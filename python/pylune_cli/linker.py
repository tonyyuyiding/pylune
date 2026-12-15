"""Cross-platform C compiler driver enforcing strict `PyInit_*` symbol hiding."""

from __future__ import annotations

import os
import platform
import shutil
import struct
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


def _read_pe_exported_symbols(binary_path: Path) -> list[str]:
    """Parse the PE32/PE32+ Export Directory Table of a Windows `.pyd` DLL."""
    data = binary_path.read_bytes()
    if len(data) < 0x40 or data[:2] != b"MZ":
        raise BuildError(f"Invalid PE DOS header in {binary_path}")
    (pe_off,) = struct.unpack_from("<I", data, 0x3C)
    if pe_off + 24 > len(data) or data[pe_off : pe_off + 4] != b"PE\x00\x00":
        raise BuildError(f"Invalid PE signature in {binary_path}")

    _, num_sections, _, _, _, opt_hdr_size, _ = struct.unpack_from("<HHIIIHH", data, pe_off + 4)
    opt_off = pe_off + 24
    (magic,) = struct.unpack_from("<H", data, opt_off)
    if magic == 0x20B:  # PE32+ (64-bit)
        dd_off = opt_off + 112
    elif magic == 0x10B:  # PE32 (32-bit)
        dd_off = opt_off + 96
    else:
        raise BuildError(f"Unsupported PE optional header magic 0x{magic:x} in {binary_path}")

    export_rva, export_size = struct.unpack_from("<II", data, dd_off)
    if export_rva == 0 or export_size == 0:
        return []

    sec_table_off = opt_off + opt_hdr_size
    sections: list[tuple[int, int, int]] = []
    for idx in range(num_sections):
        s_off = sec_table_off + idx * 40
        vsize, rva, raw_size, raw_ptr = struct.unpack_from("<IIII", data, s_off + 8)
        span = max(vsize, raw_size)
        sections.append((rva, span, raw_ptr))

    def rva_to_offset(target_rva: int) -> int:
        for s_rva, s_span, s_ptr in sections:
            if s_rva <= target_rva < s_rva + s_span:
                return s_ptr + (target_rva - s_rva)
        raise BuildError(f"Cannot map RVA 0x{target_rva:x} in {binary_path}")

    exp_off = rva_to_offset(export_rva)
    (num_names,) = struct.unpack_from("<I", data, exp_off + 24)
    (names_rva,) = struct.unpack_from("<I", data, exp_off + 32)
    names_off = rva_to_offset(names_rva)

    exports: list[str] = []
    for idx in range(num_names):
        (name_rva,) = struct.unpack_from("<I", data, names_off + idx * 4)
        n_off = rva_to_offset(name_rva)
        end = data.find(b"\x00", n_off)
        raw_name = data[n_off:] if end == -1 else data[n_off:end]
        exports.append(raw_name.decode("ascii", errors="replace"))
    return sorted(set(exports))


def list_exported_symbols(binary_path: Path) -> list[str]:
    """Return defined global dynamic symbols exported by `binary_path`."""
    system = platform.system()
    if system == "Windows":
        return _read_pe_exported_symbols(binary_path)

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
        return [f"<nm-unavailable:{system}>"]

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


_WINDOWS_COFF_RUNTIME_EXPORTS = frozenset({"libc_free", "libc_malloc"})
_WINDOWS_COFF_RUNTIME_PREFIXES = ("moonbit_", "pylune_")


def _is_allowed_windows_coff_export(sym: str) -> bool:
    return sym in _WINDOWS_COFF_RUNTIME_EXPORTS or sym.startswith(_WINDOWS_COFF_RUNTIME_PREFIXES)


def verify_exported_symbols(
    binary_path: Path,
    expected_symbol: str,
    *,
    system: str | None = None,
) -> list[str]:
    """Verify dynamic exports on `binary_path` and return `[expected_symbol]`.

    - On ELF (Linux) and Mach-O (macOS), enforces that `expected_symbol` is the
      **sole** global dynamic symbol (`RTLD_GLOBAL` / flat-namespace safety).
    - On PE/COFF (Windows), where the OS loader isolates per-DLL namespaces and
      MSVC `link.exe` unconditionally honors `__declspec(dllexport)` `.drectve`
      entries from MoonBit's `moonbit.h`, verifies `expected_symbol` is exported
      and rejects any unexpected non-runtime or foreign `PyInit_*` symbol.
    """
    sys_name = system or platform.system()
    symbols = (
        _read_pe_exported_symbols(binary_path)
        if sys_name == "Windows"
        else list_exported_symbols(binary_path)
    )
    if len(symbols) == 1 and symbols[0].startswith("<nm-unavailable:"):
        return symbols

    if sys_name == "Windows":
        if expected_symbol not in symbols:
            raise BuildError(
                f"Missing required entry point {expected_symbol!r} in {binary_path.name}: "
                f"found {symbols!r}"
            )
        unexpected = [
            s for s in symbols if s != expected_symbol and not _is_allowed_windows_coff_export(s)
        ]
        if unexpected:
            raise BuildError(f"Unexpected PE export leak in {binary_path.name}: {unexpected!r}")
        return [expected_symbol]

    if not symbols:
        return symbols
    if symbols != [expected_symbol]:
        raise BuildError(
            f"Symbol visibility leak in {binary_path.name}: "
            f"expected sole export [{expected_symbol!r}], found {symbols!r}"
        )
    return symbols
