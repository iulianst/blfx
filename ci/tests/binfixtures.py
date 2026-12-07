"""In-memory builders of the binary and archive fixtures the artifact guard
is tested on: ELF64 objects and shared objects, plain and bigobj COFF
objects, MSVC import objects, PE32+ images, GNU- and MSVC-style `ar`
archives, and zip/tar/directory trees. Nothing here is written to the
repository; tests put what they need in temporary directories.

Every builder lays its format out from the format's own definition (the
System V gABI for ELF, the PE/COFF specification for COFF and PE); the
keyword arguments exist to break exactly one field for a refusal test."""

from __future__ import annotations

import io
import os
import struct
import tarfile
import zipfile
from pathlib import Path
from typing import Dict, Iterable, List, Optional, Sequence, Tuple

BIGOBJ_CLASSID = bytes.fromhex("c7a1bad1eebaa94baf20faf66aa4dcb8")
# The same GUID text's bytes in big-endian order: not the stored layout.
BIGOBJ_CLASSID_BE = bytes.fromhex("d1baa1c7baee4ba9af20faf66aa4dcb8")
# The /GL (LTCG) object ClassID {0CB3FE38-D9A5-4DAB-AC9B-D6B6222653C2}.
LTCG_CLASSID = bytes.fromhex("38fecb0ca5d9ab4dac9bd6b6222653c2")


def _align(n: int, a: int) -> int:
    return (n + a - 1) // a * a


# --------------------------------------------------------------------------
# ELF


def elf_rel(sections: Sequence[Tuple[str, int, bytes]] = ((".text", 1, b"\xc3"),),
            *, ei_class: int = 2, ei_data: int = 1, ei_version: int = 1, e_type: int = 1,
            e_machine: int = 62, e_ehsize: int = 64, e_phnum: int = 0, e_shentsize: int = 64,
            e_shnum: Optional[int] = None, e_shstrndx: Optional[int] = None,
            shoff_delta: int = 0, name_off_override: Optional[Tuple[int, int]] = None,
            section_size_override: Optional[Tuple[int, int]] = None,
            nobits: Sequence[Tuple[str, int]] = (), gap: bytes = b"", tail: bytes = b"") -> bytes:
    """A relocatable ELF64 LE x86-64 object: header, section data, the
    section-name table, then the section header table. `sections` are
    (name, sh_type, data); `nobits` are (name, size) SHT_NOBITS sections.
    Every section is 8-aligned (sh_addralign 8), as the zero padding between
    them says. Overrides break one field: name_off_override=(index,
    sh_name), section_size_override=(index, sh_size); `gap` is placed just
    before the section-name table and `tail` after the section table."""
    names = b"\0"
    entries = []  # (name_off, type, offset, size)
    body = bytearray()
    off = 64
    for name, typ, data in sections:
        name_off = len(names)
        names += name.encode() + b"\0"
        entries.append((name_off, typ, off + len(body), len(data)))
        body += data
        body += b"\0" * (_align(len(body), 8) - len(body))
    for name, size in nobits:
        name_off = len(names)
        names += name.encode() + b"\0"
        entries.append((name_off, 8, off + len(body), size))
    shstr_name = len(names)
    names += b".shstrtab\0"
    body += gap
    shstr_off = off + len(body)
    body += names
    body += b"\0" * (_align(len(body), 8) - len(body))
    entries.append((shstr_name, 3, shstr_off, len(names)))
    shoff = off + len(body)
    table = bytearray(64)  # section 0: SHT_NULL
    for i, (no, typ, o, sz) in enumerate(entries, start=1):
        if name_off_override and name_off_override[0] == i:
            no = name_off_override[1]
        if section_size_override and section_size_override[0] == i:
            sz = section_size_override[1]
        table += struct.pack("<IIQQQQIIQQ", no, typ, 0, 0, o, sz, 0, 0, 8, 0)
    count = len(entries) + 1
    ident = b"\x7fELF" + bytes([ei_class, ei_data, ei_version]) + b"\0" * 9
    header = ident + struct.pack(
        "<HHIQQQIHHHHHH", e_type, e_machine, 1, 0, 0, shoff + shoff_delta, 0, e_ehsize, 0, e_phnum,
        e_shentsize, count if e_shnum is None else e_shnum,
        count - 1 if e_shstrndx is None else e_shstrndx)
    return bytes(header + body + table) + tail


