///|
/// Convert a MoonBit value into an owned `PyObject`.
pub(open) trait IntoPy {
  fn to_py(Self) -> PyObject raise PyError
}

///|
/// Extract a strongly-typed MoonBit value from a `PyObject`, raising `PyError`
/// (`TypeError`, `OverflowError`, `ValueError`, etc.) on mismatch.
pub(open) trait FromPy {
  fn from_py(PyObject) -> Self raise PyError
}

///|
/// Convert any `IntoPy` value into a `PyObject`.
pub fn[T : IntoPy] to_py(value : T) -> PyObject raise PyError {
  IntoPy::to_py(value)
}

///|
/// Extract a typed MoonBit value from `self` via its `FromPy` implementation.
pub fn[T : FromPy] PyObject::extract(self : PyObject) -> T raise PyError {
  FromPy::from_py(self)
}

///|
fn[T : FromPy] extract_arg_at(
  args : RawPyArgs,
  index : Int32,
) -> T raise PyError {
  let obj = PyObject::from_borrowed_raw(args_get_borrowed_ffi(args, index))
  FromPy::from_py(obj)
}

///|
pub impl IntoPy for PyObject with fn to_py(self) {
  self
}

///|
pub impl FromPy for PyObject with fn from_py(obj) {
  obj
}

///|
pub impl IntoPy for Unit with fn to_py(self) {
  ignore(self)
  PyObject::none()
}

///|
pub impl FromPy for Unit with fn from_py(obj) {
  if !obj.is_none() {
    raise TypeError("expected None, got '\{obj.type_name()}'")
  }
}

///|
pub impl IntoPy for Bool with fn to_py(self) {
  ensure_runtime()
  box_owned_or_raise(bool_from_int_ffi(if self { 1 } else { 0 }))
}

///|
pub impl FromPy for Bool with fn from_py(obj) {
  let out = Ref(0)
  let rc = obj.with_raw(raw => bool_extract_ffi(raw, out))
  if rc != 0 {
    raise TypeError("expected bool, got '\{obj.type_name()}'")
  }
  out.val != 0
}

///|
pub impl IntoPy for Int64 with fn to_py(self) {
  ensure_runtime()
  box_owned_or_raise(int_from_i64_ffi(self))
}

///|
pub impl FromPy for Int64 with fn from_py(obj) {
  let out = Ref(0L)
  let rc = obj.with_raw(raw => int_extract_i64_ffi(raw, out))
  match rc {
    0 => out.val
    2 => raise OverflowError("Python int too large to convert to Int64")
    _ => raise TypeError("expected int, got '\{obj.type_name()}'")
  }
}

///|
pub impl IntoPy for Int32 with fn to_py(self) {
  IntoPy::to_py(self.to_int64())
}

///|
pub impl FromPy for Int32 with fn from_py(obj) {
  let v : Int64 = FromPy::from_py(obj)
  if v < -2147483648L || v > 2147483647L {
    raise OverflowError("Python int out of 32-bit Int range")
  }
  v.to_int()
}

///|
pub impl IntoPy for UInt64 with fn to_py(self) {
  ensure_runtime()
  box_owned_or_raise(int_from_u64_ffi(self))
}

///|
pub impl FromPy for UInt64 with fn from_py(obj) {
  let out : Ref[UInt64] = Ref(0UL)
  let rc = obj.with_raw(raw => int_extract_u64_ffi(raw, out))
  match rc {
    0 => out.val
    2 =>
      raise OverflowError(
        "Python int out of UInt64 range (must be 0 <= x <= 2^64 - 1)",
      )
    _ => raise TypeError("expected int, got '\{obj.type_name()}'")
  }
}

///|
pub impl IntoPy for UInt32 with fn to_py(self) {
  IntoPy::to_py(self.to_uint64())
}

///|
pub impl FromPy for UInt32 with fn from_py(obj) {
  let v : UInt64 = FromPy::from_py(obj)
  if v > 4294967295UL {
    raise OverflowError("Python int out of 32-bit UInt range")
  }
  v.to_uint()
}

