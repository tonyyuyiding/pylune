/*
 * pylune_values.c
 *
 * GC-managed `PyObject` boxing/unboxing, bidirectional exception translation,
 * scalar / UTF-8 string / bytes / container conversions, and reverse Python
 * dynamic object protocol operations.
 */

#include "pylune_internal.h"

/* =========================================================================
 * 1. RawPyObj & GC-Managed MoonBit PyObject External Box
 * ========================================================================= */

static void pylune_pyobj_finalizer(void *self) {
  PylunePyObjBox *box = (PylunePyObjBox *)self;
  if (box->obj != NULL && pylune_pyapi.initialized &&
      pylune_pyapi.Py_IsInitialized()) {
    PyGILState_STATE gstate = pylune_pyapi.PyGILState_Ensure();
    PyObject *tmp = box->obj;
    box->obj = NULL;
    pylune_pyapi.Py_DecRef(tmp);
    pylune_pyapi.PyGILState_Release(gstate);
  }
}

MOONBIT_FFI_EXPORT void *pylune_raw_null(void) {
  return NULL;
}

MOONBIT_FFI_EXPORT int32_t pylune_raw_is_null(void *raw) {
  return raw == NULL ? 1 : 0;
}

MOONBIT_FFI_EXPORT void *pylune_raw_incref(void *raw) {
  if (raw != NULL) {
    pylune_pyapi.Py_IncRef((PyObject *)raw);
  }
  return raw;
}

MOONBIT_FFI_EXPORT void pylune_raw_decref(void *raw) {
  if (raw != NULL) {
    pylune_pyapi.Py_DecRef((PyObject *)raw);
  }
}

MOONBIT_FFI_EXPORT void *pylune_box_steal(void *raw) {
  PylunePyObjBox *box = (PylunePyObjBox *)moonbit_make_external_object(
      pylune_pyobj_finalizer, (uint32_t)sizeof(PylunePyObjBox));
  box->obj = (PyObject *)raw;
  return box;
}

MOONBIT_FFI_EXPORT void *pylune_box_borrowed(void *raw) {
  if (raw != NULL) {
    pylune_pyapi.Py_IncRef((PyObject *)raw);
  }
  PylunePyObjBox *box = (PylunePyObjBox *)moonbit_make_external_object(
      pylune_pyobj_finalizer, (uint32_t)sizeof(PylunePyObjBox));
  box->obj = (PyObject *)raw;
  return box;
}

MOONBIT_FFI_EXPORT void *pylune_unbox_borrowed(void *box_ptr) {
  PylunePyObjBox *box = (PylunePyObjBox *)box_ptr;
  return box ? box->obj : NULL;
}

MOONBIT_FFI_EXPORT void pylune_keep_alive(void *box_ptr) {
  (void)box_ptr;
}

MOONBIT_FFI_EXPORT void *pylune_unbox_newref(void *box_ptr) {
  PylunePyObjBox *box = (PylunePyObjBox *)box_ptr;
  if (!box || !box->obj) return NULL;
  pylune_pyapi.Py_IncRef(box->obj);
  return box->obj;
}

MOONBIT_FFI_EXPORT void *pylune_args_get_borrowed(void *args_ptr, int32_t index) {
  PyObject *const *args = (PyObject *const *)args_ptr;
  return (void *)args[index];
}

/* =========================================================================
 * 2. Exception Translation (MoonBit <-> CPython)
 * ========================================================================= */

static void pylune_set_exc_bytes(PyObject *exc_type, moonbit_bytes_t msg_utf8) {
  int32_t len = msg_utf8 ? Moonbit_array_length(msg_utf8) : 0;
  PyObject *py_msg = pylune_pyapi.PyUnicode_FromStringAndSize(
      msg_utf8 ? (const char *)msg_utf8 : "", (Py_ssize_t)len);
  if (py_msg != NULL) {
    pylune_pyapi.PyErr_SetObject(exc_type, py_msg);
    pylune_pyapi.Py_DecRef(py_msg);
  } else {
    pylune_pyapi.PyErr_SetString(exc_type, "pylune error");
  }
}

