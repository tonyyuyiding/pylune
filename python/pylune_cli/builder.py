"""End-to-end MoonBit `moon info` + `moon build` + C `abi3` linker orchestrator."""

from __future__ import annotations

import json
import os
import platform
import re
import shutil
import subprocess
from dataclasses import dataclass
from pathlib import Path

from .codegen import generate_c_pyinit_shim, generate_track_b_bridge
from .config import ProjectConfig, find_workspace_root
from .errors import BuildError
from .linker import extension_filename, link_abi3_extension, verify_exported_symbols
from .mbti_parser import MbtiPackage, parse_mbti_file
from .stubgen import generate_package_init_py, generate_pyi_stub


@dataclass(frozen=True, slots=True)
class BuiltExtension:
    """Artifacts produced by compiling a `ProjectConfig`."""

    package_dir: Path
    binary_path: Path
    init_py_path: Path
    init_pyi_path: Path
    py_typed_path: Path
    exported_symbols: list[str]


def _find_moon_binary() -> str:
    moon_bin = shutil.which("moon")
    if moon_bin:
        return moon_bin
    fallback = Path.home() / ".moon" / "bin" / "moon"
    if fallback.is_file():
        return str(fallback)
    raise BuildError("`moon` CLI not found on PATH or at ~/.moon/bin/moon")


def _run_moon(
    args: list[str],
    cwd: Path,
    env: dict[str, str] | None = None,
) -> subprocess.CompletedProcess[str]:
    moon_bin = _find_moon_binary()
    proc = subprocess.run(
        [moon_bin, *args],
        cwd=cwd,
        env=env,
        capture_output=True,
        text=True,
    )
    if proc.returncode != 0:
        raise BuildError(
            f"`moon {' '.join(args)}` failed in {cwd} (exit {proc.returncode}):\n"
            f"{proc.stdout}\n{proc.stderr}".strip()
        )
    return proc


def _linux_fpic_env(staging_dir: Path) -> dict[str, str] | None:
    """On Linux, wrap `cc`/`gcc`/`clang` on PATH so MoonBit's C runtime compiles with `-fPIC`."""
    if platform.system() != "Linux":
        return None
    shim_dir = staging_dir / "cc_fpic_shim"
    shim_dir.mkdir(parents=True, exist_ok=True)
    for name in ("cc", "gcc", "clang"):
        real = shutil.which(name)
        if not real or Path(real).resolve().parent == shim_dir.resolve():
            continue
        wrapper = shim_dir / name
        wrapper.write_text(f'#!/bin/sh\nexec "{real}" -fPIC "$@"\n', encoding="utf-8")
        wrapper.chmod(0o755)
    # `moon` resolves sibling binutils (`ar`, `ranlib`, `ld`) in the same directory as `cc`
    for tool in ("ar", "ranlib", "ld", "nm", "strip", "objcopy"):
        real_tool = shutil.which(tool)
        if not real_tool or Path(real_tool).resolve().parent == shim_dir.resolve():
            continue
        tool_wrapper = shim_dir / tool
        tool_wrapper.write_text(f'#!/bin/sh\nexec "{real_tool}" "$@"\n', encoding="utf-8")
        tool_wrapper.chmod(0o755)
    env = os.environ.copy()
    env["PATH"] = f"{shim_dir}{os.pathsep}{env.get('PATH', '')}"
    return env


def refresh_and_parse_mbti(cfg: ProjectConfig) -> MbtiPackage:
    """Run `moon info --target native` and parse the resulting `pkg.generated.mbti`."""
    _run_moon(["info", "--target", "native"], cwd=cfg.project_dir)
    mbti_path = cfg.moon_pkg_dir / "pkg.generated.mbti"
    return parse_mbti_file(mbti_path, pkg_dir=cfg.moon_pkg_dir)


def _extract_archive_from_moon_json(stdout: str, target_pkg: str) -> Path:
    candidates: list[tuple[str, Path]] = []
    for line in stdout.splitlines():
        s = line.strip()
        if not s.startswith("{"):
            continue
        try:
            msg = json.loads(s)
        except json.JSONDecodeError:
            continue
        if msg.get("$message_type") == "artifact" and msg.get("target_backend") == "native":
            p = Path(str(msg.get("path", "")))
            if p.suffix in (".a", ".lib") and p.is_file():
                candidates.append((str(msg.get("package", "")), p))

    for pkg_name, path in candidates:
        if pkg_name == target_pkg:
            return path
    for pkg_name, path in candidates:
        if pkg_name.startswith(target_pkg):
            return path
    raise BuildError(
        f"MoonBit build succeeded but did not emit a native static archive for `{target_pkg}`.\n"
        f"Discovered artifacts: {candidates!r}"
    )


def _has_direct_exec_export(cfg: ProjectConfig) -> bool:
    pat = re.compile(rf'#export_name\(\s*"{re.escape(cfg.mbt_exec_symbol)}"\s*\)')
    for mbt in cfg.moon_pkg_dir.glob("*.mbt"):
        if mbt.name.endswith(("_test.mbt", "_wbtest.mbt")):
            continue
        if pat.search(mbt.read_text(encoding="utf-8")):
            return True
    return False


def _generate_track_a_register_bridge(cfg: ProjectConfig) -> tuple[str, str]:
    pkg_alias = cfg.moon_module_name.split("/")[-1]
    moon_pkg = (
        "import {\n"
        f'  "{cfg.moon_module_name}",\n'
        f'  "{cfg.runtime_package}" @pylune,\n'
        "}\n\n"
        'pkgtype(kind: "foreign_library")\n'
    )
    bridge_mbt = (
        "///|\n"
        f'#export_name("{cfg.mbt_exec_symbol}")\n'
        "pub fn pylune_ext_exec(mod_raw : @pylune.RawPyObj) -> Int {\n"
        f"  @pylune.run_module_init(mod_raw, m => @{pkg_alias}.pylune_register(m))\n"
        "}\n"
    )
    return moon_pkg, bridge_mbt


