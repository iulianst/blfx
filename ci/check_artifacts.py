#!/usr/bin/env python3
"""Artifact guard: refuse a release artifact that could carry Vector's
binlog library, a dependency on it, or the oracle harness (stdlib only,
fails closed).

blfx itself defines binlog's identifiers (its C interface exports BL*
functions and ships include/blfx/binlog_compat.h), so a binlog-like symbol
name is not a finding. What must never ship is a Vector file (by name, or a
binary that is Vector's library under another name), a dependency on
Vector's library (an import, a NEEDED entry, a linker directive) and the
oracle harness. ELF, PE/COFF and `ar` are parsed here, so the same guard
runs on Linux and Windows.

Rules:
1  members. Every archive member name is refused if absolute, holding a
   backslash or NUL, or with an empty, `.` or `..` component; it must lie
   under the one top directory blfx-X.Y.Z (a component test); any other
   non-regular member (symlink, hardlink, device, FIFO) is refused. A file
   must be on the allowlist of its OS and zlib variant, and every required
   member must be there: the zlib variant holds lib/(lib)blfx_zlib and
   zlib-LICENSE, the zlib-ng variant lib/(lib)blfx_zlibng and
   zlib-ng-LICENSE, never the other's. An archive file's name ends in
   -zlib-ng before its extension exactly when it is checked as the zlib-ng
   variant, and a zlib archive's name holds no `zlib-ng` (a directory has
   no archive name and is checked by content alone). Independently, a member whose basename (any case) is binlog.dll,
   binlog-*.dll, binlog.lib, libbinlog.so*, binlog.h, binlog_objects.h or
   binlog*.pdb, or whose path has a `binlog` component, is refused
   (binlog_compat.h is not such a name), and so is a path with an `oracle`
   or `realfiles` component.
   Type by content: an allowlisted library must be an `ar` archive, and a
   text member (header, CMake file, licence, README) must not start with
   an ELF, PE or `ar` magic. Every `ar` member is parsed completely as one
   listed kind or refused: the `/`, `//` and `/SYM64/` tables (at the
   start, in their writer's order: GNU at most one `/` or `/SYM64/` then at
   most one `//` on Linux, MSVC `/`, `/`, an optional `//` on Windows; every
   count inside its member, every symbol offset on an object member's
   header, exactly the counted names with at most 7 NUL bytes of padding,
   every second-linker-member index in 1..m; every `//` entry terminated
   ("name/" + LF for GNU, NUL with no LF inside for MSVC; one LF of padding
   allowed as the table's last byte) and named by some member's /<n>,
   which must name an entry's start); a relocatable ELF64 little-endian
   x86-64 object (Linux); a plain COFF object for machine 0x8664 (with
   SizeOfOptionalHeader 0) or a bigobj object (Windows), whose string
   table ends with a NUL and whose sections have a relocation pointer
   whenever they have relocations, and a line-number pointer exactly when
   they have line numbers. A `//`
   entry, or a name read from a string table (ELF section names, COFF
   section long names, DT_* strings, PE DLL names), longer than 4096 bytes
   is refused. Every byte of an object belongs to what the
   parse read: COFF headers, raw data, relocations, line numbers, symbol
   and string tables tile the member exactly; an ELF object's header,
   section table and section data cover it, with only zero-byte gaps
   shorter than the alignment of what follows. An odd member is followed
   by the padding byte LF, and an archive holds at least one object
   member. Refused by name:
   a PE image, an ELF shared object or executable, an import object, any
   other anonymous object, an unknown special member, an object with a
   dependent-library section (.deplibs, type 0x6fff4c04), and a member
   whose decoded name has a binlog basename.
2  binaries (ELF, PE and `ar` by magic, and every `ar` member): no ELF
   DT_NEEDED or DT_SONAME naming binlog, no DT_RPATH/DT_RUNPATH entry that
   names binlog or is not $ORIGIN-relative; no PE import, delay-load import
   or export-directory DLL name naming binlog; no COFF `.drectve` (section
   name in any case) /DEFAULTLIB: naming binlog (a leading UTF-8 BOM
   dropped, tokens split at whitespace and NUL), and no `.drectve` holding
   `binlog` anywhere (any case, ASCII or UTF-16LE); no import object naming
   a binlog DLL; every COFF header, section table, section raw data,
   relocation and line-number table, symbol table and string table range
   inside its member; none of the byte strings binlog.dll, libbinlog,
   BLFX_ORACLE_LIBRARY (ASCII or UTF-16LE, any case) in any binary or `ar`
   member.
3  CMake files (*.cmake): no `oracle`, no `binlog` other than in the name
   binlog_compat.h, and no absolute path (a drive letter, `/` plus at least
   one component, a UNC path) outside comments.
4  source archive (`git archive` tar): no member under tests/oracle/, none
   with a rule-1 binlog name, none matching rule 5.
5  data: no member named *.blf, *.asc, *.arxml, *.mf4, *.dat, *.csv or
   *.dump (any case).

Usage:
  check_artifacts.py --version X.Y.Z --os linux|windows [--zlib zlib|zlib-ng] ARCHIVE_OR_DIR...
      (rules 1-3 and 5; a directory is laid out as the archive's top
      directory; --zlib names the variant, zlib by default)
  check_artifacts.py --source TAR...         (rules 4 and 5)
  check_artifacts.py --scan-binaries FILE... (rule 2 with rule 1's parse)
  check_artifacts.py --scan-cmake FILE...    (rule 3)
Exit 0 when everything passes, 1 with one `path: member: rule: text` line
per finding, 2 on a usage error.
"""

from __future__ import annotations

import argparse
import fnmatch
import os
import re
import stat
import struct
import sys
import tarfile
import zipfile
from array import array
from pathlib import Path
from typing import Callable, Dict, FrozenSet, List, NamedTuple, Optional, Tuple

VERSION_RE = re.compile(r"\d+\.\d+\.\d+")

# Rule 1: Vector basenames (matched lower-case) and banned components.
DENY_BASENAMES = ("binlog.dll", "binlog-*.dll", "binlog.lib", "libbinlog.so*",
                  "binlog.h", "binlog_objects.h", "binlog*.pdb")
BANNED_COMPONENTS = ("oracle", "realfiles")
# Rule 2 byte strings (matched case-insensitively, ASCII and UTF-16LE).
NEEDLES = ("binlog.dll", "libbinlog", "BLFX_ORACLE_LIBRARY")
# Rule 5.
DATA_SUFFIXES = (".blf", ".asc", ".arxml", ".mf4", ".dat", ".csv", ".dump")

AR_MAGIC = b"!<arch>\n"
THIN_MAGIC = b"!<thin>\n"
# The bigobj ClassID {D1BAA1C7-BAEE-4BA9-AF20-FAF66AA4DCB8} as stored at
# offset 12 (the GUID's little-endian layout).
BIGOBJ_CLASSID = bytes.fromhex("c7a1bad1eebaa94baf20faf66aa4dcb8")
AMD64 = 0x8664
# The symbol prefix of an import library's descriptor object.
IMPORT_DESCRIPTOR = b"__IMPORT_DESCRIPTOR_"
EM_X86_64 = 62
SHT_NOBITS = 8
SHT_LLVM_DEPENDENT_LIBRARIES = 0x6FFF4C04
# The longest name (a `//` entry, an ELF section name, a COFF section long
# name) decoded: blfx's own longest are under 500 bytes. A longer one is
# refused, so a hostile table cannot make every lookup scan or decode a
# megabyte.
MAX_NAME = 4096

ELF_KIND = "elf"
COFF_KIND = "coff"
OS_KINDS: Dict[str, FrozenSet[str]] = {"linux": frozenset({ELF_KIND}), "windows": frozenset({COFF_KIND})}
ANY_KIND = frozenset({ELF_KIND, COFF_KIND})


class Finding(NamedTuple):
    where: str
    member: str
    rule: str
    text: str

    def __str__(self) -> str:
        return f"{self.where}: {self.member or '-'}: {self.rule}: {self.text}"


class UsageError(Exception):
    pass


class Refuse(Exception):
    """A parse that cannot complete as a listed kind: refuse the member."""

    def __init__(self, rule: str, text: str):
        super().__init__(text)
        self.rule = rule
        self.text = text


