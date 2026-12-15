# pylune Examples

Each directory under `examples/` is a **self-contained sub-project** with its own `pyproject.toml`, `moon.mod`, `moon.pkg`, `moon.work`, `.gitignore`, MoonBit library source, and runnable Python consumer script (`demo.py`).

| Example | Mode | Demonstrates |
| --- | --- | --- |
| [01_hello_math](01_hello_math/) | Track B (`auto`) | Zero-boilerplate `.mbti` auto-export: scalars, `Option`, tuples, `Map`, custom `MathError`, `Vec2` struct methods/comparisons, `Shape` ADT `match/case` |
| [02_stateful_class](02_stateful_class/) | Track A (`manual`) | Stateful `RingBuffer` (`len`, negative indexing, `IndexError`), recursive `Expr` AST `simplify`/`eval` + `match/case`, reverse Python callbacks & `json.dumps` |
| [03_numpy_dlpack](03_numpy_dlpack/) | Track B (`auto`) | Zero-copy DLPack in-place `axpy`/`scale_bias`/`dot`, MoonBit `export_dlpack_f64` producer, optional `numpy.from_dlpack`, `ThreadPoolExecutor` GIL release |

---

## Running Locally with `pip install`

From the repository root:

```bash
# 1. Create and activate an isolated virtual environment
python3 -m venv .venv
source .venv/bin/activate

# 2. Compile and install any example library directly via pip (fetches `pylune` from PyPI)
pip install ./examples/01_hello_math
pip install ./examples/02_stateful_class
pip install ./examples/03_numpy_dlpack

# 3. Run the Python consumer demos
python examples/01_hello_math/demo.py
python examples/02_stateful_class/demo.py
python examples/03_numpy_dlpack/demo.py
```

> **Hacking on local `./python` changes?** Install the local backend first and pass `--no-build-isolation`:
> ```bash
> pip install --no-build-isolation -e ./python
> pip install --no-build-isolation ./examples/01_hello_math
> ```

### Fast Incremental Iteration

While editing `.mbt` files in an example, you can rebuild in-place with:

```bash
pylune develop -C examples/01_hello_math
```

### Optional: Verify Zero-Copy `numpy.from_dlpack`

```bash
pip install numpy
python examples/03_numpy_dlpack/demo.py
```

### Verify Sole `PyInit_*` Symbol Export

```bash
pylune verify-symbols \
  "$(python -c 'import hello_math._hello_math as m; print(m.__file__)')" \
  --symbol PyInit__hello_math
```