MOONBIT_FFI_EXPORT void *pylune_raise_exc_ffi(int32_t kind, moonbit_bytes_t msg_utf8) {
  if (kind < 0 || kind >= 11) {
    kind = PYLUNE_EXC_RUNTIME_ERROR;
  }
  PyObject *exc = pylune_pyapi.exc_table[kind];
  if (!exc) exc = pylune_pyapi.exc_table[PYLUNE_EXC_RUNTIME_ERROR];
  pylune_set_exc_bytes(exc, msg_utf8);
  return NULL;
}

MOONBIT_FFI_EXPORT void *pylune_raise_custom_exc_ffi(void *exc_box_ptr, moonbit_bytes_t msg_utf8) {
  PylunePyObjBox *box = (PylunePyObjBox *)exc_box_ptr;
  PyObject *exc = (box && box->obj) ? box->obj : pylune_pyapi.exc_table[PYLUNE_EXC_RUNTIME_ERROR];
  pylune_set_exc_bytes(exc, msg_utf8);
  return NULL;
}

MOONBIT_FFI_EXPORT moonbit_bytes_t pylune_fetch_error_ffi(
    int32_t *kind_out,
    moonbit_bytes_t *type_name_out) {
  if (!pylune_pyapi.PyErr_Occurred()) {
    *kind_out = -1;
    return moonbit_make_bytes(0, 0);
  }
  PyObject *ptype = NULL;
  PyObject *pvalue = NULL;
  PyObject *ptraceback = NULL;
  pylune_pyapi.PyErr_Fetch(&ptype, &pvalue, &ptraceback);
  pylune_pyapi.PyErr_NormalizeException(&ptype, &pvalue, &ptraceback);

  int32_t matched_kind = -2;
  if (ptype != NULL) {
    for (int i = 0; i < 11; i++) {
      if (pylune_pyapi.exc_table[i] != NULL) {
        if (ptype == pylune_pyapi.exc_table[i] ||
            (pvalue != NULL &&
             pylune_pyapi.PyObject_IsInstance(pvalue, pylune_pyapi.exc_table[i]) == 1)) {
          matched_kind = i;
          break;
        }
      }
    }
  }
  *kind_out = matched_kind;

  moonbit_bytes_t tname_bytes = pylune_make_mbt_bytes_from_buf("Exception", 9);
  if (ptype != NULL) {
    PyObject *name_obj = pylune_pyapi.PyObject_GetAttrString(ptype, "__name__");
    if (!name_obj) {
      pylune_pyapi.PyErr_Clear();
    } else {
      Py_ssize_t nlen = 0;
      const char *ns = pylune_pyapi.PyUnicode_AsUTF8AndSize(name_obj, &nlen);
      if (ns != NULL && nlen >= 0) {
        moonbit_decref(tname_bytes);
        tname_bytes = pylune_make_mbt_bytes_from_buf(ns, (size_t)nlen);
      } else {
        pylune_pyapi.PyErr_Clear();
      }
      pylune_pyapi.Py_DecRef(name_obj);
    }
  }
  if (*type_name_out != NULL) {
    moonbit_decref(*type_name_out);
  }
  *type_name_out = tname_bytes;

  moonbit_bytes_t msg_bytes = NULL;
  if (pvalue != NULL) {
    PyObject *s_obj = pylune_pyapi.PyObject_Str(pvalue);
    if (!s_obj) {
      pylune_pyapi.PyErr_Clear();
    } else {
      Py_ssize_t slen = 0;
      const char *ss = pylune_pyapi.PyUnicode_AsUTF8AndSize(s_obj, &slen);
      if (ss != NULL && slen >= 0) {
        msg_bytes = pylune_make_mbt_bytes_from_buf(ss, (size_t)slen);
      } else {
        pylune_pyapi.PyErr_Clear();
      }
      pylune_pyapi.Py_DecRef(s_obj);
    }
  }
  if (msg_bytes == NULL) {
    msg_bytes = moonbit_make_bytes(0, 0);
  }

  if (ptype) pylune_pyapi.Py_DecRef(ptype);
  if (pvalue) pylune_pyapi.Py_DecRef(pvalue);
  if (ptraceback) pylune_pyapi.Py_DecRef(ptraceback);
  pylune_pyapi.PyErr_Clear();
  return msg_bytes;
}

