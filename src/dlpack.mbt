///|
/// DLPack standard data type classification codes (`DLDataTypeCode`).
///
/// # Example
/// ```mbt check
/// test {
///   debug_inspect(@pylune.DLDTypeCode::Float, content="Float")
/// }
/// ```
#derive(Eq, Debug)
pub(all) enum DLDTypeCode {
  Int
  UInt
  Float
  OpaqueHandle
  Bfloat
  Complex
  Bool
}

///|
/// Import any Python object implementing `__dlpack__` (such as NumPy `ndarray`,
/// PyTorch CPU `Tensor`, Arrow arrays, or a raw `"dltensor"` `PyCapsule`) as a
/// zero-copy `DLTensor` handle.
pub impl FromPy for DLTensor with fn from_py(obj) {
  let status = Ref(0)
  let t = obj.with_raw(raw => dlpack_import_ffi(raw, status))
  match status.val {
    0 => t
    1 =>
      raise TypeError(
        "expected object implementing __dlpack__ or 'dltensor' capsule, got '\{obj.type_name()}'",
      )
    3 =>
      raise ValueError(
        "pylune DLTensor currently requires a CPU (kDLCPU) tensor",
      )
    _ => raise RuntimeError("failed to import DLPack tensor capsule")
  }
}

///|
/// Deterministically invoke the underlying `DLManagedTensor` deleter early
/// before garbage collection. Idempotent.
pub fn DLTensor::close(self : DLTensor) -> Unit {
  dlpack_close_ffi(self)
}

///|
/// Return `true` if `self` has already been closed.
pub fn DLTensor::is_closed(self : DLTensor) -> Bool {
  dlpack_is_closed_ffi(self) != 0
}

///|
fn DLTensor::ensure_open(self : DLTensor) -> Unit raise PyError {
  if self.is_closed() {
    raise RuntimeError("operation on closed DLTensor")
  }
}

///|
/// Number of tensor dimensions (`ndim`).
pub fn DLTensor::ndim(self : DLTensor) -> Int32 {
  dlpack_ndim_ffi(self)
}

///|
/// Total number of scalar elements across all dimensions.
pub fn DLTensor::numel(self : DLTensor) -> Int64 {
  dlpack_numel_ffi(self)
}

///|
/// Return `true` if the tensor has compact row-major C-contiguous memory layout.
pub fn DLTensor::is_contiguous(self : DLTensor) -> Bool {
  dlpack_is_contiguous_ffi(self) != 0
}

///|
/// Return the tensor shape as an `Array[Int64]`.
pub fn DLTensor::shape(self : DLTensor) -> Array[Int64] {
  let d = self.ndim()
  let out : Array[Int64] = Array(capacity=d)
  for i in 0..<d {
    out.push(dlpack_shape_at_ffi(self, i))
  }
  out
}

///|
/// Return the extent along dimension `dim`.
pub fn DLTensor::shape_at(self : DLTensor, dim : Int32) -> Int64 raise PyError {
  self.ensure_open()
  let d = self.ndim()
  if dim < 0 || dim >= d {
    raise IndexError("dimension \{dim} out of range for \{d}-D DLTensor")
  }
  dlpack_shape_at_ffi(self, dim)
}

///|
/// Return the DLPack scalar data-type code (`Int`, `UInt`, `Float`, etc.).
pub fn DLTensor::dtype_code(self : DLTensor) -> DLDTypeCode raise PyError {
  self.ensure_open()
  match dlpack_dtype_code_ffi(self) {
    0 => Int
    1 => UInt
    2 => Float
    3 => OpaqueHandle
    4 => Bfloat
    5 => Complex
    6 => Bool
    other => raise ValueError("unsupported DLPack dtype code \{other}")
  }
}

///|
/// Bit width of each scalar element (e.g. `64` for `float64` / `int64`).
pub fn DLTensor::dtype_bits(self : DLTensor) -> Int32 {
  dlpack_dtype_bits_ffi(self)
}

///|
/// Raw virtual memory address (`data + byte_offset`) for zero-copy verification.
pub fn DLTensor::data_addr(self : DLTensor) -> UInt64 {
  dlpack_data_addr_ffi(self)
}

///|
/// Validate that `self` is an open, C-contiguous `float64` (`lanes == 1`) tensor.
pub fn DLTensor::check_f64_contiguous(self : DLTensor) -> Unit raise PyError {
  self.ensure_open()
  if dlpack_dtype_code_ffi(self) != 2 ||
    dlpack_dtype_bits_ffi(self) != 64 ||
    dlpack_dtype_lanes_ffi(self) != 1 {
    raise TypeError("expected float64 DLPack tensor")
  }
  if !self.is_contiguous() {
    raise ValueError("expected contiguous row-major DLPack tensor")
  }
}

///|
/// Validate that `self` is an open, C-contiguous `int64` (`lanes == 1`) tensor.
pub fn DLTensor::check_i64_contiguous(self : DLTensor) -> Unit raise PyError {
  self.ensure_open()
  if dlpack_dtype_code_ffi(self) != 0 ||
    dlpack_dtype_bits_ffi(self) != 64 ||
    dlpack_dtype_lanes_ffi(self) != 1 {
    raise TypeError("expected int64 DLPack tensor")
  }
  if !self.is_contiguous() {
    raise ValueError("expected contiguous row-major DLPack tensor")
  }
}

///|
/// Read flat element `idx` from a contiguous `float64` tensor with bounds checking.
pub fn DLTensor::f64_get(self : DLTensor, idx : Int64) -> Double raise PyError {
  self.check_f64_contiguous()
  let n = self.numel()
  if idx < 0L || idx >= n {
    raise IndexError("DLTensor index \{idx} out of bounds for length \{n}")
  }
  dlpack_f64_get_ffi(self, idx)
}

