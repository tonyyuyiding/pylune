///|
fn ensure_runtime() -> Unit raise PyError {
  if ensure_ready_ffi() != 0 {
    raise RuntimeError("failed to initialize CPython Stable ABI symbol table")
  }
}

///|
fn box_owned_or_raise(raw : RawPyObj) -> PyObject raise PyError {
  if raw_is_null_ffi(raw) != 0 {
    raise fetch_pending_py_error()
  }
  box_steal_ffi(raw)
}

///|
/// Wrap a borrowed raw `PyObject *` by incrementing its Python reference count.
pub fn PyObject::from_borrowed_raw(raw : RawPyObj) -> PyObject raise PyError {
  ensure_runtime()
  if raw_is_null_ffi(raw) != 0 {
    raise fetch_pending_py_error()
  }
  box_borrowed_ffi(raw)
}

///|
/// Execute `f` with a borrowed `RawPyObj` while extending `self`'s Perceus
/// reference-counted lifetime across the entire duration of `f`.
fn[R] PyObject::with_raw(
  self : PyObject,
  f : (RawPyObj) -> R raise?,
) -> R raise? {
  defer keep_alive_ffi(self)
  f(unbox_borrowed_ffi(self))
}

///|
/// Return a new strong Python reference (`Py_IncRef`) as a raw CPython pointer.
pub fn PyObject::into_new_raw_ref(self : PyObject) -> RawPyObj {
  unbox_newref_ffi(self)
}

///|
/// Return Python's `None` singleton wrapped in a `PyObject`.
pub fn PyObject::none() -> PyObject raise PyError {
  ensure_runtime()
  box_steal_ffi(none_newref_ffi())
}

///|
/// Check whether `self` is Python's `None` singleton (`self is None`).
pub fn PyObject::is_none(self : PyObject) -> Bool {
  self.with_raw(raw => is_none_ffi(raw) != 0)
}

///|
/// Return the short `__name__` of this object's Python type (e.g. `"int"`, `"list"`).
pub fn PyObject::type_name(self : PyObject) -> String {
  self.with_raw(raw => @utf8.decode_lossy(obj_type_name_ffi(raw)))
}

///|
/// Import a Python module by dotted name (equivalent to `importlib.import_module`).
pub fn PyObject::import_module(name : String) -> PyObject raise PyError {
  ensure_runtime()
  box_owned_or_raise(import_module_ffi(@utf8.encode(name)))
}

///|
/// Return Python's `builtins` module.
pub fn PyObject::builtins() -> PyObject raise PyError {
  ensure_runtime()
  box_owned_or_raise(builtins_newref_ffi())
}

///|
/// Get attribute `name` from `self` (`getattr(self, name)`).
pub fn PyObject::getattr(
  self : PyObject,
  name : String,
) -> PyObject raise PyError {
  self.with_raw(raw => box_owned_or_raise(getattr_ffi(raw, @utf8.encode(name))))
}

///|
/// Set attribute `name` on `self` (`setattr(self, name, value)`).
pub fn PyObject::setattr(
  self : PyObject,
  name : String,
  value : PyObject,
) -> Unit raise PyError {
  let rc = self.with_raw(self_raw => {
    value.with_raw(val_raw => setattr_ffi(self_raw, @utf8.encode(name), val_raw))
  })
  if rc < 0 {
    raise fetch_pending_py_error()
  }
}

///|
/// Return `true` if `self` has attribute `name` (`hasattr(self, name)`).
pub fn PyObject::hasattr(self : PyObject, name : String) -> Bool {
  self.with_raw(raw => hasattr_ffi(raw, @utf8.encode(name)) != 0)
}

///|
/// Call a Python callable with no positional arguments (`self()`).
pub fn PyObject::call0(self : PyObject) -> PyObject raise PyError {
  self.with_raw(raw => {
    box_owned_or_raise(call_ffi(raw, raw_null_ffi(), raw_null_ffi()))
  })
}

///|
/// Call a Python callable with positional `PyObject` arguments.
pub fn PyObject::call_args(
  self : PyObject,
  args : ArrayView[PyObject],
) -> PyObject raise PyError {
  let n = args.length()
  let tup = tuple_new_ffi(n)
  if raw_is_null_ffi(tup) != 0 {
    raise fetch_pending_py_error()
  }
  defer raw_decref_ffi(tup)
  for i, item in args {
    let _ = tuple_set_steal_ffi(tup, i, unbox_newref_ffi(item))
  }
  self.with_raw(self_raw => {
    box_owned_or_raise(call_ffi(self_raw, tup, raw_null_ffi()))
  })
}

