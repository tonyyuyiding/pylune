///|
/// Cycle-free extraction handle passed into recursive ADT variant constructors
/// (e.g. `Expr::Add(lhs, rhs)`) so constructors can unwrap nested variants
/// without capturing a strong `PyObject` reference to the ADT type hierarchy.
pub struct AdtCodec[E] {
  priv base_raw_ref : Ref[RawPyObj]
  priv name : String
  priv slot : Ref[E?]
}

///|
/// Extract a nested MoonBit `enum` value `E` from a Python variant object inside
/// a recursive variant constructor.
pub fn[E] AdtCodec::unwrap(
  self : AdtCodec[E],
  obj : PyObject,
) -> E raise PyError {
  let rc = obj.with_raw(obj_raw => {
    instance_extract_ffi(obj_raw, self.base_raw_ref.val)
  })
  match rc {
    0 =>
      match self.slot.val {
        Some(v) => {
          self.slot.val = None
          v
        }
        None =>
          raise RuntimeError(
            "internal pylune error: empty ADT extraction slot for '\{self.name}'",
          )
      }
    _ =>
      raise TypeError(
        "expected variant of '\{self.name}', got '\{obj.type_name()}'",
      )
  }
}

///|
/// Registered Algebraic Data Type (MoonBit `enum`) hierarchy in Python.
///
/// Creates an abstract Python base class `Base` plus variant subclasses
/// (`Base.Variant`) equipped with `__match_args__`, O(1) field descriptors,
/// structural `__repr__` and `__eq__`, and bidirectional conversion with
/// native MoonBit `enum` values.
pub struct AdtDef[E] {
  priv base_type : PyObject
  priv name : String
  priv slot : Ref[E?]
  priv variant_types : Array[PyObject]
  priv mut projector : ((AdtDef[E], E) -> PyObject raise PyError)?
}

///|
/// Return the abstract Python base `type` object for this ADT.
pub fn[E] AdtDef::base_type(self : AdtDef[E]) -> PyObject {
  self.base_type
}

///|
/// Set the MoonBit-to-Python variant projector used by `AdtDef::wrap` when
/// returning `E` values from MoonBit back to Python.
pub fn[E] AdtDef::set_projector(
  self : AdtDef[E],
  f : (AdtDef[E], E) -> PyObject raise PyError,
) -> Unit {
  self.projector = Some(f)
}

///|
/// Construct a Python variant instance for variant index `tag` holding both
/// the native MoonBit value `val : E` and Python field objects `fields`.
pub fn[E] AdtDef::make_variant(
  self : AdtDef[E],
  tag : Int32,
  val : E,
  fields : ArrayView[PyObject],
) -> PyObject raise PyError {
  guard self.variant_types.get(tag) is Some(vtype) else {
    raise IndexError("unknown ADT variant tag \{tag} for '\{self.name}'")
  }
  let n = fields.length()
  let tup = tuple_new_ffi(n)
  if raw_is_null_ffi(tup) != 0 {
    raise fetch_pending_py_error()
  }
  for i, f_obj in fields {
    let _ = tuple_set_steal_ffi(tup, i, unbox_newref_ffi(f_obj))
  }
  let slot = self.slot
  let inst_raw = vtype.with_raw(vt_raw => {
    instance_new_ffi(
      vt_raw,
      call_unit_tramp,
      () => slot.val = Some(val),
      tag,
      tup,
    )
  })
  raw_decref_ffi(tup)
  box_owned_or_raise(inst_raw)
}

///|
/// Convert a MoonBit `enum` value `val : E` into its matching Python ADT
/// variant object (requires `set_projector` to have been configured).
pub fn[E] AdtDef::wrap(self : AdtDef[E], val : E) -> PyObject raise PyError {
  match self.projector {
    Some(proj) => proj(self, val)
    None =>
      raise NotImplementedError(
        "AdtDef::projector not configured for '\{self.name}'",
      )
  }
}

