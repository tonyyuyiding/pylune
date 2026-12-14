/*
 * pylune_classes.c
 *
 * PEP 384 dynamic heap classes (`PyType_FromModuleAndSpec`), rich dunder
 * protocol slots (`__init__`, `__repr__`, `__str__`, `__eq__`/`__lt__`,
 * `__hash__`, `__len__`, `__getitem__`), and Algebraic Data Type
 * (`__match_args__`) structural pattern-matching class registration.
 */

#include "pylune_internal.h"

#include <stdio.h>

#define PYLUNE_CLS_HAS_INIT      (1 << 0)
#define PYLUNE_CLS_HAS_REPR      (1 << 1)
#define PYLUNE_CLS_HAS_STR       (1 << 2)
#define PYLUNE_CLS_HAS_EQ        (1 << 3)
#define PYLUNE_CLS_HAS_LT        (1 << 4)
#define PYLUNE_CLS_HAS_HASH      (1 << 5)
#define PYLUNE_CLS_HAS_LEN       (1 << 6)
#define PYLUNE_CLS_HAS_GETITEM   (1 << 7)
#define PYLUNE_CLS_ABSTRACT_BASE (1 << 8)
#define PYLUNE_CLS_ADT_VARIANT   (1 << 9)

typedef struct {
  int32_t flags;
  char *qualname;
  char *short_name;
  char *doc;
  char **field_names;
  int32_t field_count;
  int32_t variant_tag;

  pylune_method_tramp_t init_tramp;
  void *init_closure;

  pylune_unary_slot_tramp_t repr_tramp;
  void *repr_closure;

  pylune_unary_slot_tramp_t str_tramp;
  void *str_closure;

  pylune_binary_slot_tramp_t eq_tramp;
  void *eq_closure;

  pylune_binary_slot_tramp_t lt_tramp;
  void *lt_closure;

  pylune_unary_slot_tramp_t hash_tramp;
  void *hash_closure;

  pylune_unary_slot_tramp_t len_tramp;
  void *len_closure;

  pylune_binary_slot_tramp_t getitem_tramp;
  void *getitem_closure;
} PyluneClassSlots;

static const char *const PYLUNE_CLS_SLOTS_CAP_NAME = "pylune._cls_slots";

static void pylune_cls_slots_destructor(PyObject *cap) {
  PyluneClassSlots *s = (PyluneClassSlots *)pylune_pyapi.PyCapsule_GetPointer(
      cap, PYLUNE_CLS_SLOTS_CAP_NAME);
  if (!s) {
    pylune_pyapi.PyErr_Clear();
    return;
  }
  if (s->init_closure) moonbit_decref(s->init_closure);
  if (s->repr_closure) moonbit_decref(s->repr_closure);
  if (s->str_closure) moonbit_decref(s->str_closure);
  if (s->eq_closure) moonbit_decref(s->eq_closure);
  if (s->lt_closure) moonbit_decref(s->lt_closure);
  if (s->hash_closure) moonbit_decref(s->hash_closure);
  if (s->len_closure) moonbit_decref(s->len_closure);
  if (s->getitem_closure) moonbit_decref(s->getitem_closure);
  if (s->field_names) {
    for (int32_t i = 0; i < s->field_count; i++) {
      free(s->field_names[i]);
    }
    free(s->field_names);
  }
  free(s->qualname);
  free(s->short_name);
  free(s->doc);
  free(s);
}

static PyluneClassSlots *pylune_get_slots_from_type(PyObject *tp) {
  PyObject *cap = pylune_pyapi.PyObject_GetAttrString(tp, "__pylune_slots__");
  if (!cap) {
    pylune_pyapi.PyErr_Clear();
    return NULL;
  }
  PyluneClassSlots *s = (PyluneClassSlots *)pylune_pyapi.PyCapsule_GetPointer(
      cap, PYLUNE_CLS_SLOTS_CAP_NAME);
  pylune_pyapi.Py_DecRef(cap);
  if (!s) pylune_pyapi.PyErr_Clear();
  return s;
}

static PyluneClassSlots *pylune_get_slots_from_inst(PyObject *self) {
  PyObject *tp = pylune_pyapi.PyObject_Type(self);
  if (!tp) return NULL;
  PyluneClassSlots *s = pylune_get_slots_from_type(tp);
  pylune_pyapi.Py_DecRef(tp);
  return s;
}

