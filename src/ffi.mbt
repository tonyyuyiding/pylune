///|
/// Raw nullable CPython `PyObject *` pointer used only at internal FFI
/// boundaries. Never exposed to end users without lifecycle guards.
#external
pub type RawPyObj

///|
/// Raw CPython `PyObject *const *` fastcall argument vector.
#external
priv type RawPyArgs

///|
/// GC-managed handle to a CPython `PyObject *`.
///
/// Retaining a `PyObject` in MoonBit holds a strong reference (`Py_IncRef`).
/// When collected by MoonBit's reference counter / cycle collector, its C
/// finalizer acquires the GIL (`PyGILState_Ensure`) and decrements the Python
/// reference count (`Py_DecRef`).
pub type PyObject

///|
/// GC-managed handle to an imported zero-copy `DLManagedTensor`.
///
/// Invokes `DLManagedTensor::deleter` automatically when collected or when
/// `DLTensor::close` is called explicitly.
pub type DLTensor

///|
extern "c" fn ensure_ready_ffi() -> Int32 = "pylune_ensure_ready_ffi"

///|
extern "c" fn gil_ensure_ffi() -> Int32 = "pylune_gil_ensure_ffi"

///|
extern "c" fn gil_release_ffi(state : Int32) -> Unit = "pylune_gil_release_ffi"

///|
#borrow(closure)
extern "c" fn allow_threads_ffi(
  tramp : FuncRef[(() -> Unit) -> Unit],
  closure : () -> Unit,
) -> Unit = "pylune_allow_threads_ffi"

///|
extern "c" fn raw_null_ffi() -> RawPyObj = "pylune_raw_null"

///|
extern "c" fn raw_is_null_ffi(raw : RawPyObj) -> Int32 = "pylune_raw_is_null"

///|
extern "c" fn raw_incref_ffi(raw : RawPyObj) -> RawPyObj = "pylune_raw_incref"

///|
extern "c" fn raw_decref_ffi(raw : RawPyObj) -> Unit = "pylune_raw_decref"

///|
extern "c" fn box_steal_ffi(raw : RawPyObj) -> PyObject = "pylune_box_steal"

///|
extern "c" fn box_borrowed_ffi(raw : RawPyObj) -> PyObject = "pylune_box_borrowed"

///|
#borrow(box)
extern "c" fn unbox_borrowed_ffi(box : PyObject) -> RawPyObj = "pylune_unbox_borrowed"

///|
#borrow(box)
extern "c" fn keep_alive_ffi(box : PyObject) -> Unit = "pylune_keep_alive"

///|
#borrow(box)
extern "c" fn unbox_newref_ffi(box : PyObject) -> RawPyObj = "pylune_unbox_newref"

///|
extern "c" fn args_get_borrowed_ffi(
  args : RawPyArgs,
  index : Int32,
) -> RawPyObj = "pylune_args_get_borrowed"

///|
#borrow(msg_utf8)
extern "c" fn raise_exc_ffi(kind : Int32, msg_utf8 : Bytes) -> RawPyObj = "pylune_raise_exc_ffi"

///|
#borrow(exc_box, msg_utf8)
extern "c" fn raise_custom_exc_ffi(
  exc_box : PyObject,
  msg_utf8 : Bytes,
) -> RawPyObj = "pylune_raise_custom_exc_ffi"

///|
#borrow(kind_out, type_name_out)
extern "c" fn fetch_error_ffi(
  kind_out : Ref[Int32],
  type_name_out : Ref[Bytes],
) -> Bytes = "pylune_fetch_error_ffi"

///|
extern "c" fn none_newref_ffi() -> RawPyObj = "pylune_none_newref"

///|
extern "c" fn is_none_ffi(raw : RawPyObj) -> Int32 = "pylune_is_none_ffi"

///|
extern "c" fn bool_from_int_ffi(v : Int32) -> RawPyObj = "pylune_bool_from_int"

///|
#borrow(out)
extern "c" fn bool_extract_ffi(raw : RawPyObj, out : Ref[Int32]) -> Int32 = "pylune_bool_extract"

///|
extern "c" fn int_from_i64_ffi(v : Int64) -> RawPyObj = "pylune_int_from_i64"

