"""Showcase Python script importing the Track B `hello_math` MoonBit extension.

Local installation & run:
    pip install ./python
    pip install --no-build-isolation ./examples/01_hello_math
    python examples/01_hello_math/demo.py
"""

from __future__ import annotations

import math

import hello_math


def describe_shape(shape: hello_math.Shape) -> str:
    match shape:
        case hello_math.Shape.Origin():
            return "point at origin (area = 0.0)"
        case hello_math.Shape.Circle(radius):
            return f"circle(r={radius}) -> area = {hello_math.shape_area(shape):.4f}"
        case hello_math.Shape.Rectangle(width=w, height=h):
            return f"rect({w} x {h}) -> area = {hello_math.shape_area(shape):.4f}"
        case _:
            raise AssertionError(f"unexpected shape: {shape!r}")


def main() -> None:
    print("=== 01_hello_math (Track B .mbti auto-export) ===")

    # 1. Scalar functions, Option + Tuple, Array -> Map, and labeled/optional arguments
    g = hello_math.gcd(-54, 24)
    f10 = hello_math.fib(10)
    stats = hello_math.summary_stats([2.0, 4.0, 6.0, 8.0])
    freqs = hello_math.word_frequencies(["moonbit", "python", "moonbit", "abi3"])
    greeting = hello_math.format_greeting("MoonBit", "Bonjour")

    assert g == 6
    assert f10 == 55
    assert stats == (2.0, 8.0, 5.0)
    assert hello_math.summary_stats([]) is None
    assert freqs == {"moonbit": 2, "python": 1, "abi3": 1}
    assert greeting == "Bonjour, MoonBit!"
    print(f"gcd(-54, 24) = {g}, fib(10) = {f10}")
    print(f"summary_stats([2, 4, 6, 8]) = {stats}")
    print(f"word_frequencies = {freqs}")
    print(f"greeting = {greeting}")

    # 2. Custom MoonBit `suberror MathError` translated to Python `hello_math.MathError`
    try:
        hello_math.safe_divide(1.0, 0.0)
    except hello_math.MathError as exc:
        print(f"Caught expected MathError: {exc}")
    else:
        raise AssertionError("expected hello_math.MathError")

    # 3. Auto-exported MoonBit `struct Vec2` with methods and rich comparisons
    u = hello_math.Vec2(3.0, 4.0)
    v = hello_math.Vec2.splat(2.0)
    w = u.add(v)
    assert math.isclose(u.norm_sq(), 25.0)
    assert math.isclose(u.dot(v), 14.0)
    assert w == hello_math.Vec2(5.0, 6.0)
    assert v < u
    print(f"u = {u!r}, v = {v!r}, u + v = {w!r}, u.dot(v) = {u.dot(v)}")

    # 4. Auto-exported MoonBit `pub(all) enum Shape` with Python 3.10+ `match/case`
    shapes: list[hello_math.Shape] = [
        hello_math.Shape.Origin(),
        hello_math.Shape.Circle(2.0),
        hello_math.Shape.Rectangle(3.5, 4.0),
    ]
    for s in shapes:
        print(" ", describe_shape(s))


if __name__ == "__main__":
    main()