static PyObject *pylune_inst_tp_new(PyTypeObject *subtype, PyObject *args, PyObject *kwds) {
  (void)args;
  (void)kwds;
  allocfunc tp_alloc = (allocfunc)pylune_pyapi.PyType_GetSlot(subtype, PYLUNE_Py_tp_alloc);
  if (!tp_alloc) return NULL;
  PyluneInstanceObject *obj = (PyluneInstanceObject *)tp_alloc(subtype, 0);
  if (!obj) return NULL;
  obj->mbt_payload = NULL;
  obj->invoke_tramp = NULL;
  obj->variant_tag = 0;
  obj->fields_tuple = NULL;
  return (PyObject *)obj;
}

static void pylune_inst_tp_dealloc(PyObject *self) {
  PyluneInstanceObject *inst = (PyluneInstanceObject *)self;
  PyTypeObject *tp = self->ob_type;
  if (inst->mbt_payload != NULL) {
    void *p = inst->mbt_payload;
    inst->mbt_payload = NULL;
    moonbit_decref(p);
  }
  if (inst->fields_tuple != NULL) {
    PyObject *ft = inst->fields_tuple;
    inst->fields_tuple = NULL;
    pylune_pyapi.Py_DecRef(ft);
  }
  freefunc tp_free = (freefunc)pylune_pyapi.PyType_GetSlot(tp, PYLUNE_Py_tp_free);
  tp_free(self);
  /* PEP 384 heap-type contract: tp_alloc incremented refcount on tp */
  pylune_pyapi.Py_DecRef((PyObject *)tp);
}

static int pylune_abstract_tp_init(PyObject *self, PyObject *args, PyObject *kwds) {
  (void)args;
  (void)kwds;
  PyluneClassSlots *s = pylune_get_slots_from_inst(self);
  const char *name = (s && s->short_name) ? s->short_name : "ADT";
  char buf[256];
  snprintf(buf, sizeof(buf), "Cannot instantiate abstract ADT base type '%s' directly", name);
  pylune_pyapi.PyErr_SetString(pylune_pyapi.exc_table[PYLUNE_EXC_TYPE_ERROR], buf);
  return -1;
}

static int pylune_inst_tp_init(PyObject *self, PyObject *args, PyObject *kwds) {
  if (kwds != NULL && pylune_pyapi.PyDict_Size(kwds) > 0) {
    pylune_pyapi.PyErr_SetString(
        pylune_pyapi.exc_table[PYLUNE_EXC_TYPE_ERROR],
        "keyword arguments are not supported by this constructor");
    return -1;
  }
  PyluneClassSlots *s = pylune_get_slots_from_inst(self);
  if (!s || !s->init_closure || !s->init_tramp) {
    pylune_pyapi.PyErr_SetString(
        pylune_pyapi.exc_table[PYLUNE_EXC_TYPE_ERROR],
        "this type cannot be constructed directly from Python");
    return -1;
  }
  Py_ssize_t nargs = pylune_pyapi.PyTuple_Size(args);
  PyObject **fast_args = NULL;
  PyObject *stack_args[8];
  if (nargs > 0) {
    fast_args = (nargs <= 8) ? stack_args : (PyObject **)malloc((size_t)nargs * sizeof(PyObject *));
    if (!fast_args) {
      pylune_pyapi.PyErr_SetString(pylune_pyapi.exc_table[PYLUNE_EXC_MEMORY_ERROR], "out of memory");
      return -1;
    }
    for (Py_ssize_t i = 0; i < nargs; i++) {
      fast_args[i] = pylune_pyapi.PyTuple_GetItem(args, i);
    }
  }
  void *closure = s->init_closure;
  moonbit_incref(closure);
  PyObject *res = (PyObject *)s->init_tramp(closure, self, fast_args, (int32_t)nargs);
  moonbit_decref(closure);
  if (nargs > 8) free(fast_args);
  if (res == NULL) return -1;
  pylune_pyapi.Py_DecRef(res);
  return 0;
}

