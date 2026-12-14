/*
 * pylune_dlpack.c
 *
 * Bidirectional zero-copy DLPack (v0.8 / v1.0) tensor interoperability:
 *   1. Producer (`pylune.DLPackBuffer`): exposes MoonBit `FixedArray` / `Bytes`
 *      memory directly to `numpy.from_dlpack` / `torch.from_dlpack`.
 *   2. Consumer (`PyluneDLPackBox`): imports any Python `__dlpack__` tensor into
 *      MoonBit for zero-copy in-place reads, writes, and numerical kernels.
 */

#include "pylune_internal.h"

/* =========================================================================
 * 1. DLPack Producer Python Heap Type (`pylune.DLPackBuffer`)
 * ========================================================================= */

typedef struct {
  PyObject ob_base;
  void *mbt_owner;
  void *data_ptr;
  DLDataType dtype;
  int32_t ndim;
  int64_t shape[8];
  int64_t strides[8];
  int64_t numel;
  size_t byte_length;
} PyluneDLPackExporterObject;

typedef struct {
  DLManagedTensor managed;
  void *mbt_owner;
  int64_t shape[8];
  int64_t strides[8];
} PyluneExportedDLPack;

static void pylune_exported_dlpack_deleter(struct DLManagedTensor *self) {
  if (!self) return;
  PyluneExportedDLPack *exp = (PyluneExportedDLPack *)self->manager_ctx;
  if (!exp) return;
  if (exp->mbt_owner != NULL) {
    void *owner = exp->mbt_owner;
    exp->mbt_owner = NULL;
    if (pylune_pyapi.initialized && pylune_pyapi.Py_IsInitialized()) {
      PyGILState_STATE gstate = pylune_pyapi.PyGILState_Ensure();
      moonbit_decref(owner);
      pylune_pyapi.PyGILState_Release(gstate);
    } else {
      moonbit_decref(owner);
    }
  }
  free(exp);
}

static void pylune_unconsumed_dltensor_destructor(PyObject *cap) {
  /* Per DLPack spec: invoke deleter only if capsule was NOT renamed to "used_dltensor" */
  if (pylune_pyapi.PyCapsule_IsValid(cap, "dltensor")) {
    DLManagedTensor *m = (DLManagedTensor *)pylune_pyapi.PyCapsule_GetPointer(cap, "dltensor");
    if (m && m->deleter) {
      m->deleter(m);
    }
  } else {
    pylune_pyapi.PyErr_Clear();
  }
}

static void pylune_dlpack_exporter_dealloc(PyObject *self) {
  PyluneDLPackExporterObject *e = (PyluneDLPackExporterObject *)self;
  PyTypeObject *tp = self->ob_type;
  if (e->mbt_owner != NULL) {
    void *o = e->mbt_owner;
    e->mbt_owner = NULL;
    moonbit_decref(o);
  }
  freefunc tp_free = (freefunc)pylune_pyapi.PyType_GetSlot(tp, PYLUNE_Py_tp_free);
  tp_free(self);
  pylune_pyapi.Py_DecRef((PyObject *)tp);
}

static PyObject *pylune_dlpack_exporter_dunder_dlpack(
    PyObject *self, PyObject *args, PyObject *kwds) {
  (void)args;
  (void)kwds;
  PyluneDLPackExporterObject *e = (PyluneDLPackExporterObject *)self;
  PyluneExportedDLPack *exp = (PyluneExportedDLPack *)calloc(1, sizeof(PyluneExportedDLPack));
  if (!exp) {
    pylune_pyapi.PyErr_SetString(pylune_pyapi.exc_table[PYLUNE_EXC_MEMORY_ERROR], "out of memory");
    return NULL;
  }
  moonbit_incref(e->mbt_owner);
  exp->mbt_owner = e->mbt_owner;
  for (int32_t i = 0; i < e->ndim; i++) {
    exp->shape[i] = e->shape[i];
    exp->strides[i] = e->strides[i];
  }

  exp->managed.dl_tensor.data = e->data_ptr;
  exp->managed.dl_tensor.device.device_type = kDLCPU;
  exp->managed.dl_tensor.device.device_id = 0;
  exp->managed.dl_tensor.ndim = e->ndim;
  exp->managed.dl_tensor.dtype = e->dtype;
  exp->managed.dl_tensor.shape = exp->shape;
  exp->managed.dl_tensor.strides = exp->strides;
  exp->managed.dl_tensor.byte_offset = 0;
  exp->managed.manager_ctx = exp;
  exp->managed.deleter = pylune_exported_dlpack_deleter;

  PyObject *cap = pylune_pyapi.PyCapsule_New(
      &exp->managed, "dltensor", pylune_unconsumed_dltensor_destructor);
  if (!cap) {
    pylune_exported_dlpack_deleter(&exp->managed);
    return NULL;
  }
  return cap;
}