///|
/// Extract the native MoonBit `enum` value `E` from any Python variant instance
/// of `self`.
pub fn[E] AdtDef::unwrap(self : AdtDef[E], obj : PyObject) -> E raise PyError {
  let rc = obj.with_raw(obj_raw => {
    self.base_type.with_raw(base_raw => instance_extract_ffi(obj_raw, base_raw))
  })
  match rc {
    0 =>
      match self.slot.val {
        Some(v) => {
          self.slot.val = None
          v
        }
        None =>
          raise RuntimeError(
            "internal pylune error: empty ADT extraction slot for '\{self.name}'",
          )
      }
    _ =>
      raise TypeError(
        "expected variant of '\{self.name}', got '\{obj.type_name()}'",
      )
  }
}

///|
priv struct PendingAdtVariant {
  vname : String
  field_names : Array[String]
  init_fn : (Int32, RawPyObj, RawPyArgs, Int32) -> RawPyObj
}

///|
/// Builder for exporting a MoonBit `enum` as a sealed Python class hierarchy
/// compatible with Python 3.10+ `match ... case` pattern matching.
pub struct AdtBuilder[E] {
  priv py_mod : PyObject
  priv mod_name : String
  priv name : String
  priv doc : String
  priv slot : Ref[E?]
  priv codec : AdtCodec[E]
  priv variants : Array[PendingAdtVariant]
  priv mut projector : ((AdtDef[E], E) -> PyObject raise PyError)?
}

///|
/// Return the cycle-free `AdtCodec[E]` handle for unwrapping recursive child
/// variants inside `variant1` / `variant2` constructors.
pub fn[E] AdtBuilder::codec(self : AdtBuilder[E]) -> AdtCodec[E] {
  self.codec
}

///|
/// Register a 0-payload variant `Base.Variant()`.
pub fn[E] AdtBuilder::variant0(
  self : AdtBuilder[E],
  vname : String,
  ctor : () -> E raise?,
) -> AdtBuilder[E] {
  let full = "\{self.name}.\{vname}"
  let slot = self.slot
  self.variants.push({
    vname,
    field_names: [],
    init_fn: (tag, inst_raw, _args, nargs) => {
      try {
        check_arity(full, 0, nargs)
        let val = ctor()
        let tup = tuple_new_ffi(0)
        instance_set_payload_ffi(
          inst_raw,
          call_unit_tramp,
          () => slot.val = Some(val),
          tag,
          tup,
        )
        raw_decref_ffi(tup)
        none_newref_ffi()
      } catch {
        err => raise_error_to_cpython(err)
      }
    },
  })
  self
}

///|
/// Register a 1-field variant `Base.Variant(field0)` with `__match_args__`.
pub fn[E, A : FromPy + IntoPy] AdtBuilder::variant1(
  self : AdtBuilder[E],
  vname : String,
  field0~ : String = "_0",
  ctor : (A) -> E raise?,
) -> AdtBuilder[E] {
  let full = "\{self.name}.\{vname}"
  let slot = self.slot
  self.variants.push({
    vname,
    field_names: [field0],
    init_fn: (tag, inst_raw, args, nargs) => {
      try {
        check_arity(full, 1, nargs)
        let a : A = extract_arg_at(args, 0)
        let py_a = IntoPy::to_py(a)
        let val = ctor(a)
        let tup = tuple_new_ffi(1)
        let _ = tuple_set_steal_ffi(tup, 0, unbox_newref_ffi(py_a))
        instance_set_payload_ffi(
          inst_raw,
          call_unit_tramp,
          () => slot.val = Some(val),
          tag,
          tup,
        )
        raw_decref_ffi(tup)
        none_newref_ffi()
      } catch {
        err => raise_error_to_cpython(err)
      }
    },
  })
  self
}

