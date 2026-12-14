# pylune

> [!WARNING]
> **Experimental Project**: `pylune` is currently an experimental, early-stage project. Public APIs, `.mbti` codegen behavior, and ABI internals may change between releases without backwards-compatibility guarantees. It is not yet recommended for production workloads.

**Ergonomic, zero-copy CPython Stable ABI (`abi3`) native extension framework and PEP 517 wheel builder for MoonBit.**

`pylune` lets you write Python native extension modules in MoonBit (`--target native`) and install or distribute them as standard `cp310-abi3` wheels — with **zero compile-time `<Python.h>` / `libpython` dependency**, **automatic PEP 604 `.pyi` type stubs**, **strict single-symbol isolation**, and **bidirectional zero-copy DLPack** tensor interop.

---

## Highlights

- **Zero `<Python.h>` / `libpython` Build Dependency**: Resolves all CPython Stable ABI (`abi3`) entry points dynamically at runtime via `dlsym` / `GetProcAddress`, so a single `cp310-abi3` wheel runs across GIL-enabled CPython 3.10–3.14+ on the same OS/architecture.
- **Dual-Track Ergonomics**:
  - **Track B (`mode = "auto"`)**: Write pure MoonBit functions, `pub struct`s, `pub(all) enum`s, and `pub(all) suberror`s with zero `@pylune` boilerplate — `pylune` reads `pkg.generated.mbti` and generates both the native bridge and PEP 561 `.pyi` stubs automatically.
  - **Track A (`mode = "manual"`)**: Use `@pylune.Module`, `ClassBuilder`, `AdtBuilder`, `PyObject`, and `allow_threads` directly for mutable state, Python dunder protocols (`__len__`, `__getitem__`, `__eq__`, `__repr__`), recursive `match/case` ADTs, and reverse Python callbacks.
- **Strict Symbol Isolation**: Every compiled `_<module>.abi3.so` / `.pyd` hides all MoonBit & `pylune` runtime symbols and exports **only `PyInit__<module>`** (verified automatically by `nm` on every build), so multiple independent MoonBit extensions load safely in the same Python process.
- **Zero-Copy DLPack & GIL Release**: Consume or produce CPU tensors (`numpy.from_dlpack`, PyTorch, Arrow, etc.) with zero buffer copies, `"used_dltensor"` double-free protection, and `@pylune.allow_threads` GIL-released compute.
- **Zero-Dependency PEP 517 / 660 Backend**: Pure Python stdlib wheel, editable wheel, and sdist builder (`build-backend = "pylune_cli.pep517"`).

> **Runtime Scope**: `pylune` currently targets standard **GIL-enabled CPython 3.10+ (`abi3`)**. Loading into a free-threaded (`Py_GIL_DISABLED`) interpreter is detected fail-fast at `PyInit_*` time via `object.__basicsize__` verification.

---

## Architecture

```text
pylune/
├── src/                  # MoonBit `@pylune` core library + modular C11 dynamic abi3 runtime
│   ├── pylune_abi3.h     # PEP 384 Stable ABI & DLPack C ABI declarations (no <Python.h>)
│   ├── pylune_*.c        # Dynamic loader, value/error bridge, descriptors, heap classes, DLPack
│   └── *.mbt             # Safe MoonBit API: PyObject, FromPy/IntoPy, ClassBuilder, AdtBuilder, DLTensor
├── python/               # Zero-dependency `pylune` CLI & PEP 517/660 build backend (`pylune_cli`)
├── examples/             # Standalone sub-projects (MoonBit + pyproject.toml + Python demo.py)
│   ├── 01_hello_math/    # Track B zero-boilerplate .mbti auto-export
│   ├── 02_stateful_class/# Track A stateful RingBuffer, recursive Expr ADT match/case, callbacks
│   └── 03_numpy_dlpack/  # Zero-copy DLPack kernels & ThreadPoolExecutor GIL-released compute
├── tests/                # pytest suite (unit, symbol isolation, refcount stress, DLPack, packaging)
└── scripts/run-asan.py   # AddressSanitizer + LeakSanitizer runner for native C + MoonBit tests
```

---

## Quick Start

### Track B: Zero-Boilerplate Pure MoonBit (`mode = "auto"`)

Write ordinary MoonBit — no `@pylune` import needed:

```moonbit
#derive(Eq, Compare, Debug)
pub struct Vec2 {
  x : Double
  y : Double
}

pub fn Vec2::new(x : Double, y : Double) -> Vec2 {
  { x, y }
}

pub fn Vec2::dot(self : Vec2, other : Vec2) -> Double {
  self.x * other.x + self.y * other.y
}
```

Pair with a minimal `pyproject.toml`:

```toml
[build-system]
requires = ["pylune>=0.1.0"]
build-backend = "pylune_cli.pep517"

[project]
name = "hello-math"
version = "0.1.0"
requires-python = ">=3.10"

[tool.pylune]
module-name = "hello_math"
mode = "auto"
```

