///|
const CLS_HAS_INIT : Int32 = 1

///|
const CLS_HAS_REPR : Int32 = 2

///|
const CLS_HAS_STR : Int32 = 4

///|
const CLS_HAS_EQ : Int32 = 8

///|
const CLS_HAS_LT : Int32 = 16

///|
const CLS_HAS_HASH : Int32 = 32

///|
const CLS_HAS_LEN : Int32 = 64

///|
const CLS_HAS_GETITEM : Int32 = 128

///|
const CLS_ABSTRACT_BASE : Int32 = 256

///|
const CLS_ADT_VARIANT : Int32 = 512

///|
/// Non-owning internal extraction handle used inside method/slot closures
/// attached to `py_type` so method closures never create a cross-heap strong
/// reference cycle back to `py_type`.
priv struct ClassHandle[T] {
  tp_raw : RawPyObj
  name : String
  slot : Ref[T?]
}

///|
fn[T] ClassHandle::unwrap_raw(
  self : ClassHandle[T],
  inst_raw : RawPyObj,
) -> T raise PyError {
  let rc = instance_extract_ffi(inst_raw, self.tp_raw)
  match rc {
    0 =>
      match self.slot.val {
        Some(v) => {
          self.slot.val = None
          v
        }
        None =>
          raise RuntimeError(
            "internal pylune error: empty extraction slot for '\{self.name}'",
          )
      }
    2 =>
      raise RuntimeError(
        "uninitialized '\{self.name}' instance (did you bypass __init__?)",
      )
    _ => raise TypeError("expected instance of '\{self.name}'")
  }
}

///|
fn[T] ClassHandle::wrap_raw(
  self : ClassHandle[T],
  val : T,
) -> PyObject raise PyError {
  let slot = self.slot
  let payload_closure = () => slot.val = Some(val)
  let raw = instance_new_ffi(
    self.tp_raw,
    call_unit_tramp,
    payload_closure,
    0,
    raw_null_ffi(),
  )
  box_owned_or_raise(raw)
}

///|
/// Registered Python heap class wrapping values of MoonBit type `T` with
/// 100% static type safety and zero unsafe pointer casts.
pub struct ClassDef[T] {
  priv py_type : PyObject
  priv name : String
  priv slot : Ref[T?]
}

///|
/// Return the underlying Python `type` object for this registered class.
pub fn[T] ClassDef::py_type(self : ClassDef[T]) -> PyObject {
  self.py_type
}

///|
/// Wrap a MoonBit value `val : T` into a newly allocated Python instance of
/// this class. When the Python instance is garbage collected, `val` is dropped
/// automatically by MoonBit's reference counter.
pub fn[T] ClassDef::wrap(self : ClassDef[T], val : T) -> PyObject raise PyError {
  let slot = self.slot
  let payload_closure = () => slot.val = Some(val)
  let raw = self.py_type.with_raw(tp_raw => {
    instance_new_ffi(
      tp_raw,
      call_unit_tramp,
      payload_closure,
      0,
      raw_null_ffi(),
    )
  })
  box_owned_or_raise(raw)
}

///|
/// Extract the underlying MoonBit `T` from a Python instance `obj`, verifying
/// at runtime that `isinstance(obj, self.py_type)` holds.
pub fn[T] ClassDef::unwrap(
  self : ClassDef[T],
  obj : PyObject,
) -> T raise PyError {
  self.py_type.with_raw(tp_raw => {
    let h : ClassHandle[T] = { tp_raw, name: self.name, slot: self.slot, }
    obj.with_raw(inst_raw => h.unwrap_raw(inst_raw))
  })
}

///|
priv struct PendingMethod {
  name : String
  doc : String
  cb : (RawPyObj, RawPyArgs, Int32) -> RawPyObj
}

///|
priv struct PendingStaticMethod {
  name : String
  doc : String
  cb : (RawPyArgs, Int32) -> RawPyObj
}