static PyObject *pylune_dlpack_exporter_dunder_device(PyObject *self, PyObject *unused) {
  (void)self;
  (void)unused;
  PyObject *tup = pylune_pyapi.PyTuple_New(2);
  if (!tup) return NULL;
  pylune_pyapi.PyTuple_SetItem(tup, 0, pylune_pyapi.PyLong_FromLongLong(1));
  pylune_pyapi.PyTuple_SetItem(tup, 1, pylune_pyapi.PyLong_FromLongLong(0));
  return tup;
}

static PyObject *pylune_dlpack_exporter_data_ptr(PyObject *self, PyObject *unused) {
  (void)unused;
  PyluneDLPackExporterObject *e = (PyluneDLPackExporterObject *)self;
  return pylune_pyapi.PyLong_FromUnsignedLongLong((unsigned long long)(uintptr_t)e->data_ptr);
}

static PyObject *pylune_dlpack_exporter_shape(PyObject *self, PyObject *unused) {
  (void)unused;
  PyluneDLPackExporterObject *e = (PyluneDLPackExporterObject *)self;
  PyObject *tup = pylune_pyapi.PyTuple_New((Py_ssize_t)e->ndim);
  if (!tup) return NULL;
  for (int32_t i = 0; i < e->ndim; i++) {
    pylune_pyapi.PyTuple_SetItem(
        tup, (Py_ssize_t)i, pylune_pyapi.PyLong_FromLongLong((long long)e->shape[i]));
  }
  return tup;
}

static Py_ssize_t pylune_dlpack_exporter_len(PyObject *self) {
  PyluneDLPackExporterObject *e = (PyluneDLPackExporterObject *)self;
  return e->ndim > 0 ? (Py_ssize_t)e->shape[0] : 0;
}

static PyMethodDef g_dlpack_exporter_methods[] = {
    {"__dlpack__", (PyCFunction)(void (*)(void))pylune_dlpack_exporter_dunder_dlpack,
     PYLUNE_METH_VARARGS | PYLUNE_METH_KEYWORDS, "Export zero-copy DLPack capsule"},
    {"__dlpack_device__", pylune_dlpack_exporter_dunder_device,
     PYLUNE_METH_NOARGS, "Return DLPack (device_type, device_id) tuple"},
    {"data_ptr", pylune_dlpack_exporter_data_ptr,
     PYLUNE_METH_NOARGS, "Return raw memory address of underlying MoonBit buffer"},
    {"shape", pylune_dlpack_exporter_shape,
     PYLUNE_METH_NOARGS, "Return tensor shape tuple"},
    {NULL, NULL, 0, NULL}};

int pylune_init_dlpack_exporter_type(void) {
  PyType_Slot dl_slots[] = {
      {PYLUNE_Py_tp_dealloc, (void *)pylune_dlpack_exporter_dealloc},
      {PYLUNE_Py_tp_methods, (void *)g_dlpack_exporter_methods},
      {PYLUNE_Py_sq_length, (void *)pylune_dlpack_exporter_len},
      {0, NULL}};
  PyType_Spec dl_spec = {
      "pylune.DLPackBuffer",
      (int)sizeof(PyluneDLPackExporterObject),
      0,
      PYLUNE_Py_TPFLAGS_DEFAULT,
      dl_slots};
  pylune_pyapi.dlpack_exporter_type = pylune_pyapi.PyType_FromSpec(&dl_spec);
  return pylune_pyapi.dlpack_exporter_type != NULL ? 0 : -1;
}

static PyObject *pylune_make_dlpack_exporter(
    void *mbt_owner /* #owned */,
    void *data_ptr,
    uint8_t code,
    uint8_t bits,
    const int64_t *shape,
    int32_t ndim,
    size_t elem_bytes) {
  if (ndim < 1 || ndim > 8) {
    moonbit_decref(mbt_owner);
    pylune_pyapi.PyErr_SetString(
        pylune_pyapi.exc_table[PYLUNE_EXC_VALUE_ERROR],
        "DLPack exporter supports 1 <= ndim <= 8");
    return NULL;
  }
  PyTypeObject *tp = (PyTypeObject *)pylune_pyapi.dlpack_exporter_type;
  allocfunc tp_alloc = (allocfunc)pylune_pyapi.PyType_GetSlot(tp, PYLUNE_Py_tp_alloc);
  PyluneDLPackExporterObject *e = (PyluneDLPackExporterObject *)tp_alloc(tp, 0);
  if (!e) {
    moonbit_decref(mbt_owner);
    return NULL;
  }
  e->mbt_owner = mbt_owner;
  e->data_ptr = data_ptr;
  e->dtype.code = code;
  e->dtype.bits = bits;
  e->dtype.lanes = 1;
  e->ndim = ndim;

  int64_t total = 1;
  for (int32_t i = 0; i < ndim; i++) {
    e->shape[i] = shape[i];
    total *= shape[i];
  }
  int64_t stride = 1;
  for (int32_t i = ndim - 1; i >= 0; i--) {
    e->strides[i] = stride;
    stride *= shape[i];
  }
  e->numel = total;
  e->byte_length = (size_t)total * elem_bytes;
  return (PyObject *)e;
}

