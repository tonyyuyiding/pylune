"""Parser for MoonBit `pkg.generated.mbti` public interfaces and `.mbt` docstrings."""

from __future__ import annotations

import re
from dataclasses import dataclass, field
from pathlib import Path

from .errors import MbtiParseError


@dataclass(frozen=True, slots=True)
class MbtType:
    """Structured representation of a MoonBit type expression in `.mbti`."""

    kind: str  # "prim" | "option" | "array" | "fixed_array" | "map" | "tuple" | "named" | "self"
    name: str = ""
    args: tuple[MbtType, ...] = ()


@dataclass(frozen=True, slots=True)
class MbtiParam:
    """Function or constructor parameter in a MoonBit signature."""

    name: str
    ty: MbtType
    is_optional: bool = False
    is_labeled: bool = False


@dataclass(frozen=True, slots=True)
class MbtiFunc:
    """Top-level public function or type method."""

    name: str
    owner_type: str | None
    params: tuple[MbtiParam, ...]
    return_type: MbtType
    raises: str | None = None
    doc: str = ""
    is_generic: bool = False


@dataclass(frozen=True, slots=True)
class MbtiVariantField:
    """Single payload field of an `enum` or `suberror` constructor."""

    name: str
    ty: MbtType
    is_labeled: bool = False


@dataclass(frozen=True, slots=True)
class MbtiVariant:
    """Variant constructor inside a MoonBit `enum` or `suberror`."""

    name: str
    fields: tuple[MbtiVariantField, ...]


@dataclass(slots=True)
class MbtiStruct:
    """Public MoonBit `struct` or opaque `type` declaration and its attached methods."""

    name: str
    is_generic: bool = False
    has_eq: bool = False
    has_compare: bool = False
    has_show: bool = False
    has_debug: bool = False
    has_hash: bool = False
    doc: str = ""
    methods: list[MbtiFunc] = field(default_factory=list)


@dataclass(slots=True)
class MbtiEnum:
    """Public MoonBit `pub(all) enum` ADT declaration."""

    name: str
    is_generic: bool = False
    variants: list[MbtiVariant] = field(default_factory=list)
    doc: str = ""


@dataclass(slots=True)
class MbtiError:
    """Public MoonBit `suberror` declaration."""

    name: str
    variants: list[MbtiVariant] = field(default_factory=list)
    doc: str = ""


@dataclass(slots=True)
class MbtiPackage:
    """Complete parsed public surface of a MoonBit package."""

    package_name: str
    functions: list[MbtiFunc] = field(default_factory=list)
    structs: dict[str, MbtiStruct] = field(default_factory=dict)
    enums: dict[str, MbtiEnum] = field(default_factory=dict)
    errors: dict[str, MbtiError] = field(default_factory=dict)


_PRIMITIVE_TYPES = frozenset(
    {
        "Unit",
        "Bool",
        "Int",
        "Int32",
        "Int64",
        "UInt",
        "UInt32",
        "UInt64",
        "Float",
        "Double",
        "String",
        "Bytes",
    }
)


def split_top_level(text: str, sep: str = ",") -> list[str]:
    """Split `text` by `sep`, respecting nested `[]`, `()`, and `{}`."""
    parts: list[str] = []
    depth = 0
    start = 0
    i = 0
    while i < len(text):
        ch = text[i]
        if ch in "([{":
            depth += 1
        elif ch in ")]}":
            depth -= 1
        elif depth == 0 and text.startswith(sep, i):
            part = text[start:i].strip()
            if part:
                parts.append(part)
            start = i + len(sep)
            i = start
            continue
        i += 1
    tail = text[start:].strip()
    if tail:
        parts.append(tail)
    return parts


