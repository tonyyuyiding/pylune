///|
/// Apply a Python callable `py_fn` to every element of `items` from MoonBit.
pub fn map_with_python_cb(
  items : Array[Double],
  py_fn : @pylune.PyObject,
) -> Array[Double] raise @pylune.PyError {
  if !py_fn.is_callable() {
    raise @pylune.PyError::TypeError("expected a callable Python object")
  }
  let out : Array[Double] = Array(capacity=items.length())
  for x in items {
    let arg = @pylune.to_py(x)
    let res = py_fn.call_args([arg])
    out.push(res.extract())
  }
  out
}

///|
/// Serialize a `Map[String, Int]` via Python's stdlib `json.dumps(..., sort_keys=True)`.
pub fn python_json_dumps(
  payload : Map[String, Int32],
) -> String raise @pylune.PyError {
  let json_mod = @pylune.PyObject::import_module("json")
  let dumps_fn = json_mod.getattr("dumps")
  let kwargs : Map[String, @pylune.PyObject] = Map([], capacity=1)
  kwargs["sort_keys"] = @pylune.to_py(true)
  let rendered = dumps_fn.call_with_kwargs([@pylune.to_py(payload)], kwargs)
  rendered.extract()
}

///|
/// Track A module registration entry point invoked during PEP 489 `Py_mod_exec`.
pub fn pylune_register(m : @pylune.Module) -> Unit raise @pylune.PyError {
  m.add("VERSION", "0.1.0")
  let _ = register_ring_buffer(m)
  let expr_adt = register_expr_adt(m)

  m.def_fn2(
    "eval_expr",
    doc="Evaluate an Expr AST with a dict[str, float] environment.",
    (expr_obj : @pylune.PyObject, env : Map[String, Double]) => {
      eval_expr(expr_adt.unwrap(expr_obj), env)
    },
  )
  m.def_fn1(
    "simplify_expr",
    doc="Constant-fold and simplify an Expr AST, returning a projected Expr.",
    (expr_obj : @pylune.PyObject) => {
      expr_adt.wrap(simplify_expr(expr_adt.unwrap(expr_obj)))
    },
  )
  m.def_fn2(
    "map_with_python_cb",
    doc="Invoke a Python callback over an array of floats inside MoonBit.",
    (items : Array[Double], cb : @pylune.PyObject) => {
      map_with_python_cb(items, cb)
    },
  )
  m.def_fn1(
    "python_json_dumps",
    doc="Call Python's stdlib json.dumps(payload, sort_keys=True) from MoonBit.",
    (payload : Map[String, Int32]) => python_json_dumps(payload),
  )
}
