#!/usr/bin/env python3
"""Run MoonBit native tests with AddressSanitizer.

Snapshots each specified package file (`moon.pkg` DSL or `moon.pkg.json`),
patches `link.native` with ASan flags, disables mimalloc, runs `moon test`,
and restores everything in a finally block.
"""

from __future__ import annotations

import argparse
import json
import os
import platform
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path
from typing import Any

ASAN_COMPILE_FLAGS = "-g -fsanitize=address -fno-omit-frame-pointer"


def _find_brew_clang() -> str | None:
    """Find Homebrew LLVM clang, which supports both ASan and LSan."""
    brew = shutil.which("brew")
    if not brew:
        if Path("/opt/homebrew/bin/brew").exists():
            brew = "/opt/homebrew/bin/brew"
        else:
            return None
    for llvm in ("llvm", "llvm@19", "llvm@18", "llvm@15", "llvm@13"):
        try:
            llvm_prefix = subprocess.run(
                [brew, "--prefix", llvm], check=True, text=True, capture_output=True
            ).stdout.strip()
        except subprocess.CalledProcessError:
            continue
        clang_path = Path(llvm_prefix) / "bin" / "clang"
        if clang_path.exists():
            return str(clang_path)
    return None


def macos_flags() -> tuple[str, dict[str, str]]:
    """Try Homebrew LLVM first (supports LSan), fall back to system clang."""
    brew_clang = _find_brew_clang()
    if brew_clang:
        return (brew_clang, {"cc-flags": ASAN_COMPILE_FLAGS, "detect_leaks": "1"})

    system_cc = shutil.which("cc") or "/usr/bin/cc"
    result = subprocess.run(
        [system_cc, "-fsanitize=address", "-x", "c", "-", "-o", "/dev/null"],
        input="int main(){return 0;}",
        text=True,
        capture_output=True,
    )
    if result.returncode == 0:
        return (system_cc, {"cc-flags": ASAN_COMPILE_FLAGS, "detect_leaks": "0"})

    raise RuntimeError(
        "No ASan-capable compiler found. Install Homebrew LLVM: brew install llvm"
    )


def linux_flags() -> tuple[str, dict[str, str]]:
    cc = shutil.which("cc") or "gcc"
    return (cc, {"cc-flags": ASAN_COMPILE_FLAGS, "detect_leaks": "1"})


def windows_flags() -> tuple[str, dict[str, str]]:
    return (
        "cl",
        {
            "cc-flags": "/Z7 /fsanitize=address",
            "stub-cc-flags": "/Z7 /fsanitize=address",
            "detect_leaks": "0",
        },
    )


def get_flags() -> tuple[str, dict[str, str]]:
    system = platform.system()
    if system == "Darwin":
        return macos_flags()
    if system == "Linux":
        return linux_flags()
    if system == "Windows":
        return windows_flags()
    raise RuntimeError(f"Unsupported platform: {system}")


def _find_libmoonbitrun() -> Path | None:
    moon_bin = shutil.which("moon")
    if moon_bin:
        lib_dir = Path(moon_bin).resolve().parent.parent / "lib"
        moonbitrun = lib_dir / "libmoonbitrun.o"
        if moonbitrun.exists():
            return moonbitrun
    moon_home = os.environ.get("MOON_HOME", str(Path.home() / ".moon"))
    moonbitrun = Path(moon_home) / "lib" / "libmoonbitrun.o"
    if moonbitrun.exists():
        return moonbitrun
    return None


