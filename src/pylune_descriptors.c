/*
 * pylune_descriptors.c
 *
 * Module-level closure trampolines (`PyCFunction_NewEx` + `PyCapsule`) and
 * internal Python descriptor heap types (`_MethodDescriptor`, `_BoundMethod`,
 * `_FieldDescriptor`) supporting bound/unbound method calls without reference
 * cycles (`PyWeakref_NewRef`) and O(1) ADT field projection.
 */

#include "pylune_internal.h"

/* =========================================================================
 * 1. Module Function Trampoline (`PyCFunction_NewEx` + `PyCapsule`)
 * ========================================================================= */

typedef struct {
  PyMethodDef def;
  char *name;
  char *doc;
  pylune_mbt_fn_tramp_t tramp;
  void *mbt_closure;
} PyluneFuncCapsule;

static const char *const PYLUNE_FN_CAP_NAME = "pylune._fn_closure";

static void pylune_fn_capsule_destructor(PyObject *cap) {
  PyluneFuncCapsule *payload = (PyluneFuncCapsule *)pylune_pyapi.PyCapsule_GetPointer(
      cap, PYLUNE_FN_CAP_NAME);
  if (!payload) {
    pylune_pyapi.PyErr_Clear();
    return;
  }
  if (payload->mbt_closure != NULL) {
    moonbit_decref(payload->mbt_closure);
    payload->mbt_closure = NULL;
  }
  free(payload->name);
  free(payload->doc);
  free(payload);
}

static PyObject *pylune_cfunc_fastcall_trampoline(
    PyObject *self_capsule,
    PyObject *const *args,
    Py_ssize_t nargs) {
  PyluneFuncCapsule *payload = (PyluneFuncCapsule *)pylune_pyapi.PyCapsule_GetPointer(
      self_capsule, PYLUNE_FN_CAP_NAME);
  if (!payload || !payload->mbt_closure) {
    return NULL;
  }
  void *closure = payload->mbt_closure;
  /* Re-entrancy guard: retain closure across callback execution */
  moonbit_incref(closure);
  PyObject *res = (PyObject *)payload->tramp(closure, (void *)args, (int32_t)nargs);
  moonbit_decref(closure);
  return res;
}

PyObject *pylune_make_cfunction(
    PyObject *mod_or_null,
    moonbit_bytes_t name_utf8,
    moonbit_bytes_t doc_utf8,
    pylune_mbt_fn_tramp_t tramp,
    void *mbt_closure /* #owned +1 */) {
  PyluneFuncCapsule *payload = (PyluneFuncCapsule *)calloc(1, sizeof(PyluneFuncCapsule));
  if (!payload) {
    moonbit_decref(mbt_closure);
    pylune_pyapi.PyErr_SetString(pylune_pyapi.exc_table[PYLUNE_EXC_MEMORY_ERROR], "out of memory");
    return NULL;
  }
  payload->name = pylune_bytes_to_cstr(name_utf8);
  payload->doc = pylune_bytes_to_cstr(doc_utf8);
  payload->tramp = tramp;
  payload->mbt_closure = mbt_closure;

  payload->def.ml_name = payload->name;
  PyCFunctionFast fast_fn = pylune_cfunc_fastcall_trampoline;
  memcpy((void *)&payload->def.ml_meth, &fast_fn, sizeof(void *));
  payload->def.ml_flags = PYLUNE_METH_FASTCALL;
  payload->def.ml_doc = (payload->doc && payload->doc[0] != '\0') ? payload->doc : NULL;

  PyObject *cap = pylune_pyapi.PyCapsule_New(
      payload, PYLUNE_FN_CAP_NAME, pylune_fn_capsule_destructor);
  if (!cap) {
    moonbit_decref(mbt_closure);
    free(payload->name);
    free(payload->doc);
    free(payload);
    return NULL;
  }
  PyObject *fn_obj = pylune_pyapi.PyCFunction_NewEx(&payload->def, cap, mod_or_null);
  pylune_pyapi.Py_DecRef(cap);
  return fn_obj;
}

MOONBIT_FFI_EXPORT int32_t pylune_module_add_fn_ffi(
    void *mod_raw,
    moonbit_bytes_t name_utf8,
    moonbit_bytes_t doc_utf8,
    pylune_mbt_fn_tramp_t tramp,
    void *mbt_closure /* #owned */) {
  PyObject *fn_obj = pylune_make_cfunction(
      (PyObject *)mod_raw, name_utf8, doc_utf8, tramp, mbt_closure);
  if (!fn_obj) return -1;
  char *cname = pylune_bytes_to_cstr(name_utf8);
  int rc = pylune_pyapi.PyObject_SetAttrString((PyObject *)mod_raw, cname, fn_obj);
  free(cname);
  pylune_pyapi.Py_DecRef(fn_obj);
  return (int32_t)rc;
}

MOONBIT_FFI_EXPORT int32_t pylune_module_add_obj_ffi(
    void *mod_raw,
    moonbit_bytes_t name_utf8,
    void *val_raw) {
  char *cname = pylune_bytes_to_cstr(name_utf8);
  if (!cname) return -1;
  int rc = pylune_pyapi.PyObject_SetAttrString(
      (PyObject *)mod_raw, cname, (PyObject *)val_raw);
  free(cname);
  return (int32_t)rc;
}

