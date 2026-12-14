"""Self-hosted zero-dependency PEP 517/660 build backend for packaging `pylune` itself."""

from __future__ import annotations

import tarfile
import tomllib
from pathlib import Path
from typing import Any

from .wheel import _add_bytes_to_tar, _write_wheel_archive


def _load_self_meta(root: Path) -> tuple[str, str, str, str]:
    with (root / "pyproject.toml").open("rb") as fp:
        data = tomllib.load(fp)
    proj = data["project"]
    return (
        str(proj["name"]),
        str(proj["version"]),
        str(proj.get("description", "")),
        str(proj.get("requires-python", ">=3.11")),
    )


def _metadata_and_wheel_texts(
    name: str, version: str, summary: str, req_py: str
) -> tuple[str, str, str]:
    metadata = "\n".join(
        [
            "Metadata-Version: 2.1",
            f"Name: {name}",
            f"Version: {version}",
            f"Summary: {summary}",
            f"Requires-Python: {req_py}",
            "",
        ]
    )
    wheel_meta = "\n".join(
        [
            "Wheel-Version: 1.0",
            f"Generator: pylune ({version})",
            "Root-Is-Purelib: true",
            "Tag: py3-none-any",
            "",
        ]
    )
    entry_points = "[console_scripts]\npylune = pylune_cli.cli:main\n"
    return metadata, wheel_meta, entry_points


def get_requires_for_build_wheel(config_settings: dict[str, Any] | None = None) -> list[str]:
    del config_settings
    return []


def get_requires_for_build_editable(config_settings: dict[str, Any] | None = None) -> list[str]:
    del config_settings
    return []


def get_requires_for_build_sdist(config_settings: dict[str, Any] | None = None) -> list[str]:
    del config_settings
    return []


def build_wheel(
    wheel_directory: str,
    config_settings: dict[str, Any] | None = None,
    metadata_directory: str | None = None,
) -> str:
    del config_settings, metadata_directory
    root = Path.cwd().resolve()
    name, version, summary, req_py = _load_self_meta(root)
    dist_info = f"{name}-{version}.dist-info"
    whl_name = f"{name}-{version}-py3-none-any.whl"
    metadata, wheel_meta, entry_points = _metadata_and_wheel_texts(name, version, summary, req_py)

    pkg_root = root / "pylune_cli"
    files: list[tuple[str, bytes]] = []
    for path in sorted(pkg_root.rglob("*")):
        if "__pycache__" in path.parts or path.suffix == ".pyc":
            continue
        if path.is_file():
            files.append((path.relative_to(root).as_posix(), path.read_bytes()))
    files.append((f"{dist_info}/entry_points.txt", entry_points.encode("utf-8")))

    _write_wheel_archive(
        wheel_path=Path(wheel_directory).resolve() / whl_name,
        dist_info_name=dist_info,
        files=files,
        metadata_text=metadata,
        wheel_meta_text=wheel_meta,
    )
    return whl_name


def build_editable(
    wheel_directory: str,
    config_settings: dict[str, Any] | None = None,
    metadata_directory: str | None = None,
) -> str:
    del config_settings, metadata_directory
    root = Path.cwd().resolve()
    name, version, summary, req_py = _load_self_meta(root)
    dist_info = f"{name}-{version}.dist-info"
    whl_name = f"{name}-{version}-0.editable-py3-none-any.whl"
    metadata, wheel_meta, entry_points = _metadata_and_wheel_texts(name, version, summary, req_py)

    files: list[tuple[str, bytes]] = [
        (f"_{name}_editable.pth", (str(root) + "\n").encode("utf-8")),
        (f"{dist_info}/entry_points.txt", entry_points.encode("utf-8")),
    ]
    _write_wheel_archive(
        wheel_path=Path(wheel_directory).resolve() / whl_name,
        dist_info_name=dist_info,
        files=files,
        metadata_text=metadata,
        wheel_meta_text=wheel_meta,
    )
    return whl_name


def build_sdist(
    sdist_directory: str,
    config_settings: dict[str, Any] | None = None,
) -> str:
    del config_settings
    root = Path.cwd().resolve()
    name, version, summary, req_py = _load_self_meta(root)
    metadata, _, _ = _metadata_and_wheel_texts(name, version, summary, req_py)
    base = f"{name}-{version}"
    sdist_path = Path(sdist_directory).resolve() / f"{base}.tar.gz"
    sdist_path.parent.mkdir(parents=True, exist_ok=True)
    with tarfile.open(sdist_path, "w:gz") as tf:
        _add_bytes_to_tar(tf, f"{base}/PKG-INFO", metadata.encode("utf-8"))
        tf.add(root / "pyproject.toml", arcname=f"{base}/pyproject.toml")
        for path in sorted((root / "pylune_cli").rglob("*")):
            if "__pycache__" in path.parts or path.suffix == ".pyc":
                continue
            if path.is_file():
                tf.add(path, arcname=f"{base}/{path.relative_to(root).as_posix()}")
    return sdist_path.name