static PyObject *pylune_inst_tp_repr(PyObject *self) {
  PyluneClassSlots *s = pylune_get_slots_from_inst(self);
  if (s && s->repr_closure && s->repr_tramp) {
    void *c = s->repr_closure;
    moonbit_incref(c);
    PyObject *res = (PyObject *)s->repr_tramp(c, self);
    moonbit_decref(c);
    return res;
  }
  PyluneInstanceObject *inst = (PyluneInstanceObject *)self;
  if (s && (s->flags & PYLUNE_CLS_ADT_VARIANT)) {
    const char *vname = s->short_name ? s->short_name : "Variant";
    Py_ssize_t n = inst->fields_tuple ? pylune_pyapi.PyTuple_Size(inst->fields_tuple) : 0;
    if (n == 0) {
      return pylune_pyapi.PyUnicode_FromStringAndSize(vname, (Py_ssize_t)strlen(vname));
    }
    size_t cap = strlen(vname) + 64;
    char *buf = (char *)malloc(cap);
    if (!buf) return NULL;
    size_t len = strlen(vname);
    memcpy(buf, vname, len);
    buf[len++] = '(';
    for (Py_ssize_t i = 0; i < n; i++) {
      if (i > 0) {
        if (len + 4 >= cap) {
          cap *= 2;
          char *nb = (char *)realloc(buf, cap);
          if (!nb) { free(buf); return NULL; }
          buf = nb;
        }
        buf[len++] = ',';
        buf[len++] = ' ';
      }
      if (s->field_names && i < s->field_count && s->field_names[i][0] != '_') {
        size_t flen = strlen(s->field_names[i]);
        while (len + flen + 4 >= cap) {
          cap *= 2;
          char *nb = (char *)realloc(buf, cap);
          if (!nb) { free(buf); return NULL; }
          buf = nb;
        }
        memcpy(buf + len, s->field_names[i], flen);
        len += flen;
        buf[len++] = '=';
      }
      PyObject *item = pylune_pyapi.PyTuple_GetItem(inst->fields_tuple, i);
      PyObject *r = pylune_pyapi.PyObject_Repr(item);
      if (!r) { free(buf); return NULL; }
      Py_ssize_t rlen = 0;
      const char *rs = pylune_pyapi.PyUnicode_AsUTF8AndSize(r, &rlen);
      if (!rs) { pylune_pyapi.Py_DecRef(r); free(buf); return NULL; }
      while (len + (size_t)rlen + 4 >= cap) {
        cap = (cap + (size_t)rlen) * 2;
        char *nb = (char *)realloc(buf, cap);
        if (!nb) { pylune_pyapi.Py_DecRef(r); free(buf); return NULL; }
        buf = nb;
      }
      memcpy(buf + len, rs, (size_t)rlen);
      len += (size_t)rlen;
      pylune_pyapi.Py_DecRef(r);
    }
    buf[len++] = ')';
    PyObject *out = pylune_pyapi.PyUnicode_FromStringAndSize(buf, (Py_ssize_t)len);
    free(buf);
    return out;
  }
  const char *qname = (s && s->qualname) ? s->qualname : "pylune.Object";
  char fallback[256];
  int n = snprintf(fallback, sizeof(fallback), "<%s at %p>", qname, (void *)self);
  return pylune_pyapi.PyUnicode_FromStringAndSize(fallback, (Py_ssize_t)n);
}

static PyObject *pylune_inst_tp_str(PyObject *self) {
  PyluneClassSlots *s = pylune_get_slots_from_inst(self);
  if (s && s->str_closure && s->str_tramp) {
    void *c = s->str_closure;
    moonbit_incref(c);
    PyObject *res = (PyObject *)s->str_tramp(c, self);
    moonbit_decref(c);
    return res;
  }
  return pylune_inst_tp_repr(self);
}

