///|
/// Capability token proving the current thread has initialized `pylune`'s
/// CPython Stable ABI table and holds the Global Interpreter Lock (GIL).
pub struct PyToken {
  priv _marker : Int32
}

///|
/// Ensure the CPython Stable ABI table is initialized, acquire the GIL for the
/// duration of `f`, and release the GIL cleanly even when `f` raises an error.
pub fn[R] with_gil(f : (PyToken) -> R raise?) -> R raise? {
  if ensure_ready_ffi() != 0 {
    abort("pylune: failed to resolve CPython Stable ABI runtime symbols")
  }
  let state = gil_ensure_ffi()
  defer gil_release_ffi(state)
  let token = PyToken::{ _marker: 0, }
  f(token)
}

///|
/// Import a Python module while holding a `PyToken`.
pub fn PyToken::import_module(
  self : PyToken,
  name : String,
) -> PyObject raise PyError {
  ignore(self)
  PyObject::import_module(name)
}

///|
/// Return Python's `builtins` module while holding a `PyToken`.
pub fn PyToken::builtins(self : PyToken) -> PyObject raise PyError {
  ignore(self)
  PyObject::builtins()
}

///|
/// Temporarily release CPython's Global Interpreter Lock (`Py_BEGIN_ALLOW_THREADS`)
/// while executing a pure MoonBit computation `f`.
///
/// Safety contract:
/// - `f` must not touch `PyObject` values or call CPython C-API functions.
/// - `pylune` serializes MoonBit's non-atomic reference-counting runtime under
///   an internal recursive mutex while allowing other Python threads to run
///   concurrently.
pub fn[R] allow_threads(f : () -> R) -> R {
  let result : Ref[R?] = Ref(None)
  allow_threads_ffi(call_unit_tramp, () => result.val = Some(f()))
  match result.val {
    Some(v) => v
    None => abort("pylune: allow_threads closure did not produce a result")
  }
}