///|
/// Register a 2-field variant `Base.Variant(field0, field1)` with `__match_args__`.
pub fn[E, A : FromPy + IntoPy, B : FromPy + IntoPy] AdtBuilder::variant2(
  self : AdtBuilder[E],
  vname : String,
  field0~ : String = "_0",
  field1~ : String = "_1",
  ctor : (A, B) -> E raise?,
) -> AdtBuilder[E] {
  let full = "\{self.name}.\{vname}"
  let slot = self.slot
  self.variants.push({
    vname,
    field_names: [field0, field1],
    init_fn: (tag, inst_raw, args, nargs) => {
      try {
        check_arity(full, 2, nargs)
        let a : A = extract_arg_at(args, 0)
        let b : B = extract_arg_at(args, 1)
        let py_a = IntoPy::to_py(a)
        let py_b = IntoPy::to_py(b)
        let val = ctor(a, b)
        let tup = tuple_new_ffi(2)
        let _ = tuple_set_steal_ffi(tup, 0, unbox_newref_ffi(py_a))
        let _ = tuple_set_steal_ffi(tup, 1, unbox_newref_ffi(py_b))
        instance_set_payload_ffi(
          inst_raw,
          call_unit_tramp,
          () => slot.val = Some(val),
          tag,
          tup,
        )
        raw_decref_ffi(tup)
        none_newref_ffi()
      } catch {
        err => raise_error_to_cpython(err)
      }
    },
  })
  self
}

///|
/// Configure how MoonBit `E` values project back into Python variant instances.
pub fn[E] AdtBuilder::projector(
  self : AdtBuilder[E],
  f : (AdtDef[E], E) -> PyObject raise PyError,
) -> AdtBuilder[E] {
  self.projector = Some(f)
  self
}

///|
/// Finalize the abstract ADT base class and all variant subclasses on the module.
pub fn[E] AdtBuilder::register(self : AdtBuilder[E]) -> AdtDef[E] raise PyError {
  let base_qual = "\{self.mod_name}.\{self.name}"
  defer keep_alive_ffi(self.py_mod)
  let mod_raw = unbox_borrowed_ffi(self.py_mod)
  let base_raw = class_create_ffi(
    mod_raw,
    @utf8.encode(base_qual),
    @utf8.encode(self.name),
    @utf8.encode(self.doc),
    raw_null_ffi(),
    CLS_ABSTRACT_BASE,
    -1,
  )
  let base_type = box_owned_or_raise(base_raw)
  defer keep_alive_ffi(base_type)
  let base_borrowed = unbox_borrowed_ffi(base_type)
  self.codec.base_raw_ref.val = base_borrowed

  let adt_def : AdtDef[E] = {
    base_type,
    name: self.name,
    slot: self.slot,
    variant_types: [],
    projector: self.projector,
  }

  for tag, v in self.variants {
    let v_short = "\{self.name}.\{v.vname}"
    let v_qual = "\{self.mod_name}.\{self.name}.\{v.vname}"
    let v_raw = class_create_ffi(
      mod_raw,
      @utf8.encode(v_qual),
      @utf8.encode(v_short),
      @utf8.encode(""),
      base_borrowed,
      CLS_HAS_INIT | CLS_ADT_VARIANT,
      tag,
    )
    let v_type = box_owned_or_raise(v_raw)
    defer keep_alive_ffi(v_type)
    let v_borrowed = unbox_borrowed_ffi(v_type)
    adt_def.variant_types.push(v_type)

    let init_fn = v.init_fn
    class_set_init_ffi(v_borrowed, call_method_tramp, (inst_raw, args, nargs) => {
      init_fn(tag, inst_raw, args, nargs)
    })

    let names_tup_obj = IntoPy::to_py(v.field_names)
    names_tup_obj.with_raw(names_list_raw => {
      let fn_count = v.field_names.length()
      let tup = tuple_new_ffi(fn_count)
      if raw_is_null_ffi(tup) != 0 {
        raise fetch_pending_py_error()
      }
      for i in 0..<fn_count {
        let item = list_get_borrowed_ffi(names_list_raw, i)
        let _ = tuple_set_steal_ffi(tup, i, raw_incref_ffi(item))
      }
      let rc = class_configure_adt_fields_ffi(v_borrowed, tup)
      raw_decref_ffi(tup)
      if rc < 0 {
        raise fetch_pending_py_error()
      }
    })

    base_type.setattr(v.vname, v_type)
  }

  if module_add_obj_ffi(mod_raw, @utf8.encode(self.name), base_borrowed) < 0 {
    raise fetch_pending_py_error()
  }
  adt_def
}