static PyObject *pylune_inst_tp_richcompare(PyObject *lhs, PyObject *rhs, int op) {
  PyluneClassSlots *s = pylune_get_slots_from_inst(lhs);
  if (!s) {
    pylune_pyapi.Py_IncRef(pylune_pyapi.obj_not_implemented);
    return pylune_pyapi.obj_not_implemented;
  }

  if ((s->flags & PYLUNE_CLS_ADT_VARIANT) && !s->eq_closure &&
      (op == PYLUNE_Py_EQ || op == PYLUNE_Py_NE)) {
    if (lhs->ob_type != rhs->ob_type) {
      PyObject *res = (op == PYLUNE_Py_NE) ? pylune_pyapi.obj_true : pylune_pyapi.obj_false;
      pylune_pyapi.Py_IncRef(res);
      return res;
    }
    PyluneInstanceObject *a = (PyluneInstanceObject *)lhs;
    PyluneInstanceObject *b = (PyluneInstanceObject *)rhs;
    int eq = 1;
    if (a->fields_tuple && b->fields_tuple) {
      eq = pylune_pyapi.PyObject_RichCompareBool(a->fields_tuple, b->fields_tuple, PYLUNE_Py_EQ);
      if (eq < 0) return NULL;
    }
    int truth = (op == PYLUNE_Py_EQ) ? eq : !eq;
    PyObject *res = truth ? pylune_pyapi.obj_true : pylune_pyapi.obj_false;
    pylune_pyapi.Py_IncRef(res);
    return res;
  }

  if ((op == PYLUNE_Py_EQ || op == PYLUNE_Py_NE) && s->eq_closure && s->eq_tramp) {
    if (lhs->ob_type != rhs->ob_type) {
      pylune_pyapi.Py_IncRef(pylune_pyapi.obj_not_implemented);
      return pylune_pyapi.obj_not_implemented;
    }
    void *c = s->eq_closure;
    moonbit_incref(c);
    PyObject *eq_obj = (PyObject *)s->eq_tramp(c, lhs, rhs);
    moonbit_decref(c);
    if (!eq_obj) return NULL;
    if (op == PYLUNE_Py_EQ) return eq_obj;
    int is_eq = (eq_obj == pylune_pyapi.obj_true);
    pylune_pyapi.Py_DecRef(eq_obj);
    PyObject *res = is_eq ? pylune_pyapi.obj_false : pylune_pyapi.obj_true;
    pylune_pyapi.Py_IncRef(res);
    return res;
  }

  if (s->lt_closure && s->lt_tramp && lhs->ob_type == rhs->ob_type) {
    void *c = s->lt_closure;
    if (op == PYLUNE_Py_LT) {
      moonbit_incref(c);
      PyObject *r = (PyObject *)s->lt_tramp(c, lhs, rhs);
      moonbit_decref(c);
      return r;
    }
    if (op == PYLUNE_Py_GT) {
      moonbit_incref(c);
      PyObject *r = (PyObject *)s->lt_tramp(c, rhs, lhs);
      moonbit_decref(c);
      return r;
    }
    if (op == PYLUNE_Py_LE) {
      moonbit_incref(c);
      PyObject *gt = (PyObject *)s->lt_tramp(c, rhs, lhs);
      moonbit_decref(c);
      if (!gt) return NULL;
      int is_gt = (gt == pylune_pyapi.obj_true);
      pylune_pyapi.Py_DecRef(gt);
      PyObject *res = is_gt ? pylune_pyapi.obj_false : pylune_pyapi.obj_true;
      pylune_pyapi.Py_IncRef(res);
      return res;
    }
    if (op == PYLUNE_Py_GE) {
      moonbit_incref(c);
      PyObject *lt = (PyObject *)s->lt_tramp(c, lhs, rhs);
      moonbit_decref(c);
      if (!lt) return NULL;
      int is_lt = (lt == pylune_pyapi.obj_true);
      pylune_pyapi.Py_DecRef(lt);
      PyObject *res = is_lt ? pylune_pyapi.obj_false : pylune_pyapi.obj_true;
      pylune_pyapi.Py_IncRef(res);
      return res;
    }
  }

  pylune_pyapi.Py_IncRef(pylune_pyapi.obj_not_implemented);
  return pylune_pyapi.obj_not_implemented;
}

static Py_hash_t pylune_inst_tp_hash(PyObject *self) {
  PyluneClassSlots *s = pylune_get_slots_from_inst(self);
  if (s && s->hash_closure && s->hash_tramp) {
    void *c = s->hash_closure;
    moonbit_incref(c);
    PyObject *hobj = (PyObject *)s->hash_tramp(c, self);
    moonbit_decref(c);
    if (!hobj) return -1;
    int overflow = 0;
    long long h = pylune_pyapi.PyLong_AsLongLongAndOverflow(hobj, &overflow);
    pylune_pyapi.Py_DecRef(hobj);
    Py_hash_t ph = (Py_hash_t)h;
    if (ph == -1) ph = -2;
    return ph;
  }
  return -1;
}

