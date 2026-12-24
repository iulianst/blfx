#!/usr/bin/env python3
"""Write the Python bindings' tables from blfx's public headers (stdlib only).

The bindings need the names of the typed structs, their members and the
enumerators, which C++ cannot list. This reads them from include/blfx/ and
writes two files:

- python/src/typed_table.hpp: for each struct its members as pointers to
  members (so the compiler, not this script, knows where they lie and how
  wide they are), and each enumerator with its C++ value;
- python/blfx/_blfx.pyi: the type stub of the extension, from the same lists
  and the hand-written head python/src/stub_head.pyi.

A declaration it cannot read is an error, never skipped, and the C++ side
checks the list of structs against the one blfx::visit() uses.

Usage: make_typed.py [--check]
--check writes nothing and exits 1 when a file is not what it would write.
"""

from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path
from typing import Dict, List, NamedTuple, Tuple

HERE = Path(__file__).resolve().parent
INCLUDE = HERE.parent / "include" / "blfx"
TABLE = HERE / "src" / "typed_table.hpp"
STUB = HERE / "blfx" / "_blfx.pyi"
STUB_HEAD = HERE / "src" / "stub_head.pyi"

# Plain structs handed out as named tuples, besides those the typed structs hold.
RECORD_HEADERS = {"system_time.hpp": ("system_time", "time_zone_info"),
                  "object_header.hpp": ("object_header",),
                  "file_info.hpp": ("file_info",)}
ENUMS = (("object_type.hpp", "object_type", "ObjectType", "IntEnum"),
         ("object.hpp", "object_flags", "ObjectFlags", "IntFlag"),
         ("error.hpp", "errc", "ErrorCode", "IntEnum"),
         ("file_info.hpp", "tail_status", "TailStatus", "IntEnum"))
# Members the base class serves under its own names.
BASE_MEMBERS = ("header", "kind", "anomalies")
# Exported functions with no attribute: the codec's own, and those taking an index.
LEFT_OUT = ("decode", "encoded_size", "encode_to", "encode_with",
            "double_element", "signed_element", "unsigned_element")


class HeaderError(Exception):
    pass


class Member(NamedTuple):
    name: str
    type: str        # the C++ type, without std::optional<>
    optional: bool
    call: bool       # a member function without arguments, not a data member


class Struct(NamedTuple):
    name: str
    members: List[Member]


def class_name(name: str) -> str:
    return "".join(part[:1].upper() + part[1:] for part in name.split("_"))


def strip_comments(text: str) -> str:
    return re.sub(r"//[^\n]*|/\*.*?\*/", "", text, flags=re.S)


def struct_body(text: str, name: str) -> str:
    m = re.search(r"^struct (?:BLFX_API )?" + name + r" \{(.*?)^\};", text, re.S | re.M)
    if not m:
        raise HeaderError(f"no struct {name}")
    return m.group(1)


def statements(body: str) -> List[str]:
    """The struct's declarations at brace depth 0: a data member with its
    initialiser, or a function's signature (its body dropped)."""
    out, depth, cur = [], 0, ""
    for ch in body:
        if ch == "{":
            depth += 1
            if depth == 1:
                cur += "{"
        elif ch == "}":
            depth -= 1
            if depth == 0:
                cur += "}"
                # A function body ends its declaration; an initialiser does not.
                if re.search(r"\)\s*(?:const\s*&?\s*)?(?:noexcept\s*)?\{\}$", cur) and "=" not in cur.split("(")[0]:
                    out.append(cur)
                    cur = ""
        elif depth == 0:
            if ch == ";":
                out.append(cur)
                cur = ""
            else:
                cur += ch
    if cur.strip():
        raise HeaderError(f"unread text: {cur.strip()[:80]!r}")
    return [re.sub(r"\s+", " ", s).strip() for s in out if s.strip()]