///|
pub impl IntoPy for Double with fn to_py(self) {
  ensure_runtime()
  box_owned_or_raise(float_from_f64_ffi(self))
}

///|
pub impl FromPy for Double with fn from_py(obj) {
  let out = Ref(0.0)
  let rc = obj.with_raw(raw => float_extract_f64_ffi(raw, out))
  match rc {
    0 => out.val
    2 => raise OverflowError("Python number too large to convert to Double")
    _ => raise TypeError("expected float or int, got '\{obj.type_name()}'")
  }
}

///|
pub impl IntoPy for Float with fn to_py(self) {
  IntoPy::to_py(self.to_double())
}

///|
pub impl FromPy for Float with fn from_py(obj) {
  let d : Double = FromPy::from_py(obj)
  Float::from_double(d)
}

///|
pub impl IntoPy for String with fn to_py(self) {
  ensure_runtime()
  box_owned_or_raise(str_from_utf8_ffi(@utf8.encode(self)))
}

///|
pub impl FromPy for String with fn from_py(obj) {
  let status = Ref(0)
  let utf8 = obj.with_raw(raw => str_extract_utf8_ffi(raw, status))
  match status.val {
    0 =>
      @utf8.decode(utf8) catch {
        _ => raise ValueError("Python str contained invalid UTF-8 sequence")
      }
    2 =>
      raise ValueError(
        "Python str contained lone UTF-16 surrogates invalid in UTF-8",
      )
    _ => raise TypeError("expected str, got '\{obj.type_name()}'")
  }
}

///|
pub impl IntoPy for Bytes with fn to_py(self) {
  ensure_runtime()
  box_owned_or_raise(bytes_from_mbt_ffi(self))
}

///|
pub impl FromPy for Bytes with fn from_py(obj) {
  let status = Ref(0)
  let b = obj.with_raw(raw => bytes_extract_mbt_ffi(raw, status))
  if status.val != 0 {
    raise TypeError("expected bytes, got '\{obj.type_name()}'")
  }
  b
}

///|
pub impl[T : IntoPy] IntoPy for T? with fn to_py(self) {
  match self {
    None => PyObject::none()
    Some(v) => IntoPy::to_py(v)
  }
}

///|
pub impl[T : FromPy] FromPy for T? with fn from_py(obj) {
  if obj.is_none() {
    None
  } else {
    Some(FromPy::from_py(obj))
  }
}

///|
pub impl[T : IntoPy] IntoPy for Array[T] with fn to_py(self) {
  ensure_runtime()
  let n = self.length()
  let list_raw = list_new_ffi(n)
  if raw_is_null_ffi(list_raw) != 0 {
    raise fetch_pending_py_error()
  }
  errdefer raw_decref_ffi(list_raw)
  for i, item in self {
    let py_item = IntoPy::to_py(item)
    let _ = list_set_steal_ffi(list_raw, i, unbox_newref_ffi(py_item))
  }
  box_steal_ffi(list_raw)
}

///|
pub impl[T : FromPy] FromPy for Array[T] with fn from_py(obj) {
  obj.with_raw(raw => {
    if is_list_ffi(raw) == 0 {
      raise TypeError("expected list, got '\{obj.type_name()}'")
    }
    let n = list_len_ffi(raw)
    let out : Array[T] = Array(capacity=n)
    for i in 0..<n {
      let item_obj = PyObject::from_borrowed_raw(list_get_borrowed_ffi(raw, i))
      out.push(FromPy::from_py(item_obj))
    }
    out
  })
}

///|
pub impl[V : IntoPy] IntoPy for Map[String, V] with fn to_py(self) {
  ensure_runtime()
  let d_raw = dict_new_ffi()
  if raw_is_null_ffi(d_raw) != 0 {
    raise fetch_pending_py_error()
  }
  errdefer raw_decref_ffi(d_raw)
  for k, v in self {
    let py_k = IntoPy::to_py(k)
    let py_v = IntoPy::to_py(v)
    let rc = py_k.with_raw(k_raw => {
      py_v.with_raw(v_raw => dict_set_item_ffi(d_raw, k_raw, v_raw))
    })
    if rc < 0 {
      raise fetch_pending_py_error()
    }
  }
  box_steal_ffi(d_raw)
}