///|
/// Fluent builder for exporting a MoonBit `struct` or stateful type `T` as a
/// CPython Stable ABI (`PyType_FromModuleAndSpec`) heap class.
pub struct ClassBuilder[T] {
  priv py_mod : PyObject
  priv mod_name : String
  priv name : String
  priv doc : String
  priv slot : Ref[T?]
  priv mut init_cb : ((ClassHandle[T], RawPyObj, RawPyArgs, Int32) -> RawPyObj)?
  priv mut repr_cb : ((ClassHandle[T], RawPyObj) -> RawPyObj)?
  priv mut str_cb : ((ClassHandle[T], RawPyObj) -> RawPyObj)?
  priv mut eq_cb : ((ClassHandle[T], RawPyObj, RawPyObj) -> RawPyObj)?
  priv mut lt_cb : ((ClassHandle[T], RawPyObj, RawPyObj) -> RawPyObj)?
  priv mut hash_cb : ((ClassHandle[T], RawPyObj) -> RawPyObj)?
  priv mut len_cb : ((ClassHandle[T], RawPyObj) -> RawPyObj)?
  priv mut getitem_cb : ((ClassHandle[T], RawPyObj, RawPyObj) -> RawPyObj)?
  priv methods : Array[
    (String, String, (ClassHandle[T], RawPyObj, RawPyArgs, Int32) -> RawPyObj),
  ]
  priv static_methods : Array[
    (String, String, (ClassHandle[T], RawPyArgs, Int32) -> RawPyObj),
  ]
}

///|
fn check_arity(
  fn_name : String,
  expected : Int32,
  actual : Int32,
) -> Unit raise PyError {
  if actual != expected {
    raise TypeError(
      "\{fn_name}() takes \{expected} positional argument(s) but \{actual} were given",
    )
  }
}

///|
/// Define a 0-argument `__init__(self)` Python constructor.
pub fn[T] ClassBuilder::ctor0(
  self : ClassBuilder[T],
  f : () -> T raise?,
) -> ClassBuilder[T] {
  let cls_name = self.name
  let slot = self.slot
  self.init_cb = Some((_cls, inst_raw, _args, nargs) => {
    try {
      check_arity("\{cls_name}.__init__", 0, nargs)
      let val = f()
      instance_set_payload_ffi(
        inst_raw,
        call_unit_tramp,
        () => slot.val = Some(val),
        0,
        raw_null_ffi(),
      )
      none_newref_ffi()
    } catch {
      err => raise_error_to_cpython(err)
    }
  })
  self
}

///|
/// Define a 1-argument `__init__(self, a)` Python constructor.
pub fn[T, A : FromPy] ClassBuilder::ctor1(
  self : ClassBuilder[T],
  f : (A) -> T raise?,
) -> ClassBuilder[T] {
  let cls_name = self.name
  let slot = self.slot
  self.init_cb = Some((_cls, inst_raw, args, nargs) => {
    try {
      check_arity("\{cls_name}.__init__", 1, nargs)
      let a : A = extract_arg_at(args, 0)
      let val = f(a)
      instance_set_payload_ffi(
        inst_raw,
        call_unit_tramp,
        () => slot.val = Some(val),
        0,
        raw_null_ffi(),
      )
      none_newref_ffi()
    } catch {
      err => raise_error_to_cpython(err)
    }
  })
  self
}

///|
/// Define a 2-argument `__init__(self, a, b)` Python constructor.
pub fn[T, A : FromPy, B : FromPy] ClassBuilder::ctor2(
  self : ClassBuilder[T],
  f : (A, B) -> T raise?,
) -> ClassBuilder[T] {
  let cls_name = self.name
  let slot = self.slot
  self.init_cb = Some((_cls, inst_raw, args, nargs) => {
    try {
      check_arity("\{cls_name}.__init__", 2, nargs)
      let a : A = extract_arg_at(args, 0)
      let b : B = extract_arg_at(args, 1)
      let val = f(a, b)
      instance_set_payload_ffi(
        inst_raw,
        call_unit_tramp,
        () => slot.val = Some(val),
        0,
        raw_null_ffi(),
      )
      none_newref_ffi()
    } catch {
      err => raise_error_to_cpython(err)
    }
  })
  self
}