MOONBIT_FFI_EXPORT void *pylune_new_exception_ffi(
    moonbit_bytes_t qualname_utf8,
    void *base_raw) {
  char *cname = pylune_bytes_to_cstr(qualname_utf8);
  if (!cname) return NULL;
  PyObject *exc = pylune_pyapi.PyErr_NewException(
      cname, (PyObject *)base_raw, NULL);
  free(cname);
  return exc;
}

/* =========================================================================
 * 2. Descriptor Heap Types (Method Descriptor, Bound Method, ADT Field Descr)
 * ========================================================================= */

typedef struct {
  PyObject ob_base;
  PyluneMethodDescrObject *descr;
  PyObject *self_inst;
} PyluneBoundMethodObject;

static void pylune_method_descr_dealloc(PyObject *self) {
  PyluneMethodDescrObject *d = (PyluneMethodDescrObject *)self;
  PyTypeObject *tp = self->ob_type;
  if (d->mbt_closure) {
    void *c = d->mbt_closure;
    d->mbt_closure = NULL;
    moonbit_decref(c);
  }
  if (d->owner_weakref) {
    PyObject *ow = d->owner_weakref;
    d->owner_weakref = NULL;
    pylune_pyapi.Py_DecRef(ow);
  }
  free(d->name);
  free(d->doc);
  freefunc tp_free = (freefunc)pylune_pyapi.PyType_GetSlot(tp, PYLUNE_Py_tp_free);
  tp_free(self);
  pylune_pyapi.Py_DecRef((PyObject *)tp);
}

static void pylune_bound_method_dealloc(PyObject *self) {
  PyluneBoundMethodObject *bm = (PyluneBoundMethodObject *)self;
  PyTypeObject *tp = self->ob_type;
  if (bm->descr) {
    PyObject *d = (PyObject *)bm->descr;
    bm->descr = NULL;
    pylune_pyapi.Py_DecRef(d);
  }
  if (bm->self_inst) {
    PyObject *inst = bm->self_inst;
    bm->self_inst = NULL;
    pylune_pyapi.Py_DecRef(inst);
  }
  freefunc tp_free = (freefunc)pylune_pyapi.PyType_GetSlot(tp, PYLUNE_Py_tp_free);
  tp_free(self);
  pylune_pyapi.Py_DecRef((PyObject *)tp);
}

static PyObject *pylune_method_descr_get(PyObject *self, PyObject *obj, PyObject *type) {
  (void)type;
  if (obj == NULL || obj == pylune_pyapi.obj_none) {
    pylune_pyapi.Py_IncRef(self);
    return self;
  }
  PyTypeObject *bm_tp = (PyTypeObject *)pylune_pyapi.bound_method_type;
  allocfunc tp_alloc = (allocfunc)pylune_pyapi.PyType_GetSlot(bm_tp, PYLUNE_Py_tp_alloc);
  PyluneBoundMethodObject *bm = (PyluneBoundMethodObject *)tp_alloc(bm_tp, 0);
  if (!bm) return NULL;
  pylune_pyapi.Py_IncRef(self);
  pylune_pyapi.Py_IncRef(obj);
  bm->descr = (PyluneMethodDescrObject *)self;
  bm->self_inst = obj;
  return (PyObject *)bm;
}

static PyObject *pylune_invoke_method_with_tuple(
    PyluneMethodDescrObject *d,
    PyObject *self_inst,
    PyObject *args_tuple,
    Py_ssize_t offset,
    PyObject *kwds) {
  if (kwds != NULL && pylune_pyapi.PyDict_Size(kwds) > 0) {
    pylune_pyapi.PyErr_SetString(
        pylune_pyapi.exc_table[PYLUNE_EXC_TYPE_ERROR],
        "keyword arguments are not supported by this method");
    return NULL;
  }
  if (d->owner_weakref) {
    PyObject *owner_tp = pylune_pyapi.PyObject_Call(
        d->owner_weakref, pylune_pyapi.empty_tuple, NULL);
    if (!owner_tp) return NULL;
    int valid = (owner_tp != pylune_pyapi.obj_none) &&
                (pylune_pyapi.PyObject_IsInstance(self_inst, owner_tp) == 1);
    pylune_pyapi.Py_DecRef(owner_tp);
    if (!valid) {
      pylune_pyapi.PyErr_SetString(
          pylune_pyapi.exc_table[PYLUNE_EXC_TYPE_ERROR],
          "descriptor received an incompatible 'self' instance type");
      return NULL;
    }
  }
  Py_ssize_t total = pylune_pyapi.PyTuple_Size(args_tuple);
  Py_ssize_t nargs = total - offset;
  if (nargs < 0) nargs = 0;
  PyObject *stack_args[8];
  PyObject **fast_args = NULL;
  if (nargs > 0) {
    fast_args = (nargs <= 8) ? stack_args : (PyObject **)malloc((size_t)nargs * sizeof(PyObject *));
    if (!fast_args) {
      pylune_pyapi.PyErr_SetString(pylune_pyapi.exc_table[PYLUNE_EXC_MEMORY_ERROR], "out of memory");
      return NULL;
    }
    for (Py_ssize_t i = 0; i < nargs; i++) {
      fast_args[i] = pylune_pyapi.PyTuple_GetItem(args_tuple, offset + i);
    }
  }
  void *c = d->mbt_closure;
  moonbit_incref(c);
  PyObject *res = (PyObject *)d->tramp(c, self_inst, fast_args, (int32_t)nargs);
  moonbit_decref(c);
  if (nargs > 8) free(fast_args);
  return res;
}

