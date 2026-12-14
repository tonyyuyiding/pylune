/*
 * pylune_internal.h
 *
 * Internal declarations shared across pylune's C compilation units:
 *   - pylune_runtime.c  (dynamic symbol loader, mutex, GIL & module init)
 *   - pylune_values.c   (PyObject boxing, exceptions, type conversions, object ops)
 *   - pylune_classes.c  (closure trampolines, heap classes, descriptors, ADTs)
 *   - pylune_dlpack.c   (zero-copy DLPack consumer & producer)
 */

#ifndef PYLUNE_INTERNAL_H_INCLUDED
#define PYLUNE_INTERNAL_H_INCLUDED

#include "pylune_abi3.h"
#include <moonbit.h>

#include <stdlib.h>
#include <string.h>

#if defined(_WIN32) || defined(_WIN64)
#define PYLUNE_INTERNAL
#else
#define PYLUNE_INTERNAL __attribute__((visibility("hidden")))
#endif

/* MoonBit GC external-object payload wrapping a strong `PyObject *` reference */
typedef struct {
  PyObject *obj;
} PylunePyObjBox;

/* MoonBit closure trampoline signatures */
typedef void (*pylune_unit_tramp_t)(void *closure);
typedef void *(*pylune_mbt_fn_tramp_t)(void *closure, void *args_ptr, int32_t nargs);
typedef void *(*pylune_method_tramp_t)(void *closure, void *self_py, void *args_ptr, int32_t nargs);
typedef void *(*pylune_unary_slot_tramp_t)(void *closure, void *self_py);
typedef void *(*pylune_binary_slot_tramp_t)(void *closure, void *lhs_py, void *rhs_py);

/* Dynamic heap-class / ADT variant instance layout */
typedef struct {
  PyObject ob_base;
  void *mbt_payload;
  pylune_unit_tramp_t invoke_tramp;
  int32_t variant_tag;
  PyObject *fields_tuple;
} PyluneInstanceObject;

/* Method & ADT field descriptor objects (implemented in pylune_descriptors.c) */
typedef struct {
  PyObject ob_base;
  PyObject *owner_weakref;
  char *name;
  char *doc;
  pylune_method_tramp_t tramp;
  void *mbt_closure;
} PyluneMethodDescrObject;

typedef struct {
  PyObject ob_base;
  int32_t field_index;
} PyluneFieldDescrObject;

/* Recursive runtime lock protecting MoonBit's non-atomic RC during GIL release */
PYLUNE_INTERNAL void pylune_rt_lock(void);
PYLUNE_INTERNAL void pylune_rt_unlock(void);

/* Helper heap-type initializers invoked once by `pylune_runtime_ensure_ready` */
PYLUNE_INTERNAL int pylune_init_class_helper_types(void);
PYLUNE_INTERNAL int pylune_init_dlpack_exporter_type(void);

/* Shared `PyCFunction_NewEx` + `PyCapsule` constructor (module fns & staticmethods) */
PYLUNE_INTERNAL PyObject *pylune_make_cfunction(
    PyObject *mod_or_null,
    moonbit_bytes_t name_utf8,
    moonbit_bytes_t doc_utf8,
    pylune_mbt_fn_tramp_t tramp,
    void *mbt_closure /* #owned +1 */);

/* Duplicate MoonBit `Bytes` into a NUL-terminated heap C string using exact length */
static inline char *pylune_bytes_to_cstr(moonbit_bytes_t b) {
  if (b == NULL) {
    char *empty = (char *)malloc(1);
    if (empty) empty[0] = '\0';
    return empty;
  }
  int32_t len = Moonbit_array_length(b);
  if (len < 0) len = 0;
  char *out = (char *)malloc((size_t)len + 1);
  if (!out) return NULL;
  if (len > 0) {
    memcpy(out, b, (size_t)len);
  }
  out[len] = '\0';
  return out;
}

/* Copy a raw byte slice into a newly allocated MoonBit `Bytes` object */
static inline moonbit_bytes_t pylune_make_mbt_bytes_from_buf(const char *src, size_t len) {
  if (src == NULL || len == 0) {
    return moonbit_make_bytes(0, 0);
  }
  int32_t ilen = (int32_t)len;
  moonbit_bytes_t out = moonbit_make_bytes_raw(ilen);
  memcpy(out, src, (size_t)ilen);
  return out;
}

#endif /* PYLUNE_INTERNAL_H_INCLUDED */