///|
/// Add a 0-argument instance method `self.name()`.
pub fn[T, R : IntoPy] ClassBuilder::method0(
  self : ClassBuilder[T],
  name : String,
  doc~ : String = "",
  f : (T) -> R raise?,
) -> ClassBuilder[T] {
  let full_name = "\{self.name}.\{name}"
  self.methods.push(
    (
      name,
      doc,
      (cls, self_raw, _args, nargs) => {
        try {
          check_arity(full_name, 0, nargs)
          let inst = cls.unwrap_raw(self_raw)
          let res = f(inst)
          IntoPy::to_py(res).into_new_raw_ref()
        } catch {
          err => raise_error_to_cpython(err)
        }
      },
    ),
  )
  self
}

///|
/// Add a 1-argument instance method `self.name(a)`.
pub fn[T, A : FromPy, R : IntoPy] ClassBuilder::method1(
  self : ClassBuilder[T],
  name : String,
  doc~ : String = "",
  f : (T, A) -> R raise?,
) -> ClassBuilder[T] {
  let full_name = "\{self.name}.\{name}"
  self.methods.push(
    (
      name,
      doc,
      (cls, self_raw, args, nargs) => {
        try {
          check_arity(full_name, 1, nargs)
          let inst = cls.unwrap_raw(self_raw)
          let a : A = extract_arg_at(args, 0)
          let res = f(inst, a)
          IntoPy::to_py(res).into_new_raw_ref()
        } catch {
          err => raise_error_to_cpython(err)
        }
      },
    ),
  )
  self
}

///|
/// Add a 2-argument instance method `self.name(a, b)`.
pub fn[T, A : FromPy, B : FromPy, R : IntoPy] ClassBuilder::method2(
  self : ClassBuilder[T],
  name : String,
  doc~ : String = "",
  f : (T, A, B) -> R raise?,
) -> ClassBuilder[T] {
  let full_name = "\{self.name}.\{name}"
  self.methods.push(
    (
      name,
      doc,
      (cls, self_raw, args, nargs) => {
        try {
          check_arity(full_name, 2, nargs)
          let inst = cls.unwrap_raw(self_raw)
          let a : A = extract_arg_at(args, 0)
          let b : B = extract_arg_at(args, 1)
          let res = f(inst, a, b)
          IntoPy::to_py(res).into_new_raw_ref()
        } catch {
          err => raise_error_to_cpython(err)
        }
      },
    ),
  )
  self
}

///|
/// Add a 1-argument `@staticmethod` factory constructing a `T` instance.
pub fn[T, A : FromPy] ClassBuilder::static_factory1(
  self : ClassBuilder[T],
  name : String,
  doc~ : String = "",
  f : (A) -> T raise?,
) -> ClassBuilder[T] {
  let full_name = "\{self.name}.\{name}"
  self.static_methods.push(
    (
      name,
      doc,
      (cls, args, nargs) => {
        try {
          check_arity(full_name, 1, nargs)
          let a : A = extract_arg_at(args, 0)
          cls.wrap_raw(f(a)).into_new_raw_ref()
        } catch {
          err => raise_error_to_cpython(err)
        }
      },
    ),
  )
  self
}

///|
/// Implement Python's `__repr__(self) -> str` protocol.
pub fn[T] ClassBuilder::repr(
  self : ClassBuilder[T],
  f : (T) -> String raise?,
) -> ClassBuilder[T] {
  self.repr_cb = Some((cls, self_raw) => {
    try {
      let inst = cls.unwrap_raw(self_raw)
      IntoPy::to_py(f(inst)).into_new_raw_ref()
    } catch {
      err => raise_error_to_cpython(err)
    }
  })
  self
}

///|
/// Implement Python's `__str__(self) -> str` protocol.
pub fn[T] ClassBuilder::str(
  self : ClassBuilder[T],
  f : (T) -> String raise?,
) -> ClassBuilder[T] {
  self.str_cb = Some((cls, self_raw) => {
    try {
      let inst = cls.unwrap_raw(self_raw)
      IntoPy::to_py(f(inst)).into_new_raw_ref()
    } catch {
      err => raise_error_to_cpython(err)
    }
  })
  self
}

