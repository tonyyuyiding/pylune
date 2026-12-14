///|
/// Return the raw virtual memory address (`data + byte_offset`) of a DLPack tensor
/// to verify zero-copy buffer sharing across Python and MoonBit.
pub fn tensor_data_addr(tensor : @pylune.DLTensor) -> UInt64 {
  defer tensor.close()
  tensor.data_addr()
}

///|
/// Return the shape dimensions of any CPU DLPack tensor.
pub fn tensor_shape(tensor : @pylune.DLTensor) -> Array[Int64] {
  defer tensor.close()
  tensor.shape()
}

///|
/// Compute `x[i] = x[i] * scale + bias` in place on a contiguous `float64`
/// DLPack tensor while releasing CPython's GIL.
pub fn scale_bias_inplace(
  x : @pylune.DLTensor,
  scale : Double,
  bias : Double,
) -> Unit raise @pylune.PyError {
  defer x.close()
  x.check_f64_contiguous()
  @pylune.allow_threads(() => {
    x.f64_scale_add_inplace(scale, bias) catch {
      _ => ()
    }
  })
}

///|
/// Compute BLAS-1 `y[i] += alpha * x[i]` in place on two equal-length `float64`
/// DLPack tensors with zero buffer copies and GIL release.
pub fn axpy_inplace(
  y : @pylune.DLTensor,
  alpha : Double,
  x : @pylune.DLTensor,
) -> Unit raise @pylune.PyError {
  defer y.close()
  defer x.close()
  y.check_f64_contiguous()
  x.check_f64_contiguous()
  if y.numel() != x.numel() {
    raise @pylune.PyError::ValueError(
      "axpy_inplace length mismatch: \{y.numel()} vs \{x.numel()}",
    )
  }
  @pylune.allow_threads(() => y.f64_axpy_inplace(alpha, x) catch { _ => () })
}

///|
/// Compute the dot product `sum_i(a[i] * b[i])` over two contiguous `float64`
/// DLPack tensors while releasing the GIL.
pub fn dot_f64(
  a : @pylune.DLTensor,
  b : @pylune.DLTensor,
) -> Double raise @pylune.PyError {
  defer a.close()
  defer b.close()
  a.check_f64_contiguous()
  b.check_f64_contiguous()
  if a.numel() != b.numel() {
    raise @pylune.PyError::ValueError(
      "dot_f64 length mismatch: \{a.numel()} vs \{b.numel()}",
    )
  }
  @pylune.allow_threads(() => a.f64_dot(b) catch { _ => 0.0 })
}

///|
/// Allocate a 1-D arithmetic progression in MoonBit heap memory and export it
/// zero-copy to Python via the DLPack (`__dlpack__`) protocol.
pub fn arange_dlpack_f64(
  length : Int32,
  start~ : Double,
  step~ : Double,
) -> @pylune.PyObject raise @pylune.PyError {
  if length < 0 {
    raise @pylune.PyError::ValueError("length must be non-negative")
  }
  let buf = FixedArray::make(length, 0.0)
  for i in 0..<length {
    buf[i] = start + i.to_double() * step
  }
  @pylune.export_dlpack_f64(buf)
}

///|
/// Compute `sum_{k=1}^{n} k^2` in native MoonBit while releasing CPython's GIL
/// so multiple Python `ThreadPoolExecutor` workers execute concurrently.
pub fn parallel_sum_squares(n : Int64) -> Int64 {
  @pylune.allow_threads(() => {
    let mut acc = 0L
    let mut i = 1L
    while i <= n {
      acc = acc + i * i
      i = i + 1L
    }
    acc
  })
}