MOONBIT_FFI_EXPORT void *pylune_dlpack_export_f64_ffi(
    double *mbt_arr /* #owned FixedArray[Double] */,
    int64_t *shape_arr /* #borrow FixedArray[Int64] */,
    int32_t ndim) {
  return pylune_make_dlpack_exporter(
      (void *)mbt_arr, (void *)mbt_arr, (uint8_t)kDLFloat, 64, shape_arr, ndim, sizeof(double));
}

MOONBIT_FFI_EXPORT void *pylune_dlpack_export_i64_ffi(
    int64_t *mbt_arr /* #owned FixedArray[Int64] */,
    int64_t *shape_arr /* #borrow FixedArray[Int64] */,
    int32_t ndim) {
  return pylune_make_dlpack_exporter(
      (void *)mbt_arr, (void *)mbt_arr, (uint8_t)kDLInt, 64, shape_arr, ndim, sizeof(int64_t));
}

MOONBIT_FFI_EXPORT void *pylune_dlpack_export_u8_ffi(
    moonbit_bytes_t mbt_bytes /* #owned Bytes */,
    int64_t len) {
  int64_t shape1[1] = {len};
  return pylune_make_dlpack_exporter(
      (void *)mbt_bytes, (void *)mbt_bytes, (uint8_t)kDLUInt, 8, shape1, 1, sizeof(uint8_t));
}

/* =========================================================================
 * 2. DLPack Consumer External Object (`PyluneDLPackBox`) & Zero-Copy Kernels
 * ========================================================================= */

typedef struct {
  DLManagedTensor *managed;
  int64_t numel;
  int32_t is_contiguous;
} PyluneDLPackBox;

static void pylune_dlpack_release_inner(PyluneDLPackBox *box) {
  if (box && box->managed != NULL) {
    DLManagedTensor *m = box->managed;
    box->managed = NULL;
    if (m->deleter != NULL) {
      if (pylune_pyapi.initialized && pylune_pyapi.Py_IsInitialized()) {
        PyGILState_STATE gstate = pylune_pyapi.PyGILState_Ensure();
        m->deleter(m);
        pylune_pyapi.PyGILState_Release(gstate);
      } else {
        m->deleter(m);
      }
    }
  }
}

static void pylune_dlpack_finalizer(void *self) {
  pylune_dlpack_release_inner((PyluneDLPackBox *)self);
}

static void pylune_compute_tensor_meta(
    const DLTensor *t, int64_t *numel_out, int32_t *contig_out) {
  int64_t total = 1;
  for (int32_t i = 0; i < t->ndim; i++) {
    int64_t d = t->shape ? t->shape[i] : 0;
    if (d < 0) d = 0;
    total *= d;
  }
  *numel_out = total;

  if (t->strides == NULL || t->ndim <= 0 || total == 0) {
    *contig_out = 1;
    return;
  }
  int64_t expected_stride = 1;
  int32_t contig = 1;
  for (int32_t i = t->ndim - 1; i >= 0; i--) {
    if (t->shape[i] > 1 && t->strides[i] != expected_stride) {
      contig = 0;
      break;
    }
    expected_stride *= t->shape[i];
  }
  *contig_out = contig;
}