///|
/// Call a Python callable with keyword arguments in addition to positional arguments.
pub fn PyObject::call_with_kwargs(
  self : PyObject,
  args : ArrayView[PyObject],
  kwargs : Map[String, PyObject],
) -> PyObject raise PyError {
  let n = args.length()
  let tup = tuple_new_ffi(n)
  if raw_is_null_ffi(tup) != 0 {
    raise fetch_pending_py_error()
  }
  defer raw_decref_ffi(tup)
  for i, item in args {
    let _ = tuple_set_steal_ffi(tup, i, unbox_newref_ffi(item))
  }
  let kw = dict_new_ffi()
  if raw_is_null_ffi(kw) != 0 {
    raise fetch_pending_py_error()
  }
  defer raw_decref_ffi(kw)
  for k, v in kwargs {
    let k_raw = str_from_utf8_ffi(@utf8.encode(k))
    if raw_is_null_ffi(k_raw) != 0 {
      raise fetch_pending_py_error()
    }
    let rc = v.with_raw(v_raw => dict_set_item_ffi(kw, k_raw, v_raw))
    raw_decref_ffi(k_raw)
    if rc < 0 {
      raise fetch_pending_py_error()
    }
  }
  self.with_raw(self_raw => box_owned_or_raise(call_ffi(self_raw, tup, kw)))
}

///|
/// Invoke a named method on `self` with no arguments (`self.method()`).
pub fn PyObject::call_method0(
  self : PyObject,
  method_name : String,
) -> PyObject raise PyError {
  let m = self.getattr(method_name)
  m.call0()
}

///|
/// Invoke a named method on `self` with positional arguments (`self.method(*args)`).
pub fn PyObject::call_method_args(
  self : PyObject,
  method_name : String,
  args : ArrayView[PyObject],
) -> PyObject raise PyError {
  let m = self.getattr(method_name)
  m.call_args(args)
}

///|
/// Subscript lookup (`self[key]`).
pub fn PyObject::getitem(
  self : PyObject,
  key : PyObject,
) -> PyObject raise PyError {
  self.with_raw(self_raw => {
    key.with_raw(key_raw => box_owned_or_raise(getitem_ffi(self_raw, key_raw)))
  })
}

///|
/// Subscript assignment (`self[key] = value`).
pub fn PyObject::setitem(
  self : PyObject,
  key : PyObject,
  value : PyObject,
) -> Unit raise PyError {
  let rc = self.with_raw(self_raw => {
    key.with_raw(key_raw => {
      value.with_raw(val_raw => setitem_ffi(self_raw, key_raw, val_raw))
    })
  })
  if rc < 0 {
    raise fetch_pending_py_error()
  }
}

///|
/// Return `len(self)` using Python's sequence/mapping protocol.
pub fn PyObject::len(self : PyObject) -> Int32 raise PyError {
  let n = self.with_raw(raw => obj_len_ffi(raw))
  if n < 0L {
    raise fetch_pending_py_error()
  }
  n.to_int()
}

///|
/// Return `str(self)` as a MoonBit `String`.
pub fn PyObject::to_py_str(self : PyObject) -> String raise PyError {
  let s_obj = self.with_raw(raw => box_owned_or_raise(obj_str_ffi(raw)))
  let status = Ref(0)
  let utf8 = s_obj.with_raw(s_raw => str_extract_utf8_ffi(s_raw, status))
  if status.val != 0 {
    raise TypeError("PyObject::__str__ did not return a valid str")
  }
  @utf8.decode_lossy(utf8)
}

///|
/// Return `repr(self)` as a MoonBit `String`.
pub fn PyObject::to_py_repr(self : PyObject) -> String raise PyError {
  let r_obj = self.with_raw(raw => box_owned_or_raise(obj_repr_ffi(raw)))
  let status = Ref(0)
  let utf8 = r_obj.with_raw(r_raw => str_extract_utf8_ffi(r_raw, status))
  if status.val != 0 {
    raise TypeError("PyObject::__repr__ did not return a valid str")
  }
  @utf8.decode_lossy(utf8)
}

///|
/// Evaluate Python truthiness (`bool(self)`).
pub fn PyObject::is_truthy(self : PyObject) -> Bool raise PyError {
  let r = self.with_raw(raw => obj_is_true_ffi(raw))
  if r < 0 {
    raise fetch_pending_py_error()
  }
  r != 0
}

///|
/// Return `true` if `callable(self)` holds in Python.
pub fn PyObject::is_callable(self : PyObject) -> Bool {
  self.with_raw(raw => obj_is_callable_ffi(raw) != 0)
}

///|
/// Compare two Python objects using Python's `==` rich comparison (`self == other`).
pub fn PyObject::py_eq(self : PyObject, other : PyObject) -> Bool raise PyError {
  let r = self.with_raw(lhs_raw => {
    other.with_raw(rhs_raw => obj_eq_ffi(lhs_raw, rhs_raw))
  })
  if r < 0 {
    raise fetch_pending_py_error()
  }
  r != 0
}