static Py_ssize_t pylune_inst_sq_length(PyObject *self) {
  PyluneClassSlots *s = pylune_get_slots_from_inst(self);
  if (s && s->len_closure && s->len_tramp) {
    void *c = s->len_closure;
    moonbit_incref(c);
    PyObject *lobj = (PyObject *)s->len_tramp(c, self);
    moonbit_decref(c);
    if (!lobj) return -1;
    int overflow = 0;
    long long n = pylune_pyapi.PyLong_AsLongLongAndOverflow(lobj, &overflow);
    pylune_pyapi.Py_DecRef(lobj);
    return (Py_ssize_t)n;
  }
  return -1;
}

static PyObject *pylune_inst_mp_subscript(PyObject *self, PyObject *key) {
  PyluneClassSlots *s = pylune_get_slots_from_inst(self);
  if (s && s->getitem_closure && s->getitem_tramp) {
    void *c = s->getitem_closure;
    moonbit_incref(c);
    PyObject *res = (PyObject *)s->getitem_tramp(c, self, key);
    moonbit_decref(c);
    return res;
  }
  pylune_pyapi.PyErr_SetString(pylune_pyapi.exc_table[PYLUNE_EXC_TYPE_ERROR], "object is not subscriptable");
  return NULL;
}

MOONBIT_FFI_EXPORT void *pylune_class_create_ffi(
    void *mod_raw,
    moonbit_bytes_t qualname_utf8,
    moonbit_bytes_t short_name_utf8,
    moonbit_bytes_t doc_utf8,
    void *base_type_raw,
    int32_t flags_mask,
    int32_t variant_tag) {
  PyluneClassSlots *s = (PyluneClassSlots *)calloc(1, sizeof(PyluneClassSlots));
  if (!s) return NULL;
  s->flags = flags_mask;
  s->variant_tag = variant_tag;
  s->qualname = pylune_bytes_to_cstr(qualname_utf8);
  s->short_name = pylune_bytes_to_cstr(short_name_utf8);
  s->doc = pylune_bytes_to_cstr(doc_utf8);

  PyType_Slot slots[16];
  int n = 0;
  slots[n].slot = PYLUNE_Py_tp_new;
  slots[n++].pfunc = (void *)pylune_inst_tp_new;
  slots[n].slot = PYLUNE_Py_tp_dealloc;
  slots[n++].pfunc = (void *)pylune_inst_tp_dealloc;

  if (s->doc && s->doc[0] != '\0') {
    slots[n].slot = PYLUNE_Py_tp_doc;
    slots[n++].pfunc = (void *)s->doc;
  }
  if (flags_mask & PYLUNE_CLS_ABSTRACT_BASE) {
    slots[n].slot = PYLUNE_Py_tp_init;
    slots[n++].pfunc = (void *)pylune_abstract_tp_init;
  } else if (flags_mask & PYLUNE_CLS_HAS_INIT) {
    slots[n].slot = PYLUNE_Py_tp_init;
    slots[n++].pfunc = (void *)pylune_inst_tp_init;
  }
  if ((flags_mask & PYLUNE_CLS_HAS_REPR) || (flags_mask & PYLUNE_CLS_ADT_VARIANT)) {
    slots[n].slot = PYLUNE_Py_tp_repr;
    slots[n++].pfunc = (void *)pylune_inst_tp_repr;
  }
  if (flags_mask & PYLUNE_CLS_HAS_STR) {
    slots[n].slot = PYLUNE_Py_tp_str;
    slots[n++].pfunc = (void *)pylune_inst_tp_str;
  }
  if ((flags_mask & PYLUNE_CLS_HAS_EQ) ||
      (flags_mask & PYLUNE_CLS_HAS_LT) ||
      (flags_mask & PYLUNE_CLS_ADT_VARIANT)) {
    slots[n].slot = PYLUNE_Py_tp_richcompare;
    slots[n++].pfunc = (void *)pylune_inst_tp_richcompare;
  }
  if (flags_mask & PYLUNE_CLS_HAS_HASH) {
    slots[n].slot = PYLUNE_Py_tp_hash;
    slots[n++].pfunc = (void *)pylune_inst_tp_hash;
  }
  if (flags_mask & PYLUNE_CLS_HAS_LEN) {
    slots[n].slot = PYLUNE_Py_sq_length;
    slots[n++].pfunc = (void *)pylune_inst_sq_length;
  }
  if (flags_mask & PYLUNE_CLS_HAS_GETITEM) {
    slots[n].slot = PYLUNE_Py_mp_subscript;
    slots[n++].pfunc = (void *)pylune_inst_mp_subscript;
  }
  slots[n].slot = 0;
  slots[n].pfunc = NULL;

  unsigned int tp_flags = PYLUNE_Py_TPFLAGS_DEFAULT | PYLUNE_Py_TPFLAGS_BASETYPE;
  PyType_Spec spec = {
      s->qualname,
      (int)sizeof(PyluneInstanceObject),
      0,
      tp_flags,
      slots};

  PyObject *bases = NULL;
  if (base_type_raw != NULL) {
    bases = pylune_pyapi.PyTuple_New(1);
    pylune_pyapi.Py_IncRef((PyObject *)base_type_raw);
    pylune_pyapi.PyTuple_SetItem(bases, 0, (PyObject *)base_type_raw);
  }

  PyObject *tp = NULL;
  if (mod_raw != NULL) {
    tp = pylune_pyapi.PyType_FromModuleAndSpec((PyObject *)mod_raw, &spec, bases);
  } else if (bases != NULL) {
    tp = pylune_pyapi.PyType_FromSpecWithBases(&spec, bases);
  } else {
    tp = pylune_pyapi.PyType_FromSpec(&spec);
  }
  if (bases) pylune_pyapi.Py_DecRef(bases);

  if (!tp) {
    free(s->qualname);
    free(s->short_name);
    free(s->doc);
    free(s);
    return NULL;
  }

  PyObject *cap = pylune_pyapi.PyCapsule_New(
      s, PYLUNE_CLS_SLOTS_CAP_NAME, pylune_cls_slots_destructor);
  if (!cap) {
    pylune_pyapi.Py_DecRef(tp);
    free(s->qualname);
    free(s->short_name);
    free(s->doc);
    free(s);
    return NULL;
  }
  pylune_pyapi.PyObject_SetAttrString(tp, "__pylune_slots__", cap);
  pylune_pyapi.Py_DecRef(cap);
  return tp;
}

