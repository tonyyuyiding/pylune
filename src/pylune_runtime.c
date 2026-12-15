/*
 * pylune_runtime.c
 *
 * Dynamic CPython Stable ABI symbol resolution (dlsym / GetProcAddress),
 * fail-fast PyObject ABI verification, recursive runtime mutex, PEP 489
 * multi-phase module initialization, and GIL / allow_threads FFI primitives.
 */

#if !defined(_WIN32) && !defined(_WIN64)
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#ifndef _DARWIN_C_SOURCE
#define _DARWIN_C_SOURCE
#endif
#endif

#include "pylune_internal.h"

#include <stdio.h>

#if defined(_WIN32) || defined(_WIN64)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <psapi.h>
#else
#include <dlfcn.h>
#include <pthread.h>
#endif

pylune_pyapi_t pylune_pyapi = {0};

static int g_moonbit_initialized = 0;

#if defined(_WIN32) || defined(_WIN64)
static INIT_ONCE g_lock_once = INIT_ONCE_STATIC_INIT;
static CRITICAL_SECTION g_rt_cs;

static BOOL CALLBACK pylune_init_cs(PINIT_ONCE once, PVOID param, PVOID *ctx) {
  (void)once;
  (void)param;
  (void)ctx;
  InitializeCriticalSection(&g_rt_cs);
  return TRUE;
}

void pylune_rt_lock(void) {
  InitOnceExecuteOnce(&g_lock_once, pylune_init_cs, NULL, NULL);
  EnterCriticalSection(&g_rt_cs);
}

void pylune_rt_unlock(void) {
  LeaveCriticalSection(&g_rt_cs);
}
#else
static pthread_once_t g_lock_once = PTHREAD_ONCE_INIT;
static pthread_mutex_t g_rt_mutex;

static void pylune_init_mutex(void) {
  pthread_mutexattr_t attr;
  pthread_mutexattr_init(&attr);
  pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE);
  pthread_mutex_init(&g_rt_mutex, &attr);
  pthread_mutexattr_destroy(&attr);
}

void pylune_rt_lock(void) {
  pthread_once(&g_lock_once, pylune_init_mutex);
  pthread_mutex_lock(&g_rt_mutex);
}

void pylune_rt_unlock(void) {
  pthread_mutex_unlock(&g_rt_mutex);
}
#endif

void pylune_moonbit_once_init(void) {
  pylune_rt_lock();
  if (!g_moonbit_initialized) {
    moonbit_init();
    g_moonbit_initialized = 1;
  }
  pylune_rt_unlock();
}

#if defined(_WIN32) || defined(_WIN64)
static HMODULE g_py_dll = NULL;

static int pylune_locate_python_host(void) {
  if (g_py_dll != NULL) return 0;
  HMODULE mods[1024];
  DWORD cb_needed = 0;
  HANDLE proc = GetCurrentProcess();
  if (EnumProcessModules(proc, mods, sizeof(mods), &cb_needed)) {
    DWORD count = cb_needed / sizeof(HMODULE);
    if (count > 1024) count = 1024;
    for (DWORD i = 0; i < count; i++) {
      if (GetProcAddress(mods[i], "Py_IsInitialized") != NULL) {
        g_py_dll = mods[i];
        return 0;
      }
    }
  }
  const char *env_dll = getenv("PYLUNE_LIBPYTHON");
  if (env_dll && env_dll[0] != '\0') {
    g_py_dll = LoadLibraryA(env_dll);
    if (g_py_dll) return 0;
  }
  g_py_dll = LoadLibraryA("python3.dll");
  return g_py_dll != NULL ? 0 : -1;
}

static void *pylune_sym(const char *name) {
  if (!g_py_dll) return NULL;
  return (void *)GetProcAddress(g_py_dll, name);
}
#else
static void *g_py_dlhandle = NULL;

static void *pylune_sym(const char *name) {
  void *p = dlsym(RTLD_DEFAULT, name);
  if (!p && g_py_dlhandle != NULL) {
    p = dlsym(g_py_dlhandle, name);
  }
  return p;
}