def disable_mimalloc(cc_path: str) -> tuple[Path, bytes] | None:
    moonbitrun = _find_libmoonbitrun()
    if moonbitrun is None:
        print("Warning: libmoonbitrun.o not found, skipping mimalloc disable")
        return None

    original = moonbitrun.read_bytes()
    fd, dummy_c = tempfile.mkstemp(suffix=".c")
    shim_src = (
        "#include <stddef.h>\n"
        "#include <stdlib.h>\n"
        "void *mi_malloc(size_t n) { return malloc(n); }\n"
        "void *mi_calloc(size_t n, size_t s) { return calloc(n, s); }\n"
        "void *mi_zalloc(size_t n) { return calloc(1, n); }\n"
        "void *mi_realloc(void *p, size_t n) { return realloc(p, n); }\n"
        "void mi_free(void *p) { free(p); }\n"
        "void mi_register_deferred_free("
        "void (*f)(int, unsigned long long, void *), void *arg) { "
        "(void)f; (void)arg; }\n"
    )
    os.write(fd, shim_src.encode("utf-8"))
    os.close(fd)
    try:
        if platform.system() == "Windows":
            subprocess.run(
                ["cl.exe", dummy_c, "/c", f"/Fo:{moonbitrun}"],
                check=True,
                capture_output=True,
            )
        else:
            subprocess.run(
                [cc_path, "-c", dummy_c, "-o", str(moonbitrun)],
                check=True,
                capture_output=True,
            )
    finally:
        os.unlink(dummy_c)

    print(f"Disabled mimalloc: {moonbitrun}")
    return (moonbitrun, original)


def display_path(path: Path, repo_root: Path) -> str:
    try:
        return str(path.relative_to(repo_root))
    except ValueError:
        return str(path)


def resolve_pkg_path(repo_root: Path, pkg_arg: str) -> Path:
    requested = Path(pkg_arg)
    requested = requested if requested.is_absolute() else (repo_root / requested)

    candidates: list[Path] = []
    if requested.name == "moon.pkg":
        candidates.extend([requested, requested.with_name("moon.pkg.json")])
    elif requested.name == "moon.pkg.json":
        candidates.extend([requested, requested.with_name("moon.pkg")])
    else:
        candidates.append(requested)

    for candidate in candidates:
        if candidate.is_file():
            return candidate.resolve()

    searched = ", ".join(str(p) for p in candidates)
    sys.exit(f"Package file not found for --pkg {pkg_arg}. Tried: {searched}")


def patch_link_native_json(
    moon_pkg: dict[str, Any],
    flags: dict[str, str],
    pkg_path: Path,
    is_entry: bool,
) -> None:
    link = moon_pkg.get("link")
    if link is None:
        link = {}
        moon_pkg["link"] = link
    elif not isinstance(link, dict):
        raise ValueError(f'Expected "link" object in {pkg_path}')

    native = link.get("native")
    if native is None:
        native = {}
    elif not isinstance(native, dict):
        raise ValueError(f'Expected "link.native" object in {pkg_path}')

    if is_entry and "cc-flags" in flags:
        native["cc-flags"] = flags["cc-flags"]

    existing_stub_flags = native.get("stub-cc-flags", "")
    if "stub-cc-flags" in flags:
        native["stub-cc-flags"] = flags["stub-cc-flags"]
    elif existing_stub_flags:
        native["stub-cc-flags"] = f"{existing_stub_flags} {ASAN_COMPILE_FLAGS}"
    else:
        native["stub-cc-flags"] = ASAN_COMPILE_FLAGS

    link["native"] = native


def patch_json_file(pkg_path: Path, flags: dict[str, str], is_entry: bool) -> str:
    text = pkg_path.read_text(encoding="utf-8")
    moon_pkg = json.loads(text)
    if not isinstance(moon_pkg, dict):
        sys.exit(f"Package file is not a JSON object: {pkg_path}")
    patch_link_native_json(moon_pkg, flags, pkg_path, is_entry)
    return json.dumps(moon_pkg, indent=2) + "\n"


def _find_object_block(
    text: str,
    key: str,
    search_start: int = 0,
    search_end: int | None = None,
) -> tuple[int, int] | None:
    key_pattern = rf'(?:{re.escape(key)}|"{re.escape(key)}")'
    haystack = text[search_start:search_end]
    m = re.search(rf"{key_pattern}\s*:\s*\{{", haystack)
    if m is None:
        return None
    start = search_start + m.end()
    depth = 1
    pos = start
    limit = len(text) if search_end is None else search_end
    while pos < limit and depth > 0:
        if text[pos] == "{":
            depth += 1
        elif text[pos] == "}":
            depth -= 1
        pos += 1
    if depth != 0:
        return None
    return (start, pos)


def _find_options_block(text: str) -> tuple[int, int] | None:
    m = re.search(r"\boptions\s*\(", text)
    if m is None:
        return None
    start = m.end()
    depth = 1
    pos = start
    while pos < len(text) and depth > 0:
        if text[pos] == "(":
            depth += 1
        elif text[pos] == ")":
            depth -= 1
        pos += 1
    if depth != 0:
        return None
    return (start, pos)