def elf_dyn(*, needed: Iterable[str] = (), soname: Optional[str] = None,
            rpath: Optional[str] = None, runpath: Optional[str] = None, e_type: int = 3) -> bytes:
    """An ELF64 LE x86-64 shared object (or executable with e_type 2): one
    PT_LOAD mapping the whole file at address 0 and a PT_DYNAMIC, with a
    string table holding the given names."""
    strtab = bytearray(b"\0")
    dyn: List[Tuple[int, int]] = []

    def s(text: str) -> int:
        off = len(strtab)
        strtab.extend(text.encode() + b"\0")
        return off

    for n in needed:
        dyn.append((1, s(n)))
    if soname is not None:
        dyn.append((14, s(soname)))
    if rpath is not None:
        dyn.append((15, s(rpath)))
    if runpath is not None:
        dyn.append((29, s(runpath)))
    phoff = 64
    str_off = phoff + 2 * 56
    dyn_off = _align(str_off + len(strtab), 8)
    entries = dyn + [(5, str_off), (10, len(strtab)), (0, 0)]
    total = dyn_off + 16 * len(entries)
    out = bytearray(b"\x7fELF" + bytes([2, 1, 1]) + b"\0" * 9)
    out += struct.pack("<HHIQQQIHHHHHH", e_type, 62, 1, 0, phoff, 0, 0, 64, 56, 2, 64, 0, 0)
    out += struct.pack("<IIQQQQQQ", 1, 5, 0, 0, 0, total, total, 0x1000)
    out += struct.pack("<IIQQQQQQ", 2, 6, dyn_off, dyn_off, dyn_off, 16 * len(entries), 16 * len(entries), 8)
    out += strtab
    out += b"\0" * (dyn_off - len(out))
    for tag, val in entries:
        out += struct.pack("<qQ", tag, val)
    return bytes(out)


# --------------------------------------------------------------------------
# COFF objects