static int pylune_locate_python_host(void) {
  if (dlsym(RTLD_DEFAULT, "Py_IsInitialized") != NULL) {
    return 0;
  }
  if (g_py_dlhandle != NULL) {
    return 0;
  }
  const char *env_lib = getenv("PYLUNE_LIBPYTHON");
  if (env_lib && env_lib[0] != '\0') {
    g_py_dlhandle = dlopen(env_lib, RTLD_NOW | RTLD_GLOBAL);
    if (g_py_dlhandle != NULL) return 0;
  }
  /* Fallback for standalone `moon test --target native`: query python3 sysconfig
   * across macOS Framework (`PYTHONFRAMEWORKPREFIX`), standard Unix (`LIBDIR`),
   * multiarch (`LIBDIR/MULTIARCH`), and `LIBPL` layouts. */
  FILE *fp = popen(
      "python3 -c \"import sys, sysconfig, pathlib; "
      "g = sysconfig.get_config_var; "
      "ld = g('LDLIBRARY') or ''; "
      "inst = g('INSTSONAME') or ld; "
      "ma = g('MULTIARCH') or ''; "
      "dirs = [g('PYTHONFRAMEWORKPREFIX'), g('LIBDIR'), g('LIBPL'), "
      "str(pathlib.Path(sys.base_prefix) / 'lib')]; "
      "subs = ('', ma) if ma else ('',); "
      "cands = [pathlib.Path(d) / s / n for d in dirs if d for s in subs for n in (ld, inst) if n]; "
      "print(next((str(p) for p in cands if p.is_file()), ''))\" 2>/dev/null",
      "r");
  if (fp != NULL) {
    char path_buf[1024];
    if (fgets(path_buf, (int)sizeof(path_buf), fp) != NULL) {
      size_t n = strlen(path_buf);
      while (n > 0 && (path_buf[n - 1] == '\n' || path_buf[n - 1] == '\r')) {
        path_buf[--n] = '\0';
      }
      if (n > 0) {
        g_py_dlhandle = dlopen(path_buf, RTLD_NOW | RTLD_GLOBAL);
      }
    }
    pclose(fp);
  }
  return (g_py_dlhandle != NULL || dlsym(RTLD_DEFAULT, "Py_IsInitialized") != NULL) ? 0 : -1;
}
#endif