MOONBIT_FFI_EXPORT void pylune_class_set_init_ffi(
    void *tp_raw,
    pylune_method_tramp_t tramp,
    void *closure /* #owned */) {
  PyluneClassSlots *s = pylune_get_slots_from_type((PyObject *)tp_raw);
  if (!s) {
    moonbit_decref(closure);
    return;
  }
  if (s->init_closure) moonbit_decref(s->init_closure);
  s->init_tramp = tramp;
  s->init_closure = closure;
}

MOONBIT_FFI_EXPORT void pylune_class_set_unary_slot_ffi(
    void *tp_raw,
    int32_t which /* 0=repr, 1=str, 2=hash, 3=len */,
    pylune_unary_slot_tramp_t tramp,
    void *closure /* #owned */) {
  PyluneClassSlots *s = pylune_get_slots_from_type((PyObject *)tp_raw);
  if (!s) {
    moonbit_decref(closure);
    return;
  }
  if (which == 0) {
    if (s->repr_closure) moonbit_decref(s->repr_closure);
    s->repr_tramp = tramp;
    s->repr_closure = closure;
  } else if (which == 1) {
    if (s->str_closure) moonbit_decref(s->str_closure);
    s->str_tramp = tramp;
    s->str_closure = closure;
  } else if (which == 2) {
    if (s->hash_closure) moonbit_decref(s->hash_closure);
    s->hash_tramp = tramp;
    s->hash_closure = closure;
  } else if (which == 3) {
    if (s->len_closure) moonbit_decref(s->len_closure);
    s->len_tramp = tramp;
    s->len_closure = closure;
  } else {
    moonbit_decref(closure);
  }
}