def parse_mbt_type(raw: str) -> MbtType:
    """Parse a MoonBit type expression from `.mbti` into an `MbtType`."""
    s = raw.strip()
    if not s:
        raise MbtiParseError("Empty type expression in .mbti")

    if s.endswith("?"):
        inner = s[:-1].strip()
        return MbtType(kind="option", args=(parse_mbt_type(inner),))

    if s == "Self" or s.startswith("Self["):
        return MbtType(kind="self", name="Self")

    if s.startswith("(") and s.endswith(")"):
        inner_items = split_top_level(s[1:-1], ",")
        if len(inner_items) == 1:
            return parse_mbt_type(inner_items[0])
        return MbtType(kind="tuple", args=tuple(parse_mbt_type(x) for x in inner_items))

    bracket_idx = s.find("[")
    if bracket_idx != -1 and s.endswith("]"):
        head = s[:bracket_idx].strip()
        type_args = tuple(parse_mbt_type(x) for x in split_top_level(s[bracket_idx + 1 : -1], ","))
        if head in ("Option", "@builtin.Option"):
            return MbtType(kind="option", args=type_args)
        if head in ("Array", "@builtin.Array"):
            return MbtType(kind="array", args=type_args)
        if head in ("FixedArray", "@builtin.FixedArray"):
            return MbtType(kind="fixed_array", args=type_args)
        if head in ("Map", "@builtin.Map"):
            return MbtType(kind="map", args=type_args)
        return MbtType(kind="named", name=head, args=type_args)

    if s in _PRIMITIVE_TYPES:
        norm = "Int" if s == "Int32" else ("UInt" if s == "UInt32" else s)
        return MbtType(kind="prim", name=norm)

    short = s.split(".")[-1]
    if short in ("PyObject", "DLTensor"):
        return MbtType(kind="named", name=short)

    return MbtType(kind="named", name=short)


@dataclass(slots=True)
class _SourceMetadata:
    docs: dict[str, str] = field(default_factory=dict)
    param_names: dict[str, list[str]] = field(default_factory=dict)


_DOC_DECL_RE = re.compile(
    r"^\s*pub(?:\([a-z]+\))?\s+(?:fn(?:\[[^\]]*\])?\s+(?:([A-Z][A-Za-z0-9_]*)::)?([a-z_][A-Za-z0-9_]*)"
    r"|(?:struct|enum|type|suberror)\s+([A-Z][A-Za-z0-9_]*))"
)
_SRC_PARAM_RE = re.compile(r"^\s*(?:mut\s+)?([a-z_][A-Za-z0-9_]*)\s*[~?]?\s*:")


def _extract_source_metadata(pkg_dir: Path) -> _SourceMetadata:
    """Scan `.mbt` source files to recover `///` docstrings and parameter names."""
    meta = _SourceMetadata()
    for mbt_path in sorted(pkg_dir.glob("*.mbt")):
        if mbt_path.name.endswith(("_test.mbt", "_wbtest.mbt")):
            continue
        lines = mbt_path.read_text(encoding="utf-8").splitlines()
        doc_buf: list[str] = []
        i = 0
        while i < len(lines):
            stripped = lines[i].strip()
            if stripped == "///|":
                doc_buf.clear()
                i += 1
                continue
            if stripped.startswith("///"):
                content = stripped[3:]
                if content.startswith(" "):
                    content = content[1:]
                doc_buf.append(content)
                i += 1
                continue
            if stripped.startswith("#"):
                i += 1
                continue

            m = _DOC_DECL_RE.match(lines[i])
            if m:
                owner, fn_name, type_name = m.group(1), m.group(2), m.group(3)
                key = f"{owner}::{fn_name}" if owner else (fn_name or type_name or "")
                if key and doc_buf:
                    meta.docs[key] = "\n".join(doc_buf).strip()
                if fn_name:
                    sig_chunk = lines[i]
                    j = i
                    while ")" not in sig_chunk and j + 1 < len(lines):
                        j += 1
                        sig_chunk += " " + lines[j]
                    p_open = sig_chunk.find("(")
                    p_close = sig_chunk.find(")", p_open + 1) if p_open != -1 else -1
                    if p_open != -1 and p_close != -1:
                        raw_params = split_top_level(sig_chunk[p_open + 1 : p_close], ",")
                        names: list[str] = []
                        for rp in raw_params:
                            pm = _SRC_PARAM_RE.match(rp)
                            names.append(pm.group(1) if pm else "")
                        meta.param_names[key] = names
            doc_buf.clear()
            i += 1
    return meta