class Member(NamedTuple):
    name: str          # as stored (directory entries may end with "/")
    kind: str          # "file", "dir" or "other"
    read: Callable[[], bytes]


# --------------------------------------------------------------------------
# Bounded reads


def _u(fmt: str, data: bytes, off: int, rule: str = "2-parse") -> tuple:
    size = struct.calcsize(fmt)
    if off < 0 or off > len(data) or size > len(data) - off:
        raise Refuse(rule, f"read of {size} bytes at offset {off} is outside the data ({len(data)} bytes)")
    return struct.unpack_from(fmt, data, off)


def _within(off: int, size: int, total: int) -> bool:
    return 0 <= off <= total and 0 <= size <= total - off


def _cstr_end(data: bytes, off: int, limit: int, rule: str = "2-parse") -> int:
    """The offset of the NUL ending the string at `off`, which must lie
    before `limit` and at most MAX_NAME bytes after `off`. The search
    window is bounded too, so a lookup never scans more than MAX_NAME + 1
    bytes."""
    limit = min(limit, len(data))
    if off < 0 or off >= limit:
        raise Refuse(rule, f"string at offset {off} is outside its table")
    end = data.find(b"\0", off, min(limit, off + MAX_NAME + 1))
    if end < 0:
        if limit > off + MAX_NAME:
            raise Refuse(rule, f"string at offset {off} is longer than {MAX_NAME} bytes")
        raise Refuse(rule, f"string at offset {off} is not terminated inside its table")
    return end


def _cstr(data: bytes, off: int, limit: int, rule: str = "2-parse") -> str:
    return data[off:_cstr_end(data, off, limit, rule)].decode("utf-8", "replace")


def magic(data: bytes) -> Optional[str]:
    if data[:4] == b"\x7fELF":
        return "elf"
    if data[:8] == AR_MAGIC:
        return "ar"
    if data[:8] == THIN_MAGIC:
        return "thin"
    if data[:2] == b"MZ":
        return "pe"
    return None


def scan_bytes(data: bytes) -> List[str]:
    low = data.lower()
    hits = []
    for n in NEEDLES:
        if n.lower().encode("ascii") in low:
            hits.append(f"holds the string {n!r}")
        if n.lower().encode("utf-16-le") in low:
            hits.append(f"holds the string {n!r} (UTF-16LE)")
    return hits


def names_binlog(name: str) -> bool:
    return "binlog" in name.lower()


# --------------------------------------------------------------------------
# ELF


def elf_rel(data: bytes) -> None:
    """Complete parse of a relocatable ELF64 little-endian x86-64 object, or
    Refuse. The coverage check runs before any section name is read, and
    no name is kept."""
    r = "1-parse"
    if len(data) < 64 or data[:4] != b"\x7fELF":
        raise Refuse(r, "ELF header shorter than 64 bytes")
    if data[4] != 2:
        raise Refuse(r, f"EI_CLASS {data[4]}, expected 2 (ELF64)")
    if data[5] != 1:
        raise Refuse(r, f"EI_DATA {data[5]}, expected 1 (little-endian)")
    if data[6] != 1:
        raise Refuse(r, f"EI_VERSION {data[6]}, expected 1")
    (e_type, e_machine, _v, _entry, _phoff, e_shoff, _flags, e_ehsize, _phentsize, e_phnum,
     e_shentsize, e_shnum, e_shstrndx) = _u("<HHIQQQIHHHHHH", data, 16, r)
    if e_type in (2, 3):
        raise Refuse("1-kind", "ELF executable" if e_type == 2 else "ELF shared object (ET_DYN)")
    if e_type != 1:
        raise Refuse(r, f"e_type {e_type}, expected ET_REL")
    if e_machine != EM_X86_64:
        raise Refuse(r, f"e_machine {e_machine}, expected EM_X86_64")
    if e_ehsize != 64:
        raise Refuse(r, f"e_ehsize {e_ehsize}, expected 64")
    if e_phnum != 0:
        raise Refuse(r, f"e_phnum {e_phnum}, expected 0 in an object")
    if e_shentsize != 64:
        raise Refuse(r, f"e_shentsize {e_shentsize}, expected 64")
    if e_shnum == 0:
        raise Refuse(r, "e_shnum 0 (extended section numbering is not accepted)")
    if not _within(e_shoff, e_shnum * 64, len(data)):
        raise Refuse(r, "section header table runs past the end of the object")
    if e_shstrndx >= e_shnum:
        raise Refuse(r, f"e_shstrndx {e_shstrndx} is not below e_shnum {e_shnum}")
    heads = [_u("<IIQQQQIIQQ", data, e_shoff + 64 * i, r) for i in range(e_shnum)]
    for i, h in enumerate(heads):
        sh_type, sh_offset, sh_size = h[1], h[4], h[5]
        if sh_type != SHT_NOBITS and not _within(sh_offset, sh_size, len(data)):
            raise Refuse(r, f"section {i} runs past the end of the object")
    str_off, str_size = heads[e_shstrndx][4], heads[e_shstrndx][5]
    if heads[e_shstrndx][1] == SHT_NOBITS:
        raise Refuse(r, "section-name table has no file data")
    # Every byte belongs to the header, the section table or a section's
    # file data. A gap is only alignment padding: zero bytes, shorter than
    # the largest alignment of what starts right after it (gas leaves such
    # gaps, also before an empty or SHT_NOBITS section at that offset).
    # Checked before any name is read: it needs the headers only.
    regions = [(0, 64), (e_shoff, e_shoff + 64 * e_shnum)]
    align_at: Dict[int, int] = {e_shoff: 8}
    for h in heads:
        sh_type, sh_offset, sh_size, sh_addralign = h[1], h[4], h[5], h[8]
        if sh_type != 0:
            align_at[sh_offset] = max(align_at.get(sh_offset, 1), sh_addralign or 1)
        if sh_type not in (0, SHT_NOBITS) and sh_size:
            regions.append((sh_offset, sh_offset + sh_size))
    _covered(data, regions, align_at, "section")
    # Each name is bounded (MAX_NAME) and compared in place, not decoded.
    for i, h in enumerate(heads):
        if h[0] >= str_size:
            raise Refuse(r, f"name of section {i} is outside the section-name table")
        start = str_off + h[0]
        end = _cstr_end(data, start, str_off + str_size, r)
        if h[1] == SHT_LLVM_DEPENDENT_LIBRARIES or data.startswith(b".deplibs\0", start):
            name = data[start:end].decode("utf-8", "replace")
            raise Refuse("1-deplibs", f"dependent-library section {name!r} (type {h[1]:#x})")


def _covered(data: bytes, regions: List[Tuple[int, int]], align_at: Optional[Dict[int, int]],
             what: str) -> None:
    """Refuse an object holding bytes no region the parse read covers: a gap
    (unless align_at allows it as zero padding) or anything past the end of
    the last region. Regions are already known to lie inside the data."""
    end = 0
    for start, stop in sorted(regions):
        if start > end:
            gap = data[end:start]
            limit = align_at.get(start, 1) if align_at is not None else 0
            if any(gap) or len(gap) >= limit:
                raise Refuse("1-parse", f"bytes {end}..{start} are covered by nothing the parse read "
                                        f"(no header, {what} or table)")
        end = max(end, stop)
    if end != len(data):
        raise Refuse("1-parse", f"{len(data) - end} bytes past the end of the last header, {what} or table")