///|
extern "c" fn int_from_u64_ffi(v : UInt64) -> RawPyObj = "pylune_int_from_u64"

///|
#borrow(out)
extern "c" fn int_extract_i64_ffi(raw : RawPyObj, out : Ref[Int64]) -> Int32 = "pylune_int_extract_i64"

///|
#borrow(out)
extern "c" fn int_extract_u64_ffi(raw : RawPyObj, out : Ref[UInt64]) -> Int32 = "pylune_int_extract_u64"

///|
extern "c" fn float_from_f64_ffi(v : Double) -> RawPyObj = "pylune_float_from_f64"

///|
#borrow(out)
extern "c" fn float_extract_f64_ffi(raw : RawPyObj, out : Ref[Double]) -> Int32 = "pylune_float_extract_f64"

///|
#borrow(utf8)
extern "c" fn str_from_utf8_ffi(utf8 : Bytes) -> RawPyObj = "pylune_str_from_utf8"

///|
#borrow(status_out)
extern "c" fn str_extract_utf8_ffi(
  raw : RawPyObj,
  status_out : Ref[Int32],
) -> Bytes = "pylune_str_extract_utf8"

///|
#borrow(b)
extern "c" fn bytes_from_mbt_ffi(b : Bytes) -> RawPyObj = "pylune_bytes_from_mbt"

///|
#borrow(status_out)
extern "c" fn bytes_extract_mbt_ffi(
  raw : RawPyObj,
  status_out : Ref[Int32],
) -> Bytes = "pylune_bytes_extract_mbt"

///|
extern "c" fn is_list_ffi(raw : RawPyObj) -> Int32 = "pylune_is_list"

///|
extern "c" fn list_new_ffi(len : Int32) -> RawPyObj = "pylune_list_new"

///|
extern "c" fn list_len_ffi(raw : RawPyObj) -> Int32 = "pylune_list_len"

///|
extern "c" fn list_get_borrowed_ffi(raw : RawPyObj, idx : Int32) -> RawPyObj = "pylune_list_get_borrowed"

///|
extern "c" fn list_set_steal_ffi(
  list_raw : RawPyObj,
  idx : Int32,
  item_raw : RawPyObj,
) -> Int32 = "pylune_list_set_steal"

///|
extern "c" fn is_tuple_ffi(raw : RawPyObj) -> Int32 = "pylune_is_tuple"

///|
extern "c" fn tuple_new_ffi(len : Int32) -> RawPyObj = "pylune_tuple_new"

///|
extern "c" fn tuple_len_ffi(raw : RawPyObj) -> Int32 = "pylune_tuple_len"

///|
extern "c" fn tuple_get_borrowed_ffi(raw : RawPyObj, idx : Int32) -> RawPyObj = "pylune_tuple_get_borrowed"

///|
extern "c" fn tuple_set_steal_ffi(
  tup_raw : RawPyObj,
  idx : Int32,
  item_raw : RawPyObj,
) -> Int32 = "pylune_tuple_set_steal"

///|
extern "c" fn is_dict_ffi(raw : RawPyObj) -> Int32 = "pylune_is_dict"

///|
extern "c" fn dict_new_ffi() -> RawPyObj = "pylune_dict_new"

///|
extern "c" fn dict_set_item_ffi(
  dict_raw : RawPyObj,
  key_raw : RawPyObj,
  val_raw : RawPyObj,
) -> Int32 = "pylune_dict_set_item"

///|
extern "c" fn dict_keys_ffi(dict_raw : RawPyObj) -> RawPyObj = "pylune_dict_keys"

///|
#borrow(name_utf8)
extern "c" fn import_module_ffi(name_utf8 : Bytes) -> RawPyObj = "pylune_import_module_ffi"

///|
extern "c" fn builtins_newref_ffi() -> RawPyObj = "pylune_builtins_newref"

///|
#borrow(attr_utf8)
extern "c" fn getattr_ffi(obj_raw : RawPyObj, attr_utf8 : Bytes) -> RawPyObj = "pylune_getattr_ffi"

///|
#borrow(attr_utf8)
extern "c" fn setattr_ffi(
  obj_raw : RawPyObj,
  attr_utf8 : Bytes,
  val_raw : RawPyObj,
) -> Int32 = "pylune_setattr_ffi"