_FN_LINE_RE = re.compile(
    r"^pub\s+fn(\[[^\]]+\])?\s+(?:([A-Z][A-Za-z0-9_]*)::)?([a-z_][A-Za-z0-9_]*)\((.*)\)\s*->\s*(.+)$"
)
_IMPL_RE = re.compile(r"^pub\s+impl\s+([A-Za-z0-9_.]+)\s+for\s+([A-Z][A-Za-z0-9_]*)$")


def _parse_fn_line(line: str, meta: _SourceMetadata) -> MbtiFunc | None:
    m = _FN_LINE_RE.match(line)
    if not m:
        return None
    generics, owner, fn_name, raw_params_str, ret_and_raise = (
        m.group(1),
        m.group(2),
        m.group(3),
        m.group(4),
        m.group(5).strip(),
    )
    if "->" in raw_params_str:
        # Higher-order callback signatures are Track A territory; skip in Track B auto-export
        return None

    raises: str | None = None
    if " raise " in ret_and_raise:
        ret_part, raise_part = ret_and_raise.split(" raise ", 1)
        raises = raise_part.strip()
    elif ret_and_raise.endswith(" raise"):
        ret_part = ret_and_raise[: -len(" raise")].strip()
        raises = "Error"
    elif ret_and_raise.endswith(" raise?"):
        return None
    else:
        ret_part = ret_and_raise

    key = f"{owner}::{fn_name}" if owner else fn_name
    src_names = meta.param_names.get(key, [])

    params: list[MbtiParam] = []
    for idx, tok in enumerate(split_top_level(raw_params_str, ",")):
        is_opt = False
        is_lbl = False
        if ":" in tok:
            lhs, rhs = tok.split(":", 1)
            lhs = lhs.strip()
            if lhs.endswith("?"):
                pname = lhs[:-1].strip()
                is_opt = True
            elif lhs.endswith("~"):
                pname = lhs[:-1].strip()
                is_lbl = True
            else:
                pname = lhs
            pty = parse_mbt_type(rhs)
        else:
            pty = parse_mbt_type(tok)
            if idx == 0 and owner is not None and pty.kind == "self":
                pname = "self"
            elif idx < len(src_names) and src_names[idx] and src_names[idx] != "self":
                pname = src_names[idx]
            else:
                arg_num = idx if (not params or params[0].ty.kind != "self") else idx - 1
                pname = f"arg{arg_num}"
        params.append(MbtiParam(name=pname, ty=pty, is_optional=is_opt, is_labeled=is_lbl))

    return MbtiFunc(
        name=fn_name,
        owner_type=owner,
        params=tuple(params),
        return_type=parse_mbt_type(ret_part),
        raises=raises,
        doc=meta.docs.get(key, ""),
        is_generic=bool(generics),
    )


def _parse_variants(block_lines: list[str]) -> list[MbtiVariant]:
    variants: list[MbtiVariant] = []
    for raw_line in block_lines:
        s = raw_line.strip()
        if not s or s.startswith("//"):
            continue
        paren = s.find("(")
        if paren == -1:
            variants.append(MbtiVariant(name=s, fields=()))
            continue
        if not s.endswith(")"):
            continue
        vname = s[:paren].strip()
        fields: list[MbtiVariantField] = []
        for idx, ftok in enumerate(split_top_level(s[paren + 1 : -1], ",")):
            if ":" in ftok:
                flhs, frhs = ftok.split(":", 1)
                fname = flhs.strip().rstrip("~").strip()
                fields.append(
                    MbtiVariantField(name=fname, ty=parse_mbt_type(frhs), is_labeled=True)
                )
            else:
                fields.append(
                    MbtiVariantField(name=f"_{idx}", ty=parse_mbt_type(ftok), is_labeled=False)
                )
        variants.append(MbtiVariant(name=vname, fields=tuple(fields)))
    return variants