def coff(sections: Sequence[Tuple[str, bytes]] = ((".text$mn", b"\xc3"),),
         symbols: Sequence[Tuple[str, int]] = (("f", 1),), *, bigobj: bool = False,
         machine: int = 0x8664, version: int = 2, classid: bytes = BIGOBJ_CLASSID,
         bss: Sequence[Tuple[str, int]] = (), nsec_delta: int = 0, symptr_delta: int = 0,
         strsize_override: Optional[int] = None, drectve_rawptr_delta: int = 0,
         truncate: int = 0, gap: bytes = b"", tail: bytes = b"", relocs: int = 0, linenums: int = 0,
         reloc_ovfl: bool = False, nreloc_override: Optional[int] = None,
         nline_override: Optional[int] = None) -> bytes:
    """A plain or bigobj COFF object: header, section headers, raw data,
    relocations and line numbers of the first section, symbol table, string
    table. `sections` are (name, raw data); `bss` are (name, size)
    uninitialised sections (PointerToRawData 0); `symbols` are (name,
    1-based section number). Names longer than 8 bytes go to the string
    table. `relocs` 10-byte relocation and `linenums` 6-byte line-number
    records follow the raw data; with `reloc_ovfl` the first section gets
    IMAGE_SCN_LNK_NRELOC_OVFL, NumberOfRelocations 0xFFFF and one extra
    leading record whose VirtualAddress holds the record count, that record
    included (PE/COFF spec, section flags). The deltas and overrides break
    one field each (nreloc_override replaces the overflow count when
    reloc_ovfl is set); `gap` is placed between the line numbers and the
    symbol table, `tail` after the string table."""
    hdr_size = 56 if bigobj else 20
    all_secs = list(sections) + [(n, None) for n, _ in bss]
    sec_table = hdr_size
    raw_off = sec_table + 40 * len(all_secs)
    strtab = bytearray()

    def name8(name: str) -> bytes:
        b = name.encode()
        if len(b) <= 8:
            return b.ljust(8, b"\0")
        off = 4 + len(strtab)
        strtab.extend(b + b"\0")
        return ("/" + str(off)).encode().ljust(8, b"\0")

    heads = bytearray()
    raw = bytearray()
    bss_sizes = dict(bss)
    for name, data in all_secs:
        if data is None:
            size, ptr, ch = bss_sizes[name], 0, 0xC0500080
        else:
            size, ptr, ch = len(data), raw_off + len(raw), 0x60500020
            if name == ".drectve":
                ptr += drectve_rawptr_delta
                ch = 0x00100A00
            raw += data
        heads += name8(name) + struct.pack("<IIIIIIHHI", 0, 0, size, ptr, 0, 0, 0, 0, ch)
    if relocs or reloc_ovfl:
        count = relocs + 1 if reloc_ovfl else relocs
        relptr = raw_off + len(raw)
        recs = [struct.pack("<IIH", 0, 0, 4) for _ in range(count)]
        if reloc_ovfl:
            first = count if nreloc_override is None else nreloc_override
            recs[0] = struct.pack("<IIH", first, 0, 0)
            nrel = 0xFFFF
        else:
            nrel = relocs if nreloc_override is None else nreloc_override
        raw += b"".join(recs)
        struct.pack_into("<I", heads, 24, relptr)
        struct.pack_into("<H", heads, 32, nrel)
        if reloc_ovfl:
            struct.pack_into("<I", heads, 36, struct.unpack_from("<I", heads, 36)[0] | 0x01000000)
    if linenums:
        struct.pack_into("<I", heads, 28, raw_off + len(raw))
        struct.pack_into("<H", heads, 34, linenums if nline_override is None else nline_override)
        raw += b"\0" * (6 * linenums)
    raw += gap
    symptr = raw_off + len(raw)
    rec_size = 20 if bigobj else 18
    syms = bytearray()
    for name, secno in symbols:
        b = name.encode()
        if len(b) <= 8:
            n8 = b.ljust(8, b"\0")
        else:
            n8 = b"\0\0\0\0" + struct.pack("<I", 4 + len(strtab))
            strtab.extend(b + b"\0")
        if bigobj:
            syms += n8 + struct.pack("<IiHBB", 0, secno, 0x20, 2, 0)
        else:
            syms += n8 + struct.pack("<IhHBB", 0, secno, 0x20, 2, 0)
    strsize = 4 + len(strtab) if strsize_override is None else strsize_override
    nsec = len(all_secs) + nsec_delta
    nsym = len(symbols)
    if bigobj:
        header = struct.pack("<HHHHI", 0, 0xFFFF, version, machine, 0) + classid
        header += struct.pack("<IIIIIII", 0, 0, 0, 0, nsec, symptr + symptr_delta, nsym)
    else:
        header = struct.pack("<HHIIIHH", machine, nsec, 0, symptr + symptr_delta, nsym, 0, 0)
    out = bytes(header + heads + raw + syms + struct.pack("<I", strsize) + strtab) + tail
    return out[:len(out) - truncate] if truncate else out


def drectve(*libs: str, quoted: bool = True) -> bytes:
    parts = ["/DEFAULTLIB:" + (f'"{x}"' if quoted else x) for x in libs]
    return (" " + " ".join(parts) + " ").encode("latin-1")


def anon(version: int, classid: bytes, machine: int = 0x8664) -> bytes:
    """An anonymous object header (Sig1 0, Sig2 0xFFFF) with a body."""
    return struct.pack("<HHHHI", 0, 0xFFFF, version, machine, 0) + classid + b"\0" * 32


def short_import(dll: str, symbol: str = "f", version: int = 0) -> bytes:
    """An MSVC short import object: 20-byte header, then the symbol and DLL
    names, NUL-terminated."""
    data = symbol.encode() + b"\0" + dll.encode() + b"\0"
    return struct.pack("<HHHHIIHH", 0, 0xFFFF, version, 0x8664, 0, len(data), 0, 0) + data


# --------------------------------------------------------------------------
# PE images