static PyObject *pylune_method_descr_call(PyObject *self, PyObject *args, PyObject *kwds) {
  PyluneMethodDescrObject *d = (PyluneMethodDescrObject *)self;
  Py_ssize_t total = pylune_pyapi.PyTuple_Size(args);
  if (total < 1) {
    pylune_pyapi.PyErr_SetString(
        pylune_pyapi.exc_table[PYLUNE_EXC_TYPE_ERROR],
        "unbound method requires a 'self' instance argument");
    return NULL;
  }
  PyObject *inst = pylune_pyapi.PyTuple_GetItem(args, 0);
  return pylune_invoke_method_with_tuple(d, inst, args, 1, kwds);
}

static PyObject *pylune_bound_method_call(PyObject *self, PyObject *args, PyObject *kwds) {
  PyluneBoundMethodObject *bm = (PyluneBoundMethodObject *)self;
  return pylune_invoke_method_with_tuple(bm->descr, bm->self_inst, args, 0, kwds);
}

static void pylune_field_descr_dealloc(PyObject *self) {
  PyTypeObject *tp = self->ob_type;
  freefunc tp_free = (freefunc)pylune_pyapi.PyType_GetSlot(tp, PYLUNE_Py_tp_free);
  tp_free(self);
  pylune_pyapi.Py_DecRef((PyObject *)tp);
}

static PyObject *pylune_field_descr_get(PyObject *self, PyObject *obj, PyObject *type) {
  (void)type;
  if (obj == NULL || obj == pylune_pyapi.obj_none) {
    pylune_pyapi.Py_IncRef(self);
    return self;
  }
  PyluneFieldDescrObject *fd = (PyluneFieldDescrObject *)self;
  PyluneInstanceObject *inst = (PyluneInstanceObject *)obj;
  if (!inst->fields_tuple ||
      fd->field_index < 0 ||
      fd->field_index >= pylune_pyapi.PyTuple_Size(inst->fields_tuple)) {
    pylune_pyapi.PyErr_SetString(
        pylune_pyapi.exc_table[PYLUNE_EXC_ATTRIBUTE_ERROR],
        "ADT variant field out of range");
    return NULL;
  }
  PyObject *val = pylune_pyapi.PyTuple_GetItem(inst->fields_tuple, (Py_ssize_t)fd->field_index);
  pylune_pyapi.Py_IncRef(val);
  return val;
}

int pylune_init_class_helper_types(void) {
  PyType_Slot md_slots[] = {
      {PYLUNE_Py_tp_dealloc, (void *)pylune_method_descr_dealloc},
      {PYLUNE_Py_tp_descr_get, (void *)pylune_method_descr_get},
      {PYLUNE_Py_tp_call, (void *)pylune_method_descr_call},
      {0, NULL}};
  PyType_Spec md_spec = {
      "pylune._MethodDescriptor",
      (int)sizeof(PyluneMethodDescrObject),
      0,
      PYLUNE_Py_TPFLAGS_DEFAULT,
      md_slots};
  pylune_pyapi.method_descr_type = pylune_pyapi.PyType_FromSpec(&md_spec);
  if (!pylune_pyapi.method_descr_type) return -1;

  PyType_Slot bm_slots[] = {
      {PYLUNE_Py_tp_dealloc, (void *)pylune_bound_method_dealloc},
      {PYLUNE_Py_tp_call, (void *)pylune_bound_method_call},
      {0, NULL}};
  PyType_Spec bm_spec = {
      "pylune._BoundMethod",
      (int)sizeof(PyluneBoundMethodObject),
      0,
      PYLUNE_Py_TPFLAGS_DEFAULT,
      bm_slots};
  pylune_pyapi.bound_method_type = pylune_pyapi.PyType_FromSpec(&bm_spec);
  if (!pylune_pyapi.bound_method_type) return -1;

  PyType_Slot fd_slots[] = {
      {PYLUNE_Py_tp_dealloc, (void *)pylune_field_descr_dealloc},
      {PYLUNE_Py_tp_descr_get, (void *)pylune_field_descr_get},
      {0, NULL}};
  PyType_Spec fd_spec = {
      "pylune._FieldDescriptor",
      (int)sizeof(PyluneFieldDescrObject),
      0,
      PYLUNE_Py_TPFLAGS_DEFAULT,
      fd_slots};
  pylune_pyapi.field_descr_type = pylune_pyapi.PyType_FromSpec(&fd_spec);
  if (!pylune_pyapi.field_descr_type) return -1;

  return 0;
}