///|
/// Mutate flat element `idx` of a contiguous `float64` tensor in place (zero-copy).
pub fn DLTensor::f64_set(
  self : DLTensor,
  idx : Int64,
  val : Double,
) -> Unit raise PyError {
  self.check_f64_contiguous()
  let n = self.numel()
  if idx < 0L || idx >= n {
    raise IndexError("DLTensor index \{idx} out of bounds for length \{n}")
  }
  dlpack_f64_set_ffi(self, idx, val)
}

///|
/// Compute `self[i] = self[i] * scale + bias` in place with zero memory allocation.
pub fn DLTensor::f64_scale_add_inplace(
  self : DLTensor,
  scale : Double,
  bias : Double,
) -> Unit raise PyError {
  self.check_f64_contiguous()
  dlpack_f64_scale_add_inplace_ffi(self, scale, bias)
}

///|
/// Compute BLAS-1 `self[i] += alpha * x[i]` in place on two equal-length `float64` tensors.
pub fn DLTensor::f64_axpy_inplace(
  self : DLTensor,
  alpha : Double,
  x : DLTensor,
) -> Unit raise PyError {
  self.check_f64_contiguous()
  x.check_f64_contiguous()
  if self.numel() != x.numel() {
    raise ValueError(
      "DLTensor length mismatch in axpy: \{self.numel()} vs \{x.numel()}",
    )
  }
  dlpack_f64_axpy_inplace_ffi(self, alpha, x)
}

///|
/// Compute dot product `sum_i(self[i] * other[i])` over two contiguous `float64` tensors.
pub fn DLTensor::f64_dot(
  self : DLTensor,
  other : DLTensor,
) -> Double raise PyError {
  self.check_f64_contiguous()
  other.check_f64_contiguous()
  if self.numel() != other.numel() {
    raise ValueError(
      "DLTensor length mismatch in dot: \{self.numel()} vs \{other.numel()}",
    )
  }
  dlpack_f64_dot_ffi(self, other)
}

///|
/// Sum all elements of a contiguous `float64` tensor.
pub fn DLTensor::f64_sum(self : DLTensor) -> Double raise PyError {
  self.check_f64_contiguous()
  dlpack_f64_sum_ffi(self)
}

///|
/// Read flat element `idx` from a contiguous `int64` tensor with bounds checking.
pub fn DLTensor::i64_get(self : DLTensor, idx : Int64) -> Int64 raise PyError {
  self.check_i64_contiguous()
  let n = self.numel()
  if idx < 0L || idx >= n {
    raise IndexError("DLTensor index \{idx} out of bounds for length \{n}")
  }
  dlpack_i64_get_ffi(self, idx)
}

///|
/// Mutate flat element `idx` of a contiguous `int64` tensor in place (zero-copy).
pub fn DLTensor::i64_set(
  self : DLTensor,
  idx : Int64,
  val : Int64,
) -> Unit raise PyError {
  self.check_i64_contiguous()
  let n = self.numel()
  if idx < 0L || idx >= n {
    raise IndexError("DLTensor index \{idx} out of bounds for length \{n}")
  }
  dlpack_i64_set_ffi(self, idx, val)
}

///|
/// Export a MoonBit `FixedArray[Double]` to Python as a zero-copy `DLPackBuffer`
/// object implementing `__dlpack__` and `__dlpack_device__` (`numpy.from_dlpack`).
pub fn export_dlpack_f64(
  data : FixedArray[Double],
  shape? : Array[Int64],
) -> PyObject raise PyError {
  ensure_runtime()
  let total = data.length().to_int64()
  let dims : FixedArray[Int64] = match shape {
    None => [total]
    Some(s) => {
      if s.length() < 1 || s.length() > 8 {
        raise ValueError("DLPack shape rank must satisfy 1 <= ndim <= 8")
      }
      let prod = for d in s; acc = 1L {
        if d < 0L {
          raise ValueError("DLPack shape dimensions must be non-negative")
        }
        continue acc * d
      } nobreak {
        acc
      }
      if prod != total {
        raise ValueError(
          "DLPack shape product \{prod} does not match buffer length \{total}",
        )
      }
      FixedArray::from_array(s)
    }
  }
  box_owned_or_raise(dlpack_export_f64_ffi(data, dims, dims.length()))
}

///|
/// Export a MoonBit `FixedArray[Int64]` to Python as a zero-copy `DLPackBuffer`
/// object implementing `__dlpack__` and `__dlpack_device__`.
pub fn export_dlpack_i64(
  data : FixedArray[Int64],
  shape? : Array[Int64],
) -> PyObject raise PyError {
  ensure_runtime()
  let total = data.length().to_int64()
  let dims : FixedArray[Int64] = match shape {
    None => [total]
    Some(s) => {
      if s.length() < 1 || s.length() > 8 {
        raise ValueError("DLPack shape rank must satisfy 1 <= ndim <= 8")
      }
      let prod = for d in s; acc = 1L {
        if d < 0L {
          raise ValueError("DLPack shape dimensions must be non-negative")
        }
        continue acc * d
      } nobreak {
        acc
      }
      if prod != total {
        raise ValueError(
          "DLPack shape product \{prod} does not match buffer length \{total}",
        )
      }
      FixedArray::from_array(s)
    }
  }
  box_owned_or_raise(dlpack_export_i64_ffi(data, dims, dims.length()))
}

///|
/// Export an immutable MoonBit `Bytes` buffer as a 1-D `uint8` zero-copy DLPack
/// object to Python.
pub fn export_dlpack_bytes(data : Bytes) -> PyObject raise PyError {
  ensure_runtime()
  box_owned_or_raise(dlpack_export_u8_ffi(data, data.length().to_int64()))
}
