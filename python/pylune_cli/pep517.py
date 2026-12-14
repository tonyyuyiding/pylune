"""PEP 517 and PEP 660 build-backend hooks (`build-backend = "pylune_cli.pep517"`)."""

from __future__ import annotations

from pathlib import Path
from typing import Any

from .config import load_project_config
from .wheel import (
    _build_metadata_text,
    _build_wheel_meta_text,
    _normalize_dist_name,
    build_editable_wheel_artifact,
    build_sdist_artifact,
    build_wheel_artifact,
    compute_abi3_platform_tag,
)


def get_requires_for_build_wheel(config_settings: dict[str, Any] | None = None) -> list[str]:
    del config_settings
    return []


def get_requires_for_build_editable(config_settings: dict[str, Any] | None = None) -> list[str]:
    del config_settings
    return []


def get_requires_for_build_sdist(config_settings: dict[str, Any] | None = None) -> list[str]:
    del config_settings
    return []


def _write_dist_info(metadata_directory: str) -> str:
    cfg = load_project_config(Path.cwd())
    norm_name = _normalize_dist_name(cfg.dist_name)
    wheel_tag = f"cp310-abi3-{compute_abi3_platform_tag()}"
    dist_info_name = f"{norm_name}-{cfg.version}.dist-info"
    dist_info_dir = Path(metadata_directory).resolve() / dist_info_name
    dist_info_dir.mkdir(parents=True, exist_ok=True)
    (dist_info_dir / "METADATA").write_text(_build_metadata_text(cfg), encoding="utf-8")
    (dist_info_dir / "WHEEL").write_text(_build_wheel_meta_text(wheel_tag), encoding="utf-8")
    return dist_info_name


def prepare_metadata_for_build_wheel(
    metadata_directory: str,
    config_settings: dict[str, Any] | None = None,
) -> str:
    del config_settings
    return _write_dist_info(metadata_directory)


def prepare_metadata_for_build_editable(
    metadata_directory: str,
    config_settings: dict[str, Any] | None = None,
) -> str:
    del config_settings
    return _write_dist_info(metadata_directory)


def build_wheel(
    wheel_directory: str,
    config_settings: dict[str, Any] | None = None,
    metadata_directory: str | None = None,
) -> str:
    del metadata_directory
    settings = config_settings or {}
    release = str(settings.get("build-type", "release")).lower() != "debug"
    cfg = load_project_config(Path.cwd())
    whl = build_wheel_artifact(cfg, Path(wheel_directory).resolve(), release=release)
    return whl.name


def build_editable(
    wheel_directory: str,
    config_settings: dict[str, Any] | None = None,
    metadata_directory: str | None = None,
) -> str:
    del metadata_directory
    settings = config_settings or {}
    release = str(settings.get("build-type", "debug")).lower() == "release"
    cfg = load_project_config(Path.cwd())
    whl = build_editable_wheel_artifact(cfg, Path(wheel_directory).resolve(), release=release)
    return whl.name


def build_sdist(
    sdist_directory: str,
    config_settings: dict[str, Any] | None = None,
) -> str:
    del config_settings
    cfg = load_project_config(Path.cwd())
    sdist = build_sdist_artifact(cfg, Path(sdist_directory).resolve())
    return sdist.name