/* =========================================================================
 * 3. Scalar, String, Bytes, and Container Conversions
 * ========================================================================= */

MOONBIT_FFI_EXPORT void *pylune_none_newref(void) {
  pylune_pyapi.Py_IncRef(pylune_pyapi.obj_none);
  return pylune_pyapi.obj_none;
}

MOONBIT_FFI_EXPORT int32_t pylune_is_none_ffi(void *raw) {
  return ((PyObject *)raw == pylune_pyapi.obj_none) ? 1 : 0;
}

MOONBIT_FFI_EXPORT void *pylune_bool_from_int(int32_t v) {
  PyObject *res = v ? pylune_pyapi.obj_true : pylune_pyapi.obj_false;
  pylune_pyapi.Py_IncRef(res);
  return res;
}

MOONBIT_FFI_EXPORT int32_t pylune_bool_extract(void *raw, int32_t *out) {
  PyObject *obj = (PyObject *)raw;
  if (obj == pylune_pyapi.obj_true) {
    *out = 1;
    return 0;
  }
  if (obj == pylune_pyapi.obj_false) {
    *out = 0;
    return 0;
  }
  return 1;
}

MOONBIT_FFI_EXPORT void *pylune_int_from_i64(int64_t v) {
  return pylune_pyapi.PyLong_FromLongLong((long long)v);
}

MOONBIT_FFI_EXPORT void *pylune_int_from_u64(uint64_t v) {
  return pylune_pyapi.PyLong_FromUnsignedLongLong((unsigned long long)v);
}

MOONBIT_FFI_EXPORT int32_t pylune_int_extract_i64(void *raw, int64_t *out) {
  PyObject *obj = (PyObject *)raw;
  if (obj == NULL || obj == pylune_pyapi.obj_true || obj == pylune_pyapi.obj_false) {
    return 1;
  }
  if (pylune_pyapi.PyObject_IsInstance(obj, pylune_pyapi.type_int) != 1) {
    pylune_pyapi.PyErr_Clear();
    return 1;
  }
  int overflow = 0;
  long long val = pylune_pyapi.PyLong_AsLongLongAndOverflow(obj, &overflow);
  if (overflow != 0) {
    return 2;
  }
  if (pylune_pyapi.PyErr_Occurred()) {
    pylune_pyapi.PyErr_Clear();
    return 1;
  }
  *out = (int64_t)val;
  return 0;
}

MOONBIT_FFI_EXPORT int32_t pylune_int_extract_u64(void *raw, uint64_t *out) {
  PyObject *obj = (PyObject *)raw;
  if (obj == NULL || obj == pylune_pyapi.obj_true || obj == pylune_pyapi.obj_false) {
    return 1;
  }
  if (pylune_pyapi.PyObject_IsInstance(obj, pylune_pyapi.type_int) != 1) {
    pylune_pyapi.PyErr_Clear();
    return 1;
  }
  unsigned long long val = pylune_pyapi.PyLong_AsUnsignedLongLong(obj);
  if (pylune_pyapi.PyErr_Occurred()) {
    pylune_pyapi.PyErr_Clear();
    return 2;
  }
  *out = (uint64_t)val;
  return 0;
}

MOONBIT_FFI_EXPORT void *pylune_float_from_f64(double v) {
  return pylune_pyapi.PyFloat_FromDouble(v);
}