MOONBIT_FFI_EXPORT void pylune_class_set_binary_slot_ffi(
    void *tp_raw,
    int32_t which /* 0=eq, 1=lt, 2=getitem */,
    pylune_binary_slot_tramp_t tramp,
    void *closure /* #owned */) {
  PyluneClassSlots *s = pylune_get_slots_from_type((PyObject *)tp_raw);
  if (!s) {
    moonbit_decref(closure);
    return;
  }
  if (which == 0) {
    if (s->eq_closure) moonbit_decref(s->eq_closure);
    s->eq_tramp = tramp;
    s->eq_closure = closure;
  } else if (which == 1) {
    if (s->lt_closure) moonbit_decref(s->lt_closure);
    s->lt_tramp = tramp;
    s->lt_closure = closure;
  } else if (which == 2) {
    if (s->getitem_closure) moonbit_decref(s->getitem_closure);
    s->getitem_tramp = tramp;
    s->getitem_closure = closure;
  } else {
    moonbit_decref(closure);
  }
}

MOONBIT_FFI_EXPORT int32_t pylune_class_add_method_ffi(
    void *tp_raw,
    moonbit_bytes_t name_utf8,
    moonbit_bytes_t doc_utf8,
    pylune_method_tramp_t tramp,
    void *closure /* #owned */) {
  PyTypeObject *md_tp = (PyTypeObject *)pylune_pyapi.method_descr_type;
  allocfunc tp_alloc = (allocfunc)pylune_pyapi.PyType_GetSlot(md_tp, PYLUNE_Py_tp_alloc);
  PyluneMethodDescrObject *d = (PyluneMethodDescrObject *)tp_alloc(md_tp, 0);
  if (!d) {
    moonbit_decref(closure);
    return -1;
  }
  d->owner_weakref = pylune_pyapi.PyWeakref_NewRef((PyObject *)tp_raw, NULL);
  if (!d->owner_weakref) {
    pylune_pyapi.PyErr_Clear();
  }
  d->name = pylune_bytes_to_cstr(name_utf8);
  d->doc = pylune_bytes_to_cstr(doc_utf8);
  d->tramp = tramp;
  d->mbt_closure = closure;

  int rc = pylune_pyapi.PyObject_SetAttrString((PyObject *)tp_raw, d->name, (PyObject *)d);
  pylune_pyapi.Py_DecRef((PyObject *)d);
  return (int32_t)rc;
}

MOONBIT_FFI_EXPORT int32_t pylune_class_add_staticmethod_ffi(
    void *tp_raw,
    moonbit_bytes_t name_utf8,
    moonbit_bytes_t doc_utf8,
    pylune_mbt_fn_tramp_t tramp,
    void *closure /* #owned */) {
  PyObject *fn_obj = pylune_make_cfunction(NULL, name_utf8, doc_utf8, tramp, closure);
  if (!fn_obj) return -1;
  char *cname = pylune_bytes_to_cstr(name_utf8);
  int rc = pylune_pyapi.PyObject_SetAttrString((PyObject *)tp_raw, cname, fn_obj);
  free(cname);
  pylune_pyapi.Py_DecRef(fn_obj);
  return (int32_t)rc;
}