///|
#borrow(attr_utf8)
extern "c" fn hasattr_ffi(obj_raw : RawPyObj, attr_utf8 : Bytes) -> Int32 = "pylune_hasattr_ffi"

///|
extern "c" fn call_ffi(
  callable_raw : RawPyObj,
  args_tuple_raw : RawPyObj,
  kwargs_dict_raw : RawPyObj,
) -> RawPyObj = "pylune_call_ffi"

///|
extern "c" fn getitem_ffi(obj_raw : RawPyObj, key_raw : RawPyObj) -> RawPyObj = "pylune_getitem_ffi"

///|
extern "c" fn setitem_ffi(
  obj_raw : RawPyObj,
  key_raw : RawPyObj,
  val_raw : RawPyObj,
) -> Int32 = "pylune_setitem_ffi"

///|
extern "c" fn obj_len_ffi(obj_raw : RawPyObj) -> Int64 = "pylune_obj_len_ffi"

///|
extern "c" fn obj_str_ffi(obj_raw : RawPyObj) -> RawPyObj = "pylune_obj_str_ffi"

///|
extern "c" fn obj_repr_ffi(obj_raw : RawPyObj) -> RawPyObj = "pylune_obj_repr_ffi"

///|
extern "c" fn obj_type_name_ffi(obj_raw : RawPyObj) -> Bytes = "pylune_obj_type_name_ffi"

///|
extern "c" fn obj_is_true_ffi(obj_raw : RawPyObj) -> Int32 = "pylune_obj_is_true_ffi"

///|
extern "c" fn obj_is_callable_ffi(obj_raw : RawPyObj) -> Int32 = "pylune_obj_is_callable_ffi"

///|
extern "c" fn obj_eq_ffi(lhs_raw : RawPyObj, rhs_raw : RawPyObj) -> Int32 = "pylune_obj_eq_ffi"

///|
#borrow(name_utf8, doc_utf8)
#owned(closure)
extern "c" fn module_add_fn_ffi(
  mod_raw : RawPyObj,
  name_utf8 : Bytes,
  doc_utf8 : Bytes,
  tramp : FuncRef[
    ((RawPyArgs, Int32) -> RawPyObj, RawPyArgs, Int32) -> RawPyObj,
  ],
  closure : (RawPyArgs, Int32) -> RawPyObj,
) -> Int32 = "pylune_module_add_fn_ffi"

///|
#borrow(name_utf8)
extern "c" fn module_add_obj_ffi(
  mod_raw : RawPyObj,
  name_utf8 : Bytes,
  val_raw : RawPyObj,
) -> Int32 = "pylune_module_add_obj_ffi"

///|
#borrow(qualname_utf8)
extern "c" fn new_exception_ffi(
  qualname_utf8 : Bytes,
  base_raw : RawPyObj,
) -> RawPyObj = "pylune_new_exception_ffi"

///|
#borrow(qualname_utf8, short_name_utf8, doc_utf8)
extern "c" fn class_create_ffi(
  mod_raw : RawPyObj,
  qualname_utf8 : Bytes,
  short_name_utf8 : Bytes,
  doc_utf8 : Bytes,
  base_type_raw : RawPyObj,
  flags_mask : Int32,
  variant_tag : Int32,
) -> RawPyObj = "pylune_class_create_ffi"

///|
#owned(closure)
extern "c" fn class_set_init_ffi(
  tp_raw : RawPyObj,
  tramp : FuncRef[
    ((RawPyObj, RawPyArgs, Int32) -> RawPyObj, RawPyObj, RawPyArgs, Int32) -> RawPyObj,
  ],
  closure : (RawPyObj, RawPyArgs, Int32) -> RawPyObj,
) -> Unit = "pylune_class_set_init_ffi"

///|
#owned(closure)
extern "c" fn class_set_unary_slot_ffi(
  tp_raw : RawPyObj,
  which : Int32,
  tramp : FuncRef[((RawPyObj) -> RawPyObj, RawPyObj) -> RawPyObj],
  closure : (RawPyObj) -> RawPyObj,
) -> Unit = "pylune_class_set_unary_slot_ffi"