def parse_mbti_file(mbti_path: Path, pkg_dir: Path | None = None) -> MbtiPackage:
    """Parse a MoonBit `pkg.generated.mbti` file into an `MbtiPackage`."""
    if not mbti_path.is_file():
        raise MbtiParseError(f"Interface file not found: {mbti_path}")

    meta = _extract_source_metadata(pkg_dir) if pkg_dir is not None else _SourceMetadata()
    lines = mbti_path.read_text(encoding="utf-8").splitlines()

    pkg_name = ""
    for line in lines:
        if line.startswith("package "):
            pkg_name = line.split('"')[1]
            break

    result = MbtiPackage(package_name=pkg_name)
    pending_derives: set[str] = set()

    i = 0
    while i < len(lines):
        s = lines[i].strip()
        if not s or s.startswith("//"):
            i += 1
            continue

        if s.startswith("#derive(") and s.endswith(")"):
            for d in s[len("#derive(") : -1].split(","):
                pending_derives.add(d.strip().split(".")[-1])
            i += 1
            continue

        if s.startswith("#"):
            i += 1
            continue

        # Block declarations: suberror, enum, struct
        suberr_m = re.match(r"^pub(?:\([a-z]+\))?\s+suberror\s+([A-Z][A-Za-z0-9_]*)\s*\{$", s)
        if suberr_m:
            ename = suberr_m.group(1)
            body: list[str] = []
            i += 1
            while i < len(lines) and lines[i].strip() != "}":
                body.append(lines[i])
                i += 1
            result.errors[ename] = MbtiError(
                name=ename,
                variants=_parse_variants(body),
                doc=meta.docs.get(ename, ""),
            )
            pending_derives.clear()
            i += 1
            continue

        enum_m = re.match(r"^pub\(all\)\s+enum\s+([A-Z][A-Za-z0-9_]*)(\[[^\]]+\])?\s*\{$", s)
        if enum_m:
            ename, egen = enum_m.group(1), bool(enum_m.group(2))
            body = []
            i += 1
            while i < len(lines) and lines[i].strip() != "}":
                body.append(lines[i])
                i += 1
            result.enums[ename] = MbtiEnum(
                name=ename,
                is_generic=egen,
                variants=_parse_variants(body),
                doc=meta.docs.get(ename, ""),
            )
            pending_derives.clear()
            i += 1
            continue

        struct_m = re.match(
            r"^pub(?:\([a-z]+\))?\s+struct\s+([A-Z][A-Za-z0-9_]*)(\[[^\]]+\])?\s*\{$", s
        )
        type_m = re.match(r"^pub\s+type\s+([A-Z][A-Za-z0-9_]*)(\[[^\]]+\])?$", s)
        if struct_m or type_m:
            if struct_m:
                sname, sgen = struct_m.group(1), bool(struct_m.group(2))
                i += 1
                while i < len(lines) and lines[i].strip() != "}":
                    i += 1
            else:
                assert type_m is not None
                sname, sgen = type_m.group(1), bool(type_m.group(2))
            st = result.structs.setdefault(
                sname,
                MbtiStruct(
                    name=sname,
                    is_generic=sgen,
                    doc=meta.docs.get(sname, ""),
                ),
            )
            if "Eq" in pending_derives:
                st.has_eq = True
            if "Compare" in pending_derives:
                st.has_compare = True
            if "Show" in pending_derives:
                st.has_show = True
            if "Debug" in pending_derives:
                st.has_debug = True
            if "Hash" in pending_derives:
                st.has_hash = True
            pending_derives.clear()
            i += 1
            continue

        impl_m = _IMPL_RE.match(s)
        if impl_m:
            trait_short = impl_m.group(1).split(".")[-1]
            target_type = impl_m.group(2)
            if target_type in result.structs:
                st = result.structs[target_type]
                if trait_short == "Eq":
                    st.has_eq = True
                elif trait_short == "Compare":
                    st.has_compare = True
                elif trait_short == "Show":
                    st.has_show = True
                elif trait_short == "Debug":
                    st.has_debug = True
                elif trait_short == "Hash":
                    st.has_hash = True
            i += 1
            continue

        if s.startswith("pub fn"):
            fn_item = _parse_fn_line(s, meta)
            if fn_item is not None:
                if fn_item.owner_type is None:
                    result.functions.append(fn_item)
                elif fn_item.owner_type in result.structs:
                    result.structs[fn_item.owner_type].methods.append(fn_item)
            pending_derives.clear()
            i += 1
            continue

        pending_derives.clear()
        i += 1

    return result
