"""PEP 517 and PEP 660 build-backend hooks (`build-backend = "pylune_cli.pep517"`)."""

from __future__ import annotations

from pathlib import Path
from typing import Any

from .config import load_project_config
from .wheel import (
    build_editable_wheel_artifact,
    build_sdist_artifact,
    build_wheel_artifact,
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