MOONBIT_FFI_EXPORT void *pylune_dlpack_import_ffi(void *src_raw, int32_t *status_out) {
  PyObject *src = (PyObject *)src_raw;
  if (!src) {
    *status_out = 1;
    return moonbit_make_external_object(pylune_dlpack_finalizer, (uint32_t)sizeof(PyluneDLPackBox));
  }

  PyObject *cap = NULL;
  if (pylune_pyapi.PyCapsule_IsValid(src, "dltensor")) {
    pylune_pyapi.Py_IncRef(src);
    cap = src;
  } else {
    PyObject *dl_fn = pylune_pyapi.PyObject_GetAttrString(src, "__dlpack__");
    if (!dl_fn) {
      pylune_pyapi.PyErr_Clear();
      *status_out = 1;
      PyluneDLPackBox *empty = (PyluneDLPackBox *)moonbit_make_external_object(
          pylune_dlpack_finalizer, (uint32_t)sizeof(PyluneDLPackBox));
      empty->managed = NULL;
      empty->numel = 0;
      empty->is_contiguous = 0;
      return empty;
    }
    cap = pylune_pyapi.PyObject_Call(dl_fn, pylune_pyapi.empty_tuple, NULL);
    pylune_pyapi.Py_DecRef(dl_fn);
    if (!cap) {
      pylune_pyapi.PyErr_Clear();
      *status_out = 2;
      PyluneDLPackBox *empty = (PyluneDLPackBox *)moonbit_make_external_object(
          pylune_dlpack_finalizer, (uint32_t)sizeof(PyluneDLPackBox));
      empty->managed = NULL;
      empty->numel = 0;
      empty->is_contiguous = 0;
      return empty;
    }
  }

  DLManagedTensor *managed = (DLManagedTensor *)pylune_pyapi.PyCapsule_GetPointer(cap, "dltensor");
  if (!managed) {
    pylune_pyapi.PyErr_Clear();
    pylune_pyapi.Py_DecRef(cap);
    *status_out = 2;
    PyluneDLPackBox *empty = (PyluneDLPackBox *)moonbit_make_external_object(
        pylune_dlpack_finalizer, (uint32_t)sizeof(PyluneDLPackBox));
    empty->managed = NULL;
    empty->numel = 0;
    empty->is_contiguous = 0;
    return empty;
  }

  if (managed->dl_tensor.device.device_type != kDLCPU) {
    pylune_pyapi.Py_DecRef(cap);
    *status_out = 3;
    PyluneDLPackBox *empty = (PyluneDLPackBox *)moonbit_make_external_object(
        pylune_dlpack_finalizer, (uint32_t)sizeof(PyluneDLPackBox));
    empty->managed = NULL;
    empty->numel = 0;
    empty->is_contiguous = 0;
    return empty;
  }

  pylune_pyapi.PyCapsule_SetName(cap, "used_dltensor");
  pylune_pyapi.Py_DecRef(cap);

  PyluneDLPackBox *box = (PyluneDLPackBox *)moonbit_make_external_object(
      pylune_dlpack_finalizer, (uint32_t)sizeof(PyluneDLPackBox));
  box->managed = managed;
  pylune_compute_tensor_meta(&managed->dl_tensor, &box->numel, &box->is_contiguous);
  *status_out = 0;
  return box;
}

static inline uint8_t *pylune_dl_base_ptr(const PyluneDLPackBox *box) {
  if (!box || !box->managed || !box->managed->dl_tensor.data) return NULL;
  return (uint8_t *)box->managed->dl_tensor.data + box->managed->dl_tensor.byte_offset;
}

MOONBIT_FFI_EXPORT void pylune_dlpack_close_ffi(void *box_ptr) {
  pylune_dlpack_release_inner((PyluneDLPackBox *)box_ptr);
}

MOONBIT_FFI_EXPORT int32_t pylune_dlpack_is_closed_ffi(void *box_ptr) {
  PyluneDLPackBox *box = (PyluneDLPackBox *)box_ptr;
  return (!box || box->managed == NULL) ? 1 : 0;
}

MOONBIT_FFI_EXPORT int32_t pylune_dlpack_ndim_ffi(void *box_ptr) {
  PyluneDLPackBox *box = (PyluneDLPackBox *)box_ptr;
  return (box && box->managed) ? box->managed->dl_tensor.ndim : 0;
}

MOONBIT_FFI_EXPORT int32_t pylune_dlpack_dtype_code_ffi(void *box_ptr) {
  PyluneDLPackBox *box = (PyluneDLPackBox *)box_ptr;
  return (box && box->managed) ? (int32_t)box->managed->dl_tensor.dtype.code : -1;
}

MOONBIT_FFI_EXPORT int32_t pylune_dlpack_dtype_bits_ffi(void *box_ptr) {
  PyluneDLPackBox *box = (PyluneDLPackBox *)box_ptr;
  return (box && box->managed) ? (int32_t)box->managed->dl_tensor.dtype.bits : 0;
}

MOONBIT_FFI_EXPORT int32_t pylune_dlpack_dtype_lanes_ffi(void *box_ptr) {
  PyluneDLPackBox *box = (PyluneDLPackBox *)box_ptr;
  return (box && box->managed) ? (int32_t)box->managed->dl_tensor.dtype.lanes : 0;
}