#define PYLUNE_LOAD_SYM(field)                                        \
  do {                                                                \
    void *fn_ptr = pylune_sym(#field);                                \
    if (fn_ptr == NULL) {                                             \
      fprintf(stderr, "pylune: missing CPython symbol %s\n", #field); \
      return -1;                                                      \
    }                                                                 \
    memcpy((void *)&pylune_pyapi.field, &fn_ptr, sizeof(void *));     \
  } while (0)

int pylune_runtime_ensure_ready(void) {
  if (pylune_pyapi.initialized) {
    return 0;
  }
  pylune_rt_lock();
  if (pylune_pyapi.initialized) {
    pylune_rt_unlock();
    return 0;
  }

  if (pylune_locate_python_host() != 0) {
    pylune_rt_unlock();
    return -1;
  }

  PYLUNE_LOAD_SYM(Py_IsInitialized);
  PYLUNE_LOAD_SYM(Py_InitializeEx);
  PYLUNE_LOAD_SYM(Py_GetVersion);
  PYLUNE_LOAD_SYM(PyGILState_Ensure);
  PYLUNE_LOAD_SYM(PyGILState_Release);
  PYLUNE_LOAD_SYM(PyEval_SaveThread);
  PYLUNE_LOAD_SYM(PyEval_RestoreThread);

  PYLUNE_LOAD_SYM(Py_IncRef);
  PYLUNE_LOAD_SYM(Py_DecRef);

  PYLUNE_LOAD_SYM(PyModuleDef_Init);
  PYLUNE_LOAD_SYM(PyModule_New);
  PYLUNE_LOAD_SYM(PyModule_GetDict);
  PYLUNE_LOAD_SYM(PyCapsule_New);
  PYLUNE_LOAD_SYM(PyCapsule_GetPointer);
  PYLUNE_LOAD_SYM(PyCapsule_SetName);
  PYLUNE_LOAD_SYM(PyCapsule_IsValid);
  PYLUNE_LOAD_SYM(PyCFunction_NewEx);
  PYLUNE_LOAD_SYM(PyWeakref_NewRef);

  PYLUNE_LOAD_SYM(PyType_FromSpec);
  PYLUNE_LOAD_SYM(PyType_FromSpecWithBases);
  PYLUNE_LOAD_SYM(PyType_FromModuleAndSpec);
  PYLUNE_LOAD_SYM(PyType_GetSlot);
  PYLUNE_LOAD_SYM(PyObject_IsInstance);
  PYLUNE_LOAD_SYM(PyObject_Type);

  PYLUNE_LOAD_SYM(PyErr_SetString);
  PYLUNE_LOAD_SYM(PyErr_SetObject);
  PYLUNE_LOAD_SYM(PyErr_Occurred);
  PYLUNE_LOAD_SYM(PyErr_Clear);
  PYLUNE_LOAD_SYM(PyErr_Fetch);
  PYLUNE_LOAD_SYM(PyErr_NormalizeException);
  PYLUNE_LOAD_SYM(PyErr_NewException);

  PYLUNE_LOAD_SYM(PyObject_GetAttrString);
  PYLUNE_LOAD_SYM(PyObject_SetAttrString);
  PYLUNE_LOAD_SYM(PyObject_HasAttrString);
  PYLUNE_LOAD_SYM(PyObject_Call);
  PYLUNE_LOAD_SYM(PyObject_GetItem);
  PYLUNE_LOAD_SYM(PyObject_SetItem);
  PYLUNE_LOAD_SYM(PyObject_Length);
  PYLUNE_LOAD_SYM(PyObject_Str);
  PYLUNE_LOAD_SYM(PyObject_Repr);
  PYLUNE_LOAD_SYM(PyObject_RichCompareBool);
  PYLUNE_LOAD_SYM(PyObject_Hash);
  PYLUNE_LOAD_SYM(PyObject_IsTrue);
  PYLUNE_LOAD_SYM(PyCallable_Check);

  PYLUNE_LOAD_SYM(Py_BuildValue);
  PYLUNE_LOAD_SYM(PyBool_FromLong);
  PYLUNE_LOAD_SYM(PyLong_FromLongLong);
  PYLUNE_LOAD_SYM(PyLong_FromUnsignedLongLong);
  PYLUNE_LOAD_SYM(PyLong_AsLongLongAndOverflow);
  PYLUNE_LOAD_SYM(PyLong_AsUnsignedLongLong);
  PYLUNE_LOAD_SYM(PyFloat_FromDouble);
  PYLUNE_LOAD_SYM(PyFloat_AsDouble);

  PYLUNE_LOAD_SYM(PyUnicode_FromStringAndSize);
  PYLUNE_LOAD_SYM(PyUnicode_AsUTF8AndSize);
  PYLUNE_LOAD_SYM(PyBytes_FromStringAndSize);
  PYLUNE_LOAD_SYM(PyBytes_AsStringAndSize);

  PYLUNE_LOAD_SYM(PyTuple_New);
  PYLUNE_LOAD_SYM(PyTuple_Size);
  PYLUNE_LOAD_SYM(PyTuple_GetItem);
  PYLUNE_LOAD_SYM(PyTuple_SetItem);
  PYLUNE_LOAD_SYM(PyList_New);
  PYLUNE_LOAD_SYM(PyList_Size);
  PYLUNE_LOAD_SYM(PyList_GetItem);
  PYLUNE_LOAD_SYM(PyList_SetItem);
  PYLUNE_LOAD_SYM(PyList_Append);
  PYLUNE_LOAD_SYM(PyDict_New);
  PYLUNE_LOAD_SYM(PyDict_Size);
  PYLUNE_LOAD_SYM(PyDict_GetItemString);
  PYLUNE_LOAD_SYM(PyDict_SetItemString);
  PYLUNE_LOAD_SYM(PyDict_SetItem);
  PYLUNE_LOAD_SYM(PyDict_Next);
  PYLUNE_LOAD_SYM(PyDict_Keys);

  PYLUNE_LOAD_SYM(PyImport_ImportModule);

  if (!pylune_pyapi.Py_IsInitialized()) {
    pylune_pyapi.Py_InitializeEx(0);
  }

  PyGILState_STATE gstate = pylune_pyapi.PyGILState_Ensure();

  const char *ver = pylune_pyapi.Py_GetVersion();
  pylune_pyapi.py_major = 3;
  pylune_pyapi.py_minor = 10;
  if (ver != NULL) {
    int maj = 0, min = 0;
    if (sscanf(ver, "%d.%d", &maj, &min) == 2) {
      pylune_pyapi.py_major = maj;
      pylune_pyapi.py_minor = min;
    }
  }

  PyObject *builtins = pylune_pyapi.PyImport_ImportModule("builtins");
  if (!builtins) {
    pylune_pyapi.PyGILState_Release(gstate);
    pylune_rt_unlock();
    return -1;
  }

  /* Fail-fast ABI guard: reject free-threaded Python (Py_GIL_DISABLED),
   * where sizeof(PyObject) is 32 bytes instead of 16 bytes on 64-bit. */
  PyObject *type_object = pylune_pyapi.PyObject_GetAttrString(builtins, "object");
  if (type_object != NULL) {
    PyObject *bsize_obj = pylune_pyapi.PyObject_GetAttrString(type_object, "__basicsize__");
    pylune_pyapi.Py_DecRef(type_object);
    if (bsize_obj != NULL) {
      int ovf = 0;
      long long host_pyobj_size = pylune_pyapi.PyLong_AsLongLongAndOverflow(bsize_obj, &ovf);
      pylune_pyapi.Py_DecRef(bsize_obj);
      if (ovf == 0 && host_pyobj_size != (long long)sizeof(PyObject)) {
        fprintf(
            stderr,
            "pylune: incompatible PyObject header size (%lld vs %zu); "
            "free-threaded CPython (Py_GIL_DISABLED) is not supported yet\n",
            host_pyobj_size,
            sizeof(PyObject));
        pylune_pyapi.Py_DecRef(builtins);
        pylune_pyapi.PyGILState_Release(gstate);
        pylune_rt_unlock();
        return -1;
      }
    } else {
      pylune_pyapi.PyErr_Clear();
    }
  } else {
    pylune_pyapi.PyErr_Clear();
  }

  pylune_pyapi.builtins = builtins;
  pylune_pyapi.obj_none = pylune_pyapi.Py_BuildValue("");
  pylune_pyapi.obj_true = pylune_pyapi.PyBool_FromLong(1);
  pylune_pyapi.obj_false = pylune_pyapi.PyBool_FromLong(0);
  pylune_pyapi.obj_not_implemented = pylune_pyapi.PyObject_GetAttrString(builtins, "NotImplemented");
  pylune_pyapi.empty_tuple = pylune_pyapi.PyTuple_New(0);

  pylune_pyapi.type_bool = pylune_pyapi.PyObject_GetAttrString(builtins, "bool");
  pylune_pyapi.type_int = pylune_pyapi.PyObject_GetAttrString(builtins, "int");
  pylune_pyapi.type_float = pylune_pyapi.PyObject_GetAttrString(builtins, "float");
  pylune_pyapi.type_str = pylune_pyapi.PyObject_GetAttrString(builtins, "str");
  pylune_pyapi.type_bytes = pylune_pyapi.PyObject_GetAttrString(builtins, "bytes");
  pylune_pyapi.type_list = pylune_pyapi.PyObject_GetAttrString(builtins, "list");
  pylune_pyapi.type_tuple = pylune_pyapi.PyObject_GetAttrString(builtins, "tuple");
  pylune_pyapi.type_dict = pylune_pyapi.PyObject_GetAttrString(builtins, "dict");

  static const char *const exc_names[11] = {
      "RuntimeError",
      "TypeError",
      "ValueError",
      "KeyError",
      "IndexError",
      "OverflowError",
      "ZeroDivisionError",
      "AttributeError",
      "NotImplementedError",
      "MemoryError",
      "StopIteration",
  };
  for (int i = 0; i < 11; i++) {
    pylune_pyapi.exc_table[i] = pylune_pyapi.PyObject_GetAttrString(builtins, exc_names[i]);
  }

  if (pylune_init_class_helper_types() != 0 ||
      pylune_init_dlpack_exporter_type() != 0) {
    pylune_pyapi.PyGILState_Release(gstate);
    pylune_rt_unlock();
    return -1;
  }

  pylune_pyapi.initialized = 1;
  pylune_pyapi.PyGILState_Release(gstate);
  pylune_rt_unlock();
  return 0;
}

#undef PYLUNE_LOAD_SYM

PyObject *pylune_moduledef_init(
    PyModuleDef *def,
    PyModuleDef_Slot *slots_buf,
    int (*exec_fn)(PyObject *mod)) {
  if (pylune_runtime_ensure_ready() != 0) {
    return NULL;
  }
  slots_buf[0].slot = PYLUNE_Py_mod_exec;
  memcpy((void *)&slots_buf[0].value, &exec_fn, sizeof(void *));
  slots_buf[1].slot = 0;
  slots_buf[1].value = NULL;
  def->m_slots = slots_buf;
  return pylune_pyapi.PyModuleDef_Init(def);
}

MOONBIT_FFI_EXPORT int32_t pylune_ensure_ready_ffi(void) {
  return pylune_runtime_ensure_ready();
}

MOONBIT_FFI_EXPORT int32_t pylune_gil_ensure_ffi(void) {
  if (pylune_runtime_ensure_ready() != 0) return 0;
  return (int32_t)pylune_pyapi.PyGILState_Ensure();
}

MOONBIT_FFI_EXPORT void pylune_gil_release_ffi(int32_t state) {
  if (!pylune_pyapi.initialized) return;
  pylune_pyapi.PyGILState_Release((PyGILState_STATE)state);
}

MOONBIT_FFI_EXPORT void pylune_allow_threads_ffi(
    void (*tramp)(void *closure),
    void *closure) {
  if (!pylune_pyapi.initialized) {
    pylune_rt_lock();
    tramp(closure);
    pylune_rt_unlock();
    return;
  }
  void *save = pylune_pyapi.PyEval_SaveThread();
  pylune_rt_lock();
  tramp(closure);
  pylune_rt_unlock();
  pylune_pyapi.PyEval_RestoreThread(save);
}
