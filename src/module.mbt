///|
/// Wrapper around a CPython `module` object during PEP 489 `Py_mod_exec`
/// initialization (Track A combinator API & Track B generated bridge API).
pub struct Module {
  priv py_mod : PyObject
  priv mod_name : String
}

///|
/// Construct a `Module` wrapper from the borrowed raw `PyObject *` passed by C
/// into `Py_mod_exec`.
pub fn Module::from_raw_borrowed(raw : RawPyObj) -> Module raise PyError {
  let py_mod = PyObject::from_borrowed_raw(raw)
  let mod_name : String = py_mod.getattr("__name__").extract() catch {
      _ => "pylune_ext"
    }
  { py_mod, mod_name, }
}

///|
/// Create a standalone in-memory Python module (useful in native unit tests).
pub fn Module::new_standalone(name : String) -> Module raise PyError {
  ensure_runtime()
  let types_mod = PyObject::import_module("types")
  let mod_type = types_mod.getattr("ModuleType")
  let py_mod = mod_type.call_args([IntoPy::to_py(name)])
  { py_mod, mod_name: name, }
}

///|
/// Return the underlying `PyObject` of this Python module.
pub fn Module::as_py_object(self : Module) -> PyObject {
  self.py_mod
}

///|
/// Attach an arbitrary `IntoPy` constant or object onto the module.
pub fn[T : IntoPy] Module::add(
  self : Module,
  name : String,
  value : T,
) -> Unit raise PyError {
  let py_val = IntoPy::to_py(value)
  let rc = self.py_mod.with_raw(mod_raw => {
    py_val.with_raw(val_raw => {
      module_add_obj_ffi(mod_raw, @utf8.encode(name), val_raw)
    })
  })
  if rc < 0 {
    raise fetch_pending_py_error()
  }
}

///|
/// Create and attach a custom Python exception subclass (defaulting to
/// inheriting from `Exception`) on this module.
pub fn Module::def_exception(
  self : Module,
  name : String,
  base? : PyObject,
) -> PyObject raise PyError {
  let qualname = "\{self.mod_name}.\{name}"
  let exc = match base {
    Some(b) =>
      b.with_raw(base_raw => {
        box_owned_or_raise(new_exception_ffi(@utf8.encode(qualname), base_raw))
      })
    None =>
      box_owned_or_raise(
        new_exception_ffi(@utf8.encode(qualname), raw_null_ffi()),
      )
  }
  self.add(name, exc)
  exc
}

///|
fn Module::add_raw_fn(
  self : Module,
  name : String,
  doc : String,
  cb : (RawPyArgs, Int32) -> RawPyObj,
) -> Unit raise PyError {
  let rc = self.py_mod.with_raw(mod_raw => {
    module_add_fn_ffi(
      mod_raw,
      @utf8.encode(name),
      @utf8.encode(doc),
      call_fn_tramp,
      cb,
    )
  })
  if rc < 0 {
    raise fetch_pending_py_error()
  }
}

///|
/// Register a 0-argument MoonBit function `() -> R` on the Python module.
pub fn[R : IntoPy] Module::def_fn0(
  self : Module,
  name : String,
  doc~ : String = "",
  f : () -> R raise?,
) -> Unit raise PyError {
  self.add_raw_fn(name, doc, (_args, nargs) => {
    try {
      check_arity(name, 0, nargs)
      IntoPy::to_py(f()).into_new_raw_ref()
    } catch {
      err => raise_error_to_cpython(err)
    }
  })
}

///|
/// Register a 1-argument MoonBit function `(A) -> R` on the Python module.
pub fn[A : FromPy, R : IntoPy] Module::def_fn1(
  self : Module,
  name : String,
  doc~ : String = "",
  f : (A) -> R raise?,
) -> Unit raise PyError {
  self.add_raw_fn(name, doc, (args, nargs) => {
    try {
      check_arity(name, 1, nargs)
      let a : A = extract_arg_at(args, 0)
      IntoPy::to_py(f(a)).into_new_raw_ref()
    } catch {
      err => raise_error_to_cpython(err)
    }
  })
}

///|
/// Register a 2-argument MoonBit function `(A, B) -> R` on the Python module.
pub fn[A : FromPy, B : FromPy, R : IntoPy] Module::def_fn2(
  self : Module,
  name : String,
  doc~ : String = "",
  f : (A, B) -> R raise?,
) -> Unit raise PyError {
  self.add_raw_fn(name, doc, (args, nargs) => {
    try {
      check_arity(name, 2, nargs)
      let a : A = extract_arg_at(args, 0)
      let b : B = extract_arg_at(args, 1)
      IntoPy::to_py(f(a, b)).into_new_raw_ref()
    } catch {
      err => raise_error_to_cpython(err)
    }
  })
}