def elf_dynamic(data: bytes) -> Dict[str, List[str]]:
    """DT_NEEDED, DT_SONAME, DT_RPATH and DT_RUNPATH strings, read the way the
    loader reads them: PT_DYNAMIC from the program headers, DT_STRTAB's
    address mapped to a file offset through PT_LOAD."""
    r = "2-elf"
    if len(data) < 16:
        raise Refuse(r, "truncated ELF identification")
    cls, enc = data[4], data[5]
    if cls not in (1, 2) or enc not in (1, 2):
        raise Refuse(r, f"unknown ELF class {cls} or data encoding {enc}")
    e = "<" if enc == 1 else ">"
    if cls == 2:
        f = _u(e + "HHIQQQIHHHHHH", data, 16, r)
        ph_fmt, ph_size, dyn_fmt = e + "IIQQQQQQ", 56, e + "qQ"
    else:
        f = _u(e + "HHIIIIIHHHHHH", data, 16, r)
        ph_fmt, ph_size, dyn_fmt = e + "IIIIIIII", 32, e + "iI"
    phoff, phentsize, phnum = f[4], f[8], f[9]
    out: Dict[str, List[str]] = {"needed": [], "soname": [], "rpath": [], "runpath": []}
    if phnum == 0:
        return out
    if phnum == 0xFFFF:
        raise Refuse(r, "extended program header count")
    if phentsize != ph_size:
        raise Refuse(r, f"program header size {phentsize}, expected {ph_size}")
    loads: List[Tuple[int, int, int]] = []
    dynamics: List[Tuple[int, int]] = []
    for i in range(phnum):
        p = _u(ph_fmt, data, phoff + i * ph_size, r)
        if cls == 2:
            p_type, p_offset, p_vaddr, p_filesz = p[0], p[2], p[3], p[5]
        else:
            p_type, p_offset, p_vaddr, p_filesz = p[0], p[1], p[2], p[4]
        if p_type == 1:
            loads.append((p_vaddr, p_offset, p_filesz))
        elif p_type == 2:
            dynamics.append((p_offset, p_filesz))

    def to_offset(addr: int) -> int:
        for vaddr, offset, filesz in loads:
            if vaddr <= addr < vaddr + filesz:
                return offset + (addr - vaddr)
        raise Refuse(r, f"address {addr:#x} is in no PT_LOAD segment")

    dyn_size = struct.calcsize(dyn_fmt)
    tags = {1: "needed", 14: "soname", 15: "rpath", 29: "runpath"}
    for d_off, d_size in dynamics:
        if not _within(d_off, d_size, len(data)):
            raise Refuse(r, "PT_DYNAMIC runs past the end of the file")
        entries: List[Tuple[int, int]] = []
        for k in range(d_size // dyn_size):
            tag, val = _u(dyn_fmt, data, d_off + k * dyn_size, r)
            if tag == 0:
                break
            entries.append((tag, val))
        strtab = [v for t, v in entries if t == 5]
        strsz = [v for t, v in entries if t == 10]
        named = [(t, v) for t, v in entries if t in tags]
        if not named:
            continue
        if len(strtab) != 1 or len(strsz) != 1:
            raise Refuse(r, "dynamic section names strings but has no single DT_STRTAB/DT_STRSZ")
        base = to_offset(strtab[0])
        if not _within(base, strsz[0], len(data)):
            raise Refuse(r, "DT_STRTAB runs past the end of the file")
        for tag, val in named:
            out[tags[tag]].append(_cstr(data, base + val, base + strsz[0], r))
    return out


def _rpath_ok(entry: str) -> bool:
    if names_binlog(entry):
        return False
    return re.fullmatch(r"\$(ORIGIN|\{ORIGIN\})(/.*)?", entry) is not None


def check_elf_dynamic(data: bytes) -> List[Tuple[str, str]]:
    out: List[Tuple[str, str]] = []
    dyn = elf_dynamic(data)
    for n in dyn["needed"]:
        if names_binlog(n):
            out.append(("2-elf-needed", f"DT_NEEDED {n}"))
    for n in dyn["soname"]:
        if names_binlog(n):
            out.append(("2-elf-soname", f"DT_SONAME {n}"))
    for tag in ("rpath", "runpath"):
        for value in dyn[tag]:
            for entry in value.split(":"):
                if not _rpath_ok(entry):
                    out.append(("2-elf-rpath", f"DT_{tag.upper()} entry {entry!r} "
                                                "(only $ORIGIN-relative, never binlog)"))
    return out


# --------------------------------------------------------------------------
# COFF objects (plain and bigobj) and import objects


def drectve_libs(text: str) -> List[str]:
    """The /DEFAULTLIB: values of a .drectve text, double quotes removed. A
    leading UTF-8 byte-order mark (as text or as its latin-1 bytes) is
    dropped, and tokens end at whitespace and at NUL alike."""
    for bom in ("\ufeff", "\xef\xbb\xbf"):
        if text.startswith(bom):
            text = text[len(bom):]
    out = []
    for m in re.finditer(r'(?:"[^"]*"|[^\s\0])+', text):
        tok = m.group(0)
        low = tok.lower()
        for prefix in ("/defaultlib:", "-defaultlib:"):
            if low.startswith(prefix):
                out.append(tok[len(prefix):].replace('"', ""))
    return out


def coff_object(data: bytes) -> List[Tuple[str, str]]:
    """Complete parse of a plain COFF (machine 0x8664) or bigobj object, or
    Refuse; returns rule 2 findings of that parse."""
    r = "2-coff"
    if len(data) >= 4 and data[:4] == b"\0\0\xff\xff":
        (version, machine) = _u("<HH", data, 4, r)
        if version == 0:
            raise Refuse("1-kind", "import object (an import library member)")
        if version != 2 or data[12:28] != BIGOBJ_CLASSID:
            raise Refuse("1-kind", f"anonymous object (version {version}) that is not a bigobj object")
        if machine != AMD64:
            raise Refuse("1-kind", f"bigobj object for machine {machine:#x}")
        (nsec, symptr, nsym) = _u("<III", data, 44, r)
        sec_off, sym_size, nsec_fmt = 56, 20, "<8sIiHBB"
    else:
        (machine, nsec, _ts, symptr, nsym, opt_size, _ch) = _u("<HHIIIHH", data, 0, r)
        if machine != AMD64:
            raise Refuse("1-kind", f"COFF object for machine {machine:#x}, not 0x8664")
        if opt_size != 0:
            # An object has no optional header (PE/COFF spec, COFF File
            # Header): the bytes it would name are read as nothing.
            raise Refuse(r, f"SizeOfOptionalHeader {opt_size} in an object (must be 0)")
        sec_off, sym_size, nsec_fmt = 20, 18, "<8sIhHBB"
    if not _within(sec_off, 40 * nsec, len(data)):
        raise Refuse(r, "section headers run past the end of the object")
    strtab_off = None
    strtab_end = None
    if nsym or symptr:
        if not _within(symptr, sym_size * nsym, len(data)):
            raise Refuse(r, "symbol table runs past the end of the object")
        strtab_off = symptr + sym_size * nsym
        if not _within(strtab_off, 4, len(data)):
            raise Refuse(r, "string-table size field runs past the end of the object")
        (strsize,) = _u("<I", data, strtab_off, r)
        if strsize < 4 or not _within(strtab_off, strsize, len(data)):
            raise Refuse(r, "string table runs past the end of the object")
        strtab_end = strtab_off + strsize
        # Every entry is NUL-terminated, so a nonempty table ends with a
        # NUL; then any offset inside it names a terminated string, and the
        # symbol loop below needs no search.
        if strsize > 4 and data[strtab_end - 1] != 0:
            raise Refuse(r, "string table does not end with a NUL")

    def long_name(off: int) -> str:
        if strtab_off is None:
            raise Refuse(r, "long name without a string table")
        if off < 4:
            # The table's first four bytes are its size field (PE/COFF spec,
            # COFF String Table): no name starts inside them.
            raise Refuse(r, f"long name at offset {off} points into the string table's size field")
        return _cstr(data, strtab_off + off, strtab_end, r)

    out: List[Tuple[str, str]] = []
    regions = [(0, sec_off + 40 * nsec)]
    if strtab_off is not None:
        regions.append((symptr, strtab_end))
    drectve_bytes = 0
    for i in range(nsec):
        h = sec_off + 40 * i
        raw_name = data[h:h + 8]
        if raw_name[:1] == b"/" and raw_name[1:2] != b"/":
            digits = raw_name[1:].rstrip(b"\0").decode("ascii", "replace")
            if not digits.isdigit():
                raise Refuse(r, f"section {i} has an unreadable long name")
            name = long_name(int(digits))
        elif raw_name[:2] == b"//":
            raise Refuse(r, f"section {i} has a base-64 long name (not read)")
        else:
            name = raw_name.rstrip(b"\0").decode("utf-8", "replace")
        (rawsize, rawptr, relptr, lineptr, nrel, nline, chars) = _u("<IIIIHHI", data, h + 16, r)
        # Directives: a section named .drectve (any letter case, any suffix,
        # as a grouped .drectve$x) or flagged IMAGE_SCN_LNK_INFO (0x200,
        # "contains comments or other information", PE/COFF spec, Section
        # Flags), so a renamed directive section is still read. MSVC also
        # flags .chks64 and .voltbl so; they are read the same way.
        is_drectve = name.lower().startswith(".drectve") or bool(chars & 0x200)
        # PointerToRawData 0 is an uninitialised section (.bss): no file data.
        if rawptr or is_drectve:
            if not _within(rawptr, rawsize, len(data)):
                what = ".drectve data" if is_drectve else f"section {i} raw data"
                raise Refuse(r, f"{what} runs past the end of the object")
            if rawsize:
                regions.append((rawptr, rawptr + rawsize))
        # A count with no pointer names records nowhere, and a pointer with
        # no count points at bytes nothing reads: both refused, except
        # PointerToRelocations with no relocations, which is accepted and
        # covers nothing (seen in the import descriptor object of an
        # MSVC-built import library); the bytes it points at must still be
        # covered.
        if nrel and not relptr:
            raise Refuse(r, f"section {i} has {nrel} relocations but PointerToRelocations 0")
        if nline and not lineptr:
            raise Refuse(r, f"section {i} has {nline} line numbers but PointerToLinenumbers 0")
        if lineptr and not nline:
            raise Refuse(r, f"section {i} has PointerToLinenumbers {lineptr:#x} but no line numbers")
        if nrel:
            if nrel == 0xFFFF and chars & 0x01000000:  # IMAGE_SCN_LNK_NRELOC_OVFL
                (nrel,) = _u("<I", data, relptr, r)    # the first record holds the count
            if not _within(relptr, 10 * nrel, len(data)):
                raise Refuse(r, f"section {i} relocations run past the end of the object")
            regions.append((relptr, relptr + 10 * nrel))
        if nline:
            if not _within(lineptr, 6 * nline, len(data)):
                raise Refuse(r, f"section {i} line numbers run past the end of the object")
            regions.append((lineptr, lineptr + 6 * nline))
        if is_drectve:
            # Sections may share raw data; reading the same bytes once per
            # header would make many headers over one large region
            # quadratic, so all .drectve data together is at most the object.
            drectve_bytes += rawsize
            if drectve_bytes > len(data):
                raise Refuse(r, ".drectve sections together hold more bytes than the object (they overlap)")
            raw = data[rawptr:rawptr + rawsize]
            low = raw.lower()
            if b"binlog" in low or "binlog".encode("utf-16-le") in low:
                out.append(("2-drectve", f".drectve section {name!r} names binlog"))
            if raw.startswith(b"\xef\xbb\xbf"):
                raw = raw[3:]
            for lib in drectve_libs(raw.decode("latin-1")):
                if names_binlog(lib):
                    out.append(("2-drectve", f".drectve /DEFAULTLIB:{lib}"))
    # Symbol names are compared in place, never searched or decoded: a long
    # name is an offset inside the string table, which ends with a NUL. A
    # short (8-byte) name cannot hold the 20-byte import-descriptor prefix.
    k = 0
    while k < nsym:
        rec = symptr + sym_size * k
        (raw, _value, _secno, _type, _cls, naux) = _u(nsec_fmt, data, rec, r)
        if raw[:4] == b"\0\0\0\0":
            (off,) = struct.unpack_from("<I", raw, 4)
            if strtab_off is None or off >= strtab_end - strtab_off:
                raise Refuse(r, f"symbol {k}: long name at offset {off} is outside the string table")
            if off < 4:
                raise Refuse(r, f"symbol {k}: long name at offset {off} points into the string table's size field")
            if data.startswith(IMPORT_DESCRIPTOR, strtab_off + off):
                raise Refuse("1-kind", f"import library member (symbol {long_name(off)})")
        k += 1 + naux
    if k != nsym:
        raise Refuse(r, "auxiliary symbol records run past the symbol table")
    # Every byte belongs to the headers, a section's raw data, relocations
    # or line numbers, or the symbol and string tables: MSVC and clang-cl
    # objects tile exactly (no gap, nothing after the string table).
    _covered(data, regions, None, "section")
    return out


def import_object_dll(data: bytes) -> Optional[str]:
    """The DLL name of an MSVC short import object, or None if the data is
    not one or its names cannot be read."""
    if len(data) < 20 or data[:4] != b"\0\0\xff\xff" or struct.unpack_from("<H", data, 4)[0] != 0:
        return None
    (size,) = struct.unpack_from("<I", data, 12)
    body = data[20:20 + size]
    parts = body.split(b"\0")
    if len(parts) < 2:
        return None
    return parts[1].decode("utf-8", "replace")


# --------------------------------------------------------------------------
# PE images


def pe_names(data: bytes) -> Optional[Dict[str, List[str]]]:
    """DLL names of the import (data directory 1) and delay-load import (13)
    tables, and the export directory's DLL name (0). None when the file
    starts with MZ but holds no PE signature where e_lfanew points."""
    r = "2-pe"
    (lfanew,) = _u("<I", data, 0x3C, r)
    if data[lfanew:lfanew + 4] != b"PE\0\0":
        return None
    coff = lfanew + 4
    (_machine, nsec, _ts, _sym, _nsym, opt_size, _ch) = _u("<HHIIIHH", data, coff, r)
    opt = coff + 20
    (opt_magic,) = _u("<H", data, opt, r)
    if opt_magic == 0x10B:
        (image_base,) = _u("<I", data, opt + 28, r)
        (nrva,) = _u("<I", data, opt + 92, r)
        dd = opt + 96
    elif opt_magic == 0x20B:
        (image_base,) = _u("<Q", data, opt + 24, r)
        (nrva,) = _u("<I", data, opt + 108, r)
        dd = opt + 112
    else:
        raise Refuse(r, f"unknown optional header magic {opt_magic:#x}")
    if dd + 8 * min(nrva, 16) > opt + opt_size:
        raise Refuse(r, "data directories run past the optional header")
    sections = []
    for i in range(nsec):
        (vsize, va, rawsize, rawptr) = _u("<IIII", data, opt + opt_size + i * 40 + 8, r)
        sections.append((va, max(vsize, rawsize), rawsize, rawptr))

    def to_offset(rva: int) -> int:
        for va, span, rawsize, rawptr in sections:
            if va <= rva < va + span:
                if rva - va >= rawsize:
                    raise Refuse(r, f"RVA {rva:#x} has no file data")
                return rawptr + (rva - va)
        if sections and rva < min(s[0] for s in sections) and rva < len(data):
            return rva
        raise Refuse(r, f"RVA {rva:#x} is in no section")

    def directory(index: int) -> Tuple[int, int]:
        if index >= nrva:
            return 0, 0
        return _u("<II", data, dd + 8 * index, r)

    out: Dict[str, List[str]] = {"imports": [], "delay": [], "export": []}
    rva, _size = directory(0)
    if rva:
        (name_rva,) = _u("<I", data, to_offset(rva) + 12, r)
        out["export"].append(_cstr(data, to_offset(name_rva), len(data), r))
    rva, _size = directory(1)
    if rva:
        off = to_offset(rva)
        for k in range(100000):
            desc = _u("<IIIII", data, off + 20 * k, r)
            if desc == (0, 0, 0, 0, 0):
                break
            out["imports"].append(_cstr(data, to_offset(desc[3]), len(data), r))
        else:
            raise Refuse(r, "import directory is not terminated")
    rva, _size = directory(13)
    if rva:
        off = to_offset(rva)
        for k in range(100000):
            desc = _u("<IIIIIIII", data, off + 32 * k, r)
            if desc == (0,) * 8:
                break
            attrs, name = desc[0], desc[1]
            if not attrs & 1:  # pre-VC7 descriptor: virtual addresses
                if name < image_base:
                    raise Refuse(r, "delay-load name address below the image base")
                name -= image_base
            out["delay"].append(_cstr(data, to_offset(name), len(data), r))
        else:
            raise Refuse(r, "delay-load import directory is not terminated")
    return out


def check_pe(data: bytes) -> List[Tuple[str, str]]:
    names = pe_names(data)
    if names is None:
        return [("2-pe", "MZ file without a PE header")]
    out: List[Tuple[str, str]] = []
    for n in names["imports"]:
        if names_binlog(n):
            out.append(("2-pe-import", f"imports {n}"))
    for n in names["delay"]:
        if names_binlog(n):
            out.append(("2-pe-import", f"delay-loads {n}"))
    for n in names["export"]:
        if names_binlog(n):
            out.append(("2-pe-export", f"export directory names {n}"))
    return out


# --------------------------------------------------------------------------
# ar archives


class ArMember(NamedTuple):
    index: int
    raw: str           # the header's name field, trailing spaces removed
    name: str          # decoded name (long names resolved, terminator removed)
    special: bool      # a symbol or long-name table
    body: bytes


SPECIAL_MEMBERS = ("/", "//", "/SYM64/")
# The special members an archive starts with, by writer: GNU ar / llvm-ar
# (at most one symbol table, then at most one long-name table) and MSVC
# lib.exe / llvm-lib (the first and second linker members, then an optional
# long-name table).
GNU_LEADS = ((), ("/",), ("/SYM64/",), ("//",), ("/", "//"), ("/SYM64/", "//"))
MSVC_LEADS = (("/", "/"), ("/", "/", "//"))
# Padding allowed after a symbol table's names: NUL bytes only, fewer than
# eight (binutils pads `/` to even and `/SYM64/` to 8, llvm-ar and
# llvm-lib add one NUL).
MAX_NAME_PAD = 7


def _ar_walk(data: bytes) -> List[Tuple[int, str, bytes]]:
    """(header offset, header name field, body) of every member; each odd
    body must be followed by the padding byte `\\n`."""
    r = "1-parse"
    raw: List[Tuple[int, str, bytes]] = []
    off = 8
    while off < len(data):
        hdr = data[off:off + 60]
        if len(hdr) < 60 or hdr[58:60] != b"`\n":
            raise Refuse(r, f"bad ar member header at offset {off}")
        size_txt = hdr[48:58].strip()
        if not size_txt.isdigit():
            raise Refuse(r, f"bad ar member size at offset {off}")
        size = int(size_txt)
        if not _within(off + 60, size, len(data)):
            raise Refuse(r, f"ar member at offset {off} runs past the end of the archive")
        end = off + 60 + size
        if size & 1:
            if end >= len(data):
                raise Refuse(r, f"ar member at offset {off}: padding byte missing at the end of the archive")
            if data[end] != 0x0A:
                raise Refuse(r, f"ar member at offset {off}: padding byte {data[end]:#04x} is not a line feed")
        raw.append((off, hdr[:16].decode("latin-1").rstrip(" "), data[off + 60:end]))
        off = end + (size & 1)
    return raw


def _ar_style(names: List[str], kinds: FrozenSet[str]) -> str:
    """"gnu" or "msvc": the writer whose special-member order the archive
    follows (a Linux archive must be GNU's, a Windows one MSVC's), or
    Refuse."""
    lead = 0
    while lead < len(names) and names[lead] in SPECIAL_MEMBERS:
        lead += 1
    for name in names[lead:]:
        if name in SPECIAL_MEMBERS:
            raise Refuse("1-parse", f"special member {name!r} after an object member")
    got = tuple(names[:lead])
    styles = []
    if ELF_KIND in kinds and got in GNU_LEADS:
        styles.append("gnu")
    if COFF_KIND in kinds and got in MSVC_LEADS:
        styles.append("msvc")
    if not styles:
        want = " or ".join(w for k, w in ((ELF_KIND, "GNU (at most one / or /SYM64/, then at most one //)"),
                                          (COFF_KIND, "MSVC (/, /, then an optional //)")) if k in kinds)
        raise Refuse("1-parse", f"special members {list(got)} are not in the {want} layout")
    return styles[0]


def _long_names(table: bytes, style: str) -> Dict[int, str]:
    """The long-name table's entries by offset: GNU "name/" + LF each, MSVC
    NUL-terminated names (no LF inside); in both, one trailing LF of padding
    is allowed as the table's last byte. Each name is at most MAX_NAME
    bytes."""
    r = "1-parse"
    out: Dict[int, str] = {}
    pos = 0
    while pos < len(table):
        if pos == len(table) - 1 and table[pos:] == b"\n":
            # binutils pads the GNU table to an even size; llvm-lib pads an
            # odd MSVC table the same way, inside the member.
            break
        if style == "gnu":
            stop = table.find(b"\n", pos)
            if stop < 0:
                raise Refuse(r, f"long-name entry at offset {pos} is not terminated by a line feed")
            entry = table[pos:stop]
            if len(entry) < 2 or not entry.endswith(b"/"):
                raise Refuse(r, f"long-name entry at offset {pos} does not end with '/' before its line feed")
            entry = entry[:-1]
            if b"\0" in entry:
                # A name ends at its first NUL wherever it is read as a C
                # string: the name tested and the name used would differ.
                raise Refuse(r, f"long-name entry at offset {pos} holds a NUL")
        else:
            stop = table.find(b"\0", pos)
            if stop < 0:
                raise Refuse(r, f"long-name entry at offset {pos} is not terminated by a NUL")
            entry = table[pos:stop]
            if not entry:
                raise Refuse(r, f"long-name entry at offset {pos} is empty")
            if b"\n" in entry:
                raise Refuse(r, f"long-name entry at offset {pos} holds a line feed")
        if len(entry) > MAX_NAME:
            raise Refuse(r, f"long-name entry at offset {pos} is longer than {MAX_NAME} bytes")
        out[pos] = entry.decode("utf-8", "replace")
        pos = stop + 1
    return out


def _symbol_names(body: bytes, pos: int, n: int, what: str) -> None:
    """Exactly n non-empty NUL-terminated names from pos, then at most
    MAX_NAME_PAD NUL bytes to the end of the member."""
    r = "1-parse"
    for k in range(n):
        stop = body.find(b"\0", pos)
        if stop < 0:
            raise Refuse(r, f"{what}: symbol name {k} is not NUL-terminated inside the member")
        if stop == pos:
            raise Refuse(r, f"{what}: symbol name {k} is empty")
        pos = stop + 1
    tail = body[pos:]
    if len(tail) > MAX_NAME_PAD or any(tail):
        raise Refuse(r, f"{what}: {len(tail)} bytes after the {n} symbol names "
                        f"(only up to {MAX_NAME_PAD} NUL bytes of padding)")


def _ints(body: bytes, off: int, n: int, code: str, big: bool) -> array:
    """n unsigned integers of array typecode `code` (H, I or Q: 2, 4 or 8
    bytes) at `off`, already known to lie inside `body`: one compact copy,
    not a Python int per entry (a table can hold millions)."""
    a = array(code)
    a.frombytes(memoryview(body)[off:off + n * a.itemsize])
    if big != (sys.byteorder == "big"):
        a.byteswap()
    return a


def _symtab_be(body: bytes, width: int, what: str) -> array:
    """A GNU `/` or `/SYM64/` table, or MSVC's first linker member:
    big-endian count, that many big-endian member offsets, the names.
    Returns the offsets."""
    fmt = ">I" if width == 4 else ">Q"
    if len(body) < width:
        raise Refuse("1-parse", f"{what}: shorter than its symbol count")
    (n,) = struct.unpack_from(fmt, body, 0)
    if n > (len(body) - width) // width:
        raise Refuse("1-parse", f"{what}: {n} offsets run past the member")
    offs = _ints(body, width, n, fmt[1], big=True)
    _symbol_names(body, width + width * n, n, what)
    return offs


def _second_linker(body: bytes) -> array:
    """MSVC's second linker member: little-endian member count m, m member
    offsets, symbol count n, n 1-based member indices (u16), the names.
    Returns the member offsets."""
    what = "second linker member"
    r = "1-parse"
    (m,) = _u("<I", body, 0, r)
    if m > (len(body) - 8) // 4:
        raise Refuse(r, f"{what}: {m} member offsets run past the member")
    offs = _ints(body, 4, m, "I", big=False)
    (n,) = _u("<I", body, 4 + 4 * m, r)
    if n > (len(body) - 8 - 4 * m) // 2:
        raise Refuse(r, f"{what}: {n} symbol indices run past the member")
    idx = _ints(body, 8 + 4 * m, n, "H", big=False)
    if n and (min(idx) < 1 or max(idx) > m):
        k = next(k for k, v in enumerate(idx) if not 1 <= v <= m)
        raise Refuse(r, f"{what}: symbol {k} has member index {idx[k]}, not in 1..{m}")
    _symbol_names(body, 8 + 4 * m + 2 * n, n, what)
    return offs


def ar_members(data: bytes, kinds: FrozenSet[str] = ANY_KIND) -> List[ArMember]:
    """Every member of a GNU or MSVC `ar` archive, names decoded, or Refuse.
    The special members are parsed completely: their order per writer (and
    per OS through `kinds`), the long-name table's entries (each one named
    by some member; a member's /<n> names the start of an entry), and every
    symbol table (its counts inside the member, every offset on an object
    member's header, exactly its names, NUL padding only). An archive with
    no object member is refused."""
    r = "1-parse"
    raw = _ar_walk(data)
    style = _ar_style([name for _, name, _ in raw], kinds)
    tables = [(name, body) for _, name, body in raw if name in SPECIAL_MEMBERS]
    longnames = next((body for name, body in tables if name == "//"), None)
    entries = _long_names(longnames, style) if longnames is not None else {}
    named: set = set()
    out = []
    for i, (_off, name, body) in enumerate(raw):
        if name in SPECIAL_MEMBERS:
            out.append(ArMember(i, name, name, True, body))
            continue
        if re.fullmatch(r"/[0-9]+", name):
            idx = int(name[1:])
            if longnames is None:
                raise Refuse(r, f"member {i}: long name {name} but no long-name table")
            if idx not in entries:
                raise Refuse(r, f"member {i}: long name {name} is not the start of an entry in the long-name table")
            named.add(idx)
            entry = entries[idx]
        elif name.startswith("/"):
            raise Refuse("1-kind", f"member {i}: unknown special member {name!r}")
        elif name.startswith("#1/"):
            raise Refuse("1-kind", f"member {i}: BSD-style name {name!r}")
        else:
            entry = name
        if entry.endswith("/"):
            entry = entry[:-1]
        out.append(ArMember(i, name, entry, False, body))
    for pos in sorted(set(entries) - named):
        raise Refuse(r, f"long-name entry at offset {pos} ({entries[pos]!r}) is referenced by no member")
    objects = {off for off, name, _ in raw if name not in SPECIAL_MEMBERS}
    if not objects:
        raise Refuse(r, "archive holds no object member")
    # Structure first, offsets after: a table's own shape is reported even
    # when a size change elsewhere has moved the members.
    checked: List[Tuple[str, array]] = []
    syms = [(name, body) for name, body in tables if name != "//"]
    for k, (name, body) in enumerate(syms):
        if style == "msvc":
            what = "first linker member" if k == 0 else "second linker member"
            offs = _symtab_be(body, 4, what) if k == 0 else _second_linker(body)
        else:
            what = f"symbol table {name}"
            offs = _symtab_be(body, 8 if name == "/SYM64/" else 4, what)
        checked.append((what, offs))
    for what, offs in checked:
        for o in offs:
            if o not in objects:
                raise Refuse(r, f"{what}: offset {o} does not point at an object member header")
    return out


def object_findings(body: bytes, kinds: FrozenSet[str]) -> List[Tuple[str, str]]:
    """Parse-or-refuse of one `ar` member's content as a listed kind, with
    rule 2's object checks on that same parse."""
    m = magic(body)
    if m == "pe":
        raise Refuse("1-kind", "PE image")
    if m in ("ar", "thin"):
        raise Refuse("1-kind", "nested archive")
    if m == "elf":
        if ELF_KIND not in kinds:
            raise Refuse("1-kind", "ELF object where only COFF objects are accepted")
        elf_rel(body)
        return []
    if COFF_KIND not in kinds:
        raise Refuse("1-kind", "not a relocatable ELF64 x86-64 object")
    return coff_object(body)


def denied_basename(base: str) -> Optional[str]:
    low = base.lower()
    for pat in DENY_BASENAMES:
        if fnmatch.fnmatchcase(low, pat):
            return pat
    return None


def scan_ar(data: bytes, where: str, member: str, kinds: FrozenSet[str]) -> List[Finding]:
    out: List[Finding] = []
    try:
        members = ar_members(data, kinds)
    except Refuse as e:
        out.append(Finding(where, member, e.rule, f"unreadable ar archive: {e.text}"))
        for hit in scan_bytes(data):
            out.append(Finding(where, member, "2-bytes", hit))
        return out
    for am in members:
        sub = f"{member}[{am.index}:{am.raw}]"
        for hit in scan_bytes(am.body):
            out.append(Finding(where, sub, "2-bytes", hit))
        if am.special:
            continue
        base = re.split(r"[/\\]", am.name)[-1]
        pat = denied_basename(base)
        if pat:
            out.append(Finding(where, sub, "1-deny", f"member name {am.name!r} is a binlog file name ({pat})"))
        dll = import_object_dll(am.body)
        if dll is not None and names_binlog(dll):
            out.append(Finding(where, sub, "2-import", f"import object for {dll}"))
        try:
            for rule, text in object_findings(am.body, kinds):
                out.append(Finding(where, sub, rule, text))
        except Refuse as e:
            out.append(Finding(where, sub, e.rule, e.text))
    return out


def scan_binary(data: bytes, where: str, member: str, kinds: FrozenSet[str] = ANY_KIND) -> List[Finding]:
    """Rule 2 (and rule 1's parse-or-refuse for `ar` members) on one binary."""
    kind = magic(data)
    out: List[Finding] = []
    if kind == "thin":
        return [Finding(where, member, "1-kind", "thin ar archive (members live outside it)")]
    if kind == "ar":
        return scan_ar(data, where, member, kinds)
    try:
        if kind == "elf":
            if len(data) >= 18 and data[5] == 1 and struct.unpack_from("<H", data, 16)[0] == 1:
                elf_rel(data)
            else:
                out += [Finding(where, member, r, t) for r, t in check_elf_dynamic(data)]
        elif kind == "pe":
            out += [Finding(where, member, r, t) for r, t in check_pe(data)]
    except Refuse as e:
        out.append(Finding(where, member, e.rule, e.text))
    for hit in scan_bytes(data):
        out.append(Finding(where, member, "2-bytes", hit))
    return out


# --------------------------------------------------------------------------
# Rule 3: CMake files


LINE_BREAKS = frozenset("\n\r\v\f\x1c\x1d\x1e\x85  ")


def cmake_code(text: str) -> str:
    """The text with comments (`# ...` and bracket comments `#[[ ... ]]`)
    blanked out; quoted and bracket arguments are kept whole, so a `#`
    inside them is not a comment. Line breaks are kept."""
    out: List[str] = []
    i, n = 0, len(text)
    bracket = re.compile(r"\[(=*)\[")
    while i < n:
        c = text[i]
        if c == '"':
            j = i + 1
            while j < n and text[j] != '"':
                j += 2 if text[j] == "\\" else 1
            out.append(text[i:j + 1])
            i = j + 1
        elif c == "[" and bracket.match(text, i):
            m = bracket.match(text, i)
            close = "]" + m.group(1) + "]"
            j = text.find(close, m.end())
            j = n if j < 0 else j + len(close)
            out.append(text[i:j])
            i = j
        elif c == "#":
            m = bracket.match(text, i + 1)
            if m:
                close = "]" + m.group(1) + "]"
                j = text.find(close, m.end())
                j = n if j < 0 else j + len(close)
            else:
                j = text.find("\n", i)
                j = n if j < 0 else j
            # Keep every line break splitlines() sees, so findings keep
            # their line numbers.
            out.append("".join(ch for ch in text[i:j] if ch in LINE_BREAKS))
            i = j
        elif c == "\\":
            # An escape (`\#`, `\"`, `\[`) is a literal character, never the
            # start of a comment, quoted or bracket argument.
            out.append(text[i:i + 2])
            i += 2
        else:
            out.append(c)
            i += 1
    return "".join(out)


# `binlog` other than in the exact name binlog_compat.h (so not in
# binlog_compat.hpp or binlog_compat.h2 either).
BINLOG_RE = re.compile(r"(?i)binlog(?!_compat\.h(?![A-Za-z0-9_]))")
ORACLE_RE = re.compile(r"(?i)oracle")
# A drive letter, also glued to a flag (`-IC:/x`); a URL scheme's last
# letter followed by `://` (`https://`) is not one.
DRIVE_RE = re.compile(r"(?<![A-Za-z])[A-Za-z]:[/\\]|(?<=[A-Za-z])[A-Za-z]:[/\\](?!/)")
# A `/` starting a value, an argument, a list item, a bracket argument or a
# generator-expression branch (`$<cond:/abs>`, `-Wl,-rpath,/abs`,
# `--sysroot=/abs`, `[[/abs]]`), followed by at least one component. `}/`
# and `>/` (paths under ${_IMPORT_PREFIX} or $<INSTALL_PREFIX>) and `://`
# (a URL) do not match.
ROOTED_RE = re.compile(r"(^|[\s\"';(:,=\[])/[^/\s\"';)\]]+")
# A `/`-rooted path glued to a compiler or linker flag (`-L/abs`, `-I/abs`)
# or to a response-file `@` (`-Wl,@/abs`).
GLUED_RE = re.compile(r"(^|[\s\"';(:,=\[])(?:-[A-Za-z][A-Za-z0-9_-]*|@)/[^/\s\"';)\]]+")
# A UNC path (`//server/share`, `\\server\share`) in the same places,
# except after `:` (a URL).
UNC_RE = re.compile(r"(^|[\s\"';(,=\[])(//|\\{2,})[^/\\\s\"';)\]]+")
# After `:`, `//host` is a URL only behind a URL scheme (`https://`).
COLON_UNC_RE = re.compile(r"(?:(?<![A-Za-z0-9+.-])(?P<scheme>[A-Za-z][A-Za-z0-9+.-]*))?://[^/\s\"';)\]]+")
URL_SCHEMES = frozenset(("http", "https", "ftp", "ftps", "sftp", "ssh", "git", "git+ssh",
                         "git+https", "svn", "svn+ssh", "hg", "s3"))
# A file URL always names a place on some machine.
FILE_URL_RE = re.compile(r"(?i)(?<![A-Za-z0-9])file:/")


def _colon_unc(line: str) -> bool:
    return any(m.group("scheme") is None or m.group("scheme").lower() not in URL_SCHEMES
               for m in COLON_UNC_RE.finditer(line))


def scan_cmake(text: str, where: str, member: str) -> List[Finding]:
    out: List[Finding] = []
    for no, line in enumerate(text.splitlines(), start=1):
        if BINLOG_RE.search(line):
            out.append(Finding(where, f"{member}:{no}", "3-binlog", line.strip()[:200]))
        if ORACLE_RE.search(line):
            out.append(Finding(where, f"{member}:{no}", "3-oracle", line.strip()[:200]))
    for no, line in enumerate(cmake_code(text).splitlines(), start=1):
        if (DRIVE_RE.search(line) or ROOTED_RE.search(line) or GLUED_RE.search(line)
                or UNC_RE.search(line) or _colon_unc(line) or FILE_URL_RE.search(line)):
            out.append(Finding(where, f"{member}:{no}", "3-path", "absolute path: " + line.strip()[:200]))
    return out


# --------------------------------------------------------------------------
# Rule 1 (names, components, allowlists) and rule 5


def name_problem(name: str, kind: str) -> Optional[str]:
    if "\\" in name:
        return "holds a backslash"
    if "\0" in name:
        return "holds a NUL"
    if name.startswith("/") or re.match(r"[A-Za-z]:", name):
        return "is absolute"
    n = name[:-1] if kind == "dir" and name.endswith("/") else name
    if any(p in ("", ".", "..") for p in n.split("/")):
        return "has an empty, '.' or '..' component"
    return None


def resolved_parts(name: str) -> Optional[List[str]]:
    """Components after resolving '.' and '..' (None if it climbs above the
    root): the parts a path really lands on, for the top-directory test."""
    parts: List[str] = []
    for p in name.rstrip("/").split("/"):
        if p in ("", "."):
            continue
        if p == "..":
            if not parts:
                return None
            parts.pop()
        else:
            parts.append(p)
    return parts


def denied(name: str, kind: str = "file") -> Optional[str]:
    parts = name.rstrip("/").split("/")
    base = parts[-1]
    pat = denied_basename(base)
    if pat:
        return f"binlog file name ({pat})"
    # A directory entry: a zip name ends with "/", tarfile strips the "/".
    is_dir = kind == "dir" or name.endswith("/")
    if any(p.lower() == "binlog" for p in parts[:-1]) or (is_dir and base.lower() == "binlog"):
        return "binlog directory"
    return None


def banned_component(name: str) -> Optional[str]:
    for p in name.rstrip("/").split("/"):
        if p.lower() in BANNED_COMPONENTS:
            return p
    return None


def data_file(name: str) -> bool:
    return name.rstrip("/").lower().endswith(DATA_SUFFIXES)


ZLIB_VARIANTS = ("zlib", "zlib-ng")
# The compression library's archive name and licence file, per variant.
ZLIB_LIBRARY = {"zlib": "blfx_zlib", "zlib-ng": "blfx_zlibng"}
ZLIB_LICENCE = {"zlib": "share/licenses/blfx/zlib-LICENSE", "zlib-ng": "share/licenses/blfx/zlib-ng-LICENSE"}
ZLIB_NG_MARK = "-zlib-ng"
ARCHIVE_EXTENSIONS = (".tar.gz", ".tgz", ".tar", ".zip")


def library_paths(os_: str, zlib: str = "zlib") -> Tuple[str, str]:
    z = ZLIB_LIBRARY[zlib]
    if os_ == "windows":
        return "lib/blfx.lib", f"lib/{z}.lib"
    return "lib/libblfx.a", f"lib/lib{z}.a"


def archive_allowlist(os_: str, zlib: str = "zlib") -> List[re.Pattern]:
    pats = [r"include/blfx/(.+/)?[^/]+\.(hpp|h)",
            r"lib/cmake/blfx/[^/]+\.cmake",
            r"LICENSE", r"README\.md",
            r"share/licenses/blfx/LICENSE", re.escape(ZLIB_LICENCE[zlib])]
    pats += [re.escape(p) for p in library_paths(os_, zlib)]
    return [re.compile(p) for p in pats]


def archive_required(os_: str, zlib: str = "zlib") -> List[str]:
    return ["LICENSE", "README.md", "share/licenses/blfx/LICENSE", ZLIB_LICENCE[zlib],
            *library_paths(os_, zlib), "lib/cmake/blfx/blfxConfig.cmake", "include/blfx/blfx.hpp",
            "include/blfx/binlog_compat.h"]


def variant_name_problem(name: str, zlib: str) -> Optional[str]:
    """Rule 1: an archive file's name says its zlib variant. The zlib-ng
    variant's name ends in -zlib-ng right before the archive extension; a
    zlib archive's name holds no zlib-ng at all."""
    low = name.lower()
    ext = next((e for e in ARCHIVE_EXTENSIONS if low.endswith(e)), None)
    stem = low[: -len(ext)] if ext else low
    if zlib == "zlib-ng":
        if not stem.endswith(ZLIB_NG_MARK):
            return f"a zlib-ng archive's name must end in {ZLIB_NG_MARK} before its extension"
        return None
    if ZLIB_NG_MARK.lstrip("-") in low:
        return "a zlib archive's name must not name zlib-ng"
    return None


# --------------------------------------------------------------------------
# Readers


def _const(data: bytes) -> Callable[[], bytes]:
    return lambda: data


def read_zip(path: Path) -> List[Member]:
    out = []
    with zipfile.ZipFile(path) as zf:
        for zi in zf.infolist():
            name = zi.orig_filename  # as stored: ZipInfo.filename rewrites os.sep
            mode = (zi.external_attr >> 16) & 0o170000
            if name.endswith("/"):
                # A directory only with a directory mode (or none) and no
                # data.
                dir_ok = mode in (0, stat.S_IFDIR) and zi.file_size == 0
                kind = "dir" if dir_ok else "other"
            elif mode and mode != stat.S_IFREG:
                kind = "other"
            else:
                kind = "file"
            out.append(Member(name, kind, _const(zf.read(zi) if kind == "file" else b"")))
    return out


def read_tar(path: Path) -> List[Member]:
    out = []
    with tarfile.open(path, "r:*") as tf:
        for ti in tf.getmembers():
            if ti.isreg():
                f = tf.extractfile(ti)
                out.append(Member(ti.name, "file", _const(f.read() if f else b"")))
            else:
                out.append(Member(ti.name, "dir" if ti.isdir() else "other", _const(b"")))
    return out


def _walk_error(e: OSError) -> None:
    raise e  # os.walk would otherwise skip an unreadable directory silently


def read_dir(top: Path) -> List[Member]:
    out = []
    for root, dirs, files in os.walk(top, onerror=_walk_error, followlinks=False):
        for d in list(dirs):
            p = Path(root, d)
            rel = p.relative_to(top).as_posix()
            # A symlink, or on Windows any reparse point, is not a plain
            # directory.
            if p.is_symlink() or getattr(p.lstat(), "st_file_attributes", 0) & 0x400:
                out.append(Member(rel, "other", lambda: b""))
                dirs.remove(d)
            else:
                out.append(Member(rel + "/", "dir", lambda: b""))
        for f in files:
            p = Path(root, f)
            st = p.lstat()
            rel = p.relative_to(top).as_posix()
            if stat.S_ISREG(st.st_mode):
                out.append(Member(rel, "file", (lambda p=p: p.read_bytes())))
            else:
                out.append(Member(rel, "other", lambda: b""))
    return out


def read_any(path: Path) -> List[Member]:
    if path.is_dir():
        return read_dir(path)
    low = path.name.lower()
    if low.endswith(".zip"):
        return read_zip(path)
    if low.endswith((".tar", ".tar.gz", ".tgz")):
        return read_tar(path)
    raise UsageError(f"{path}: not a .zip, .tar, .tar.gz or .tgz file or a directory")


# --------------------------------------------------------------------------
# Checks


def check_members(members: List[Member], where: str, ver: str, os_: str,
                  under_top: bool = True, zlib: str = "zlib") -> List[Finding]:
    """Rules 1-3 and 5 on a package archive's members. With under_top
    False (a directory), member names are relative to the top directory."""
    out: List[Finding] = []
    top = f"blfx-{ver}"
    allow = archive_allowlist(os_, zlib)
    libs = library_paths(os_, zlib)
    kinds = OS_KINDS[os_]
    seen = set()

    def add(member: str, rule: str, text: str) -> None:
        out.append(Finding(where, member, rule, text))

    for m in members:
        name = m.name
        prob = name_problem(name, m.kind)
        if prob:
            add(name, "1-name", "member name " + prob)
        d = denied(name, m.kind)
        if d:
            add(name, "1-deny", d)
        b = banned_component(name)
        if b:
            add(name, "1-path", f"path component {b!r} (oracle and real-log files never ship)")
        if data_file(name):
            add(name, "5-data", "data file type")
        if m.kind == "other":
            add(name, "1-type", "not a regular file or directory (symlink, link, device or FIFO)")
            continue
        if under_top:
            parts = resolved_parts(name)
            if not parts or parts[0] != top:
                add(name, "1-topdir", f"not under the top directory {top}/")
                continue
            rel = "/".join(parts[1:])
        else:
            rel = name.rstrip("/") if m.kind == "dir" else name
        if m.kind == "dir":
            continue
        seen.add(rel)
        if not any(p.fullmatch(rel) for p in allow):
            add(name, "1-allow", "not in the archive allowlist")
        try:
            data = m.read()
        except Exception as e:  # noqa: BLE001 - any read failure refuses
            add(name, "read", f"cannot read member: {type(e).__name__}: {e}")
            continue
        kind = magic(data)
        if rel in libs:
            if kind != "ar":
                add(name, "1-content", "library that is not an ar archive")
        elif kind:
            add(name, "1-content", f"non-library member with {kind} content")
        if kind:
            out += scan_binary(data, where, name, kinds)
        if name.lower().endswith(".cmake"):
            out += scan_cmake(data.decode("utf-8", "replace"), where, name)

    for req in archive_required(os_, zlib):
        if req not in seen:
            add(req, "1-required", "required member missing")
    return out


def check_archive(path: Path, version: str, os_: str, zlib: str = "zlib") -> List[Finding]:
    where = str(path)
    if zlib not in ZLIB_VARIANTS:
        raise UsageError(f"unknown zlib variant {zlib!r}")
    head: List[Finding] = []
    if not path.is_dir():
        prob = variant_name_problem(path.name, zlib)
        if prob:
            head.append(Finding(where, "", "1-variant", prob))
    try:
        members = read_any(path)
        return head + check_members(members, where, version, os_, under_top=not path.is_dir(), zlib=zlib)
    except UsageError:
        raise
    except Exception as e:  # noqa: BLE001 - any read failure refuses as a
        # finding, not a traceback: zlib.error, an unknown compression, an
        # encrypted member, an unreadable directory, ...
        return head + [Finding(where, "", "read", f"cannot read the artifact: {type(e).__name__}: {e}")]


def check_source(path: Path) -> List[Finding]:
    """Rule 4 and rule 5 on a source tar (`git archive --format=tar`)."""
    where = str(path)
    out: List[Finding] = []
    try:
        members = read_tar(path)
    except Exception as e:  # noqa: BLE001
        return [Finding(where, "", "read", f"cannot read the source archive: {type(e).__name__}: {e}")]
    for m in members:
        parts = [p.lower() for p in m.name.rstrip("/").split("/")]
        if any(parts[i:i + 2] == ["tests", "oracle"] for i in range(len(parts) - 1)):
            out.append(Finding(where, m.name, "4-oracle", "under tests/oracle/ (export-ignore missing?)"))
        d = denied(m.name, m.kind)
        if d:
            out.append(Finding(where, m.name, "1-deny", d))
        if data_file(m.name):
            out.append(Finding(where, m.name, "5-data", "data file type"))
    return out


def scan_binary_file(path: Path, kinds: FrozenSet[str]) -> List[Finding]:
    data = path.read_bytes()
    if not magic(data):
        raise UsageError(f"{path}: not an ELF, PE or ar file")
    return scan_binary(data, str(path), "", kinds)


def scan_cmake_file(path: Path) -> List[Finding]:
    return scan_cmake(path.read_text(encoding="utf-8", errors="replace"), str(path), "")


def main(argv: List[str]) -> int:
    ap = argparse.ArgumentParser(prog="check_artifacts.py", allow_abbrev=False,
                                 description="Refuse artifacts that could ship Vector files, a dependency "
                                             "on them, or the oracle harness.")
    ap.add_argument("--version", help="X.Y.Z the archives must carry")
    ap.add_argument("--os", choices=["linux", "windows"], dest="os_")
    ap.add_argument("--zlib", choices=list(ZLIB_VARIANTS), default="zlib",
                    help="the archives' zlib variant (default zlib); an archive file's name must say it, "
                         "a directory is checked by content alone")
    ap.add_argument("--source", nargs="+", metavar="TAR", default=[])
    ap.add_argument("--scan-binaries", nargs="+", metavar="FILE", default=[])
    ap.add_argument("--scan-cmake", nargs="+", metavar="FILE", default=[])
    ap.add_argument("paths", nargs="*", metavar="ARCHIVE_OR_DIR")
    try:
        a = ap.parse_args(argv)
    except SystemExit as e:
        return 2 if e.code else 0
    findings: List[Finding] = []
    try:
        if not (a.paths or a.source or a.scan_binaries or a.scan_cmake):
            raise UsageError("nothing to check")
        if a.paths:
            if not a.version or not VERSION_RE.fullmatch(a.version):
                raise UsageError("--version X.Y.Z is required with archive paths")
            if a.os_ is None:
                raise UsageError("--os linux|windows is required with archive paths")
        for p in a.paths + a.source + a.scan_binaries + a.scan_cmake:
            if not Path(p).exists():
                raise UsageError(f"{p}: not found")
        for p in a.source + a.scan_binaries + a.scan_cmake:
            if not Path(p).is_file():
                raise UsageError(f"{p}: not a file")
        kinds = OS_KINDS[a.os_] if a.os_ else ANY_KIND
        for p in a.paths:
            findings += check_archive(Path(p), a.version, a.os_, a.zlib)
        for p in a.source:
            findings += check_source(Path(p))
        for p in a.scan_binaries:
            findings += scan_binary_file(Path(p), kinds)
        for p in a.scan_cmake:
            findings += scan_cmake_file(Path(p))
    except UsageError as e:
        print(f"check_artifacts: {e}", file=sys.stderr)
        return 2
    for f in findings:
        print(f)
    n = len(a.paths) + len(a.source) + len(a.scan_binaries) + len(a.scan_cmake)
    print(f"check_artifacts: {n} checked, {len(findings)} finding(s)", file=sys.stderr)
    return 1 if findings else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
