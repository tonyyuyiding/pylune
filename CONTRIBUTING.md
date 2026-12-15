# Contributing to pylune

Thank you for your interest in contributing to **pylune**!

## Development Setup

### Prerequisites

- **MoonBit toolchain** (`moon` / `moonc` on `PATH` or `~/.moon/bin/moon`)
- **C11 compiler** (`clang`, `gcc`, or MSVC `cl.exe`)
- **Python 3.11+** (`venv`, `pip`, and optionally `uv`)

### Local Environment

```bash
python3 -m venv .venv
source .venv/bin/activate

# Install the local pylune PEP 517 build backend in editable mode
pip install --no-build-isolation -e ./python

# Install Python dev tools
pip install pytest ruff
```

## Verification Checklist

Run these checks locally before opening a pull request:

### 1. MoonBit Core & C11 `abi3` Runtime (`src/`)

```bash
moon fmt --check
moon check --target native --deny-warn
moon info --target native && git diff --exit-code src/pkg.generated.mbti
moon test --target native -v

# AddressSanitizer + LeakSanitizer check (Linux / macOS)
python3 scripts/run-asan.py --repo-root . --pkg src/moon.pkg
```

### 2. Python CLI, Codegen & End-to-End Suite (`python/`, `tests/`, `examples/`)

```bash
ruff check --config python/pyproject.toml python examples tests
ruff format --check python examples tests
pytest tests -v
```

### 3. Example `pip install` Smoke Test (Optional)

Each directory under `examples/` is a standalone sub-project. To verify local installation end-to-end:

```bash
pip install --no-build-isolation ./examples/01_hello_math
python examples/01_hello_math/demo.py
```

## Code Style & Architecture Guidelines

- **Modular files**: Keep C, MoonBit, and Python source files focused on a single responsibility.
- **No `<Python.h>` / `libpython` compile-time dependency**: All CPython Stable ABI (`abi3`) symbols must be resolved dynamically via `pylune_abi3.h` / `pylune_runtime.c`.
- **Strict symbol visibility**: Compiled extensions must export **only** `PyInit__<module>`.
- **Tracked `.mbti` interfaces**: Whenever public MoonBit APIs change, run `moon info --target native` and commit the updated `pkg.generated.mbti`.
- **Zero-dependency Python runtime**: Keep `python/pylune_cli/` strictly on the Python standard library.

## Commit Convention

This repository uses [Conventional Commits](https://www.conventionalcommits.org/):

- `feat(scope): ...` — new feature
- `fix(scope): ...` — bug fix
- `docs: ...` — documentation changes
- `test: ...` — adding or updating tests
- `refactor(scope): ...` — refactoring without behavior change
- `chore: ...` — tooling, CI, or maintenance tasks

Keep commit messages concise and focused on one logical change per commit.

## Pre-Release Checklist

Before tagging `vX.Y.Z` and publishing to `mooncakes.io` or PyPI, verify every item below:

1. **Version alignment**: Bump `version` in `moon.mod` and `python/pyproject.toml` (both `pylune_cli.__version__` and `pylune init` read it automatically), and update `examples/*/moon.mod` imports if needed.
2. **MoonBit & ASan gate**:
   - `moon fmt --check`
   - `moon check --target native --deny-warn`
   - `moon info --target native && git diff --exit-code src/pkg.generated.mbti`
   - `moon test --target native -v`
   - `python3 scripts/run-asan.py --repo-root . --pkg src/moon.pkg`
3. **Python & packaging gate**:
   - `ruff check --config python/pyproject.toml python examples tests`
   - `ruff format --check python examples tests`
   - `pytest tests -v`
   - Build fresh `python/dist/` artifacts (`cd python && rm -rf dist && uv build`) and verify `PKG-INFO` exists in the `.tar.gz` sdist and `RECORD` hashes match in the `.whl`.
4. **Green multi-OS CI**: Push to `main` and confirm all GitHub Actions jobs (`MoonBit Core & ASan` on Linux, `Python E2E` on Linux & Windows) pass **before** creating the release tag or publishing to `mooncakes.io` / PyPI.
5. **Tag & publish**: Create annotated tag `git tag -a vX.Y.Z -m "Release vX.Y.Z"`, push `--tags`, then run `moon publish` and `uv publish dist/*`.
