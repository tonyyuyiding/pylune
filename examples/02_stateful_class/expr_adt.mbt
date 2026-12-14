///|
/// Recursive symbolic arithmetic AST projected to Python 3.10+ `match/case`.
#derive(Eq, Debug)
pub(all) enum Expr {
  Num(Double)
  Var(String)
  Neg(Expr)
  Add(lhs~ : Expr, rhs~ : Expr)
  Mul(lhs~ : Expr, rhs~ : Expr)
}

///|
/// Evaluate `expr` against variable bindings in `env`.
pub fn eval_expr(
  expr : Expr,
  env : Map[String, Double],
) -> Double raise @pylune.PyError {
  match expr {
    Num(n) => n
    Var(name) =>
      match env.get(name) {
        Some(v) => v
        None => raise @pylune.PyError::KeyError("unbound variable: \{name}")
      }
    Neg(inner) => -eval_expr(inner, env)
    Add(lhs~, rhs~) => eval_expr(lhs, env) + eval_expr(rhs, env)
    Mul(lhs~, rhs~) => eval_expr(lhs, env) * eval_expr(rhs, env)
  }
}

///|
/// Perform bottom-up constant folding and algebraic identity simplification.
pub fn simplify_expr(expr : Expr) -> Expr {
  match expr {
    Num(_) | Var(_) => expr
    Neg(inner) =>
      match simplify_expr(inner) {
        Num(n) => Num(-n)
        Neg(x) => x
        s => Neg(s)
      }
    Add(lhs~, rhs~) =>
      match (simplify_expr(lhs), simplify_expr(rhs)) {
        (Num(a), Num(b)) => Num(a + b)
        (Num(0.0), r) => r
        (l, Num(0.0)) => l
        (l, r) => Add(lhs=l, rhs=r)
      }
    Mul(lhs~, rhs~) =>
      match (simplify_expr(lhs), simplify_expr(rhs)) {
        (Num(a), Num(b)) => Num(a * b)
        (Num(0.0), _) | (_, Num(0.0)) => Num(0.0)
        (Num(1.0), r) => r
        (l, Num(1.0)) => l
        (l, r) => Mul(lhs=l, rhs=r)
      }
  }
}

///|
fn register_expr_adt(
  m : @pylune.Module,
) -> @pylune.AdtDef[Expr] raise @pylune.PyError {
  let builder : @pylune.AdtBuilder[Expr] = m.def_adt(
    "Expr",
    doc="Symbolic arithmetic expression AST supporting Python `match/case`.",
  )
  let codec = builder.codec()
  let adt_def = builder
    .variant1("Num", field0="value", (v : Double) => Num(v))
    .variant1("Var", field0="name", (s : String) => Var(s))
    .variant1("Neg", field0="inner", (inner : @pylune.PyObject) => {
      Neg(codec.unwrap(inner))
    })
    .variant2("Add", field0="lhs", field1="rhs", (
      l : @pylune.PyObject,
      r : @pylune.PyObject,
    ) => Add(lhs=codec.unwrap(l), rhs=codec.unwrap(r)))
    .variant2("Mul", field0="lhs", field1="rhs", (
      l : @pylune.PyObject,
      r : @pylune.PyObject,
    ) => Mul(lhs=codec.unwrap(l), rhs=codec.unwrap(r)))
    .register()

  adt_def.set_projector((adt, val) => {
    match val {
      Num(v) => adt.make_variant(0, val, [@pylune.to_py(v)])
      Var(s) => adt.make_variant(1, val, [@pylune.to_py(s)])
      Neg(inner) => adt.make_variant(2, val, [adt.wrap(inner)])
      Add(lhs~, rhs~) =>
        adt.make_variant(3, val, [adt.wrap(lhs), adt.wrap(rhs)])
      Mul(lhs~, rhs~) =>
        adt.make_variant(4, val, [adt.wrap(lhs), adt.wrap(rhs)])
    }
  })
  adt_def
}