def _closing_indent(text: str, closing_brace: int) -> str:
    line_start = text.rfind("\n", 0, closing_brace) + 1
    indent = text[line_start:closing_brace]
    return indent if indent.isspace() else ""


def _detect_entry_indent(text: str, content_start: int, content_end: int) -> str:
    m = re.search(r"\n(\s+)\S", text[content_start : content_end - 1])
    return m.group(1) if m else "      "


def _insert_entry_in_container(
    text: str,
    content_start: int,
    container_end: int,
    entry: str,
    entry_indent: str,
) -> str:
    closing_brace = container_end - 1
    block_content = text[content_start:closing_brace]
    has_entries = bool(block_content.strip())
    multiline = "\n" in block_content

    if not has_entries:
        if multiline:
            insertion = f"\n{entry_indent}{entry},\n{_closing_indent(text, closing_brace)}"
        else:
            insertion = f" {entry} "
        return text[:content_start] + insertion + text[closing_brace:]

    last = closing_brace - 1
    while last >= content_start and text[last].isspace():
        last -= 1
    if last < content_start:
        return text

    needs_comma = text[last] != ","
    if multiline:
        separator = "," if needs_comma else ""
        insertion = f"{separator}\n{entry_indent}{entry},\n{_closing_indent(text, closing_brace)}"
    else:
        tail_ws = text[last + 1 : closing_brace]
        separator = ", " if needs_comma else " "
        insertion = f"{separator}{entry}{tail_ws}"
    return text[: last + 1] + insertion + text[closing_brace:]


def _ensure_native_block(text: str) -> str:
    if _find_object_block(text, "native") is not None:
        return text

    options_bounds = _find_options_block(text)
    if options_bounds is not None:
        options_start, options_end = options_bounds
        link_bounds = _find_object_block(text, "link", options_start, options_end)
        if link_bounds is not None:
            content_start, block_end = link_bounds
            entry_indent = _detect_entry_indent(text, content_start, block_end)
            return _insert_entry_in_container(
                text, content_start, block_end, '"native": {}', entry_indent
            )

        entry_indent = _detect_entry_indent(text, options_start, options_end)
        return _insert_entry_in_container(
            text,
            options_start,
            options_end,
            'link: { "native": {} }',
            entry_indent,
        )

    return text + '\noptions(\n  link: {\n    "native": {},\n  },\n)\n'


def _find_string_value_in_native(text: str, key: str) -> str | None:
    bounds = _find_object_block(text, "native")
    if bounds is None:
        return None
    content_start, block_end = bounds
    native_text = text[content_start : block_end - 1]
    pattern = re.compile(rf'(?:{re.escape(key)}|"{re.escape(key)}")\s*:\s*"([^"]*)"')
    m = pattern.search(native_text)
    return m.group(1) if m else None


def _replace_or_insert_in_native(text: str, key: str, value: str) -> str:
    bounds = _find_object_block(text, "native")
    if bounds is None:
        raise ValueError('No "native" block found in moon.pkg')
    content_start, block_end = bounds
    native_text = text[content_start : block_end - 1]

    pattern = re.compile(rf'((?:{re.escape(key)}|"{re.escape(key)}")\s*:\s*)"([^"]*)"')
    if pattern.search(native_text):
        replaced = pattern.sub(rf'\g<1>"{value}"', native_text, count=1)
        return text[:content_start] + replaced + text[block_end - 1 :]

    entry_indent = _detect_entry_indent(text, content_start, block_end)
    return _insert_entry_in_container(
        text, content_start, block_end, f'"{key}": "{value}"', entry_indent
    )


def patch_dsl_file(pkg_path: Path, flags: dict[str, str], is_entry: bool) -> str:
    text = _ensure_native_block(pkg_path.read_text(encoding="utf-8"))
    if is_entry and "cc-flags" in flags:
        text = _replace_or_insert_in_native(text, "cc-flags", flags["cc-flags"])

    if "stub-cc-flags" in flags:
        text = _replace_or_insert_in_native(
            text, "stub-cc-flags", flags["stub-cc-flags"]
        )
    else:
        existing = _find_string_value_in_native(text, "stub-cc-flags")
        new_value = (
            f"{existing} {ASAN_COMPILE_FLAGS}" if existing else ASAN_COMPILE_FLAGS
        )
        text = _replace_or_insert_in_native(text, "stub-cc-flags", new_value)
    return text