MOONBIT_FFI_EXPORT int32_t pylune_class_configure_adt_fields_ffi(
    void *tp_raw,
    void *field_names_tuple_raw) {
  PyObject *tp = (PyObject *)tp_raw;
  PyObject *names_tup = (PyObject *)field_names_tuple_raw;
  if (pylune_pyapi.PyObject_SetAttrString(tp, "__match_args__", names_tup) < 0) {
    return -1;
  }
  PyluneClassSlots *s = pylune_get_slots_from_type(tp);
  Py_ssize_t n = pylune_pyapi.PyTuple_Size(names_tup);
  if (s && n > 0) {
    s->field_count = (int32_t)n;
    s->field_names = (char **)calloc((size_t)n, sizeof(char *));
  }
  PyTypeObject *fd_tp = (PyTypeObject *)pylune_pyapi.field_descr_type;
  allocfunc tp_alloc = (allocfunc)pylune_pyapi.PyType_GetSlot(fd_tp, PYLUNE_Py_tp_alloc);

  for (Py_ssize_t i = 0; i < n; i++) {
    PyObject *item = pylune_pyapi.PyTuple_GetItem(names_tup, i);
    Py_ssize_t slen = 0;
    const char *sname = pylune_pyapi.PyUnicode_AsUTF8AndSize(item, &slen);
    if (!sname) return -1;
    if (s && s->field_names) {
      s->field_names[i] = (char *)malloc((size_t)slen + 1);
      if (s->field_names[i]) {
        memcpy(s->field_names[i], sname, (size_t)slen);
        s->field_names[i][slen] = '\0';
      }
    }
    PyluneFieldDescrObject *fd = (PyluneFieldDescrObject *)tp_alloc(fd_tp, 0);
    if (!fd) return -1;
    fd->field_index = (int32_t)i;
    char *attr_cstr = (char *)malloc((size_t)slen + 1);
    memcpy(attr_cstr, sname, (size_t)slen);
    attr_cstr[slen] = '\0';
    int rc = pylune_pyapi.PyObject_SetAttrString(tp, attr_cstr, (PyObject *)fd);
    free(attr_cstr);
    pylune_pyapi.Py_DecRef((PyObject *)fd);
    if (rc < 0) return -1;
  }
  return 0;
}

MOONBIT_FFI_EXPORT void *pylune_instance_new_ffi(
    void *tp_raw,
    pylune_unit_tramp_t invoke_tramp,
    void *payload_closure /* #owned */,
    int32_t variant_tag,
    void *fields_tuple_raw) {
  PyTypeObject *tp = (PyTypeObject *)tp_raw;
  allocfunc tp_alloc = (allocfunc)pylune_pyapi.PyType_GetSlot(tp, PYLUNE_Py_tp_alloc);
  if (!tp_alloc) {
    moonbit_decref(payload_closure);
    return NULL;
  }
  PyluneInstanceObject *inst = (PyluneInstanceObject *)tp_alloc(tp, 0);
  if (!inst) {
    moonbit_decref(payload_closure);
    return NULL;
  }
  inst->mbt_payload = payload_closure;
  inst->invoke_tramp = invoke_tramp;
  inst->variant_tag = variant_tag;
  if (fields_tuple_raw != NULL) {
    pylune_pyapi.Py_IncRef((PyObject *)fields_tuple_raw);
    inst->fields_tuple = (PyObject *)fields_tuple_raw;
  } else {
    inst->fields_tuple = NULL;
  }
  return (PyObject *)inst;
}

MOONBIT_FFI_EXPORT void pylune_instance_set_payload_ffi(
    void *inst_raw,
    pylune_unit_tramp_t invoke_tramp,
    void *payload_closure /* #owned */,
    int32_t variant_tag,
    void *fields_tuple_raw) {
  PyluneInstanceObject *inst = (PyluneInstanceObject *)inst_raw;
  if (inst->mbt_payload != NULL) {
    moonbit_decref(inst->mbt_payload);
  }
  inst->mbt_payload = payload_closure;
  inst->invoke_tramp = invoke_tramp;
  inst->variant_tag = variant_tag;
  if (inst->fields_tuple != NULL) {
    pylune_pyapi.Py_DecRef(inst->fields_tuple);
    inst->fields_tuple = NULL;
  }
  if (fields_tuple_raw != NULL) {
    pylune_pyapi.Py_IncRef((PyObject *)fields_tuple_raw);
    inst->fields_tuple = (PyObject *)fields_tuple_raw;
  }
}

MOONBIT_FFI_EXPORT int32_t pylune_instance_extract_ffi(
    void *inst_raw,
    void *expected_tp_raw) {
  if (!inst_raw || !expected_tp_raw) return 1;
  int ok = pylune_pyapi.PyObject_IsInstance((PyObject *)inst_raw, (PyObject *)expected_tp_raw);
  if (ok != 1) {
    pylune_pyapi.PyErr_Clear();
    return 1;
  }
  PyluneInstanceObject *inst = (PyluneInstanceObject *)inst_raw;
  if (inst->mbt_payload == NULL || inst->invoke_tramp == NULL) {
    return 2;
  }
  void *p = inst->mbt_payload;
  moonbit_incref(p);
  inst->invoke_tramp(p);
  moonbit_decref(p);
  return 0;
}