Build and install with `pip`, then import directly in Python with full IDE autocompletion from the generated `__init__.pyi`:

```python
import hello_math

u = hello_math.Vec2(3.0, 4.0)
v = hello_math.Vec2.splat(2.0)
print(u.dot(v))  # 14.0
```

### Track A: Full Control (`mode = "manual"`)

Define `pub fn pylune_register(m : @pylune.Module) -> Unit raise @pylune.PyError` to register stateful classes with Python dunder protocols, recursive `AdtBuilder` types with `__match_args__`, or reverse Python interop (`PyObject::import_module`, `call_with_kwargs`). See [examples/02_stateful_class](examples/02_stateful_class/) for a complete walkthrough.

---

## Type Mapping

| MoonBit Type | Python Runtime Type | Generated `.pyi` Stub |
| --- | --- | --- |
| `Unit` | `None` | `None` |
| `Bool` | `bool` | `bool` |
| `Int` / `Int64` / `UInt` / `UInt64` | `int` (rejects `bool`, overflow-checked) | `int` |
| `Float` / `Double` | `float` | `float` |
| `String` | `str` (UTF-8) | `str` |
| `Bytes` | `bytes` | `bytes` |
| `T?` / `Option[T]` | `T \| None` | `T \| None` |
| `Array[T]` / `FixedArray[T]` | `list[T]` | `list[T]` |
| `Map[String, V]` | `dict[str, V]` | `dict[str, V]` |
| `(A, B)` / `(A, B, C)` | `tuple[A, B]` / `tuple[A, B, C]` | `tuple[...]` |
| `@pylune.DLTensor` | Any `__dlpack__` object / `"dltensor"` capsule | `SupportsDLPack` |
| `pub struct T` | Heap `class T` | `class T:` |
| `pub(all) enum E` | Nested variant subclasses with `__match_args__` | `class E:` + nested classes |
| `pub(all) suberror Err` | `class Err(RuntimeError)` | `class Err(RuntimeError):` |

---

## CLI Reference

| Command | Purpose |
| --- | --- |
| `pylune init <dir> [--mode auto\|manual]` | Scaffold a new MoonBit + Python extension project |
| `pylune build [-C <dir>] [-o dist]` | Compile and package a `cp310-abi3-<platform>.whl` |
| `pylune develop [-C <dir>] [--dest <dir>]` | Build extension + `.pyi` stubs in-place (links `.pth` into active venv) |
| `pylune stub [-C <dir>] [-o <file.pyi>]` | Refresh `moon info` and emit PEP 604 `.pyi` stubs only |
| `pylune verify-symbols <binary> --symbol <PyInit_*>` | Audit dynamic symbol table for sole `PyInit_*` export |

---

## Local Development & Verification

### Prerequisites

- **MoonBit toolchain** (`moon` / `moonc` on `PATH` or `~/.moon/bin/moon`)
- **C11 compiler** (`clang` / `gcc` / MSVC `cl.exe`)
- **Python 3.11+** (with `venv` / `pip`, and optionally `uv`)

### 1. Verify the MoonBit Core Runtime & C `abi3` Layer

```bash
moon fmt --check
moon check --target native --deny-warn
moon test --target native -v

# AddressSanitizer + LeakSanitizer verification (macOS / Linux)
python3 scripts/run-asan.py --repo-root . --pkg src/moon.pkg
```

### 2. Install Local `pylune` Backend & Run Examples via `pip install`

Before `pylune` is published to PyPI, install the local PEP 517 backend (`./python`) once into a virtual environment, then install any MoonBit example extension with `pip install --no-build-isolation`:

```bash
python3 -m venv .venv
source .venv/bin/activate

# Install the local pylune build backend in editable mode (zero external build deps)
pip install --no-build-isolation -e ./python

# Build and install MoonBit-written Python libraries locally via pip
pip install --no-build-isolation ./examples/01_hello_math
pip install --no-build-isolation ./examples/02_stateful_class
pip install --no-build-isolation ./examples/03_numpy_dlpack

# Run each example's Python consumer script
python examples/01_hello_math/demo.py
python examples/02_stateful_class/demo.py
python examples/03_numpy_dlpack/demo.py
```

See [examples/README.md](examples/README.md) for details on each example and optional NumPy zero-copy verification.

### 3. Run the Python `pytest` & `ruff` Test Suite

```bash
# Using uv (no manual dev dependency install required)
PYTHONPATH=python uv run --with pytest pytest tests -v

# Or inside your activated .venv after `pip install pytest ruff`
pytest tests -v
ruff check --config python/pyproject.toml python examples tests
ruff format --check python examples tests
```

---

## License

MIT License — see [LICENSE](LICENSE).