MOONBIT_FFI_EXPORT int64_t pylune_dlpack_numel_ffi(void *box_ptr) {
  PyluneDLPackBox *box = (PyluneDLPackBox *)box_ptr;
  return (box && box->managed) ? box->numel : 0;
}

MOONBIT_FFI_EXPORT int32_t pylune_dlpack_is_contiguous_ffi(void *box_ptr) {
  PyluneDLPackBox *box = (PyluneDLPackBox *)box_ptr;
  return (box && box->managed) ? box->is_contiguous : 0;
}

MOONBIT_FFI_EXPORT int64_t pylune_dlpack_shape_at_ffi(void *box_ptr, int32_t dim) {
  PyluneDLPackBox *box = (PyluneDLPackBox *)box_ptr;
  if (!box || !box->managed || dim < 0 || dim >= box->managed->dl_tensor.ndim) return 0;
  return box->managed->dl_tensor.shape[dim];
}

MOONBIT_FFI_EXPORT uint64_t pylune_dlpack_data_addr_ffi(void *box_ptr) {
  return (uint64_t)(uintptr_t)pylune_dl_base_ptr((PyluneDLPackBox *)box_ptr);
}

MOONBIT_FFI_EXPORT double pylune_dlpack_f64_get_ffi(void *box_ptr, int64_t idx) {
  double *p = (double *)pylune_dl_base_ptr((PyluneDLPackBox *)box_ptr);
  return p[idx];
}

MOONBIT_FFI_EXPORT void pylune_dlpack_f64_set_ffi(void *box_ptr, int64_t idx, double val) {
  double *p = (double *)pylune_dl_base_ptr((PyluneDLPackBox *)box_ptr);
  p[idx] = val;
}

MOONBIT_FFI_EXPORT void pylune_dlpack_f64_scale_add_inplace_ffi(
    void *box_ptr, double scale, double bias) {
  PyluneDLPackBox *box = (PyluneDLPackBox *)box_ptr;
  double *p = (double *)pylune_dl_base_ptr(box);
  int64_t n = box->numel;
  for (int64_t i = 0; i < n; i++) {
    p[i] = p[i] * scale + bias;
  }
}

MOONBIT_FFI_EXPORT void pylune_dlpack_f64_axpy_inplace_ffi(
    void *y_box_ptr, double alpha, void *x_box_ptr) {
  PyluneDLPackBox *y_box = (PyluneDLPackBox *)y_box_ptr;
  PyluneDLPackBox *x_box = (PyluneDLPackBox *)x_box_ptr;
  double *y = (double *)pylune_dl_base_ptr(y_box);
  const double *x = (const double *)pylune_dl_base_ptr(x_box);
  int64_t n = y_box->numel;
  for (int64_t i = 0; i < n; i++) {
    y[i] += alpha * x[i];
  }
}

MOONBIT_FFI_EXPORT double pylune_dlpack_f64_dot_ffi(void *a_box_ptr, void *b_box_ptr) {
  PyluneDLPackBox *a_box = (PyluneDLPackBox *)a_box_ptr;
  PyluneDLPackBox *b_box = (PyluneDLPackBox *)b_box_ptr;
  const double *a = (const double *)pylune_dl_base_ptr(a_box);
  const double *b = (const double *)pylune_dl_base_ptr(b_box);
  int64_t n = a_box->numel;
  double acc = 0.0;
  for (int64_t i = 0; i < n; i++) {
    acc += a[i] * b[i];
  }
  return acc;
}

MOONBIT_FFI_EXPORT double pylune_dlpack_f64_sum_ffi(void *box_ptr) {
  PyluneDLPackBox *box = (PyluneDLPackBox *)box_ptr;
  const double *p = (const double *)pylune_dl_base_ptr(box);
  int64_t n = box->numel;
  double acc = 0.0;
  for (int64_t i = 0; i < n; i++) {
    acc += p[i];
  }
  return acc;
}

MOONBIT_FFI_EXPORT int64_t pylune_dlpack_i64_get_ffi(void *box_ptr, int64_t idx) {
  int64_t *p = (int64_t *)pylune_dl_base_ptr((PyluneDLPackBox *)box_ptr);
  return p[idx];
}

MOONBIT_FFI_EXPORT void pylune_dlpack_i64_set_ffi(void *box_ptr, int64_t idx, int64_t val) {
  int64_t *p = (int64_t *)pylune_dl_base_ptr((PyluneDLPackBox *)box_ptr);
  p[idx] = val;
}
