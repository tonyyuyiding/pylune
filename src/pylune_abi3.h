/*
 * pylune_abi3.h
 *
 * Self-contained CPython Stable ABI (PEP 384 / Py_LIMITED_API >= 0x030A0000)
 * type definitions, DLPack v1.0 C ABI structures, and dynamic symbol table.
 *
 * Zero compile-time dependency on <Python.h> or libpython.
 */

#ifndef PYLUNE_ABI3_H_INCLUDED
#define PYLUNE_ABI3_H_INCLUDED

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(_WIN32) || defined(_WIN64)
#define PYLUNE_MODINIT_EXPORT __declspec(dllexport)
#else
#define PYLUNE_MODINIT_EXPORT __attribute__((visibility("default")))
#endif

/* =========================================================================
 * 1. CPython Stable ABI Core Types & Constants (PEP 384 / PEP 489 / PEP 703)
 * ========================================================================= */

typedef ptrdiff_t Py_ssize_t;
typedef Py_ssize_t Py_hash_t;

typedef struct _typeobject PyTypeObject;

typedef struct _object {
  Py_ssize_t ob_refcnt;
  PyTypeObject *ob_type;
} PyObject;

typedef enum {
  PyGILState_LOCKED = 0,
  PyGILState_UNLOCKED = 1
} PyGILState_STATE;

typedef PyObject *(*PyCFunction)(PyObject *, PyObject *);
typedef PyObject *(*PyCFunctionFast)(PyObject *, PyObject *const *, Py_ssize_t);
typedef PyObject *(*PyCFunctionWithKeywords)(PyObject *, PyObject *, PyObject *);

typedef PyObject *(*unaryfunc)(PyObject *);
typedef PyObject *(*binaryfunc)(PyObject *, PyObject *);
typedef PyObject *(*ternaryfunc)(PyObject *, PyObject *, PyObject *);
typedef int (*inquiry)(PyObject *);
typedef Py_ssize_t (*lenfunc)(PyObject *);
typedef void (*freefunc)(void *);
typedef void (*destructor)(PyObject *);
typedef PyObject *(*reprfunc)(PyObject *);
typedef Py_hash_t (*hashfunc)(PyObject *);
typedef PyObject *(*richcmpfunc)(PyObject *, PyObject *, int);
typedef PyObject *(*descrgetfunc)(PyObject *, PyObject *, PyObject *);
typedef int (*initproc)(PyObject *, PyObject *, PyObject *);
typedef PyObject *(*newfunc)(PyTypeObject *, PyObject *, PyObject *);
typedef PyObject *(*allocfunc)(PyTypeObject *, Py_ssize_t);
typedef int (*visitproc)(PyObject *, void *);
typedef int (*traverseproc)(PyObject *, visitproc, void *);
typedef void (*PyCapsule_Destructor)(PyObject *);

typedef struct PyMethodDef {
  const char *ml_name;
  PyCFunction ml_meth;
  int ml_flags;
  const char *ml_doc;
} PyMethodDef;

/* Method calling convention flags (methodobject.h) */
#define PYLUNE_METH_VARARGS  0x0001
#define PYLUNE_METH_KEYWORDS 0x0002
#define PYLUNE_METH_NOARGS   0x0004
#define PYLUNE_METH_O        0x0008
#define PYLUNE_METH_CLASS    0x0010
#define PYLUNE_METH_STATIC   0x0020
#define PYLUNE_METH_FASTCALL 0x0080

/* PEP 489 Multi-phase module initialization structures (moduleobject.h) */
typedef struct PyModuleDef_Base {
  PyObject ob_base;
  PyObject *(*m_init)(void);
  Py_ssize_t m_index;
  PyObject *m_copy;
} PyModuleDef_Base;

#define PYLUNE_MODULEDEF_HEAD_INIT \
  { { 1, NULL }, NULL, 0, NULL }

typedef struct PyModuleDef_Slot {
  int slot;
  void *value;
} PyModuleDef_Slot;

#define PYLUNE_Py_mod_create                1
#define PYLUNE_Py_mod_exec                  2
#define PYLUNE_Py_mod_multiple_interpreters 3

