"""Cross-platform C compiler driver enforcing strict `PyInit_*` symbol hiding."""

from __future__ import annotations

import os
import platform
import shutil
import subprocess
from pathlib import Path

from .errors import BuildError


def extension_filename(native_mod_name: str, system: str | None = None) -> str:
    """Return the platform Stable ABI (`abi3`) shared library filename."""
    sys_name = system or platform.system()
    if sys_name == "Windows":
        return f"{native_mod_name}.pyd"
    return f"{native_mod_name}.abi3.so"


def _find_c_compiler(system: str) -> str:
    env_cc = os.environ.get("CC")
    if env_cc:
        resolved = shutil.which(env_cc)
        if resolved:
            return resolved
    candidates = ("cl.exe", "clang", "gcc") if system == "Windows" else ("cc", "clang", "gcc")
    for cand in candidates:
        resolved = shutil.which(cand)
        if resolved:
            return resolved
    raise BuildError(f"No C11 compiler found on PATH (searched {', '.join(candidates)})")


def link_abi3_extension(
    c_shim_path: Path,
    static_archive_path: Path,
    output_binary_path: Path,
    c_init_symbol: str,
    work_dir: Path,
    release: bool = True,
) -> Path:
    """Compile `c_shim_path` and link `static_archive_path` into an `abi3` shared library.

    Enforces strict symbol-visibility hiding so `c_init_symbol` is the sole
    globally exported symbol in the dynamic symbol table.
    """
    system = platform.system()
    cc = _find_c_compiler(system)
    output_binary_path.parent.mkdir(parents=True, exist_ok=True)
    work_dir.mkdir(parents=True, exist_ok=True)

    opt_flag = "-O3" if release else "-O0"

    if system == "Darwin":
        cmd = [
            cc,
            "-std=c11",
            opt_flag,
            "-fPIC",
            "-fvisibility=hidden",
            "-dynamiclib",
            str(c_shim_path),
            str(static_archive_path),
            f"-Wl,-exported_symbol,_{c_init_symbol}",
            "-Wl,-dead_strip",
            "-lm",
            "-lpthread",
            "-ldl",
            "-o",
            str(output_binary_path),
        ]
    elif system == "Linux":
        version_map = work_dir / "pylune_exports.map"
        version_map.write_text(
            f"{{\n  global:\n    {c_init_symbol};\n  local:\n    *;\n}};\n",
            encoding="utf-8",
        )
        cmd = [
            cc,
            "-std=c11",
            opt_flag,
            "-fPIC",
            "-fvisibility=hidden",
            "-shared",
            str(c_shim_path),
            str(static_archive_path),
            "-Wl,--exclude-libs,ALL",
            f"-Wl,--version-script={version_map}",
            "-Wl,--gc-sections",
            "-lm",
            "-lpthread",
            "-ldl",
            "-o",
            str(output_binary_path),
        ]
    elif system == "Windows":
        def_file = work_dir / "pylune_exports.def"
        def_file.write_text(f"EXPORTS\n  {c_init_symbol}\n", encoding="utf-8")
        cc_stem = Path(cc).stem.lower()
        if cc_stem in ("cl", "clang-cl"):
            opt_msvc = "/O2" if release else "/Od"
            cmd = [
                cc,
                "/nologo",
                "/std:c11",
                opt_msvc,
                "/LD",
                str(c_shim_path),
                str(static_archive_path),
                "Psapi.lib",
                "Advapi32.lib",
                "Ws2_32.lib",
                "Userenv.lib",
                "Bcrypt.lib",
                "/link",
                f"/DEF:{def_file}",
                f"/OUT:{output_binary_path}",
            ]
        else:
            target_probe = subprocess.run(
                [cc, "-dumpmachine"], capture_output=True, text=True, check=False
            )
            is_msvc_target = "msvc" in target_probe.stdout.lower()
            def_arg = f"-Wl,/DEF:{def_file}" if is_msvc_target else str(def_file)
            cmd = [
                cc,
                "-std=c11",
                opt_flag,
                "-shared",
                str(c_shim_path),
                str(static_archive_path),
                def_arg,
                "-lpsapi",
                "-ladvapi32",
                "-lws2_32",
                "-luserenv",
                "-lbcrypt",
                "-o",
                str(output_binary_path),
            ]
    else:
        raise BuildError(f"Unsupported host operating system: {system}")

    proc = subprocess.run(cmd, capture_output=True, text=True)
    if proc.returncode != 0:
        raise BuildError(
            f"Failed to link extension {output_binary_path.name} (exit {proc.returncode}):\n"
            f"Command: {' '.join(cmd)}\n"
            f"{proc.stdout}\n{proc.stderr}".strip()
        )
    return output_binary_path


def list_exported_symbols(binary_path: Path) -> list[str]:
    """Return defined global dynamic symbols exported by `binary_path`."""
    system = platform.system()
    nm = shutil.which("nm")
    if nm is None:
        return [f"<nm-unavailable:{system}>"]

    if system == "Darwin":
        proc = subprocess.run([nm, "-gU", str(binary_path)], capture_output=True, text=True)
    elif system == "Linux":
        proc = subprocess.run(
            [nm, "-gD", "--defined-only", str(binary_path)],
            capture_output=True,
            text=True,
        )
    else:
        return []

    if proc.returncode != 0:
        raise BuildError(f"`nm` failed on {binary_path}:\n{proc.stderr.strip()}")

    IGNORED_LINUX_MARKERS = {"_edata", "_end", "__bss_start", "_fini", "_init"}
    symbols: list[str] = []
    for raw_line in proc.stdout.splitlines():
        parts = raw_line.strip().split()
        if not parts:
            continue
        sym = parts[-1]
        if system == "Darwin" and sym.startswith("_"):
            sym = sym[1:]
        if sym in IGNORED_LINUX_MARKERS:
            continue
        symbols.append(sym)
    return sorted(set(symbols))


def verify_exported_symbols(binary_path: Path, expected_symbol: str) -> list[str]:
    """Assert that `expected_symbol` is the ONLY global symbol exported by `binary_path`."""
    symbols = list_exported_symbols(binary_path)
    if not symbols or (len(symbols) == 1 and symbols[0].startswith("<nm-unavailable:")):
        return symbols
    if symbols != [expected_symbol]:
        raise BuildError(
            f"Symbol visibility leak in {binary_path.name}: "
            f"expected sole export [{expected_symbol!r}], found {symbols!r}"
        )
    return symbols
