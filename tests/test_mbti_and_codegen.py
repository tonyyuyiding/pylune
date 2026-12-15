"""Unit tests for `.mbti` parser edge cases, `.pyi` stubgen, Track B codegen, and config."""

from __future__ import annotations

import ast
import struct
from pathlib import Path

import pytest

from pylune_cli.codegen import generate_c_pyinit_shim, generate_track_b_bridge
from pylune_cli.config import load_project_config
from pylune_cli.errors import BuildError, CodegenError, ConfigError
from pylune_cli.linker import _read_pe_exported_symbols, verify_exported_symbols
from pylune_cli.mbti_parser import parse_mbt_type, parse_mbti_file
from pylune_cli.stubgen import generate_package_init_py, generate_pyi_stub

REPO_ROOT = Path(__file__).resolve().parent.parent


def test_nested_generic_type_parsing() -> None:
    ty = parse_mbt_type("Array[(Int32, String)]?")
    assert ty.kind == "option"
    assert ty.args[0].kind == "array"
    assert ty.args[0].args[0].kind == "tuple"
    assert ty.args[0].args[0].args[0].name == "Int"
    assert ty.args[0].args[0].args[1].name == "String"

    map_ty = parse_mbt_type("Map[String, FixedArray[Double]]")
    assert map_ty.kind == "map"
    assert map_ty.args[1].kind == "fixed_array"


def test_keyword_escaping_and_skipping_unsupported_signatures_in_stubs(
    tmp_path: Path,
) -> None:
    mbti_src = """// Generated using `moon info`
package "demo/edge"

pub fn select(from~ : Int32, class~ : String) -> Bool
pub fn[T] identity(T) -> T
pub fn apply((Int32) -> Int32, Int32) -> Int32
pub fn may_fail(Int32) -> Int32 raise?
"""
    mbti_path = tmp_path / "pkg.generated.mbti"
    mbti_path.write_text(mbti_src, encoding="utf-8")
    pkg = parse_mbti_file(mbti_path)

    fn_names = [f.name for f in pkg.functions]
    assert "select" in fn_names
    assert "apply" not in fn_names
    assert "may_fail" not in fn_names

    pyi = generate_pyi_stub(pkg, mode="auto")
    ast.parse(pyi)
    assert "def select(from_: int, class_: str) -> bool: ..." in pyi
    assert "def identity(" not in pyi


@pytest.mark.parametrize(
    "mbti_snippet",
    [
        'package "demo/bad"\npub(all) enum Triple {\n  Tri(Int32, Int32, Int32)\n}\n',
        'package "demo/bad"\npub fn f(a? : Int32, b? : Int32) -> Int32\n',
    ],
    ids=["oversized-adt-variant", "multiple-optional-params"],
)
def test_codegen_rejects_unsupported_track_b_constructs(
    tmp_path: Path, mbti_snippet: str
) -> None:
    cfg = load_project_config(REPO_ROOT / "examples" / "01_hello_math")
    mbti_path = tmp_path / "bad.mbti"
    mbti_path.write_text(mbti_snippet, encoding="utf-8")
    with pytest.raises(CodegenError):
        generate_track_b_bridge(cfg, parse_mbti_file(mbti_path))


def test_real_examples_mbti_codegen_and_c_shim_invariants() -> None:
    hm_dir = REPO_ROOT / "examples" / "01_hello_math"
    hm_cfg = load_project_config(hm_dir)
    hm_pkg = parse_mbti_file(hm_dir / "pkg.generated.mbti", pkg_dir=hm_dir)

    hm_pyi = generate_pyi_stub(hm_pkg, mode="auto")
    ast.parse(hm_pyi)
    assert "def __init__(self, x: float, y: float) -> None:" in hm_pyi
    assert "def dot(self, other: Vec2) -> float:" in hm_pyi
    assert "SupportsDLPack" not in hm_pyi

    hm_init = generate_package_init_py("_hello_math", "demo", pkg=hm_pkg, mode="auto")
    ast.parse(hm_init)
    assert "raise _native.MathError(str(_exc)) from None" in hm_init

    moon_pkg, bridge_mbt = generate_track_b_bridge(hm_cfg, hm_pkg)
    assert '"moonbitlang/core/debug"' in moon_pkg
    assert "cell_cls_Vec2" in bridge_mbt

    c_shim = generate_c_pyinit_shim(hm_cfg)
    assert "PyInit__hello_math" in c_shim
    assert "<Python.h>" not in c_shim

    dl_dir = REPO_ROOT / "examples" / "03_numpy_dlpack"
    dl_pyi = generate_pyi_stub(
        parse_mbti_file(dl_dir / "pkg.generated.mbti", pkg_dir=dl_dir),
        mode="auto",
    )
    ast.parse(dl_pyi)
    assert "class SupportsDLPack(Protocol):" in dl_pyi


@pytest.mark.parametrize(
    ("example_rel", "expected_mode"),
    [
        ("examples/01_hello_math", "auto"),
        ("examples/02_stateful_class", "manual"),
        ("examples/03_numpy_dlpack", "auto"),
    ],
)
def test_config_mode_detection(example_rel: str, expected_mode: str) -> None:
    assert load_project_config(REPO_ROOT / example_rel).mode == expected_mode


def test_config_errors_on_empty_directory(tmp_path: Path) -> None:
    with pytest.raises(ConfigError):
        load_project_config(tmp_path)


def test_pe_export_table_parser_for_windows_pyd(tmp_path: Path) -> None:
    # Build a minimal valid 64-bit PE32+ image with 1 section (.edata at RVA 0x1000, file 0x200)
    buf = bytearray(0x300)
    buf[0:2] = b"MZ"
    struct.pack_into("<I", buf, 0x3C, 0x80)  # e_lfanew
    buf[0x80:0x84] = b"PE\x00\x00"
    opt_size = 240
    struct.pack_into("<HHIIIHH", buf, 0x84, 0x8664, 1, 0, 0, 0, opt_size, 0x2022)
    opt_off = 0x98
    struct.pack_into("<H", buf, opt_off, 0x20B)  # PE32+
    struct.pack_into(
        "<II", buf, opt_off + 112, 0x1000, 0x80
    )  # Export Directory RVA & size

    sec_off = opt_off + opt_size
    buf[sec_off : sec_off + 6] = b".edata"
    struct.pack_into("<IIII", buf, sec_off + 8, 0x100, 0x1000, 0x100, 0x200)

    # IMAGE_EXPORT_DIRECTORY at file offset 0x200 (RVA 0x1000): 1 named export
    struct.pack_into("<I", buf, 0x200 + 24, 1)  # NumberOfNames = 1
    struct.pack_into("<I", buf, 0x200 + 32, 0x1040)  # AddressOfNames RVA
    struct.pack_into("<I", buf, 0x240, 0x1050)  # Name[0] RVA
    sym = b"PyInit__hello_math\x00"
    buf[0x250 : 0x250 + len(sym)] = sym

    pyd = tmp_path / "_hello_math.pyd"
    pyd.write_bytes(bytes(buf))
    assert _read_pe_exported_symbols(pyd) == ["PyInit__hello_math"]
    assert verify_exported_symbols(pyd, "PyInit__hello_math", system="Windows") == [
        "PyInit__hello_math"
    ]
    with pytest.raises(BuildError):
        verify_exported_symbols(pyd, "PyInit__other", system="Windows")

    bad = tmp_path / "not_pe.pyd"
    bad.write_bytes(b"NOT_A_PE_BINARY")
    with pytest.raises(BuildError):
        _read_pe_exported_symbols(bad)
