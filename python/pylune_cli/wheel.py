"""Zero-dependency PEP 427 Wheel, PEP 660 editable Wheel, and sdist packager."""

from __future__ import annotations

import base64
import hashlib
import io
import os
import platform
import re
import sysconfig
import tarfile
import tempfile
import zipfile
from pathlib import Path

from . import __version__
from .builder import build_extension_package
from .config import ProjectConfig


def _normalize_dist_name(name: str) -> str:
    return re.sub(r"[-_.]+", "_", name)


def compute_abi3_platform_tag() -> str:
    """Compute a PEP 425 platform tag suitable for a CPython 3.10+ `abi3` wheel."""
    plat = sysconfig.get_platform()
    system = platform.system()
    if system == "Darwin":
        # Normalize `macosx-15.0-arm64` -> `macosx_11_0_arm64` (or active deployment target)
        parts = plat.split("-")
        arch = parts[-1] if len(parts) >= 3 else platform.machine()
        target = os.environ.get("MACOSX_DEPLOYMENT_TARGET")
        if target:
            maj = target.split(".")[0]
        elif len(parts) >= 2:
            maj = parts[1].split(".")[0]
        else:
            maj = "11" if arch == "arm64" else "10"
        return f"macosx_{maj}_0_{arch}"
    return re.sub(r"[-.]", "_", plat)


def _sha256_record_digest(data: bytes) -> str:
    digest = hashlib.sha256(data).digest()
    b64 = base64.urlsafe_b64encode(digest).rstrip(b"=").decode("ascii")
    return f"sha256={b64}"


def _build_metadata_text(cfg: ProjectConfig) -> str:
    lines = [
        "Metadata-Version: 2.1",
        f"Name: {cfg.dist_name}",
        f"Version: {cfg.version}",
    ]
    if cfg.description:
        lines.append(f"Summary: {cfg.description}")
    if cfg.requires_python:
        lines.append(f"Requires-Python: {cfg.requires_python}")
    lines.append("")
    return "\n".join(lines)


def _build_wheel_meta_text(tag: str) -> str:
    return "\n".join(
        [
            "Wheel-Version: 1.0",
            f"Generator: pylune ({__version__})",
            "Root-Is-Purelib: false",
            f"Tag: {tag}",
            "",
        ]
    )


def _write_wheel_archive(
    wheel_path: Path,
    dist_info_name: str,
    files: list[tuple[str, bytes]],
    metadata_text: str,
    wheel_meta_text: str,
) -> Path:
    wheel_path.parent.mkdir(parents=True, exist_ok=True)
    all_entries: list[tuple[str, bytes]] = [
        *files,
        (f"{dist_info_name}/METADATA", metadata_text.encode("utf-8")),
        (f"{dist_info_name}/WHEEL", wheel_meta_text.encode("utf-8")),
    ]

    record_lines: list[str] = []
    for arcname, payload in all_entries:
        record_lines.append(f"{arcname},{_sha256_record_digest(payload)},{len(payload)}")
    record_arcname = f"{dist_info_name}/RECORD"
    record_lines.append(f"{record_arcname},,")
    record_bytes = ("\n".join(record_lines) + "\n").encode("utf-8")

    with zipfile.ZipFile(wheel_path, "w", compression=zipfile.ZIP_DEFLATED) as zf:
        for arcname, payload in all_entries:
            zf.writestr(arcname, payload)
        zf.writestr(record_arcname, record_bytes)
    return wheel_path


def build_wheel_artifact(
    cfg: ProjectConfig,
    wheel_directory: Path,
    release: bool = True,
) -> Path:
    """Compile the extension and package a `cp310-abi3-<platform>.whl` archive."""
    norm_name = _normalize_dist_name(cfg.dist_name)
    plat_tag = compute_abi3_platform_tag()
    wheel_tag = f"cp310-abi3-{plat_tag}"
    wheel_filename = f"{norm_name}-{cfg.version}-{wheel_tag}.whl"
    dist_info = f"{norm_name}-{cfg.version}.dist-info"

    with tempfile.TemporaryDirectory(prefix="pylune_whl_") as tmp:
        tmp_root = Path(tmp)
        built = build_extension_package(cfg, dest_root=tmp_root, release=release)
        files: list[tuple[str, bytes]] = []
        for path in sorted(built.package_dir.rglob("*")):
            if path.is_file():
                rel = path.relative_to(tmp_root).as_posix()
                files.append((rel, path.read_bytes()))

        return _write_wheel_archive(
            wheel_path=wheel_directory / wheel_filename,
            dist_info_name=dist_info,
            files=files,
            metadata_text=_build_metadata_text(cfg),
            wheel_meta_text=_build_wheel_meta_text(wheel_tag),
        )


def build_editable_wheel_artifact(
    cfg: ProjectConfig,
    wheel_directory: Path,
    release: bool = False,
) -> Path:
    """Build extension under `<project_dir>/_build/pylune/editable/` and emit a `.pth` wheel."""
    editable_root = cfg.project_dir / "_build" / "pylune" / "editable"
    editable_root.mkdir(parents=True, exist_ok=True)
    build_extension_package(cfg, dest_root=editable_root, release=release)

    norm_name = _normalize_dist_name(cfg.dist_name)
    plat_tag = compute_abi3_platform_tag()
    wheel_tag = f"cp310-abi3-{plat_tag}"
    wheel_filename = f"{norm_name}-{cfg.version}-0.editable-{wheel_tag}.whl"
    dist_info = f"{norm_name}-{cfg.version}.dist-info"

    pth_content = (str(editable_root.resolve()) + "\n").encode("utf-8")
    return _write_wheel_archive(
        wheel_path=wheel_directory / wheel_filename,
        dist_info_name=dist_info,
        files=[(f"_{norm_name}_editable.pth", pth_content)],
        metadata_text=_build_metadata_text(cfg),
        wheel_meta_text=_build_wheel_meta_text(wheel_tag),
    )


def _add_bytes_to_tar(tf: tarfile.TarFile, arcname: str, data: bytes) -> None:
    info = tarfile.TarInfo(name=arcname)
    info.size = len(data)
    info.mode = 0o644
    tf.addfile(info, io.BytesIO(data))


def build_sdist_artifact(cfg: ProjectConfig, sdist_directory: Path) -> Path:
    """Package MoonBit and Python project sources into a PEP 517 `.tar.gz` sdist."""
    sdist_directory.mkdir(parents=True, exist_ok=True)
    norm_name = _normalize_dist_name(cfg.dist_name)
    base_dir = f"{norm_name}-{cfg.version}"
    sdist_path = sdist_directory / f"{base_dir}.tar.gz"

    excluded_roots = {"_build", "target", ".git", "dist", "build", ".venv", "__pycache__"}

    with tarfile.open(sdist_path, "w:gz") as tf:
        _add_bytes_to_tar(
            tf,
            f"{base_dir}/PKG-INFO",
            _build_metadata_text(cfg).encode("utf-8"),
        )
        for path in sorted(cfg.project_dir.rglob("*")):
            rel_parts = path.relative_to(cfg.project_dir).parts
            if any(part in excluded_roots or part.endswith(".egg-info") for part in rel_parts):
                continue
            if path.is_file():
                arcname = f"{base_dir}/{path.relative_to(cfg.project_dir).as_posix()}"
                tf.add(path, arcname=arcname)
    return sdist_path