def _compile_moonbit_archive(
    cfg: ProjectConfig,
    mbti_pkg: MbtiPackage,
    staging_dir: Path,
    release: bool,
) -> Path:
    ws_root = find_workspace_root(cfg.project_dir)
    mode_flag = "--release" if release else "--debug"
    build_env = _linux_fpic_env(staging_dir)
    target_dir_args = (
        ["--target-dir", str(staging_dir / "moon_pic")] if build_env is not None else []
    )

    if cfg.mode == "manual" and _has_direct_exec_export(cfg):
        proc = _run_moon(
            [
                "build",
                "--target",
                "native",
                mode_flag,
                *target_dir_args,
                "--output-json",
                str(cfg.moon_pkg_dir),
            ],
            cwd=ws_root,
            env=build_env,
        )
        archive = _extract_archive_from_moon_json(proc.stdout, cfg.moon_module_name)
        copied = staging_dir / archive.name
        shutil.copy2(archive, copied)
        return copied

    bridge_dir = cfg.moon_pkg_dir / "_pylune_bridge"
    bridge_pkg_name = f"{cfg.moon_module_name}/_pylune_bridge"
    if cfg.mode == "manual":
        pkg_txt, mbt_txt = _generate_track_a_register_bridge(cfg)
    else:
        pkg_txt, mbt_txt = generate_track_b_bridge(cfg, mbti_pkg)

    bridge_dir.mkdir(parents=True, exist_ok=True)
    try:
        (bridge_dir / "moon.pkg").write_text(pkg_txt, encoding="utf-8")
        (bridge_dir / "bridge.mbt").write_text(mbt_txt, encoding="utf-8")
        proc = _run_moon(
            [
                "build",
                "--target",
                "native",
                mode_flag,
                *target_dir_args,
                "--output-json",
                str(bridge_dir),
            ],
            cwd=ws_root,
            env=build_env,
        )
        archive = _extract_archive_from_moon_json(proc.stdout, bridge_pkg_name)
        copied = staging_dir / f"{cfg.module_name}{archive.suffix}"
        shutil.copy2(archive, copied)
        return copied
    finally:
        shutil.rmtree(bridge_dir, ignore_errors=True)


def build_extension_package(
    cfg: ProjectConfig,
    dest_root: Path,
    release: bool = True,
) -> BuiltExtension:
    """Compile MoonBit + C `abi3` extension into `<dest_root>/<cfg.module_name>/`."""
    mbti_pkg = refresh_and_parse_mbti(cfg)

    staging_dir = cfg.project_dir / "_build" / "pylune" / cfg.module_name
    staging_dir.mkdir(parents=True, exist_ok=True)

    archive_path = _compile_moonbit_archive(cfg, mbti_pkg, staging_dir, release=release)

    c_shim_path = staging_dir / f"pyinit_{cfg.native_mod_name}.c"
    c_shim_path.write_text(generate_c_pyinit_shim(cfg), encoding="utf-8")

    pkg_out_dir = dest_root / cfg.module_name
    pkg_out_dir.mkdir(parents=True, exist_ok=True)

    if cfg.python_source_dir and cfg.python_source_dir.is_dir():
        src_pkg = cfg.python_source_dir / cfg.module_name
        if src_pkg.is_dir() and src_pkg.resolve() != pkg_out_dir.resolve():
            shutil.copytree(src_pkg, pkg_out_dir, dirs_exist_ok=True)

    ext_file = pkg_out_dir / extension_filename(cfg.native_mod_name)
    link_abi3_extension(
        c_shim_path=c_shim_path,
        static_archive_path=archive_path,
        output_binary_path=ext_file,
        c_init_symbol=cfg.c_init_symbol,
        work_dir=staging_dir,
        release=release,
    )
    exported = verify_exported_symbols(ext_file, cfg.c_init_symbol)

    init_py = pkg_out_dir / "__init__.py"
    if (
        not init_py.is_file()
        or "Auto-generated" in init_py.read_text(encoding="utf-8")
        or (cfg.python_source_dir is None)
    ):
        init_py.write_text(
            generate_package_init_py(
                cfg.native_mod_name,
                cfg.description,
                pkg=mbti_pkg,
                mode=cfg.mode,
            ),
            encoding="utf-8",
        )

    init_pyi = pkg_out_dir / "__init__.pyi"
    if not (
        cfg.python_source_dir
        and (cfg.python_source_dir / cfg.module_name / "__init__.pyi").is_file()
    ):
        init_pyi.write_text(generate_pyi_stub(mbti_pkg, mode=cfg.mode), encoding="utf-8")

    py_typed = pkg_out_dir / "py.typed"
    py_typed.write_text("", encoding="utf-8")

    return BuiltExtension(
        package_dir=pkg_out_dir,
        binary_path=ext_file,
        init_py_path=init_py,
        init_pyi_path=init_pyi,
        py_typed_path=py_typed,
        exported_symbols=exported,
    )


def generate_stubs_only(cfg: ProjectConfig, out_path: Path | None = None) -> Path:
    """Refresh `moon info` and write `<module>.pyi` stub text."""
    mbti_pkg = refresh_and_parse_mbti(cfg)
    target = out_path or (cfg.project_dir / f"{cfg.module_name}.pyi")
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text(generate_pyi_stub(mbti_pkg, mode=cfg.mode), encoding="utf-8")
    return target
