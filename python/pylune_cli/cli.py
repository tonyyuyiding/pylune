"""Command-line interface (`pylune init`, `build`, `develop`, `stub`, `verify-symbols`)."""

from __future__ import annotations

import argparse
import re
import site
import sys
from pathlib import Path

from . import __version__
from .builder import build_extension_package, generate_stubs_only
from .config import load_project_config
from .errors import PyluneError
from .linker import verify_exported_symbols
from .wheel import build_wheel_artifact


def _scaffold_project(target_dir: Path, name: str | None, mode: str, user: str) -> Path:
    root = target_dir.resolve()
    proj_name = name or root.name
    mod_name = re.sub(r"[^a-zA-Z0-9_]", "_", proj_name)
    root.mkdir(parents=True, exist_ok=True)

    (root / "pyproject.toml").write_text(
        f"""[build-system]
requires = ["pylune>={__version__}"]
build-backend = "pylune_cli.pep517"

[project]
name = "{proj_name}"
version = "0.1.0"
description = "MoonBit native Python extension built with pylune"
requires-python = ">=3.10"

[tool.pylune]
module-name = "{mod_name}"
mode = "{mode}"
""",
        encoding="utf-8",
    )

    (root / "moon.mod").write_text(
        f"""name = "{user}/{mod_name}"

version = "0.1.0"

license = "MIT"

preferred_target = "native"

import {{
  "tonyyuyiding/pylune@{__version__}",
}}
""",
        encoding="utf-8",
    )

    if mode == "manual":
        (root / "moon.pkg").write_text(
            'import {\n  "tonyyuyiding/pylune" @pylune,\n}\n',
            encoding="utf-8",
        )
        (root / "lib.mbt").write_text(
            """///|
pub fn pylune_register(m : @pylune.Module) -> Unit raise {
  m.def_fn2("add", doc="Add two 32-bit integers", (a : Int, b : Int) => a + b)
}
""",
            encoding="utf-8",
        )
    else:
        (root / "moon.pkg").write_text("\n", encoding="utf-8")
        (root / "lib.mbt").write_text(
            """///|
/// Add two 32-bit integers in MoonBit.
pub fn add(a : Int, b : Int) -> Int {
  a + b
}
""",
            encoding="utf-8",
        )

    tests_dir = root / "tests"
    tests_dir.mkdir(exist_ok=True)
    (tests_dir / f"test_{mod_name}.py").write_text(
        f"""import unittest

import {mod_name}


class TestExtension(unittest.TestCase):
    def test_add(self) -> None:
        self.assertEqual({mod_name}.add(20, 22), 42)


if __name__ == "__main__":
    unittest.main()
""",
        encoding="utf-8",
    )
    return root


def _install_pth_if_venv(editable_dir: Path, mod_name: str) -> Path | None:
    """If running inside a writable virtual environment, drop a `.pth` link."""
    if sys.prefix == sys.base_prefix:
        return None
    for sp in site.getsitepackages():
        sp_path = Path(sp)
        if sp_path.is_dir():
            pth_file = sp_path / f"_pylune_{mod_name}.pth"
            try:
                pth_file.write_text(str(editable_dir.resolve()) + "\n", encoding="utf-8")
                return pth_file
            except OSError:
                continue
    return None


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        prog="pylune",
        description="Build MoonBit packages into native CPython Stable ABI (abi3) extensions.",
    )
    parser.add_argument("-V", "--version", action="version", version=f"pylune {__version__}")
    sub = parser.add_subparsers(dest="command", required=True)

    p_init = sub.add_parser("init", help="Scaffold a new MoonBit + Python extension project")
    p_init.add_argument("path", type=Path, help="Target project directory")
    p_init.add_argument("--name", help="Distribution name (defaults to directory name)")
    p_init.add_argument(
        "--mode",
        choices=("auto", "manual"),
        default="auto",
        help="Binding mode: 'auto' (.mbti Track B) or 'manual' (@pylune.Module Track A)",
    )
    p_init.add_argument("--user", default="user", help="MoonBit module namespace owner")

    p_build = sub.add_parser("build", help="Build a PEP 427 cp310-abi3 wheel")
    p_build.add_argument("-C", "--project", type=Path, default=Path("."), help="Project directory")
    p_build.add_argument(
        "-o", "--out-dir", type=Path, default=Path("dist"), help="Output directory"
    )
    p_build.add_argument("--debug", action="store_true", help="Compile in debug mode")

    p_dev = sub.add_parser(
        "develop",
        help="Build extension package in-place (and link into active virtualenv if writable)",
    )
    p_dev.add_argument("-C", "--project", type=Path, default=Path("."), help="Project directory")
    p_dev.add_argument(
        "--dest",
        type=Path,
        default=None,
        help="Destination parent directory for built Python package (defaults to project root)",
    )
    p_dev.add_argument("--debug", action="store_true", help="Compile in debug mode")

    p_stub = sub.add_parser("stub", help="Generate `.pyi` type stubs from `moon info`")
    p_stub.add_argument("-C", "--project", type=Path, default=Path("."), help="Project directory")
    p_stub.add_argument("-o", "--output", type=Path, default=None, help="Output `.pyi` path")

    p_sym = sub.add_parser(
        "verify-symbols",
        help="Verify that a compiled extension exports only its `PyInit_*` symbol",
    )
    p_sym.add_argument("binary", type=Path, help="Path to `.abi3.so` or `.pyd` binary")
    p_sym.add_argument("--symbol", required=True, help="Expected sole exported `PyInit_*` symbol")

    return parser


def main(argv: list[str] | None = None) -> int:
    parser = build_parser()
    args = parser.parse_args(argv)

    try:
        if args.command == "init":
            created = _scaffold_project(args.path, args.name, args.mode, args.user)
            print(f"Initialized pylune ({args.mode}) project at {created}")
            return 0

        if args.command == "build":
            cfg = load_project_config(args.project)
            out_dir = (
                args.out_dir if args.out_dir.is_absolute() else (cfg.project_dir / args.out_dir)
            )
            whl = build_wheel_artifact(cfg, out_dir.resolve(), release=not args.debug)
            print(f"Built wheel: {whl}")
            return 0

        if args.command == "develop":
            cfg = load_project_config(args.project)
            dest = (args.dest or cfg.project_dir).resolve()
            built = build_extension_package(cfg, dest_root=dest, release=not args.debug)
            pth = _install_pth_if_venv(dest, cfg.module_name)
            print(f"Built in-place extension: {built.binary_path}")
            print(f"Generated type stubs:     {built.init_pyi_path}")
            if pth is not None:
                print(f"Linked into virtualenv:   {pth}")
            return 0

        if args.command == "stub":
            cfg = load_project_config(args.project)
            stub_path = generate_stubs_only(cfg, args.output)
            print(f"Generated stub: {stub_path}")
            return 0

        if args.command == "verify-symbols":
            syms = verify_exported_symbols(args.binary.resolve(), args.symbol)
            print(f"Verified sole exported symbol on {args.binary.name}: {syms}")
            return 0

    except PyluneError as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 1

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