///|
/// Implement Python's `__eq__` and `__ne__` rich comparison protocols.
pub fn[T] ClassBuilder::eq(
  self : ClassBuilder[T],
  f : (T, T) -> Bool raise?,
) -> ClassBuilder[T] {
  self.eq_cb = Some((cls, lhs_raw, rhs_raw) => {
    try {
      let lhs = cls.unwrap_raw(lhs_raw)
      let rhs = cls.unwrap_raw(rhs_raw)
      IntoPy::to_py(f(lhs, rhs)).into_new_raw_ref()
    } catch {
      err => raise_error_to_cpython(err)
    }
  })
  self
}

///|
/// Implement Python's `<`, `<=`, `>`, `>=` ordering protocols from a strict `<` comparator.
pub fn[T] ClassBuilder::lt(
  self : ClassBuilder[T],
  f : (T, T) -> Bool raise?,
) -> ClassBuilder[T] {
  self.lt_cb = Some((cls, lhs_raw, rhs_raw) => {
    try {
      let lhs = cls.unwrap_raw(lhs_raw)
      let rhs = cls.unwrap_raw(rhs_raw)
      IntoPy::to_py(f(lhs, rhs)).into_new_raw_ref()
    } catch {
      err => raise_error_to_cpython(err)
    }
  })
  self
}

///|
/// Implement Python's `__hash__(self) -> int` protocol.
pub fn[T] ClassBuilder::hash(
  self : ClassBuilder[T],
  f : (T) -> Int64 raise?,
) -> ClassBuilder[T] {
  self.hash_cb = Some((cls, self_raw) => {
    try {
      let inst = cls.unwrap_raw(self_raw)
      IntoPy::to_py(f(inst)).into_new_raw_ref()
    } catch {
      err => raise_error_to_cpython(err)
    }
  })
  self
}

///|
/// Implement Python's `__len__(self) -> int` sequence protocol.
pub fn[T] ClassBuilder::len(
  self : ClassBuilder[T],
  f : (T) -> Int32 raise?,
) -> ClassBuilder[T] {
  self.len_cb = Some((cls, self_raw) => {
    try {
      let inst = cls.unwrap_raw(self_raw)
      IntoPy::to_py(f(inst)).into_new_raw_ref()
    } catch {
      err => raise_error_to_cpython(err)
    }
  })
  self
}

///|
/// Implement Python's `__getitem__(self, key)` subscript protocol.
pub fn[T, K : FromPy, V : IntoPy] ClassBuilder::getitem(
  self : ClassBuilder[T],
  f : (T, K) -> V raise?,
) -> ClassBuilder[T] {
  self.getitem_cb = Some((cls, self_raw, key_raw) => {
    try {
      let inst = cls.unwrap_raw(self_raw)
      let key : K = FromPy::from_py(PyObject::from_borrowed_raw(key_raw))
      IntoPy::to_py(f(inst, key)).into_new_raw_ref()
    } catch {
      err => raise_error_to_cpython(err)
    }
  })
  self
}