typedef struct PyModuleDef {
  PyModuleDef_Base m_base;
  const char *m_name;
  const char *m_doc;
  Py_ssize_t m_size;
  PyMethodDef *m_methods;
  PyModuleDef_Slot *m_slots;
  traverseproc m_traverse;
  inquiry m_clear;
  freefunc m_free;
} PyModuleDef;

/* PEP 384 Dynamic Heap Type specification (typeslots.h / object.h) */
typedef struct {
  int slot;
  void *pfunc;
} PyType_Slot;

typedef struct {
  const char *name;
  int basicsize;
  int itemsize;
  unsigned int flags;
  PyType_Slot *slots;
} PyType_Spec;

#define PYLUNE_Py_TPFLAGS_DEFAULT  0UL
#define PYLUNE_Py_TPFLAGS_BASETYPE (1UL << 10)

/* Stable ABI Type Slot IDs (verified against CPython typeslots.h) */
#define PYLUNE_Py_mp_length      4
#define PYLUNE_Py_mp_subscript   5
#define PYLUNE_Py_sq_length      45
#define PYLUNE_Py_tp_alloc       47
#define PYLUNE_Py_tp_base        48
#define PYLUNE_Py_tp_bases       49
#define PYLUNE_Py_tp_call        50
#define PYLUNE_Py_tp_dealloc     52
#define PYLUNE_Py_tp_descr_get   54
#define PYLUNE_Py_tp_doc         56
#define PYLUNE_Py_tp_getattro    58
#define PYLUNE_Py_tp_hash        59
#define PYLUNE_Py_tp_init        60
#define PYLUNE_Py_tp_iter        62
#define PYLUNE_Py_tp_iternext    63
#define PYLUNE_Py_tp_methods     64
#define PYLUNE_Py_tp_new         65
#define PYLUNE_Py_tp_repr        66
#define PYLUNE_Py_tp_richcompare 67
#define PYLUNE_Py_tp_str         70
#define PYLUNE_Py_tp_getset      73
#define PYLUNE_Py_tp_free        74

/* Rich comparison opcodes (object.h) */
#define PYLUNE_Py_LT 0
#define PYLUNE_Py_LE 1
#define PYLUNE_Py_EQ 2
#define PYLUNE_Py_NE 3
#define PYLUNE_Py_GT 4
#define PYLUNE_Py_GE 5

/* Built-in exception codes used across the MoonBit <-> C boundary */
enum pylune_exc_kind {
  PYLUNE_EXC_RUNTIME_ERROR        = 0,
  PYLUNE_EXC_TYPE_ERROR           = 1,
  PYLUNE_EXC_VALUE_ERROR          = 2,
  PYLUNE_EXC_KEY_ERROR            = 3,
  PYLUNE_EXC_INDEX_ERROR          = 4,
  PYLUNE_EXC_OVERFLOW_ERROR       = 5,
  PYLUNE_EXC_ZERO_DIVISION_ERROR  = 6,
  PYLUNE_EXC_ATTRIBUTE_ERROR      = 7,
  PYLUNE_EXC_NOT_IMPLEMENTED      = 8,
  PYLUNE_EXC_MEMORY_ERROR         = 9,
  PYLUNE_EXC_STOP_ITERATION       = 10
};

/* =========================================================================
 * 2. DLPack C ABI Definitions (DLPack Standard v0.8 / v1.0)
 * ========================================================================= */

typedef enum {
  kDLCPU = 1,
  kDLCUDA = 2,
  kDLCUDAHost = 3,
  kDLOpenCL = 4,
  kDLVulkan = 7,
  kDLMetal = 8,
  kDLVPI = 9,
  kDLROCM = 10,
  kDLROCMHost = 11,
  kDLCUDAManaged = 13,
  kDLOneAPI = 14
} DLDeviceType;

typedef struct {
  DLDeviceType device_type;
  int32_t device_id;
} DLDevice;

typedef enum {
  kDLInt = 0U,
  kDLUInt = 1U,
  kDLFloat = 2U,
  kDLOpaqueHandle = 3U,
  kDLBfloat = 4U,
  kDLComplex = 5U,
  kDLBool = 6U
} DLDataTypeCode;