///|
pub impl[V : FromPy] FromPy for Map[String, V] with fn from_py(obj) {
  obj.with_raw(raw => {
    if is_dict_ffi(raw) == 0 {
      raise TypeError("expected dict, got '\{obj.type_name()}'")
    }
    let keys_obj = box_owned_or_raise(dict_keys_ffi(raw))
    keys_obj.with_raw(keys_raw => {
      let n = list_len_ffi(keys_raw)
      let out : Map[String, V] = Map([], capacity=n)
      for i in 0..<n {
        let k_obj = PyObject::from_borrowed_raw(
          list_get_borrowed_ffi(keys_raw, i),
        )
        let k_str : String = FromPy::from_py(k_obj)
        let v_obj = obj.getitem(k_obj)
        out[k_str] = FromPy::from_py(v_obj)
      }
      out
    })
  })
}

///|
pub impl[A : IntoPy, B : IntoPy] IntoPy for (A, B) with fn to_py(self) {
  ensure_runtime()
  let (a, b) = self
  let py_a = IntoPy::to_py(a)
  let py_b = IntoPy::to_py(b)
  let tup = tuple_new_ffi(2)
  if raw_is_null_ffi(tup) != 0 {
    raise fetch_pending_py_error()
  }
  let _ = tuple_set_steal_ffi(tup, 0, unbox_newref_ffi(py_a))
  let _ = tuple_set_steal_ffi(tup, 1, unbox_newref_ffi(py_b))
  box_steal_ffi(tup)
}

///|
pub impl[A : FromPy, B : FromPy] FromPy for (A, B) with fn from_py(obj) {
  obj.with_raw(raw => {
    if is_tuple_ffi(raw) == 0 {
      raise TypeError("expected tuple of length 2, got '\{obj.type_name()}'")
    }
    let n = tuple_len_ffi(raw)
    if n != 2 {
      raise ValueError("expected tuple of length 2, got length \{n}")
    }
    let a : A = FromPy::from_py(
      PyObject::from_borrowed_raw(tuple_get_borrowed_ffi(raw, 0)),
    )
    let b : B = FromPy::from_py(
      PyObject::from_borrowed_raw(tuple_get_borrowed_ffi(raw, 1)),
    )
    (a, b)
  })
}

///|
pub impl[A : IntoPy, B : IntoPy, C : IntoPy] IntoPy for (A, B, C) with fn to_py(
  self,
) {
  ensure_runtime()
  let (a, b, c) = self
  let py_a = IntoPy::to_py(a)
  let py_b = IntoPy::to_py(b)
  let py_c = IntoPy::to_py(c)
  let tup = tuple_new_ffi(3)
  if raw_is_null_ffi(tup) != 0 {
    raise fetch_pending_py_error()
  }
  let _ = tuple_set_steal_ffi(tup, 0, unbox_newref_ffi(py_a))
  let _ = tuple_set_steal_ffi(tup, 1, unbox_newref_ffi(py_b))
  let _ = tuple_set_steal_ffi(tup, 2, unbox_newref_ffi(py_c))
  box_steal_ffi(tup)
}

///|
pub impl[A : FromPy, B : FromPy, C : FromPy] FromPy for (A, B, C) with fn from_py(
  obj,
) {
  obj.with_raw(raw => {
    if is_tuple_ffi(raw) == 0 {
      raise TypeError("expected tuple of length 3, got '\{obj.type_name()}'")
    }
    let n = tuple_len_ffi(raw)
    if n != 3 {
      raise ValueError("expected tuple of length 3, got length \{n}")
    }
    let a : A = FromPy::from_py(
      PyObject::from_borrowed_raw(tuple_get_borrowed_ffi(raw, 0)),
    )
    let b : B = FromPy::from_py(
      PyObject::from_borrowed_raw(tuple_get_borrowed_ffi(raw, 1)),
    )
    let c : C = FromPy::from_py(
      PyObject::from_borrowed_raw(tuple_get_borrowed_ffi(raw, 2)),
    )
    (a, b, c)
  })
}