///|
/// Register a 3-argument MoonBit function `(A, B, C) -> R` on the Python module.
pub fn[A : FromPy, B : FromPy, C : FromPy, R : IntoPy] Module::def_fn3(
  self : Module,
  name : String,
  doc~ : String = "",
  f : (A, B, C) -> R raise?,
) -> Unit raise PyError {
  self.add_raw_fn(name, doc, (args, nargs) => {
    try {
      check_arity(name, 3, nargs)
      let a : A = extract_arg_at(args, 0)
      let b : B = extract_arg_at(args, 1)
      let c : C = extract_arg_at(args, 2)
      IntoPy::to_py(f(a, b, c)).into_new_raw_ref()
    } catch {
      err => raise_error_to_cpython(err)
    }
  })
}

///|
/// Register a 4-argument MoonBit function `(A, B, C, D) -> R` on the Python module.
pub fn[A : FromPy, B : FromPy, C : FromPy, D : FromPy, R : IntoPy] Module::def_fn4(
  self : Module,
  name : String,
  doc~ : String = "",
  f : (A, B, C, D) -> R raise?,
) -> Unit raise PyError {
  self.add_raw_fn(name, doc, (args, nargs) => {
    try {
      check_arity(name, 4, nargs)
      let a : A = extract_arg_at(args, 0)
      let b : B = extract_arg_at(args, 1)
      let c : C = extract_arg_at(args, 2)
      let d : D = extract_arg_at(args, 3)
      IntoPy::to_py(f(a, b, c, d)).into_new_raw_ref()
    } catch {
      err => raise_error_to_cpython(err)
    }
  })
}

///|
/// Register a variadic MoonBit function `(Array[PyObject]) -> R` on the Python module.
pub fn[R : IntoPy] Module::def_varargs(
  self : Module,
  name : String,
  doc~ : String = "",
  f : (Array[PyObject]) -> R raise?,
) -> Unit raise PyError {
  self.add_raw_fn(name, doc, (args, nargs) => {
    try {
      let vec : Array[PyObject] = Array(capacity=nargs)
      for i in 0..<nargs {
        vec.push(PyObject::from_borrowed_raw(args_get_borrowed_ffi(args, i)))
      }
      IntoPy::to_py(f(vec)).into_new_raw_ref()
    } catch {
      err => raise_error_to_cpython(err)
    }
  })
}

///|
/// Begin building a Python heap class backed by MoonBit type `T`.
pub fn[T] Module::def_class(
  self : Module,
  name : String,
  doc~ : String = "",
) -> ClassBuilder[T] {
  {
    py_mod: self.py_mod,
    mod_name: self.mod_name,
    name,
    doc,
    slot: Ref(None),
    init_cb: None,
    repr_cb: None,
    str_cb: None,
    eq_cb: None,
    lt_cb: None,
    hash_cb: None,
    len_cb: None,
    getitem_cb: None,
    methods: [],
    static_methods: [],
  }
}

///|
/// Begin building a sealed Algebraic Data Type (`enum`) Python class hierarchy
/// supporting Python 3.10+ `match ... case` pattern matching.
pub fn[E] Module::def_adt(
  self : Module,
  name : String,
  doc~ : String = "",
) -> AdtBuilder[E] {
  let slot : Ref[E?] = Ref(None)
  {
    py_mod: self.py_mod,
    mod_name: self.mod_name,
    name,
    doc,
    slot,
    codec: { base_raw_ref: Ref(raw_null_ffi()), name, slot, },
    variants: [],
    projector: None,
  }
}

///|
/// Entry helper invoked by generated C `Py_mod_exec` shims: wraps `mod_raw` in
/// `Module`, runs `register_fn`, and translates any raised `Error` into a CPython
/// exception returning `-1` on failure or `0` on success.
pub fn run_module_init(
  mod_raw : RawPyObj,
  register_fn : (Module) -> Unit raise?,
) -> Int32 {
  try {
    let m = Module::from_raw_borrowed(mod_raw)
    register_fn(m)
    0
  } catch {
    err => {
      let _ = raise_error_to_cpython(err)
      -1
    }
  }
}
