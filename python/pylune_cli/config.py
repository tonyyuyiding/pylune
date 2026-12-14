"""Configuration loader unifying `pyproject.toml` and MoonBit `moon.mod` manifests."""

from __future__ import annotations

import re
import tomllib
from dataclasses import dataclass
from pathlib import Path

from .errors import ConfigError

_MOON_STR_FIELD_RE = re.compile(r'^\s*([a-zA-Z0-9_-]+)\s*=\s*"([^"]*)"\s*$', re.MULTILINE)
_REGISTER_EXPORT_RE = re.compile(r'#export_name\(\s*"pylune_ext_exec_[a-zA-Z0-9_]+"\s*\)')
_MANUAL_FN_RE = re.compile(r"\bpub\s+fn\s+pylune_register\s*\(")


@dataclass(frozen=True, slots=True)
class ProjectConfig:
    """Resolved build configuration for a MoonBit + Python extension project."""

    project_dir: Path
    dist_name: str
    version: str
    description: str
    requires_python: str
    module_name: str
    native_mod_name: str
    moon_module_name: str
    moon_pkg_dir: Path
    moon_pkg_rel: str
    runtime_package: str
    mode: str  # "auto" (Track B .mbti codegen) | "manual" (Track A @pylune.Module)
    python_source_dir: Path | None

    @property
    def c_init_symbol(self) -> str:
        return f"PyInit_{self.native_mod_name}"

    @property
    def mbt_exec_symbol(self) -> str:
        return f"pylune_ext_exec_{self.module_name}"


def parse_moon_mod(moon_mod_path: Path) -> dict[str, str]:
    """Extract top-level string fields (`name`, `version`, `source`, etc.) from `moon.mod`."""
    if not moon_mod_path.is_file():
        raise ConfigError(f"MoonBit module manifest not found: {moon_mod_path}")
    text = moon_mod_path.read_text(encoding="utf-8")
    fields: dict[str, str] = {}
    for match in _MOON_STR_FIELD_RE.finditer(text):
        fields[match.group(1)] = match.group(2)
    if "name" not in fields:
        raise ConfigError(f'Missing `name = "..."` in {moon_mod_path}')
    return fields


def find_workspace_root(project_dir: Path) -> Path:
    """Locate enclosing `moon.work` workspace root if present, else `project_dir`."""
    cur = project_dir.resolve()
    for candidate in (cur, *cur.parents):
        if (candidate / "moon.work").is_file():
            return candidate
    return cur


def _detect_mode(pkg_dir: Path, configured_mode: str) -> str:
    if configured_mode in ("auto", "manual"):
        return configured_mode
    if configured_mode != "detect":
        raise ConfigError(
            f"Invalid `[tool.pylune] mode = {configured_mode!r}` (expected 'auto' or 'manual')"
        )
    for mbt_file in sorted(pkg_dir.glob("*.mbt")):
        if mbt_file.name.endswith(("_test.mbt", "_wbtest.mbt")):
            continue
        content = mbt_file.read_text(encoding="utf-8")
        if _REGISTER_EXPORT_RE.search(content) or _MANUAL_FN_RE.search(content):
            return "manual"
    return "auto"


def load_project_config(project_dir: Path) -> ProjectConfig:
    """Load and validate `pyproject.toml` + `moon.mod` from `project_dir`."""
    root = project_dir.resolve()
    pyproject_path = root / "pyproject.toml"
    if not pyproject_path.is_file():
        raise ConfigError(f"pyproject.toml not found in {root}")

    with pyproject_path.open("rb") as fp:
        raw = tomllib.load(fp)

    project_tbl = raw.get("project")
    if not isinstance(project_tbl, dict):
        raise ConfigError(f"Missing `[project]` table in {pyproject_path}")

    moon_fields = parse_moon_mod(root / "moon.mod")

    dist_name = str(project_tbl.get("name") or "").strip()
    if not dist_name:
        raise ConfigError(f"Missing `project.name` in {pyproject_path}")

    version = str(project_tbl.get("version") or moon_fields.get("version") or "0.1.0").strip()
    description = str(
        project_tbl.get("description") or moon_fields.get("description") or ""
    ).strip()
    requires_python = str(project_tbl.get("requires-python") or ">=3.10").strip()

    tool_tbl = raw.get("tool", {})
    pylune_tbl = tool_tbl.get("pylune", {}) if isinstance(tool_tbl, dict) else {}
    if not isinstance(pylune_tbl, dict):
        raise ConfigError("`[tool.pylune]` must be a TOML table")

    default_mod = re.sub(r"[^a-zA-Z0-9_]", "_", dist_name)
    module_name = str(pylune_tbl.get("module-name") or default_mod).strip()
    if not module_name.isidentifier():
        raise ConfigError(f"Invalid Python module identifier: {module_name!r}")

    native_mod_name = f"_{module_name}"

    moon_source = moon_fields.get("source", ".").strip() or "."
    pkg_subpath = str(pylune_tbl.get("package") or "").strip()
    base_source_dir = (root / moon_source).resolve()
    moon_pkg_dir = (base_source_dir / pkg_subpath).resolve() if pkg_subpath else base_source_dir
    if not (moon_pkg_dir / "moon.pkg").is_file():
        raise ConfigError(f"MoonBit package manifest `moon.pkg` not found in {moon_pkg_dir}")

    moon_module_name = moon_fields["name"]
    moon_pkg_import = (
        f"{moon_module_name}/{pkg_subpath}".rstrip("/") if pkg_subpath else moon_module_name
    )
    runtime_package = str(pylune_tbl.get("runtime-package") or "tonyyuyiding/pylune").strip()

    raw_mode = str(pylune_tbl.get("mode") or "detect").strip()
    mode = _detect_mode(moon_pkg_dir, raw_mode)

    py_src_cfg = pylune_tbl.get("python-source")
    python_source_dir: Path | None = None
    if py_src_cfg:
        python_source_dir = (root / str(py_src_cfg)).resolve()

    return ProjectConfig(
        project_dir=root,
        dist_name=dist_name,
        version=version,
        description=description,
        requires_python=requires_python,
        module_name=module_name,
        native_mod_name=native_mod_name,
        moon_module_name=moon_pkg_import,
        moon_pkg_dir=moon_pkg_dir,
        moon_pkg_rel=pkg_subpath,
        runtime_package=runtime_package,
        mode=mode,
        python_source_dir=python_source_dir,
    )