MOONBIT_FFI_EXPORT int32_t pylune_float_extract_f64(void *raw, double *out) {
  PyObject *obj = (PyObject *)raw;
  if (obj == NULL || obj == pylune_pyapi.obj_true || obj == pylune_pyapi.obj_false) {
    return 1;
  }
  int is_float = pylune_pyapi.PyObject_IsInstance(obj, pylune_pyapi.type_float);
  int is_int = (is_float == 1) ? 0 : pylune_pyapi.PyObject_IsInstance(obj, pylune_pyapi.type_int);
  if (is_float != 1 && is_int != 1) {
    pylune_pyapi.PyErr_Clear();
    return 1;
  }
  double val = pylune_pyapi.PyFloat_AsDouble(obj);
  if (val == -1.0 && pylune_pyapi.PyErr_Occurred()) {
    pylune_pyapi.PyErr_Clear();
    return 2;
  }
  *out = val;
  return 0;
}

MOONBIT_FFI_EXPORT void *pylune_str_from_utf8(moonbit_bytes_t utf8) {
  int32_t len = utf8 ? Moonbit_array_length(utf8) : 0;
  return pylune_pyapi.PyUnicode_FromStringAndSize(
      utf8 ? (const char *)utf8 : "", (Py_ssize_t)len);
}

MOONBIT_FFI_EXPORT moonbit_bytes_t pylune_str_extract_utf8(void *raw, int32_t *status_out) {
  PyObject *obj = (PyObject *)raw;
  if (obj == NULL || pylune_pyapi.PyObject_IsInstance(obj, pylune_pyapi.type_str) != 1) {
    pylune_pyapi.PyErr_Clear();
    *status_out = 1;
    return moonbit_make_bytes(0, 0);
  }
  Py_ssize_t len = 0;
  const char *data = pylune_pyapi.PyUnicode_AsUTF8AndSize(obj, &len);
  if (data == NULL) {
    pylune_pyapi.PyErr_Clear();
    *status_out = 2;
    return moonbit_make_bytes(0, 0);
  }
  *status_out = 0;
  return pylune_make_mbt_bytes_from_buf(data, (size_t)len);
}

MOONBIT_FFI_EXPORT void *pylune_bytes_from_mbt(moonbit_bytes_t b) {
  int32_t len = b ? Moonbit_array_length(b) : 0;
  return pylune_pyapi.PyBytes_FromStringAndSize(
      b ? (const char *)b : "", (Py_ssize_t)len);
}

MOONBIT_FFI_EXPORT moonbit_bytes_t pylune_bytes_extract_mbt(void *raw, int32_t *status_out) {
  PyObject *obj = (PyObject *)raw;
  if (obj == NULL || pylune_pyapi.PyObject_IsInstance(obj, pylune_pyapi.type_bytes) != 1) {
    pylune_pyapi.PyErr_Clear();
    *status_out = 1;
    return moonbit_make_bytes(0, 0);
  }
  char *buf = NULL;
  Py_ssize_t len = 0;
  if (pylune_pyapi.PyBytes_AsStringAndSize(obj, &buf, &len) < 0 || buf == NULL) {
    pylune_pyapi.PyErr_Clear();
    *status_out = 1;
    return moonbit_make_bytes(0, 0);
  }
  *status_out = 0;
  return pylune_make_mbt_bytes_from_buf(buf, (size_t)len);
}

MOONBIT_FFI_EXPORT int32_t pylune_is_list(void *raw) {
  if (!raw) return 0;
  int r = pylune_pyapi.PyObject_IsInstance((PyObject *)raw, pylune_pyapi.type_list);
  if (r < 0) {
    pylune_pyapi.PyErr_Clear();
    return 0;
  }
  return r;
}

MOONBIT_FFI_EXPORT void *pylune_list_new(int32_t len) {
  return pylune_pyapi.PyList_New((Py_ssize_t)len);
}

MOONBIT_FFI_EXPORT int32_t pylune_list_len(void *raw) {
  return (int32_t)pylune_pyapi.PyList_Size((PyObject *)raw);
}

MOONBIT_FFI_EXPORT void *pylune_list_get_borrowed(void *raw, int32_t idx) {
  return pylune_pyapi.PyList_GetItem((PyObject *)raw, (Py_ssize_t)idx);
}

