"""Tests for PEP 427/517 wheel & sdist packaging, RECORD hashes, and `pylune init` templates."""

from __future__ import annotations

import base64
import hashlib
import importlib
import sys
import tarfile
import zipfile
from pathlib import Path

import pytest

from pylune_cli.cli import main as cli_main
from pylune_cli.config import load_project_config
from pylune_cli.wheel import build_sdist_artifact, build_wheel_artifact

REPO_ROOT = Path(__file__).resolve().parent.parent


def test_wheel_record_sha256_and_sdist_contents(tmp_path: Path) -> None:
    cfg = load_project_config(REPO_ROOT / "examples" / "01_hello_math")
    whl_path = build_wheel_artifact(cfg, tmp_path, release=True)
    assert "-cp310-abi3-" in whl_path.name

    with zipfile.ZipFile(whl_path) as zf:
        names = set(zf.namelist())
        assert "hello_math/__init__.py" in names
        assert "hello_math/__init__.pyi" in names
        assert "hello_math/py.typed" in names
        assert any(n.startswith("hello_math/_hello_math.") for n in names)

        record_name = "hello_math-0.1.0.dist-info/RECORD"
        assert record_name in names
        for line in zf.read(record_name).decode("utf-8").splitlines():
            arcname, digest_col, size_col = line.split(",")
            if arcname == record_name:
                assert (digest_col, size_col) == ("", "")
                continue
            payload = zf.read(arcname)
            expected_b64 = (
                base64.urlsafe_b64encode(hashlib.sha256(payload).digest())
                .rstrip(b"=")
                .decode("ascii")
            )
            assert digest_col == f"sha256={expected_b64}"
            assert int(size_col) == len(payload)

    sdist_path = build_sdist_artifact(cfg, tmp_path)
    with tarfile.open(sdist_path, "r:gz") as tf:
        members = set(tf.getnames())
        assert "hello_math-0.1.0/PKG-INFO" in members
        assert "hello_math-0.1.0/pyproject.toml" in members
        assert "hello_math-0.1.0/math_ops.mbt" in members
        assert not any("/_build/" in m for m in members)


@pytest.mark.parametrize(
    ("mode", "mod_name"),
    [("auto", "init_auto_ext"), ("manual", "init_manual_ext")],
)
def test_cli_init_auto_and_manual_roundtrip(
    tmp_path: Path, mode: str, mod_name: str
) -> None:
    proj_dir = tmp_path / mod_name
    assert cli_main(["init", str(proj_dir), "--mode", mode, "--user", "demo"]) == 0

    (proj_dir / "moon.work").write_text(
        f'members = [\n  ".",\n  "{REPO_ROOT.as_posix()}",\n]\n',
        encoding="utf-8",
    )
    assert cli_main(["develop", "-C", str(proj_dir), "--dest", str(tmp_path)]) == 0

    sys.path.insert(0, str(tmp_path))
    try:
        mod = importlib.import_module(mod_name)
        assert mod.add(19, 23) == 42
    finally:
        if str(tmp_path) in sys.path:
            sys.path.remove(str(tmp_path))
        sys.modules.pop(mod_name, None)
        sys.modules.pop(f"{mod_name}._{mod_name}", None)