_FUNCTION = re.compile(r"^(?:constexpr )?(?P<type>\S.*?) (?P<name>\w+)\(\) const ?&? ?noexcept ?\{\}$")
_MEMBER = re.compile(r"^(?P<type>(?:std::optional<.+>|std::array<[^>]+>|std::span<const std::byte>|"
                     r"std::vector<[^>]+>|[\w:]+)) (?P<names>\w+(?: = [^,]*)?(?:, ?\w+(?: = [^,]*)?)*(?:\{\})?)$")


def unwrap(type_: str) -> Tuple[str, bool]:
    m = re.fullmatch(r"std::optional<(.+)>", type_)
    return (m.group(1), True) if m else (type_, False)


def read_struct(text: str, name: str) -> Struct:
    members = []
    private = False
    for s in statements(struct_body(text, name)):
        if s.startswith("private:"):
            private = True
        elif re.match(r"(public|protected):", s):
            raise HeaderError(f"{name}: an access section after the first")
        if private:
            continue
        if s.startswith(("static ", "friend ")) or s.endswith("= delete"):
            continue
        # An exported accessor without arguments; its body is in the library.
        exported = re.fullmatch(r"BLFX_API (\S+) (\w+)\(\) const noexcept", s)
        if exported:
            type_, optional = unwrap(exported.group(1))
            members.append(Member(exported.group(2), type_, optional, True))
            continue
        if s.startswith("BLFX_API "):
            f = re.search(r"(\w+)\(", s)
            if f is None or f.group(1) not in LEFT_OUT:
                raise HeaderError(f"{name}: a function the bindings do not know: {s!r}")
            continue
        m = _FUNCTION.match(s)
        if m:
            type_, optional = unwrap(m.group("type"))
            members.append(Member(m.group("name"), type_, optional, True))
            continue
        # `object_header header = [] {...}()`: the initialiser is not needed.
        s = re.sub(r" = \[\] ?\{\}\(\)$", "", s)
        m = _MEMBER.match(s)
        if not m:
            raise HeaderError(f"{name}: cannot read the declaration {s!r}")
        type_, optional = unwrap(m.group("type"))
        for n in m.group("names").split(","):
            members.append(Member(re.match(r"\s*(\w+)", n).group(1), type_, optional, False))
    if not members:
        raise HeaderError(f"{name}: no members")
    return Struct(name, members)


def read_enum(text: str, name: str) -> List[str]:
    m = re.search(r"^enum class " + name + r"(?: : [\w:]+)? \{(.*?)^\};", text, re.S | re.M)
    if not m:
        raise HeaderError(f"no enum {name}")
    out = []
    for item in m.group(1).split(","):
        if item.strip():
            e = re.fullmatch(r"\s*(\w+)(?:\s*=\s*[\w <]+)?\s*", item)
            if not e:
                raise HeaderError(f"{name}: cannot read the enumerator {item.strip()!r}")
            out.append(e.group(1))
    return out


class Model(NamedTuple):
    typed: List[Struct]
    records: List[Struct]     # inner structs before the ones that hold them
    enums: Dict[str, List[str]]