///|
/// Finalize the Python heap type, attach all methods and protocol slots, bind it
/// onto the enclosing `Module`, and return its `ClassDef[T]` handle.
pub fn[T] ClassBuilder::register(
  self : ClassBuilder[T],
) -> ClassDef[T] raise PyError {
  let mut mask = 0
  if self.init_cb is Some(_) {
    mask = mask | CLS_HAS_INIT
  }
  if self.repr_cb is Some(_) {
    mask = mask | CLS_HAS_REPR
  }
  if self.str_cb is Some(_) {
    mask = mask | CLS_HAS_STR
  }
  if self.eq_cb is Some(_) {
    mask = mask | CLS_HAS_EQ
  }
  if self.lt_cb is Some(_) {
    mask = mask | CLS_HAS_LT
  }
  if self.hash_cb is Some(_) {
    mask = mask | CLS_HAS_HASH
  }
  if self.len_cb is Some(_) {
    mask = mask | CLS_HAS_LEN
  }
  if self.getitem_cb is Some(_) {
    mask = mask | CLS_HAS_GETITEM
  }

  let qualname = "\{self.mod_name}.\{self.name}"
  defer keep_alive_ffi(self.py_mod)
  let mod_raw = unbox_borrowed_ffi(self.py_mod)
  let tp_raw = class_create_ffi(
    mod_raw,
    @utf8.encode(qualname),
    @utf8.encode(self.name),
    @utf8.encode(self.doc),
    raw_null_ffi(),
    mask,
    0,
  )
  let py_type = box_owned_or_raise(tp_raw)
  defer keep_alive_ffi(py_type)
  let tp_borrowed = unbox_borrowed_ffi(py_type)
  let handle : ClassHandle[T] = {
    tp_raw: tp_borrowed,
    name: self.name,
    slot: self.slot,
  }
  let cls_def : ClassDef[T] = { py_type, name: self.name, slot: self.slot, }

  if self.init_cb is Some(cb) {
    class_set_init_ffi(tp_borrowed, call_method_tramp, (s, args, n) => {
      cb(handle, s, args, n)
    })
  }
  if self.repr_cb is Some(cb) {
    class_set_unary_slot_ffi(tp_borrowed, 0, call_unary_slot_tramp, s => {
      cb(handle, s)
    })
  }
  if self.str_cb is Some(cb) {
    class_set_unary_slot_ffi(tp_borrowed, 1, call_unary_slot_tramp, s => {
      cb(handle, s)
    })
  }
  if self.hash_cb is Some(cb) {
    class_set_unary_slot_ffi(tp_borrowed, 2, call_unary_slot_tramp, s => {
      cb(handle, s)
    })
  }
  if self.len_cb is Some(cb) {
    class_set_unary_slot_ffi(tp_borrowed, 3, call_unary_slot_tramp, s => {
      cb(handle, s)
    })
  }
  if self.eq_cb is Some(cb) {
    class_set_binary_slot_ffi(tp_borrowed, 0, call_binary_slot_tramp, (a, b) => {
      cb(handle, a, b)
    })
  }
  if self.lt_cb is Some(cb) {
    class_set_binary_slot_ffi(tp_borrowed, 1, call_binary_slot_tramp, (a, b) => {
      cb(handle, a, b)
    })
  }
  if self.getitem_cb is Some(cb) {
    class_set_binary_slot_ffi(tp_borrowed, 2, call_binary_slot_tramp, (a, b) => {
      cb(handle, a, b)
    })
  }

  let pending_methods : Array[PendingMethod] = []
  for item in self.methods {
    let (mname, mdoc, mcb) = item
    pending_methods.push({
      name: mname,
      doc: mdoc,
      cb: (s, args, n) => mcb(handle, s, args, n),
    })
  }
  for pm in pending_methods {
    let rc = class_add_method_ffi(
      tp_borrowed,
      @utf8.encode(pm.name),
      @utf8.encode(pm.doc),
      call_method_tramp,
      pm.cb,
    )
    if rc < 0 {
      raise fetch_pending_py_error()
    }
  }

  let pending_statics : Array[PendingStaticMethod] = []
  for item in self.static_methods {
    let (sname, sdoc, scb) = item
    pending_statics.push({
      name: sname,
      doc: sdoc,
      cb: (args, n) => scb(handle, args, n),
    })
  }
  for ps in pending_statics {
    let rc = class_add_staticmethod_ffi(
      tp_borrowed,
      @utf8.encode(ps.name),
      @utf8.encode(ps.doc),
      call_fn_tramp,
      ps.cb,
    )
    if rc < 0 {
      raise fetch_pending_py_error()
    }
  }

  if module_add_obj_ffi(mod_raw, @utf8.encode(self.name), tp_borrowed) < 0 {
    raise fetch_pending_py_error()
  }
  cls_def
}
