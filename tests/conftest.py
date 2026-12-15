"""Shared pytest fixtures for compiling and loading pylune example extensions."""

from __future__ import annotations

import importlib
import sys
import tempfile
from collections.abc import Iterator
from dataclasses import dataclass
from pathlib import Path
from typing import Any

import pytest

from pylune_cli.builder import BuiltExtension, build_extension_package
from pylune_cli.config import load_project_config

REPO_ROOT = Path(__file__).resolve().parent.parent


@dataclass(frozen=True, slots=True)
class BuiltExamplesBundle:
    """All three compiled example extensions loaded simultaneously in one process."""

    dest_dir: Path
    artifacts: dict[str, BuiltExtension]
    hello_math: Any
    stateful_class: Any
    numpy_dlpack: Any


@pytest.fixture(scope="session")
def built_examples() -> Iterator[BuiltExamplesBundle]:
    # On Windows, imported `.pyd` DLLs stay locked by the OS until process exit.
    with tempfile.TemporaryDirectory(
        prefix="pylune_pytest_", ignore_cleanup_errors=True
    ) as tmp:
        dest = Path(tmp)
        artifacts: dict[str, BuiltExtension] = {}
        example_dirs = {
            "hello_math": REPO_ROOT / "examples" / "01_hello_math",
            "stateful_class": REPO_ROOT / "examples" / "02_stateful_class",
            "numpy_dlpack": REPO_ROOT / "examples" / "03_numpy_dlpack",
        }
        for name, ex_dir in example_dirs.items():
            cfg = load_project_config(ex_dir)
            artifacts[name] = build_extension_package(cfg, dest_root=dest, release=True)

        sys.path.insert(0, str(dest))
        try:
            # Loading all 3 independent MoonBit extensions in one process proves symbol isolation
            yield BuiltExamplesBundle(
                dest_dir=dest,
                artifacts=artifacts,
                hello_math=importlib.import_module("hello_math"),
                stateful_class=importlib.import_module("stateful_class"),
                numpy_dlpack=importlib.import_module("numpy_dlpack"),
            )
        finally:
            if str(dest) in sys.path:
                sys.path.remove(str(dest))
