"""PEP 484 / PEP 604 `.pyi` type stub and Python package wrapper generator."""

from __future__ import annotations

import keyword
import re

from .mbti_parser import MbtiEnum, MbtiFunc, MbtiPackage, MbtiStruct, MbtType

_PRIM_TO_PY: dict[str, str] = {
    "Unit": "None",
    "Bool": "bool",
    "Int": "int",
    "Int64": "int",
    "UInt": "int",
    "UInt64": "int",
    "Float": "float",
    "Double": "float",
    "String": "str",
    "Bytes": "bytes",
}


def _safe_ident(name: str) -> str:
    return f"{name}_" if keyword.iskeyword(name) else name


def mbt_type_to_pyi(ty: MbtType, self_name: str | None = None) -> str:
    """Translate a MoonBit `MbtType` into a PEP 604 Python type annotation string."""
    if ty.kind == "prim":
        return _PRIM_TO_PY.get(ty.name, "Any")
    if ty.kind == "self":
        return self_name or "Self"
    if ty.kind == "option":
        inner = mbt_type_to_pyi(ty.args[0], self_name)
        return f"{inner} | None"
    if ty.kind == "array" or ty.kind == "fixed_array":
        inner = mbt_type_to_pyi(ty.args[0], self_name)
        return f"list[{inner}]"
    if ty.kind == "map":
        k = mbt_type_to_pyi(ty.args[0], self_name)
        v = mbt_type_to_pyi(ty.args[1], self_name)
        return f"dict[{k}, {v}]"
    if ty.kind == "tuple":
        items = ", ".join(mbt_type_to_pyi(x, self_name) for x in ty.args)
        return f"tuple[{items}]"
    if ty.kind == "named":
        if ty.name == "PyObject":
            return "Any"
        if ty.name == "DLTensor":
            return "SupportsDLPack"
        return ty.name
    return "Any"


def _format_docstring(doc: str, indent: str) -> list[str]:
    cleaned_lines: list[str] = []
    in_mbt_fence = False
    for line in doc.splitlines():
        if line.strip().startswith("```mbt"):
            in_mbt_fence = True
            continue
        if in_mbt_fence and line.strip().startswith("```"):
            in_mbt_fence = False
            continue
        if not in_mbt_fence:
            cleaned_lines.append(line)
    cleaned = "\n".join(cleaned_lines).strip()
    if not cleaned:
        return []
    escaped = cleaned.replace('"""', '\\"\\"\\"')
    if "\n" not in escaped:
        return [f'{indent}"""{escaped}"""']
    out = [f'{indent}"""']
    for line in escaped.splitlines():
        out.append(f"{indent}{line}".rstrip())
    out.append(f'{indent}"""')
    return out


def _render_func_stub(fn: MbtiFunc, indent: str = "", self_name: str | None = None) -> list[str]:
    args_parts: list[str] = []
    is_method = self_name is not None
    has_self = bool(fn.params and fn.params[0].ty.kind == "self")

    if is_method and has_self:
        args_parts.append("self")
        iter_params = fn.params[1:]
    elif is_method and fn.name == "__init__":
        args_parts.append("self")
        iter_params = fn.params
    else:
        iter_params = fn.params

    for p in iter_params:
        ann = mbt_type_to_pyi(p.ty, self_name)
        pname = _safe_ident(p.name)
        if p.is_optional:
            args_parts.append(f"{pname}: {ann} | None = ...")
        else:
            args_parts.append(f"{pname}: {ann}")

    ret_ann = (
        "None"
        if (is_method and fn.name == "__init__")
        else mbt_type_to_pyi(fn.return_type, self_name)
    )

    lines: list[str] = []
    if is_method and not has_self and fn.name != "__init__":
        lines.append(f"{indent}@staticmethod")

    sig = f"{indent}def {_safe_ident(fn.name)}({', '.join(args_parts)}) -> {ret_ann}:"
    doc_lines = _format_docstring(fn.doc, indent + "    ")
    if doc_lines:
        lines.append(sig)
        lines.extend(doc_lines)
    else:
        lines.append(f"{sig} ...")
    return lines


def _render_struct_stub(st: MbtiStruct) -> list[str]:
    lines = [f"class {st.name}:"]
    body: list[str] = []
    body.extend(_format_docstring(st.doc, "    "))

    for m in st.methods:
        if m.is_generic:
            continue
        if m.name == "new" and m.return_type.kind == "self":
            init_fn = MbtiFunc(
                name="__init__",
                owner_type=st.name,
                params=m.params,
                return_type=MbtType(kind="prim", name="Unit"),
                raises=m.raises,
                doc=m.doc,
            )
            body.extend(_render_func_stub(init_fn, indent="    ", self_name=st.name))
            continue
        if m.name in ("length", "len") and len(m.params) == 1 and m.params[0].ty.kind == "self":
            len_fn = MbtiFunc(
                name="__len__",
                owner_type=st.name,
                params=m.params,
                return_type=m.return_type,
                doc=m.doc,
            )
            body.extend(_render_func_stub(len_fn, indent="    ", self_name=st.name))
        body.extend(_render_func_stub(m, indent="    ", self_name=st.name))

    if st.has_eq:
        body.append("    def __eq__(self, other: object) -> bool: ...")
    if st.has_compare:
        body.append("    def __lt__(self, other: " + st.name + ") -> bool: ...")
        body.append("    def __le__(self, other: " + st.name + ") -> bool: ...")
        body.append("    def __gt__(self, other: " + st.name + ") -> bool: ...")
        body.append("    def __ge__(self, other: " + st.name + ") -> bool: ...")

    if not body:
        body.append("    ...")
    lines.extend(body)
    return lines