///|
#owned(closure)
extern "c" fn class_set_binary_slot_ffi(
  tp_raw : RawPyObj,
  which : Int32,
  tramp : FuncRef[
    ((RawPyObj, RawPyObj) -> RawPyObj, RawPyObj, RawPyObj) -> RawPyObj,
  ],
  closure : (RawPyObj, RawPyObj) -> RawPyObj,
) -> Unit = "pylune_class_set_binary_slot_ffi"

///|
#borrow(name_utf8, doc_utf8)
#owned(closure)
extern "c" fn class_add_method_ffi(
  tp_raw : RawPyObj,
  name_utf8 : Bytes,
  doc_utf8 : Bytes,
  tramp : FuncRef[
    ((RawPyObj, RawPyArgs, Int32) -> RawPyObj, RawPyObj, RawPyArgs, Int32) -> RawPyObj,
  ],
  closure : (RawPyObj, RawPyArgs, Int32) -> RawPyObj,
) -> Int32 = "pylune_class_add_method_ffi"

///|
#borrow(name_utf8, doc_utf8)
#owned(closure)
extern "c" fn class_add_staticmethod_ffi(
  tp_raw : RawPyObj,
  name_utf8 : Bytes,
  doc_utf8 : Bytes,
  tramp : FuncRef[
    ((RawPyArgs, Int32) -> RawPyObj, RawPyArgs, Int32) -> RawPyObj,
  ],
  closure : (RawPyArgs, Int32) -> RawPyObj,
) -> Int32 = "pylune_class_add_staticmethod_ffi"

///|
extern "c" fn class_configure_adt_fields_ffi(
  tp_raw : RawPyObj,
  field_names_tuple_raw : RawPyObj,
) -> Int32 = "pylune_class_configure_adt_fields_ffi"

///|
#owned(payload_closure)
extern "c" fn instance_new_ffi(
  tp_raw : RawPyObj,
  invoke_tramp : FuncRef[(() -> Unit) -> Unit],
  payload_closure : () -> Unit,
  variant_tag : Int32,
  fields_tuple_raw : RawPyObj,
) -> RawPyObj = "pylune_instance_new_ffi"

///|
#owned(payload_closure)
extern "c" fn instance_set_payload_ffi(
  inst_raw : RawPyObj,
  invoke_tramp : FuncRef[(() -> Unit) -> Unit],
  payload_closure : () -> Unit,
  variant_tag : Int32,
  fields_tuple_raw : RawPyObj,
) -> Unit = "pylune_instance_set_payload_ffi"

///|
extern "c" fn instance_extract_ffi(
  inst_raw : RawPyObj,
  expected_tp_raw : RawPyObj,
) -> Int32 = "pylune_instance_extract_ffi"

///|
#borrow(status_out)
extern "c" fn dlpack_import_ffi(
  src_raw : RawPyObj,
  status_out : Ref[Int32],
) -> DLTensor = "pylune_dlpack_import_ffi"

///|
#borrow(tensor)
extern "c" fn dlpack_close_ffi(tensor : DLTensor) -> Unit = "pylune_dlpack_close_ffi"

///|
#borrow(tensor)
extern "c" fn dlpack_is_closed_ffi(tensor : DLTensor) -> Int32 = "pylune_dlpack_is_closed_ffi"

///|
#borrow(tensor)
extern "c" fn dlpack_ndim_ffi(tensor : DLTensor) -> Int32 = "pylune_dlpack_ndim_ffi"

///|
#borrow(tensor)
extern "c" fn dlpack_dtype_code_ffi(tensor : DLTensor) -> Int32 = "pylune_dlpack_dtype_code_ffi"

///|
#borrow(tensor)
extern "c" fn dlpack_dtype_bits_ffi(tensor : DLTensor) -> Int32 = "pylune_dlpack_dtype_bits_ffi"

///|
#borrow(tensor)
extern "c" fn dlpack_dtype_lanes_ffi(tensor : DLTensor) -> Int32 = "pylune_dlpack_dtype_lanes_ffi"

///|
#borrow(tensor)
extern "c" fn dlpack_numel_ffi(tensor : DLTensor) -> Int64 = "pylune_dlpack_numel_ffi"