def read_model(include: Path = INCLUDE) -> Model:
    def text_of(rel: str) -> str:
        return strip_comments((include / rel).read_text(encoding="utf-8"))

    objects = "\n".join(text_of(f"objects/{p.name}") for p in sorted((include / "objects").glob("*.hpp")))
    visit = re.search(r"using typed_structs =\s*type_list<(.*?)>;", text_of("visit.hpp"), re.S)
    if not visit:
        raise HeaderError("no typed_structs in visit.hpp")
    typed = [read_struct(objects, n.strip()) for n in visit.group(1).split(",")]
    for t in typed:
        for m in t.members:
            if m.name in ("type", "body", "timestamp_ns", "to_dict", "replace", "from_bytes"):
                raise HeaderError(f"{t.name}: the member {m.name} would hide Object.{m.name}")
    records: List[Struct] = []

    def add_record(source: str, name: str) -> None:
        if any(r.name == name for r in records):
            return
        s = read_struct(source, name)
        for m in s.members:
            inner = m.type.replace("blfx::", "")
            if re.fullmatch(r"[a-z]\w*", inner) and re.search(r"^struct " + inner + r" \{", source, re.M):
                add_record(source, inner)
        records.append(s)

    for rel, names in RECORD_HEADERS.items():
        for n in names:
            add_record(text_of(rel), n)
    for t in typed:
        for m in t.members:
            inner = m.type.replace("blfx::", "")
            if m.name not in BASE_MEMBERS and re.search(r"^struct " + re.escape(inner) + r" \{", objects, re.M):
                add_record(objects, inner)
    return Model(typed, records, {e: read_enum(text_of(rel), e) for rel, e, _, _ in ENUMS})


NOTE = "Written by python/make_typed.py from blfx's public headers; do not edit."


def accessor(struct: str, m: Member) -> str:
    """What reads the member: a pointer to it, or a lambda calling the function
    (some have a deleted overload for temporaries, so no pointer names them)."""
    if m.call:
        return f"[](const blfx::{struct}& s) {{ return s.{m.name}(); }}"
    return f"&blfx::{struct}::{m.name}"


def write_table(model: Model) -> str:
    out = [f"// {NOTE}", "#ifndef BLFX_PYTHON_TYPED_TABLE_HPP", "#define BLFX_PYTHON_TYPED_TABLE_HPP", "",
           '#include "fields.hpp"', "", "namespace blfx_py {", ""]
    for r in model.records:
        out.append(f"template <>\nstruct record<blfx::{r.name}> {{")
        out.append(f'  static constexpr const char* name = "blfx.{class_name(r.name)}";')
        out.append("  static constexpr auto members = std::tuple{")
        out += [f'      member<{accessor(r.name, m)}>{{"{m.name}"}},' for m in r.members]
        out += ["  };", "};", ""]
    for t in model.typed:
        out.append(f"template <>\nstruct typed<blfx::{t.name}> {{")
        out.append(f'  static constexpr const char* name = "blfx.{class_name(t.name)}";')
        out.append("  static constexpr auto members = std::tuple{")
        for m in t.members:
            if m.name not in BASE_MEMBERS:
                kind = "helper" if m.call else "member"
                out.append(f'      {kind}<{accessor(t.name, m)}>{{"{m.name}"}},')
        if lifted_channel(t, model):
            out.append(f'      member<&channel_of<blfx::{t.name}>>{{"channel"}},')
        out += ["  };", "};", ""]
    for what, structs in (("records", model.records), ("typed_structs", model.typed)):
        out.append(f"using {what} = blfx::detail::type_list<")
        out.append(",\n".join(f"    blfx::{s.name}" for s in structs) + ">;")
        out.append("")
    for _, enum, _, _ in ENUMS:
        out.append(f"inline constexpr enumerator {enum}_values[] = {{")
        out += [f'    {{"{n.upper()}", static_cast<long long>(blfx::{enum}::{n})}},' for n in model.enums[enum]]
        out += ["};", ""]
    out += ["}  // namespace blfx_py", "", "#endif", ""]
    return "\n".join(out)


def lifted_channel(t: Struct, model: Model) -> bool:
    """True when the struct holds its channel only inside a LIN event structure."""
    names = {r.name for r in model.records if r.name.startswith("lin_")}
    return not any(m.name == "channel" for m in t.members) and \
        any(m.type.replace("blfx::", "") in names for m in t.members)