def pe(*, imports: Iterable[str] = (), delay: Iterable[str] = (), export_name: Optional[str] = None,
       exports: Iterable[str] = ()) -> bytes:
    """A PE32+ image with one section (.rdata, RVA 0x1000, file offset
    0x200) holding the import, delay-load import and export directories."""
    imports, delay, exports = list(imports), list(delay), list(exports)
    base_rva, raw_ptr = 0x1000, 0x200
    sec = bytearray()

    def put(b: bytes) -> int:
        off = len(sec)
        sec.extend(b)
        while len(sec) % 4:
            sec.append(0)
        return base_rva + off

    def name_rva(text: str) -> int:
        return put(text.encode() + b"\0")

    dirs = [(0, 0)] * 16
    if imports:
        names = [name_rva(n) for n in imports]
        desc = b"".join(struct.pack("<IIIII", 0, 0, 0, r, 0) for r in names) + b"\0" * 20
        dirs[1] = (put(desc), len(desc))
    if delay:
        names = [name_rva(n) for n in delay]
        desc = b"".join(struct.pack("<IIIIIIII", 1, r, 0, 0, 0, 0, 0, 0) for r in names) + b"\0" * 32
        dirs[13] = (put(desc), len(desc))
    if export_name is not None:
        dll = name_rva(export_name)
        fn_names = [name_rva(n) for n in exports]
        names_tab = put(b"".join(struct.pack("<I", r) for r in fn_names) or b"\0" * 4)
        ords = put(b"".join(struct.pack("<H", i) for i in range(len(fn_names))) or b"\0" * 2)
        funcs = put(b"".join(struct.pack("<I", 0x1000) for _ in fn_names) or b"\0" * 4)
        ed = struct.pack("<IIHHIIIIIII", 0, 0, 0, 0, dll, 1, len(fn_names), len(fn_names), funcs, names_tab, ords)
        dirs[0] = (put(ed), len(ed))
    raw_size = _align(max(len(sec), 1), 0x200)
    dos = bytearray(0x40)
    dos[0:2] = b"MZ"
    struct.pack_into("<I", dos, 0x3C, 0x40)
    coff_hdr = struct.pack("<HHIIIHH", 0x8664, 1, 0, 0, 0, 240, 0x22)
    opt = bytearray(240)
    struct.pack_into("<H", opt, 0, 0x20B)
    struct.pack_into("<Q", opt, 24, 0x140000000)
    struct.pack_into("<I", opt, 108, 16)
    for i, (rva, size) in enumerate(dirs):
        struct.pack_into("<II", opt, 112 + 8 * i, rva, size)
    sect = b".rdata\0\0" + struct.pack("<IIIIIIHHI", len(sec), base_rva, raw_size, raw_ptr, 0, 0, 0, 0, 0x40000040)
    head = bytes(dos) + b"PE\0\0" + coff_hdr + bytes(opt) + sect
    head += b"\0" * (raw_ptr - len(head))
    return head + bytes(sec) + b"\0" * (raw_size - len(sec))


# --------------------------------------------------------------------------
# ar archives


def ar_raw(members: Sequence[Tuple[str, bytes]], pad: bytes = b"\n") -> bytes:
    """An `ar` archive with each (header name field, body) as given; an
    odd-sized body is followed by the padding byte `pad` (empty: none)."""
    out = bytearray(b"!<arch>\n")
    for name, body in members:
        hdr = name.encode("latin-1").ljust(16) + b"0".ljust(12) + b"0".ljust(6) + b"0".ljust(6)
        hdr += b"644".ljust(8) + str(len(body)).encode().ljust(10) + b"`\n"
        assert len(hdr) == 60
        out += hdr + body
        if len(body) % 2:
            out += pad
    return bytes(out)


def ar_offsets(members: Sequence[Tuple[str, bytes]]) -> List[int]:
    """The header offset of each member as ar_raw lays them out."""
    out, off = [], 8
    for _name, body in members:
        out.append(off)
        off += 60 + len(body) + len(body) % 2
    return out


def _names_blob(names: Sequence[str]) -> bytes:
    return b"".join(n.encode() + b"\0" for n in names)


def _default_symbols(objects: Sequence[Tuple[str, bytes]]) -> List[List[str]]:
    return [[f"sym{i}"] for i in range(len(objects))]


