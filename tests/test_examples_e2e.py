"""End-to-end ABI, symbol isolation, error-path refcount, DLPack safety, and GIL tests."""

from __future__ import annotations

import contextlib
import gc
import os
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from typing import Any

import pytest
from conftest import REPO_ROOT, BuiltExamplesBundle

from pylune_cli.linker import verify_exported_symbols


def test_sole_pyinit_exported_symbol_across_all_extensions(
    built_examples: BuiltExamplesBundle,
) -> None:
    for mod_name, built in built_examples.artifacts.items():
        expected = f"PyInit__{mod_name}"
        assert verify_exported_symbols(built.binary_path, expected) == [expected]


@pytest.mark.parametrize(
    "demo_rel",
    [
        "examples/01_hello_math/demo.py",
        "examples/02_stateful_class/demo.py",
        "examples/03_numpy_dlpack/demo.py",
    ],
)
def test_example_demo_scripts_run_cleanly(
    built_examples: BuiltExamplesBundle, demo_rel: str
) -> None:
    env = os.environ.copy()
    prev = env.get("PYTHONPATH", "")
    dest = str(built_examples.dest_dir)
    env["PYTHONPATH"] = f"{dest}{os.pathsep}{prev}" if prev else dest

    proc = subprocess.run(
        [sys.executable, str(REPO_ROOT / demo_rel)],
        env=env,
        capture_output=True,
        text=True,
        check=False,
    )
    assert proc.returncode == 0, f"{demo_rel} failed:\n{proc.stdout}\n{proc.stderr}"


def test_abi_boundary_errors_overflow_arity_and_strict_types(
    built_examples: BuiltExamplesBundle,
) -> None:
    hm = built_examples.hello_math
    sc = built_examples.stateful_class

    # Int32 overflow at the Python -> MoonBit boundary
    with pytest.raises(OverflowError):
        hm.fib(2**40)
    with pytest.raises(OverflowError):
        sc.RingBuffer(2**40)

    # Strict bool vs int rejection
    with pytest.raises(TypeError):
        hm.fib(True)
    with pytest.raises(TypeError):
        sc.RingBuffer(True)

    # Arity mismatch checks
    with pytest.raises(TypeError):
        hm.gcd(1)
    with pytest.raises(TypeError):
        hm.gcd(1, 2, 3)
    with pytest.raises(TypeError):
        hm.format_greeting()

    # Custom suberror inheritance & negative domain checks
    assert issubclass(hm.MathError, RuntimeError)
    with pytest.raises(hm.MathError):
        hm.fib(-1)
    with pytest.raises(ValueError):
        sc.RingBuffer(0)

    rb = sc.RingBuffer(2)
    rb.push(1.0)
    with pytest.raises(IndexError):
        _ = rb[5]
    with pytest.raises(IndexError):
        _ = rb[-5]

    # Unbound variable KeyError and Python callback exception propagation
    with pytest.raises(KeyError):
        sc.eval_expr(sc.Expr.Var("missing"), {})
    with pytest.raises(TypeError):
        sc.map_with_python_cb([1.0], 12345)

    def boom(_x: float) -> float:
        raise ValueError("callback failed")

    with pytest.raises(ValueError, match="callback failed"):
        sc.map_with_python_cb([1.0], boom)


def test_dlpack_single_consumption_guard_and_concurrent_gil_release(
    built_examples: BuiltExamplesBundle,
) -> None:
    nd = built_examples.numpy_dlpack
    x = nd.arange_dlpack_f64(5, 1.0, 1.0)
    y = nd.arange_dlpack_f64(5, 10.0, 10.0)

    # DLPack spec: a raw "dltensor" PyCapsule must be renamed to "used_dltensor"
    # on first consumption so reusing the same capsule fails cleanly (never double-frees).
    cap = y.__dlpack__()
    assert nd.tensor_shape(cap) == [5]
    with pytest.raises(TypeError):
        nd.tensor_shape(cap)

    # Length mismatch and invalid object guards
    short = nd.arange_dlpack_f64(2, 0.0, 1.0)
    with pytest.raises(ValueError):
        nd.axpy_inplace(y, 1.0, short)
    with pytest.raises(ValueError):
        nd.dot_f64(x, short)
    with pytest.raises(TypeError):
        nd.tensor_shape("not-a-tensor")

    # Concurrent GIL-released in-place mutations on disjoint DLPack buffers
    bufs = [nd.arange_dlpack_f64(1024, float(i), 1.0) for i in range(4)]
    addrs_before = [nd.tensor_data_addr(b) for b in bufs]

    def worker(buf: Any) -> float:
        nd.scale_bias_inplace(buf, 2.0, 1.0)
        return float(nd.dot_f64(buf, buf))

    with ThreadPoolExecutor(max_workers=4) as pool:
        dots = list(pool.map(worker, bufs))
    addrs_after = [nd.tensor_data_addr(b) for b in bufs]
    assert addrs_before == addrs_after
    assert all(d > 0.0 for d in dots)


def test_refcount_stability_on_success_and_error_paths(
    built_examples: BuiltExamplesBundle,
) -> None:
    hm = built_examples.hello_math
    sc = built_examples.stateful_class
    nd = built_examples.numpy_dlpack

    name_arg = "pylune_refcount_probe"
    words_arg = ["alpha", "beta", "alpha"]
    ok_cb = lambda v: v + 1.0  # noqa: E731
    dl_x = nd.arange_dlpack_f64(4, 1.0, 1.0)
    dl_y = nd.arange_dlpack_f64(4, 0.0, 0.0)
    dl_short = nd.arange_dlpack_f64(2, 0.0, 0.0)

    def fail_cb(_v: float) -> float:
        raise ValueError("boom")

    # Warm up before snapshotting refcounts
    hm.format_greeting(name_arg)
    hm.word_frequencies(words_arg)
    sc.map_with_python_cb([1.0], ok_cb)
    nd.axpy_inplace(dl_y, 0.0, dl_x)
    gc.collect()

    before = (
        sys.getrefcount(name_arg),
        sys.getrefcount(words_arg),
        sys.getrefcount(ok_cb),
        sys.getrefcount(fail_cb),
        sys.getrefcount(dl_x),
        sys.getrefcount(dl_y),
        sys.getrefcount(dl_short),
    )

    for i in range(3_000):
        # Success paths
        _ = hm.format_greeting(name_arg)
        _ = hm.word_frequencies(words_arg)
        _ = hm.Vec2(float(i), 1.0).norm_sq()
        _ = sc.map_with_python_cb([1.0], ok_cb)
        nd.axpy_inplace(dl_y, 0.0, dl_x)

        # Error / early-exit paths (most common C-API refcount leak sites)
        with contextlib.suppress(hm.MathError):
            hm.safe_divide(1.0, 0.0)
        with contextlib.suppress(TypeError):
            hm.word_frequencies(name_arg)
        with contextlib.suppress(ValueError):
            sc.map_with_python_cb([1.0], fail_cb)
        with contextlib.suppress(ValueError):
            nd.axpy_inplace(dl_y, 1.0, dl_short)

    gc.collect()
    after = (
        sys.getrefcount(name_arg),
        sys.getrefcount(words_arg),
        sys.getrefcount(ok_cb),
        sys.getrefcount(fail_cb),
        sys.getrefcount(dl_x),
        sys.getrefcount(dl_y),
        sys.getrefcount(dl_short),
    )
    assert after == before
