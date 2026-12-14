///|
/// Checked Python exception hierarchy bridged bidirectionally with CPython.
///
/// Raising any `PyError` inside a function registered with `pylune` sets the
/// matching CPython exception class and returns `NULL` cleanly without aborting
/// the Python interpreter.
///
/// # Example
/// ```mbt check
/// test {
///   let err = @pylune.PyError::ValueError("invalid dimension")
///   inspect(err, content="ValueError: invalid dimension")
/// }
/// ```
#derive(Eq, Debug)
pub(all) suberror PyError {
  RuntimeError(String)
  TypeError(String)
  ValueError(String)
  KeyError(String)
  IndexError(String)
  OverflowError(String)
  ZeroDivisionError(String)
  AttributeError(String)
  NotImplementedError(String)
  MemoryError(String)
  StopIteration(String)
  PythonException(type_name~ : String, message~ : String)
}

///|
pub impl Show for PyError with fn output(self, logger) {
  match self {
    RuntimeError(msg) => {
      logger.write_string("RuntimeError: ")
      logger.write_string(msg)
    }
    TypeError(msg) => {
      logger.write_string("TypeError: ")
      logger.write_string(msg)
    }
    ValueError(msg) => {
      logger.write_string("ValueError: ")
      logger.write_string(msg)
    }
    KeyError(msg) => {
      logger.write_string("KeyError: ")
      logger.write_string(msg)
    }
    IndexError(msg) => {
      logger.write_string("IndexError: ")
      logger.write_string(msg)
    }
    OverflowError(msg) => {
      logger.write_string("OverflowError: ")
      logger.write_string(msg)
    }
    ZeroDivisionError(msg) => {
      logger.write_string("ZeroDivisionError: ")
      logger.write_string(msg)
    }
    AttributeError(msg) => {
      logger.write_string("AttributeError: ")
      logger.write_string(msg)
    }
    NotImplementedError(msg) => {
      logger.write_string("NotImplementedError: ")
      logger.write_string(msg)
    }
    MemoryError(msg) => {
      logger.write_string("MemoryError: ")
      logger.write_string(msg)
    }
    StopIteration(msg) => {
      logger.write_string("StopIteration: ")
      logger.write_string(msg)
    }
    PythonException(type_name~, message~) => {
      logger.write_string(type_name)
      logger.write_string(": ")
      logger.write_string(message)
    }
  }
}

///|
const EXC_RUNTIME_ERROR : Int32 = 0

///|
const EXC_TYPE_ERROR : Int32 = 1

///|
const EXC_VALUE_ERROR : Int32 = 2

///|
const EXC_KEY_ERROR : Int32 = 3

///|
const EXC_INDEX_ERROR : Int32 = 4

///|
const EXC_OVERFLOW_ERROR : Int32 = 5

///|
const EXC_ZERO_DIVISION_ERROR : Int32 = 6

///|
const EXC_ATTRIBUTE_ERROR : Int32 = 7

///|
const EXC_NOT_IMPLEMENTED_ERROR : Int32 = 8

///|
const EXC_MEMORY_ERROR : Int32 = 9

///|
const EXC_STOP_ITERATION : Int32 = 10

///|
fn fetch_pending_py_error() -> PyError {
  let kind_ref = Ref(0)
  let tname_ref : Ref[Bytes] = Ref(b"")
  let msg_bytes = fetch_error_ffi(kind_ref, tname_ref)
  let msg = @utf8.decode_lossy(msg_bytes)
  match kind_ref.val {
    0 => RuntimeError(msg)
    1 => TypeError(msg)
    2 => ValueError(msg)
    3 => KeyError(msg)
    4 => IndexError(msg)
    5 => OverflowError(msg)
    6 => ZeroDivisionError(msg)
    7 => AttributeError(msg)
    8 => NotImplementedError(msg)
    9 => MemoryError(msg)
    10 => StopIteration(msg)
    -1 => RuntimeError("unknown CPython failure without pending exception")
    _ => {
      let type_name = @utf8.decode_lossy(tname_ref.val)
      PythonException(type_name~, message=msg)
    }
  }
}

///|
/// Translate any MoonBit `Error` into CPython's thread-local exception state
/// and return a null `RawPyObj` sentinel for CPython C-API callbacks.
pub fn raise_error_to_cpython(err : Error) -> RawPyObj {
  match err {
    PyError::RuntimeError(msg) =>
      raise_exc_ffi(EXC_RUNTIME_ERROR, @utf8.encode(msg))
    PyError::TypeError(msg) => raise_exc_ffi(EXC_TYPE_ERROR, @utf8.encode(msg))
    PyError::ValueError(msg) =>
      raise_exc_ffi(EXC_VALUE_ERROR, @utf8.encode(msg))
    PyError::KeyError(msg) => raise_exc_ffi(EXC_KEY_ERROR, @utf8.encode(msg))
    PyError::IndexError(msg) =>
      raise_exc_ffi(EXC_INDEX_ERROR, @utf8.encode(msg))
    PyError::OverflowError(msg) =>
      raise_exc_ffi(EXC_OVERFLOW_ERROR, @utf8.encode(msg))
    PyError::ZeroDivisionError(msg) =>
      raise_exc_ffi(EXC_ZERO_DIVISION_ERROR, @utf8.encode(msg))
    PyError::AttributeError(msg) =>
      raise_exc_ffi(EXC_ATTRIBUTE_ERROR, @utf8.encode(msg))
    PyError::NotImplementedError(msg) =>
      raise_exc_ffi(EXC_NOT_IMPLEMENTED_ERROR, @utf8.encode(msg))
    PyError::MemoryError(msg) =>
      raise_exc_ffi(EXC_MEMORY_ERROR, @utf8.encode(msg))
    PyError::StopIteration(msg) =>
      raise_exc_ffi(EXC_STOP_ITERATION, @utf8.encode(msg))
    PyError::PythonException(type_name~, message~) =>
      raise_exc_ffi(EXC_RUNTIME_ERROR, @utf8.encode("\{type_name}: \{message}"))
    other => raise_exc_ffi(EXC_RUNTIME_ERROR, @utf8.encode(other.to_string()))
  }
}

///|
/// Raise a custom Python exception class (created via `Module::new_exception`)
/// with the given message and return a null `RawPyObj` sentinel.
pub fn raise_custom_exception(
  exc_class : PyObject,
  message : String,
) -> RawPyObj {
  raise_custom_exc_ffi(exc_class, @utf8.encode(message))
}