def gnu_ar(objects: Sequence[Tuple[str, bytes]], long_table: bool = True, *, sym64: bool = False,
           symbols: Optional[Sequence[Sequence[str]]] = None, name_pad: bytes = b"", edit=None) -> bytes:
    """GNU ar: a `/` (or `/SYM64/`) symbol table whose offsets point at the
    object members' headers, `//` long names ("name/" plus a line feed per
    entry) and members named "name/" (short) or "/<offset>" (long).
    `symbols` lists each object's symbol names, `name_pad` follows them
    (padding); `edit(name, body)` may replace a special member's body after
    the layout is computed (to break one field)."""
    longnames = bytearray()
    named = []
    for name, body in objects:
        if len(name) + 1 > 16 or (long_table and len(name) > 14):
            named.append(("/" + str(len(longnames)), body))
            longnames += name.encode() + b"/\n"
        else:
            named.append((name + "/", body))
    syms = [(n, i) for i, names in enumerate(symbols if symbols is not None else _default_symbols(objects))
            for n in names]
    w, fmt, tname = (8, ">Q", "/SYM64/") if sym64 else (4, ">I", "/")
    blob = _names_blob([n for n, _ in syms]) + name_pad
    size = w + w * len(syms) + len(blob)
    specials = [(tname, b"\0" * size)]
    if longnames:
        specials.append(("//", bytes(longnames)))
    offs = ar_offsets(specials + named)[len(specials):]
    table = struct.pack(fmt, len(syms)) + b"".join(struct.pack(fmt, offs[i]) for _, i in syms) + blob
    specials[0] = (tname, table)
    if edit is not None:
        specials = [(n, edit(n, b)) for n, b in specials]
    return ar_raw(specials + named)


def msvc_ar(objects: Sequence[Tuple[str, bytes]], *, symbols: Optional[Sequence[Sequence[str]]] = None,
            edit=None) -> bytes:
    """MSVC lib.exe style: the first linker member `/` (big-endian count and
    offsets, names), the second linker member `/` (little-endian member
    offsets, symbol count, 1-based member indices, names), `//` long names
    (entries ending at NUL) and members named "/<offset>". `edit(index,
    body)` may replace special member `index` (0, 1, 2) after the layout."""
    longnames = bytearray()
    named = []
    for name, body in objects:
        named.append(("/" + str(len(longnames)), body))
        longnames += name.encode() + b"\0"
    syms = [(n, i) for i, names in enumerate(symbols if symbols is not None else _default_symbols(objects))
            for n in names]
    blob = _names_blob([n for n, _ in syms])
    first_size = 4 + 4 * len(syms) + len(blob)
    second_size = 4 + 4 * len(objects) + 4 + 2 * len(syms) + len(blob)
    specials = [("/", b"\0" * first_size), ("/", b"\0" * second_size), ("//", bytes(longnames))]
    offs = ar_offsets(specials + named)[3:]
    first = struct.pack(">I", len(syms)) + b"".join(struct.pack(">I", offs[i]) for _, i in syms) + blob
    second = (struct.pack("<I", len(objects)) + b"".join(struct.pack("<I", o) for o in offs)
              + struct.pack("<I", len(syms)) + b"".join(struct.pack("<H", i + 1) for _, i in syms) + blob)
    specials[0], specials[1] = ("/", first), ("/", second)
    if edit is not None:
        specials = [(n, edit(k, b)) for k, (n, b) in enumerate(specials)]
    return ar_raw(specials + named)


# --------------------------------------------------------------------------
# Archives and trees


def clean_elf(symbols: Sequence[str] = ()) -> bytes:
    """A clean relocatable ELF object; `symbols` are placed in a .strtab."""
    secs = [(".text", 1, b"\xc3")]
    if symbols:
        secs.append((".strtab", 3, b"\0" + b"\0".join(s.encode() for s in symbols) + b"\0"))
    return elf_rel(secs)


def clean_coff(symbols: Sequence[str] = ("f",)) -> bytes:
    return coff(sections=((".text$mn", b"\xc3"), (".drectve", drectve("LIBCMT", "OLDNAMES"))),
                symbols=[(s, 1) for s in symbols])


def library(os_: str) -> bytes:
    if os_ == "windows":
        return msvc_ar([("CMakeFiles\\blfx.dir\\src\\a.cpp.obj", clean_coff())])
    return gnu_ar([("config_check.cpp.o", clean_elf())])