typedef struct {
  uint8_t code;
  uint8_t bits;
  uint16_t lanes;
} DLDataType;

typedef struct {
  void *data;
  DLDevice device;
  int32_t ndim;
  DLDataType dtype;
  int64_t *shape;
  int64_t *strides;
  uint64_t byte_offset;
} DLTensor;

typedef struct DLManagedTensor {
  DLTensor dl_tensor;
  void *manager_ctx;
  void (*deleter)(struct DLManagedTensor *self);
} DLManagedTensor;

/* =========================================================================
 * 3. Dynamic CPython Stable ABI Function Table & Module Entry Helpers
 * ========================================================================= */

typedef struct pylune_pyapi {
  int initialized;
  int py_major;
  int py_minor;

  /* Interpreter & GIL */
  int (*Py_IsInitialized)(void);
  void (*Py_InitializeEx)(int);
  const char *(*Py_GetVersion)(void);
  PyGILState_STATE (*PyGILState_Ensure)(void);
  void (*PyGILState_Release)(PyGILState_STATE);
  void *(*PyEval_SaveThread)(void);
  void (*PyEval_RestoreThread)(void *);

  /* Reference counting */
  void (*Py_IncRef)(PyObject *);
  void (*Py_DecRef)(PyObject *);

  /* Modules, Capsules & Functions */
  PyObject *(*PyModuleDef_Init)(PyModuleDef *);
  PyObject *(*PyModule_New)(const char *);
  PyObject *(*PyModule_GetDict)(PyObject *);
  PyObject *(*PyCapsule_New)(void *, const char *, PyCapsule_Destructor);
  void *(*PyCapsule_GetPointer)(PyObject *, const char *);
  int (*PyCapsule_SetName)(PyObject *, const char *);
  int (*PyCapsule_IsValid)(PyObject *, const char *);
  PyObject *(*PyCFunction_NewEx)(PyMethodDef *, PyObject *, PyObject *);
  PyObject *(*PyWeakref_NewRef)(PyObject *, PyObject *);

  /* Dynamic Heap Types */
  PyObject *(*PyType_FromSpec)(PyType_Spec *);
  PyObject *(*PyType_FromSpecWithBases)(PyType_Spec *, PyObject *);
  PyObject *(*PyType_FromModuleAndSpec)(PyObject *, PyType_Spec *, PyObject *);
  void *(*PyType_GetSlot)(PyTypeObject *, int);
  int (*PyObject_IsInstance)(PyObject *, PyObject *);
  PyObject *(*PyObject_Type)(PyObject *);

  /* Exceptions */
  void (*PyErr_SetString)(PyObject *, const char *);
  void (*PyErr_SetObject)(PyObject *, PyObject *);
  PyObject *(*PyErr_Occurred)(void);
  void (*PyErr_Clear)(void);
  void (*PyErr_Fetch)(PyObject **, PyObject **, PyObject **);
  void (*PyErr_NormalizeException)(PyObject **, PyObject **, PyObject **);
  PyObject *(*PyErr_NewException)(const char *, PyObject *, PyObject *);

  /* Object Protocol */
  PyObject *(*PyObject_GetAttrString)(PyObject *, const char *);
  int (*PyObject_SetAttrString)(PyObject *, const char *, PyObject *);
  int (*PyObject_HasAttrString)(PyObject *, const char *);
  PyObject *(*PyObject_Call)(PyObject *, PyObject *, PyObject *);
  PyObject *(*PyObject_GetItem)(PyObject *, PyObject *);
  int (*PyObject_SetItem)(PyObject *, PyObject *, PyObject *);
  Py_ssize_t (*PyObject_Length)(PyObject *);
  PyObject *(*PyObject_Str)(PyObject *);
  PyObject *(*PyObject_Repr)(PyObject *);
  int (*PyObject_RichCompareBool)(PyObject *, PyObject *, int);
  Py_hash_t (*PyObject_Hash)(PyObject *);
  int (*PyObject_IsTrue)(PyObject *);
  int (*PyCallable_Check)(PyObject *);

  /* Scalars */
  PyObject *(*Py_BuildValue)(const char *, ...);
  PyObject *(*PyBool_FromLong)(long);
  PyObject *(*PyLong_FromLongLong)(long long);
  PyObject *(*PyLong_FromUnsignedLongLong)(unsigned long long);
  long long (*PyLong_AsLongLongAndOverflow)(PyObject *, int *);
  unsigned long long (*PyLong_AsUnsignedLongLong)(PyObject *);
  PyObject *(*PyFloat_FromDouble)(double);
  double (*PyFloat_AsDouble)(PyObject *);

  /* Unicode & Bytes */
  PyObject *(*PyUnicode_FromStringAndSize)(const char *, Py_ssize_t);
  const char *(*PyUnicode_AsUTF8AndSize)(PyObject *, Py_ssize_t *);
  PyObject *(*PyBytes_FromStringAndSize)(const char *, Py_ssize_t);
  int (*PyBytes_AsStringAndSize)(PyObject *, char **, Py_ssize_t *);

  /* Tuple, List, Dict */
  PyObject *(*PyTuple_New)(Py_ssize_t);
  Py_ssize_t (*PyTuple_Size)(PyObject *);
  PyObject *(*PyTuple_GetItem)(PyObject *, Py_ssize_t);
  int (*PyTuple_SetItem)(PyObject *, Py_ssize_t, PyObject *);
  PyObject *(*PyList_New)(Py_ssize_t);
  Py_ssize_t (*PyList_Size)(PyObject *);
  PyObject *(*PyList_GetItem)(PyObject *, Py_ssize_t);
  int (*PyList_SetItem)(PyObject *, Py_ssize_t, PyObject *);
  int (*PyList_Append)(PyObject *, PyObject *);
  PyObject *(*PyDict_New)(void);
  Py_ssize_t (*PyDict_Size)(PyObject *);
  PyObject *(*PyDict_GetItemString)(PyObject *, const char *);
  int (*PyDict_SetItemString)(PyObject *, const char *, PyObject *);
  int (*PyDict_SetItem)(PyObject *, PyObject *, PyObject *);
  int (*PyDict_Next)(PyObject *, Py_ssize_t *, PyObject **, PyObject **);
  PyObject *(*PyDict_Keys)(PyObject *);

  /* Imports */
  PyObject *(*PyImport_ImportModule)(const char *);

  /* Cached singletons & builtin type objects (resolved via pure function calls) */
  PyObject *builtins;
  PyObject *obj_none;
  PyObject *obj_true;
  PyObject *obj_false;
  PyObject *obj_not_implemented;
  PyObject *empty_tuple;

  PyObject *type_bool;
  PyObject *type_int;
  PyObject *type_float;
  PyObject *type_str;
  PyObject *type_bytes;
  PyObject *type_list;
  PyObject *type_tuple;
  PyObject *type_dict;

  /* Cached builtin exceptions */
  PyObject *exc_table[11];

  /* Internal helper heap types */
  PyObject *method_descr_type;
  PyObject *bound_method_type;
  PyObject *field_descr_type;
  PyObject *dlpack_exporter_type;
} pylune_pyapi_t;

extern pylune_pyapi_t pylune_pyapi;

/*
 * Resolve all CPython Stable ABI symbols from the active host process (or
 * dynamically embed libpython when invoked inside standalone `moon test`),
 * initialize cached singletons, and initialize the MoonBit runtime once.
 * Returns 0 on success, -1 on failure.
 */
int pylune_runtime_ensure_ready(void);

/*
 * Helper called by generated `PyInit_<mod>` C shims: resolves CPython Stable
 * ABI symbols, populates version-appropriate PEP 489 + PEP 703 module slots
 * (including `Py_mod_gil = Py_MOD_GIL_USED` on CPython >= 3.13), and returns
 * `PyModuleDef_Init(def)`.
 */
PyObject *pylune_moduledef_init(
    PyModuleDef *def,
    PyModuleDef_Slot *slots_buf,
    int (*exec_fn)(PyObject *mod));

/* Enter / leave the MoonBit runtime inside `Py_mod_exec`. */
void pylune_moonbit_once_init(void);

#ifdef __cplusplus
}
#endif

#endif /* PYLUNE_ABI3_H_INCLUDED */