MOONBIT_FFI_EXPORT int32_t pylune_list_set_steal(void *list_raw, int32_t idx, void *item_raw) {
  return pylune_pyapi.PyList_SetItem((PyObject *)list_raw, (Py_ssize_t)idx, (PyObject *)item_raw);
}

MOONBIT_FFI_EXPORT int32_t pylune_is_tuple(void *raw) {
  if (!raw) return 0;
  int r = pylune_pyapi.PyObject_IsInstance((PyObject *)raw, pylune_pyapi.type_tuple);
  if (r < 0) {
    pylune_pyapi.PyErr_Clear();
    return 0;
  }
  return r;
}

MOONBIT_FFI_EXPORT void *pylune_tuple_new(int32_t len) {
  return pylune_pyapi.PyTuple_New((Py_ssize_t)len);
}

MOONBIT_FFI_EXPORT int32_t pylune_tuple_len(void *raw) {
  return (int32_t)pylune_pyapi.PyTuple_Size((PyObject *)raw);
}

MOONBIT_FFI_EXPORT void *pylune_tuple_get_borrowed(void *raw, int32_t idx) {
  return pylune_pyapi.PyTuple_GetItem((PyObject *)raw, (Py_ssize_t)idx);
}

MOONBIT_FFI_EXPORT int32_t pylune_tuple_set_steal(void *tup_raw, int32_t idx, void *item_raw) {
  return pylune_pyapi.PyTuple_SetItem((PyObject *)tup_raw, (Py_ssize_t)idx, (PyObject *)item_raw);
}

MOONBIT_FFI_EXPORT int32_t pylune_is_dict(void *raw) {
  if (!raw) return 0;
  int r = pylune_pyapi.PyObject_IsInstance((PyObject *)raw, pylune_pyapi.type_dict);
  if (r < 0) {
    pylune_pyapi.PyErr_Clear();
    return 0;
  }
  return r;
}

MOONBIT_FFI_EXPORT void *pylune_dict_new(void) {
  return pylune_pyapi.PyDict_New();
}

MOONBIT_FFI_EXPORT int32_t pylune_dict_set_item(void *dict_raw, void *key_raw, void *val_raw) {
  return pylune_pyapi.PyDict_SetItem(
      (PyObject *)dict_raw, (PyObject *)key_raw, (PyObject *)val_raw);
}

MOONBIT_FFI_EXPORT void *pylune_dict_keys(void *dict_raw) {
  return pylune_pyapi.PyDict_Keys((PyObject *)dict_raw);
}

/* =========================================================================
 * 4. Dynamic Object Protocol (Reverse Python Interop)
 * ========================================================================= */

MOONBIT_FFI_EXPORT void *pylune_import_module_ffi(moonbit_bytes_t name_utf8) {
  char *cname = pylune_bytes_to_cstr(name_utf8);
  if (!cname) return NULL;
  PyObject *mod = pylune_pyapi.PyImport_ImportModule(cname);
  free(cname);
  return mod;
}

MOONBIT_FFI_EXPORT void *pylune_builtins_newref(void) {
  pylune_pyapi.Py_IncRef(pylune_pyapi.builtins);
  return pylune_pyapi.builtins;
}

MOONBIT_FFI_EXPORT void *pylune_getattr_ffi(void *obj_raw, moonbit_bytes_t attr_utf8) {
  char *cattr = pylune_bytes_to_cstr(attr_utf8);
  if (!cattr) return NULL;
  PyObject *res = pylune_pyapi.PyObject_GetAttrString((PyObject *)obj_raw, cattr);
  free(cattr);
  return res;
}

MOONBIT_FFI_EXPORT int32_t pylune_setattr_ffi(void *obj_raw, moonbit_bytes_t attr_utf8, void *val_raw) {
  char *cattr = pylune_bytes_to_cstr(attr_utf8);
  if (!cattr) return -1;
  int rc = pylune_pyapi.PyObject_SetAttrString((PyObject *)obj_raw, cattr, (PyObject *)val_raw);
  free(cattr);
  return (int32_t)rc;
}