def _render_enum_stub(en: MbtiEnum) -> list[str]:
    lines = [f"class {en.name}:"]
    doc_lines = _format_docstring(en.doc, "    ")
    lines.extend(doc_lines)
    for v in en.variants:
        lines.append(f"    class {v.name}({en.name}):")
        match_names = ", ".join(f'"{f.name}"' for f in v.fields)
        if len(v.fields) == 1:
            match_names += ","
        lines.append(f"        __match_args__ = ({match_names})")
        for f in v.fields:
            f_ann = mbt_type_to_pyi(f.ty, en.name)
            lines.append(f"        {_safe_ident(f.name)}: {f_ann}")
        init_args = ["self"] + [
            f"{_safe_ident(f.name)}: {mbt_type_to_pyi(f.ty, en.name)}" for f in v.fields
        ]
        lines.append(f"        def __init__({', '.join(init_args)}) -> None: ...")
        lines.append("        def __eq__(self, other: object) -> bool: ...")
    if not en.variants and not doc_lines:
        lines.append("    ...")
    return lines


def generate_pyi_stub(pkg: MbtiPackage, mode: str = "auto") -> str:
    """Render a complete PEP 484 / PEP 604 `.pyi` stub file for `pkg`."""
    header = ["# Auto-generated by pylune from MoonBit `pkg.generated.mbti`."]

    if mode == "manual":
        return "\n".join(
            [
                *header,
                "from typing import Any",
                "",
                "def __getattr__(name: str) -> Any: ...",
                "",
            ]
        )

    body_lines: list[str] = []

    for err in pkg.errors.values():
        body_lines.append("")
        doc_lines = _format_docstring(err.doc, "    ")
        if doc_lines:
            body_lines.append(f"class {err.name}(RuntimeError):")
            body_lines.extend(doc_lines)
        else:
            body_lines.append(f"class {err.name}(RuntimeError): ...")

    for st in pkg.structs.values():
        if not st.is_generic:
            body_lines.append("")
            body_lines.extend(_render_struct_stub(st))

    for en in pkg.enums.values():
        if not en.is_generic:
            body_lines.append("")
            body_lines.extend(_render_enum_stub(en))

    for fn in pkg.functions:
        if fn.is_generic or fn.name.startswith("pylune_"):
            continue
        body_lines.append("")
        body_lines.extend(_render_func_stub(fn))

    rendered_body = "\n".join(body_lines)
    needs_dlpack = "SupportsDLPack" in rendered_body
    needs_any = needs_dlpack or re.search(r"\bAny\b", rendered_body) is not None

    typing_imports: list[str] = []
    if needs_any:
        typing_imports.append("Any")
    if needs_dlpack:
        typing_imports.append("Protocol")

    lines = list(header)
    if typing_imports:
        lines.append(f"from typing import {', '.join(typing_imports)}")
    if needs_dlpack:
        lines.extend(
            [
                "",
                "class SupportsDLPack(Protocol):",
                "    def __dlpack__(self, *args: Any, **kwargs: Any) -> Any: ...",
                "    def __dlpack_device__(self) -> tuple[int, int]: ...",
            ]
        )

    lines.extend(body_lines)
    lines.append("")
    return "\n".join(lines)


def generate_package_init_py(
    native_mod_name: str,
    description: str = "",
    pkg: MbtiPackage | None = None,
    mode: str = "auto",
) -> str:
    """Generate `<module>/__init__.py` re-exporting symbols from `._<module>`."""
    doc_header = f'"""{description}"""\n\n' if description else ""
    lines = [
        f"{doc_header}# Auto-generated by pylune.",
        f"from . import {native_mod_name} as _native",
        "",
        "__all__ = [name for name in dir(_native) if not name.startswith('_')]",
        "globals().update({name: getattr(_native, name) for name in __all__})",
    ]
    if mode == "auto" and pkg is not None and pkg.errors:
        for fn in pkg.functions:
            if fn.is_generic or fn.name.startswith("pylune_") or not fn.raises:
                continue
            err_short = fn.raises.split(".")[-1]
            if err_short in pkg.errors:
                fname = _safe_ident(fn.name)
                lines.extend(
                    [
                        "",
                        "",
                        f"def {fname}(*args):",
                        "    try:",
                        f"        return _native.{fname}(*args)",
                        "    except RuntimeError as _exc:",
                        f"        raise _native.{err_short}(str(_exc)) from None",
                    ]
                )
    lines.append("")
    return "\n".join(lines)
