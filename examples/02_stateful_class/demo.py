"""Showcase Python script importing the Track A `stateful_class` MoonBit extension.

Local installation & run:
    pip install ./python
    pip install --no-build-isolation ./examples/02_stateful_class
    python examples/02_stateful_class/demo.py
"""

from __future__ import annotations

import stateful_class


def format_expr(expr: object) -> str:
    Expr = stateful_class.Expr
    match expr:
        case Expr.Num(v):
            return f"{v:g}"
        case Expr.Var(name):
            return str(name)
        case Expr.Neg(inner):
            return f"-({format_expr(inner)})"
        case Expr.Add(lhs=left, rhs=right):
            return f"({format_expr(left)} + {format_expr(right)})"
        case Expr.Mul(lhs=left, rhs=right):
            return f"({format_expr(left)} * {format_expr(right)})"
        case _:
            raise AssertionError(f"unexpected Expr node: {expr!r}")


def main() -> None:
    print(
        f"=== 02_stateful_class v{stateful_class.VERSION} (Track A @pylune.Module) ==="
    )

    # 1. Stateful mutable `RingBuffer` with Python sequence protocols (`len`, `[]`, `==`, `repr`)
    rb = stateful_class.RingBuffer(3)
    for sample in (10.0, 20.0, 30.0, 40.0):
        rb.push(sample)

    assert len(rb) == 3
    assert rb[0] == 20.0 and rb[-1] == 40.0
    assert rb.to_list() == [20.0, 30.0, 40.0]
    assert rb.mean() == 30.0
    print(f"RingBuffer: {rb!r}, len={len(rb)}, rb[-1]={rb[-1]}, mean={rb.mean()}")

    # 2. Recursive `Expr` ADT construction, simplification, and Python 3.10+ `match/case`
    Expr = stateful_class.Expr
    ast = Expr.Add(
        Expr.Mul(Expr.Num(1.0), Expr.Var("x")),
        Expr.Add(Expr.Num(2.0), Expr.Num(3.0)),
    )
    simplified = stateful_class.simplify_expr(ast)
    value = stateful_class.eval_expr(simplified, {"x": 37.0})
    assert value == 42.0
    print(f"Raw AST:        {format_expr(ast)}")
    print(f"Simplified AST: {format_expr(simplified)} -> eval(x=37) = {value}")

    # 3. Reverse Python interop: calling Python callables & stdlib `json.dumps` from MoonBit
    mapped = stateful_class.map_with_python_cb(
        [1.0, 2.0, 3.0, 4.0], lambda x: x * x + 1.0
    )
    dumped = stateful_class.python_json_dumps({"z": 3, "a": 1, "m": 2})
    assert mapped == [2.0, 5.0, 10.0, 17.0]
    assert dumped == '{"a": 1, "m": 2, "z": 3}'
    print(f"map_with_python_cb = {mapped}")
    print(f"python_json_dumps  = {dumped}")


if __name__ == "__main__":
    main()
