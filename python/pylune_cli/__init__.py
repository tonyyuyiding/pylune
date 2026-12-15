"""pylune: MoonBit native CPython Stable ABI (abi3) extension builder and PEP 517 backend."""

from __future__ import annotations

import tomllib
from importlib.metadata import PackageNotFoundError
from importlib.metadata import version as _dist_version
from pathlib import Path


def _resolve_version() -> str:
    pyproject = Path(__file__).resolve().parent.parent / "pyproject.toml"
    if pyproject.is_file():
        try:
            with pyproject.open("rb") as fp:
                data = tomllib.load(fp)
            proj_ver = data.get("project", {}).get("version")
            if isinstance(proj_ver, str) and proj_ver:
                return proj_ver
        except OSError:
            pass
    try:
        return _dist_version("pylune")
    except PackageNotFoundError:
        return "0.0.0"


__version__ = _resolve_version()

__all__ = ["__version__"]