def python_type(m: Member, model: Model) -> str:
    t = m.type.replace("blfx::", "")
    records = {r.name for r in model.records}
    if re.fullmatch(r"std::u?int\d+_t", t):
        p = "int"
    elif t in ("double", "bool"):
        p = {"double": "float", "bool": "bool"}[t]
    elif t in ("std::span<const std::byte>", "std::string_view") or re.fullmatch(r"std::array<(?:std::byte|char), \d+>", t):
        p = "bytes"
    elif re.fullmatch(r"std::array<std::uint\d+_t, \d+>", t):
        p = "Tuple[int, ...]"
    elif t == "wide_text":
        p = "str"
    elif t in records:
        p = class_name(t)
    elif t in dict((e, c) for _, e, c, _ in ENUMS):
        p = {e: c for _, e, c, _ in ENUMS}[t]
    else:
        raise HeaderError(f"no Python type for {m.type} ({m.name})")
    return f"Optional[{p}]" if m.optional else p


def argument_type(m: Member, model: Model) -> str:
    """What a constructor and replace() take for the member."""
    p = python_type(m._replace(optional=False), model)
    if p == "bytes":
        p = "Buffer"
    elif p.startswith("Tuple["):
        p = "Union[List[int], Tuple[int, ...]]"
    elif p == class_name(m.type.replace("blfx::", "")):
        p = f"Union[{p}, Tuple[Any, ...], Dict[str, Any]]"
    return f"Optional[{p}]" if m.optional else p


def write_stub(model: Model, head: str) -> str:
    out = [f"# {NOTE}", head.rstrip("\n"), ""]
    for _, enum, cls, base in ENUMS:
        out += ["", f"class {cls}({base}):"]
        out += [f"    {n.upper()} = ..." for n in model.enums[enum]]
        out.append("")
    for r in model.records:
        types = ", ".join(python_type(m, model) for m in r.members)
        out += ["", "@final", f"class {class_name(r.name)}(structseq[Any], Tuple[{types}]):"]
        for m in r.members:
            out += ["    @property", f"    def {m.name}(self) -> {python_type(m, model)}: ..."]
        out.append("")
    for t in model.typed:
        cls = class_name(t.name)
        # A struct with a kind serves several type numbers: the caller says which.
        required = "" if any(m.name == "kind" for m in t.members) else " = ..."
        taken = [m for m in t.members if m.name not in BASE_MEMBERS and not m.call]
        if lifted_channel(t, model):
            taken.append(Member("channel", "std::uint16_t", False, False))
        out += ["", f"class _{cls}Members(_Header, total=False):"]
        out += [f"    {m.name}: {argument_type(m, model)}" for m in taken]
        out += ["", "", "@final", f"class {cls}(Object):",
                f"    def __new__(cls, *, type: int{required}, **members: Unpack[_{cls}Members]) -> {cls}: ...",
                f"    def replace(self, *, type: int = ..., **members: Unpack[_{cls}Members]) -> {cls}: ..."]
        fields = [m for m in t.members if m.name not in BASE_MEMBERS]
        if lifted_channel(t, model):
            fields.append(Member("channel", "std::uint16_t", True, False))
        for m in fields:
            out += ["    @property", f"    def {m.name}(self) -> {python_type(m, model)}: ..."]
        out.append("")
    return "\n".join(out).rstrip("\n") + "\n"


def main(argv: List[str]) -> int:
    ap = argparse.ArgumentParser(description="Write the Python bindings' tables from blfx's headers.")
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args(argv)
    try:
        model = read_model()
        files = {TABLE: write_table(model), STUB: write_stub(model, STUB_HEAD.read_text(encoding="utf-8"))}
    except (OSError, HeaderError) as e:
        print(f"make_typed: {e}", file=sys.stderr)
        return 1
    stale = [p for p, text in files.items()
             if not p.is_file() or p.read_text(encoding="utf-8") != text]
    if args.check:
        for p in stale:
            print(f"make_typed: {p.relative_to(HERE.parent).as_posix()} is not what the headers give: "
                  "run python/make_typed.py", file=sys.stderr)
        return 1 if stale else 0
    for p in stale:
        p.write_bytes(files[p].encode("utf-8"))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