def is_dsl_format(pkg_path: Path) -> bool:
    return pkg_path.name == "moon.pkg"


def _is_entry_package(pkg_path: Path) -> bool:
    text = pkg_path.read_text(encoding="utf-8")
    if is_dsl_format(pkg_path):
        if re.search(r'(?:is-main|is_main|"is-main"|"is_main")\s*:\s*true\b', text):
            return True
    else:
        data = json.loads(text)
        if data.get("is-main") or data.get("is_main"):
            return True
    return bool(list(pkg_path.parent.glob("*_test.mbt")))


def main() -> None:
    parser = argparse.ArgumentParser(
        description="Run MoonBit native tests with AddressSanitizer"
    )
    parser.add_argument(
        "--repo-root", required=True, type=Path, help="Project repository root"
    )
    parser.add_argument(
        "--pkg",
        action="append",
        default=[],
        metavar="PKG_FILE",
        help="Relative path to moon.pkg or moon.pkg.json (repeatable).",
    )
    parser.add_argument(
        "--no-disable-mimalloc",
        action="store_true",
        help="Skip disabling mimalloc.",
    )
    args = parser.parse_args()

    repo_root = args.repo_root.resolve()
    if not repo_root.is_dir():
        sys.exit(f"--repo-root is not a directory: {repo_root}")
    if not (repo_root / "moon.mod").is_file() and not (
        repo_root / "moon.mod.json"
    ).is_file():
        print(
            f"Warning: no moon.mod found in {repo_root}.",
            file=sys.stderr,
        )

    pkg_paths: list[Path] = []
    seen: set[Path] = set()
    for pkg_arg in args.pkg:
        pkg_path = resolve_pkg_path(repo_root, pkg_arg)
        if pkg_path not in seen:
            seen.add(pkg_path)
            pkg_paths.append(pkg_path)

    if not pkg_paths:
        sys.exit("No --pkg arguments provided.")

    cc_path, flags = get_flags()
    detect_leaks = flags.pop("detect_leaks", "1")
    print(f"Platform: {platform.system()}")
    print(f"ASan compiler: {cc_path}")
    print(f"ASan compile flags: {flags['cc-flags']}")
    print(f"Leak detection: {'enabled' if detect_leaks == '1' else 'disabled'}")

    snapshots = {p: p.read_text(encoding="utf-8") for p in pkg_paths}
    mimalloc_backup = None if args.no_disable_mimalloc else disable_mimalloc(cc_path)

    env = os.environ.copy()
    if platform.system() == "Darwin":
        env["MOON_CC"] = cc_path
        env["MOON_AR"] = "/usr/bin/ar"
    env["ASAN_OPTIONS"] = f"detect_leaks={detect_leaks}:fast_unwind_on_malloc=0"
    lsan_suppressions = repo_root / ".lsan-suppressions"
    if lsan_suppressions.exists():
        env["LSAN_OPTIONS"] = f"suppressions={lsan_suppressions}"

    try:
        for pkg_path in pkg_paths:
            is_entry = _is_entry_package(pkg_path)
            patched = (
                patch_dsl_file(pkg_path, flags, is_entry)
                if is_dsl_format(pkg_path)
                else patch_json_file(pkg_path, flags, is_entry)
            )
            pkg_path.write_text(patched, encoding="utf-8")
            print(f"Patched: {display_path(pkg_path, repo_root)}")

        result = subprocess.run(
            ["moon", "test", "--target", "native", "-v"],
            cwd=repo_root,
            env=env,
        )
        sys.exit(result.returncode)
    finally:
        for pkg_path, original in snapshots.items():
            pkg_path.write_text(original, encoding="utf-8")
            print(f"Restored: {display_path(pkg_path, repo_root)}")
        if mimalloc_backup is not None:
            moonbitrun_path, original_bytes = mimalloc_backup
            moonbitrun_path.write_bytes(original_bytes)
            print(f"Restored mimalloc: {moonbitrun_path}")


if __name__ == "__main__":
    main()
