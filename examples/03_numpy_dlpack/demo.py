"""Showcase Python script importing the `numpy_dlpack` zero-copy MoonBit extension.

Works out-of-the-box with zero third-party dependencies (and seamlessly zero-copies
with `numpy.from_dlpack` whenever NumPy is installed in the active environment).

Local installation & run:
    pip install ./python
    pip install --no-build-isolation ./examples/03_numpy_dlpack
    python examples/03_numpy_dlpack/demo.py
"""

from __future__ import annotations

from concurrent.futures import ThreadPoolExecutor

import numpy_dlpack


def main() -> None:
    print("=== 03_numpy_dlpack (Zero-Copy DLPack & GIL-Released Compute) ===")

    # 1. Zero-copy MoonBit buffer export + in-place BLAS-1 AXPY mutation
    x = numpy_dlpack.arange_dlpack_f64(5, 1.0, 1.0)  # [1, 2, 3, 4, 5]
    y = numpy_dlpack.arange_dlpack_f64(5, 10.0, 10.0)  # [10, 20, 30, 40, 50]

    addr_before = numpy_dlpack.tensor_data_addr(y)
    shape = numpy_dlpack.tensor_shape(y)
    numpy_dlpack.axpy_inplace(y, 2.0, x)  # y <- [12, 24, 36, 48, 60] in-place
    addr_after = numpy_dlpack.tensor_data_addr(y)

    assert addr_before == addr_after, "DLPack mutation must be strictly zero-copy!"
    assert shape == [5]
    dot_xy = numpy_dlpack.dot_f64(x, y)
    assert dot_xy == 660.0
    print(f"Zero-copy pointer address preserved: 0x{addr_after:x} (shape={shape})")
    print(f"dot(x, 2*x + y_0) = {dot_xy}")

    # 2. Optional zero-copy NumPy `np.from_dlpack` interop if NumPy is installed
    try:
        import numpy as np  # type: ignore[import-not-found]
    except ImportError:
        print("NumPy not installed; skipped optional np.from_dlpack showcase.")
    else:
        arr = np.from_dlpack(y)
        print(f"np.from_dlpack(y) = {arr} (shares address 0x{arr.ctypes.data:x})")
        assert arr.ctypes.data == addr_after

    # 3. True multi-threaded execution via `@pylune.allow_threads` GIL release
    inputs = [50_000, 100_000, 150_000, 200_000]
    with ThreadPoolExecutor(max_workers=4) as pool:
        results = list(pool.map(numpy_dlpack.parallel_sum_squares, inputs))
    for n, total in zip(inputs, results, strict=True):
        expected = n * (n + 1) * (2 * n + 1) // 6
        assert total == expected
    print(f"Concurrent GIL-released sum_squares results: {results}")


if __name__ == "__main__":
    main()