MOONBIT_FFI_EXPORT int32_t pylune_hasattr_ffi(void *obj_raw, moonbit_bytes_t attr_utf8) {
  char *cattr = pylune_bytes_to_cstr(attr_utf8);
  if (!cattr) return 0;
  int rc = pylune_pyapi.PyObject_HasAttrString((PyObject *)obj_raw, cattr);
  free(cattr);
  return (int32_t)rc;
}

MOONBIT_FFI_EXPORT void *pylune_call_ffi(void *callable_raw, void *args_tuple_raw, void *kwargs_dict_raw) {
  PyObject *args = args_tuple_raw ? (PyObject *)args_tuple_raw : pylune_pyapi.empty_tuple;
  return pylune_pyapi.PyObject_Call(
      (PyObject *)callable_raw, args, (PyObject *)kwargs_dict_raw);
}

MOONBIT_FFI_EXPORT void *pylune_getitem_ffi(void *obj_raw, void *key_raw) {
  return pylune_pyapi.PyObject_GetItem((PyObject *)obj_raw, (PyObject *)key_raw);
}

MOONBIT_FFI_EXPORT int32_t pylune_setitem_ffi(void *obj_raw, void *key_raw, void *val_raw) {
  return (int32_t)pylune_pyapi.PyObject_SetItem(
      (PyObject *)obj_raw, (PyObject *)key_raw, (PyObject *)val_raw);
}

MOONBIT_FFI_EXPORT int64_t pylune_obj_len_ffi(void *obj_raw) {
  return (int64_t)pylune_pyapi.PyObject_Length((PyObject *)obj_raw);
}

MOONBIT_FFI_EXPORT void *pylune_obj_str_ffi(void *obj_raw) {
  return pylune_pyapi.PyObject_Str((PyObject *)obj_raw);
}

MOONBIT_FFI_EXPORT void *pylune_obj_repr_ffi(void *obj_raw) {
  return pylune_pyapi.PyObject_Repr((PyObject *)obj_raw);
}

MOONBIT_FFI_EXPORT moonbit_bytes_t pylune_obj_type_name_ffi(void *obj_raw) {
  if (!obj_raw) return pylune_make_mbt_bytes_from_buf("NULL", 4);
  PyObject *tp = pylune_pyapi.PyObject_Type((PyObject *)obj_raw);
  if (!tp) {
    pylune_pyapi.PyErr_Clear();
    return pylune_make_mbt_bytes_from_buf("object", 6);
  }
  PyObject *name_obj = pylune_pyapi.PyObject_GetAttrString(tp, "__name__");
  pylune_pyapi.Py_DecRef(tp);
  if (!name_obj) {
    pylune_pyapi.PyErr_Clear();
    return pylune_make_mbt_bytes_from_buf("object", 6);
  }
  Py_ssize_t len = 0;
  const char *s = pylune_pyapi.PyUnicode_AsUTF8AndSize(name_obj, &len);
  moonbit_bytes_t out = (s && len >= 0)
      ? pylune_make_mbt_bytes_from_buf(s, (size_t)len)
      : pylune_make_mbt_bytes_from_buf("object", 6);
  pylune_pyapi.Py_DecRef(name_obj);
  return out;
}

MOONBIT_FFI_EXPORT int32_t pylune_obj_is_true_ffi(void *obj_raw) {
  return (int32_t)pylune_pyapi.PyObject_IsTrue((PyObject *)obj_raw);
}

MOONBIT_FFI_EXPORT int32_t pylune_obj_is_callable_ffi(void *obj_raw) {
  return (int32_t)pylune_pyapi.PyCallable_Check((PyObject *)obj_raw);
}

MOONBIT_FFI_EXPORT int32_t pylune_obj_eq_ffi(void *lhs_raw, void *rhs_raw) {
  return (int32_t)pylune_pyapi.PyObject_RichCompareBool(
      (PyObject *)lhs_raw, (PyObject *)rhs_raw, PYLUNE_Py_EQ);
}