///|
#borrow(tensor)
extern "c" fn dlpack_is_contiguous_ffi(tensor : DLTensor) -> Int32 = "pylune_dlpack_is_contiguous_ffi"

///|
#borrow(tensor)
extern "c" fn dlpack_shape_at_ffi(tensor : DLTensor, dim : Int32) -> Int64 = "pylune_dlpack_shape_at_ffi"

///|
#borrow(tensor)
extern "c" fn dlpack_data_addr_ffi(tensor : DLTensor) -> UInt64 = "pylune_dlpack_data_addr_ffi"

///|
#borrow(tensor)
extern "c" fn dlpack_f64_get_ffi(tensor : DLTensor, idx : Int64) -> Double = "pylune_dlpack_f64_get_ffi"

///|
#borrow(tensor)
extern "c" fn dlpack_f64_set_ffi(
  tensor : DLTensor,
  idx : Int64,
  val : Double,
) -> Unit = "pylune_dlpack_f64_set_ffi"

///|
#borrow(tensor)
extern "c" fn dlpack_f64_scale_add_inplace_ffi(
  tensor : DLTensor,
  scale : Double,
  bias : Double,
) -> Unit = "pylune_dlpack_f64_scale_add_inplace_ffi"

///|
#borrow(y, x)
extern "c" fn dlpack_f64_axpy_inplace_ffi(
  y : DLTensor,
  alpha : Double,
  x : DLTensor,
) -> Unit = "pylune_dlpack_f64_axpy_inplace_ffi"

///|
#borrow(a, b)
extern "c" fn dlpack_f64_dot_ffi(a : DLTensor, b : DLTensor) -> Double = "pylune_dlpack_f64_dot_ffi"

///|
#borrow(tensor)
extern "c" fn dlpack_f64_sum_ffi(tensor : DLTensor) -> Double = "pylune_dlpack_f64_sum_ffi"

///|
#borrow(tensor)
extern "c" fn dlpack_i64_get_ffi(tensor : DLTensor, idx : Int64) -> Int64 = "pylune_dlpack_i64_get_ffi"

///|
#borrow(tensor)
extern "c" fn dlpack_i64_set_ffi(
  tensor : DLTensor,
  idx : Int64,
  val : Int64,
) -> Unit = "pylune_dlpack_i64_set_ffi"

///|
#owned(mbt_arr)
#borrow(shape_arr)
extern "c" fn dlpack_export_f64_ffi(
  mbt_arr : FixedArray[Double],
  shape_arr : FixedArray[Int64],
  ndim : Int32,
) -> RawPyObj = "pylune_dlpack_export_f64_ffi"

///|
#owned(mbt_arr)
#borrow(shape_arr)
extern "c" fn dlpack_export_i64_ffi(
  mbt_arr : FixedArray[Int64],
  shape_arr : FixedArray[Int64],
  ndim : Int32,
) -> RawPyObj = "pylune_dlpack_export_i64_ffi"

///|
#owned(mbt_bytes)
extern "c" fn dlpack_export_u8_ffi(mbt_bytes : Bytes, len : Int64) -> RawPyObj = "pylune_dlpack_export_u8_ffi"

///|
let call_fn_tramp : FuncRef[
  ((RawPyArgs, Int32) -> RawPyObj, RawPyArgs, Int32) -> RawPyObj,
] = (cb, args, nargs) => cb(args, nargs)

///|
let call_method_tramp : FuncRef[
  ((RawPyObj, RawPyArgs, Int32) -> RawPyObj, RawPyObj, RawPyArgs, Int32) -> RawPyObj,
] = (cb, self_raw, args, nargs) => cb(self_raw, args, nargs)

///|
let call_unary_slot_tramp : FuncRef[
  ((RawPyObj) -> RawPyObj, RawPyObj) -> RawPyObj,
] = (cb, self_raw) => cb(self_raw)

///|
let call_binary_slot_tramp : FuncRef[
  ((RawPyObj, RawPyObj) -> RawPyObj, RawPyObj, RawPyObj) -> RawPyObj,
] = (cb, lhs_raw, rhs_raw) => cb(lhs_raw, rhs_raw)

///|
let call_unit_tramp : FuncRef[(() -> Unit) -> Unit] = cb => cb()