CONFIG = b"include(\"${CMAKE_CURRENT_LIST_DIR}/blfxTargets.cmake\")\n"
TARGETS = (b"set(_IMPORT_PREFIX \"${CMAKE_CURRENT_LIST_DIR}/../../..\")\n"
           b"set_target_properties(blfx::blfx PROPERTIES\n"
           b"  INTERFACE_INCLUDE_DIRECTORIES \"${_IMPORT_PREFIX}/include\")\n"
           b"# installs include/blfx/binlog_compat.h\n")


def good_tree(os_: str, zlib_variant: str = "zlib") -> Dict[str, bytes]:
    """Every allowlisted and required member of a package archive of this
    OS and zlib variant (zlib or zlib-ng), relative to its top directory."""
    z = {"zlib": "blfx_zlib", "zlib-ng": "blfx_zlibng"}[zlib_variant]
    lib, zlib = (("lib/blfx.lib", f"lib/{z}.lib") if os_ == "windows"
                 else ("lib/libblfx.a", f"lib/lib{z}.a"))
    return {
        "LICENSE": b"Apache License\n",
        "README.md": b"# blfx\n",
        "share/licenses/blfx/LICENSE": b"Apache License\n",
        f"share/licenses/blfx/{zlib_variant}-LICENSE": b"zlib licence\n",
        lib: library(os_),
        zlib: library(os_),
        "lib/cmake/blfx/blfxConfig.cmake": CONFIG,
        "lib/cmake/blfx/blfxConfigVersion.cmake": b"set(PACKAGE_VERSION \"0.1.0\")\n",
        "lib/cmake/blfx/blfxTargets.cmake": TARGETS,
        "include/blfx/blfx.hpp": b"#pragma once\n",
        "include/blfx/binlog_compat.h": b"#pragma once\n",
        "include/blfx/detail/x.hpp": b"#pragma once\n",
    }


def _dirs(files: Iterable[str]) -> List[str]:
    out = set()
    for f in files:
        parts = f.split("/")[:-1]
        for i in range(1, len(parts) + 1):
            out.add("/".join(parts[:i]))
    return sorted(out)


def write_zip(path: Path, files: Dict[str, bytes], top: Optional[str] = None,
              extra: Sequence[zipfile.ZipInfo] = ()) -> Path:
    """A zip shaped as shutil.make_archive writes one: a `top/` directory
    entry, directory entries, then files under `top/`."""
    with zipfile.ZipFile(path, "w") as zf:
        prefix = f"{top}/" if top else ""
        if top:
            zf.writestr(zipfile.ZipInfo(prefix), b"")
        for d in _dirs(files):
            zf.writestr(zipfile.ZipInfo(prefix + d + "/"), b"")
        for name, data in files.items():
            zf.writestr(prefix + name, data)
        for zi in extra:
            zf.writestr(zi, b"")
    return path


def write_tar(path: Path, files: Dict[str, bytes], top: Optional[str] = None,
              extra: Sequence[tarfile.TarInfo] = (), mode: str = "w:gz") -> Path:
    """A tar shaped as shutil.make_archive writes one: a `top` directory
    entry, directory entries, then files under `top/`."""
    with tarfile.open(path, mode) as tf:
        prefix = f"{top}/" if top else ""
        if top:
            ti = tarfile.TarInfo(top)
            ti.type = tarfile.DIRTYPE
            tf.addfile(ti)
        for d in _dirs(files):
            ti = tarfile.TarInfo(prefix + d)
            ti.type = tarfile.DIRTYPE
            tf.addfile(ti)
        for name, data in files.items():
            ti = tarfile.TarInfo(prefix + name)
            ti.size = len(data)
            tf.addfile(ti, io.BytesIO(data))
        for ti in extra:
            tf.addfile(ti)
    return path


def write_dir(path: Path, files: Dict[str, bytes]) -> Path:
    for name, data in files.items():
        p = path / name
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_bytes(data)
    return path


def tar_link(name: str, kind: bytes, target: str = "x") -> tarfile.TarInfo:
    ti = tarfile.TarInfo(name)
    ti.type = kind
    ti.linkname = target
    return ti


def zip_symlink(name: str) -> zipfile.ZipInfo:
    zi = zipfile.ZipInfo(name)
    zi.external_attr = (0o120777 << 16)
    return zi


__all__ = [n for n in dir() if not n.startswith("_") and n not in ("io", "os", "struct", "tarfile",
                                                                     "zipfile", "Path")]
