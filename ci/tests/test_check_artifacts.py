"""Tests for ci/check_artifacts.py. Every refusal asserts its own rule code,
so a rule that stops firing turns its test red even where another rule
would still refuse the fixture. Fixtures are built in memory
(binfixtures.py); none is ever written into the repository."""

from __future__ import annotations

import os
import shutil
import stat
import struct
import subprocess
import sys
import tarfile
import tempfile
import time
import tracemalloc
import unittest
import zipfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parent))

import binfixtures as bf  # noqa: E402
import check_artifacts as ca  # noqa: E402

SCRIPT = HERE.parent / "check_artifacts.py"
VER = "0.1.0"
TOP = f"blfx-{VER}"


def codes(findings):
    return {f.rule for f in findings}


def refused_by(findings, rule, fragment):
    """True when a finding has this rule and its text holds `fragment`: the
    check the case targets fired, not a later layer that also refuses."""
    return any(f.rule == rule and fragment in f.text for f in findings)


def scan(data, kinds=ca.ANY_KIND):
    return ca.scan_binary(data, "t", "m", kinds)


def scan_ar_member(body, os_="linux", name="x.o"):
    lib = bf.gnu_ar([(name, body)]) if os_ == "linux" else bf.msvc_ar([(name, body)])
    return ca.scan_binary(lib, "t", "m", ca.OS_KINDS[os_])


class Tmp(unittest.TestCase):
    def setUp(self):
        self._d = tempfile.TemporaryDirectory()
        self.tmp = Path(self._d.name)

    def tearDown(self):
        self._d.cleanup()

    def archive(self, files, os_="linux", fmt="tar", top=TOP, extra=()):
        if fmt == "zip":
            p = bf.write_zip(self.tmp / f"{TOP}-{os_}.zip", files, top, extra)
        else:
            p = bf.write_tar(self.tmp / f"{TOP}-{os_}.tar.gz", files, top, extra)
        return ca.check_archive(p, VER, os_)


# --------------------------------------------------------------------------
# Rule 1: names


class Names(Tmp):
    def test_vector_names_refused(self):
        for os_ in ("linux", "windows"):
            for name in ("binlog.dll", "Binlog.H", "libbinlog.so.1", "libbinlog.so", "binlog-0a1b.dll",
                         "binlog.lib", "binlog_objects.h", "binlog.pdb", "binlogx.pdb", "x/binlog/y.h"):
                with self.subTest(os=os_, name=name):
                    files = bf.good_tree(os_)
                    files["include/blfx/" + name] = b"x"
                    self.assertIn("1-deny", codes(self.archive(files, os_)))

    def test_oracle_and_realfiles_components_refused(self):
        for name in ("tests/oracle/x.cpp", "a/realfiles/b", "include/blfx/Oracle/x.hpp"):
            with self.subTest(name=name):
                files = bf.good_tree("linux")
                files[name] = b"x"
                self.assertIn("1-path", codes(self.archive(files)))

    def test_binlog_compat_header_accepted(self):
        f = self.archive(bf.good_tree("linux"))
        self.assertEqual(f, [])
        self.assertIsNone(ca.denied("include/blfx/binlog_compat.h"))

    def test_bad_paths_refused(self):
        for name in ("/x", "C:/x", "a\\b", f"{TOP}/../x", f"{TOP}/./x", f"{TOP}//x"):
            with self.subTest(name=name):
                p = self.tmp / "a.zip"
                files = bf.good_tree("linux")
                with zipfile.ZipFile(bf.write_zip(p, files, TOP), "a") as zf:
                    zi = zipfile.ZipInfo("x")
                    zi.filename = name  # ZipInfo() rewrites os.sep on Windows
                    zf.writestr(zi, b"x")
                self.assertIn("1-name", codes(ca.check_archive(p, VER, "linux")))

    def test_climbing_out_is_not_under_the_top_dir(self):
        p = self.tmp / "a.zip"
        with zipfile.ZipFile(bf.write_zip(p, bf.good_tree("linux"), TOP), "a") as zf:
            zf.writestr(zipfile.ZipInfo(f"{TOP}/../x"), b"x")
        self.assertIn("1-topdir", codes(ca.check_archive(p, VER, "linux")))

    def test_second_top_dir_and_outside_dir_entry(self):
        for extra in ([bf.tar_link("other", tarfile.DIRTYPE)],):
            f = self.archive(bf.good_tree("linux"), extra=extra)
            self.assertIn("1-topdir", codes(f))
        files = bf.good_tree("linux")
        p = bf.write_tar(self.tmp / "b.tar.gz", files, TOP)
        with tarfile.open(p, "r:gz") as tf:
            members = [(m, tf.extractfile(m).read() if m.isreg() else None) for m in tf.getmembers()]
        q = self.tmp / "c.tar.gz"
        with tarfile.open(q, "w:gz") as tf:
            for m, data in members:
                tf.addfile(m, None if data is None else __import__("io").BytesIO(data))
            ti = tarfile.TarInfo("blfx-9.9.9/lib")
            ti.type = tarfile.DIRTYPE
            tf.addfile(ti)
        self.assertIn("1-topdir", codes(ca.check_archive(q, VER, "linux")))

    def test_non_regular_members_refused(self):
        for ti in (bf.tar_link(f"{TOP}/l", tarfile.SYMTYPE), bf.tar_link(f"{TOP}/h", tarfile.LNKTYPE),
                   bf.tar_link(f"{TOP}/f", tarfile.FIFOTYPE)):
            with self.subTest(kind=ti.type):
                self.assertIn("1-type", codes(self.archive(bf.good_tree("linux"), extra=[ti])))
        f = self.archive(bf.good_tree("linux"), fmt="zip", extra=[bf.zip_symlink(f"{TOP}/s")])
        self.assertIn("1-type", codes(f))


# --------------------------------------------------------------------------
# Rule 1: allowlist and required members


class Allowlist(Tmp):
    def test_unlisted_refused(self):
        for os_ in ("linux", "windows"):
            for name in ("lib/pkgconfig/zlib.pc", "lib64/libblfx.a", "include/zlib.h", "include/zconf.h",
                         "tests/x", "bin/tool"):
                with self.subTest(os=os_, name=name):
                    files = bf.good_tree(os_)
                    files[name] = b"x"
                    self.assertIn("1-allow", codes(self.archive(files, os_)))

    def test_other_os_library_refused(self):
        files = bf.good_tree("linux")
        files["lib/blfx.lib"] = bf.library("windows")
        self.assertIn("1-allow", codes(self.archive(files, "linux")))

    def test_required_missing_refused(self):
        for os_ in ("linux", "windows"):
            for req in ca.archive_required(os_):
                with self.subTest(os=os_, missing=req):
                    files = bf.good_tree(os_)
                    del files[req]
                    f = self.archive(files, os_)
                    self.assertIn(Finding_for(req, "1-required"), {(x.member, x.rule) for x in f})

    def test_required_list(self):
        self.assertEqual(sorted(ca.archive_required("linux")), sorted([
            "LICENSE", "README.md", "share/licenses/blfx/LICENSE", "share/licenses/blfx/zlib-LICENSE", "lib/libblfx.a",
            "lib/libblfx_zlib.a", "lib/cmake/blfx/blfxConfig.cmake", "include/blfx/blfx.hpp",
            "include/blfx/binlog_compat.h"]))

    def test_wrong_version_top_dir(self):
        f = self.archive(bf.good_tree("linux"), top="blfx-0.0.0")
        self.assertIn("1-topdir", codes(f))

    def test_accepted_shapes(self):
        for os_ in ("linux", "windows"):
            for fmt in ("zip", "tar"):
                with self.subTest(os=os_, fmt=fmt):
                    self.assertEqual([str(x) for x in self.archive(bf.good_tree(os_), os_, fmt)], [])
            with self.subTest(os=os_, fmt="dir"):
                d = bf.write_dir(self.tmp / f"dir-{os_}", bf.good_tree(os_))
                self.assertEqual([str(x) for x in ca.check_archive(d, VER, os_)], [])

    def test_make_archive_output_accepted(self):
        stage = bf.write_dir(self.tmp / "stage" / TOP, bf.good_tree("linux"))
        for fmt, os_ in (("gztar", "linux"), ("zip", "linux")):
            with self.subTest(fmt=fmt):
                p = shutil.make_archive(str(self.tmp / f"m-{fmt}"), fmt, root_dir=stage.parent, base_dir=TOP)
                self.assertEqual([str(x) for x in ca.check_archive(Path(p), VER, os_)], [])


def Finding_for(member, rule):
    return (member, rule)


# --------------------------------------------------------------------------
# Rule 1: type by content


class Content(Tmp):
    def test_library_that_is_not_ar(self):
        files = bf.good_tree("linux")
        files["lib/libblfx.a"] = bf.elf_dyn()
        self.assertIn("1-content", codes(self.archive(files)))
        files = bf.good_tree("windows")
        files["lib/blfx.lib"] = bf.pe()
        self.assertIn("1-content", codes(self.archive(files, "windows")))

    def test_text_member_with_binary_magic(self):
        files = bf.good_tree("linux")
        files["include/blfx/blfx.hpp"] = b"\x7fELF" + b"\0" * 60
        self.assertIn("1-content", codes(self.archive(files)))
        files = bf.good_tree("linux")
        files["README.md"] = b"!<arch>\n"
        self.assertIn("1-content", codes(self.archive(files)))


class ElfParse(unittest.TestCase):
    # (fixture fields, a fragment of the targeted check's message)
    CASES = {
        "EI_CLASS 1": (dict(ei_class=1), "EI_CLASS"),
        "EI_DATA 2": (dict(ei_data=2), "EI_DATA"),
        "EI_VERSION 0": (dict(ei_version=0), "EI_VERSION"),
        "EM_386": (dict(e_machine=3), "e_machine"),
        "e_ehsize 52": (dict(e_ehsize=52), "e_ehsize"),
        "e_phnum 1": (dict(e_phnum=1), "e_phnum"),
        "e_shentsize 40": (dict(e_shentsize=40), "e_shentsize"),
        # Past the end of the section-name table but inside the object.
        "name past shstrtab": (dict(name_off_override=(1, 40)), "outside the section-name table"),
        "e_shnum 0": (dict(e_shnum=0), "extended section numbering"),
        "section table past the end": (dict(shoff_delta=64), "section header table runs past"),
        "e_shstrndx >= e_shnum": (dict(e_shstrndx=99), "e_shstrndx"),
        "section past the end": (dict(section_size_override=(1, 100000)), "section 1 runs past"),
    }

    def test_each_field_refused(self):
        for label, (kw, fragment) in self.CASES.items():
            with self.subTest(case=label):
                f = scan_ar_member(bf.elf_rel(**kw))
                self.assertTrue(refused_by(f, "1-parse", fragment), [str(x) for x in f])

    def test_clean_object_and_nobits_accepted(self):
        self.assertEqual(scan_ar_member(bf.elf_rel(nobits=[(".bss", 1 << 20)])), [])


class ArKinds(unittest.TestCase):
    def test_refused_kinds(self):
        cases = {
            "PE": (bf.pe(), "windows"),
            "PE (linux)": (bf.pe(), "linux"),
            "ET_DYN": (bf.elf_dyn(), "linux"),
            "ET_EXEC": (bf.elf_dyn(e_type=2), "linux"),
            "short import": (bf.short_import("x.dll"), "windows"),
            "long import": (bf.coff(symbols=[("__IMPORT_DESCRIPTOR_x", 1)]), "windows"),
            "Version 1 anonymous": (bf.anon(1, bf.LTCG_CLASSID), "windows"),
            "Machine 0x014c": (bf.coff(machine=0x14C), "windows"),
            "big-endian ClassID": (bf.anon(2, bf.BIGOBJ_CLASSID_BE), "windows"),
            "ELF in a Windows lib": (bf.clean_elf(), "windows"),
            "COFF in a Linux lib": (bf.clean_coff(), "linux"),
            "nested ar": (bf.gnu_ar([("a.o", bf.clean_elf())]), "linux"),
        }
        for label, (body, os_) in cases.items():
            with self.subTest(case=label):
                self.assertIn("1-kind", codes(scan_ar_member(body, os_)))

    def test_unknown_special_member(self):
        lib = bf.ar_raw([("/", b"\0\0\0\0"), ("/foo/", bf.clean_elf())])
        self.assertIn("1-kind", codes(scan(lib, ca.OS_KINDS["linux"])))

    def test_thin_archive(self):
        self.assertIn("1-kind", codes(scan(b"!<thin>\n")))


class DepLibs(unittest.TestCase):
    def test_deplibs_section_refused(self):
        obj = bf.elf_rel([(".text", 1, b"\xc3"), (".deplibs", 0x6FFF4C04, b"binlog\0")])
        self.assertIn("1-deplibs", codes(scan_ar_member(obj)))

    def test_llvm_addrsig_accepted(self):
        obj = bf.elf_rel([(".text", 1, b"\xc3"), (".llvm_addrsig", 0x6FFF4C03, b"")])
        self.assertEqual(scan_ar_member(obj), [])


# --------------------------------------------------------------------------
# Rule 2: COFF


class CoffBounds(unittest.TestCase):
    def test_plain_bounds(self):
        cases = {
            "section headers past the member": (dict(nsec_delta=1000), "section headers run past"),
            "symbol table past the member": (dict(symptr_delta=100000), "symbol table runs past"),
            "string-table size past the member": (dict(truncate=4), "string-table size field"),
            "string table past the member": (dict(strsize_override=100000), "string table runs past"),
            "drectve past the member": (dict(drectve_rawptr_delta=100000), ".drectve data runs past"),
        }
        for label, (kw, fragment) in cases.items():
            with self.subTest(case=label):
                obj = bf.coff(sections=((".text$mn", b"\xc3"), (".drectve", bf.drectve("LIBCMT"))), **kw)
                f = scan_ar_member(obj, "windows")
                self.assertTrue(refused_by(f, "2-coff", fragment), [str(x) for x in f])

    def test_bigobj_symbol_table_past_the_member(self):
        f = scan_ar_member(bf.coff(bigobj=True, symptr_delta=100000), "windows")
        self.assertTrue(refused_by(f, "2-coff", "symbol table runs past"), [str(x) for x in f])

    def test_defaultlib_values_lose_their_quotes(self):
        self.assertEqual(ca.drectve_libs(' /DEFAULTLIB:"zzz.lib" -defaultlib:y.lib /EXPORT:f '),
                         ["zzz.lib", "y.lib"])

    def test_drectve(self):
        cases = {
            "bigobj quoted": bf.coff(bigobj=True, sections=((".drectve", bf.drectve("binlog.lib")),)),
            "plain unquoted": bf.coff(sections=((".drectve", bf.drectve("binlog.lib", quoted=False)),)),
            "plain quoted mixed case": bf.coff(sections=((".drectve", bf.drectve("BinLog.lib")),)),
        }
        for label, obj in cases.items():
            with self.subTest(case=label):
                self.assertIn("2-drectve", codes(scan_ar_member(obj, "windows")))

    def test_bigobj_import_descriptor(self):
        obj = bf.coff(bigobj=True, symbols=[("__IMPORT_DESCRIPTOR_x", 1)])
        self.assertIn("1-kind", codes(scan_ar_member(obj, "windows")))

    def test_short_import_naming_binlog(self):
        f = codes(scan_ar_member(bf.short_import("binlog.dll"), "windows"))
        self.assertIn("2-import", f)
        self.assertIn("1-kind", f)


# --------------------------------------------------------------------------
# Rule 2: PE and ELF dynamic


class PeNames(unittest.TestCase):
    def test_refused(self):
        cases = {
            "import": (bf.pe(imports=["kernel32.dll", "binlog.dll"]), "2-pe-import"),
            "delay": (bf.pe(delay=["BINLOG.DLL"]), "2-pe-import"),
            "export name": (bf.pe(export_name="binlog.dll"), "2-pe-export"),
            "hashed name": (bf.pe(imports=["binlog-0123abcd.dll"]), "2-pe-import"),
        }
        for label, (img, rule) in cases.items():
            with self.subTest(case=label):
                self.assertIn(rule, codes(scan(img)))

    def test_parser_reads_names(self):
        n = ca.pe_names(bf.pe(imports=["a.dll"], delay=["b.dll"], export_name="blfx.dll"))
        self.assertEqual(n, {"imports": ["a.dll"], "delay": ["b.dll"], "export": ["blfx.dll"]})

    def test_mz_without_pe(self):
        self.assertIn("2-pe", codes(scan(b"MZ" + b"\0" * 62)))


class ElfDynamic(unittest.TestCase):
    def test_refused(self):
        cases = {
            "needed": (bf.elf_dyn(needed=["libc.so.6", "libbinlog.so"]), "2-elf-needed"),
            "soname": (bf.elf_dyn(soname="libbinlog.so.1"), "2-elf-soname"),
            "runpath binlog": (bf.elf_dyn(runpath="/opt/x/binlog"), "2-elf-rpath"),
            "rpath absolute": (bf.elf_dyn(rpath="/usr/lib"), "2-elf-rpath"),
        }
        for label, (img, rule) in cases.items():
            with self.subTest(case=label):
                self.assertIn(rule, codes(scan(img)))

    def test_origin_runpath_accepted(self):
        self.assertEqual(scan(bf.elf_dyn(needed=["libc.so.6"], runpath="$ORIGIN/../lib")), [])


class Bytes(unittest.TestCase):
    def test_strings_in_ar_members(self):
        cases = {
            "oracle marker": bf.clean_elf(["BLFX_ORACLE_LIBRARY"]),
            "UTF-16LE binlog.dll": bf.elf_rel([(".text", 1, b"\xc3"), (".rodata", 1, "binlog.dll".encode("utf-16-le"))]),
            "libbinlog": bf.clean_elf(["libbinlog"]),
        }
        for label, obj in cases.items():
            with self.subTest(case=label):
                self.assertIn("2-bytes", codes(scan_ar_member(obj)))


class ArNames(unittest.TestCase):
    def test_gnu_short_name(self):
        lib = bf.ar_raw([("/", b"\0\0\0\0"), ("libbinlog.so.1/", bf.clean_elf())])
        self.assertIn("1-deny", codes(scan(lib, ca.OS_KINDS["linux"])))

    def test_long_name_resolved(self):
        lib = bf.ar_raw([("/", b"\0\0\0\0"), ("//", b"x\\binlog.lib/\n"), ("/0", bf.clean_elf())])
        self.assertIn("1-deny", codes(scan(lib, ca.OS_KINDS["linux"])))

    def test_dangling_long_name(self):
        lib = bf.ar_raw([("/", b"\0\0\0\0"), ("//", b"a.o/\n"), ("/99", bf.clean_elf())])
        self.assertIn("1-parse", codes(scan(lib, ca.OS_KINDS["linux"])))


# --------------------------------------------------------------------------
# Rule 1: the `ar` special members are parsed, not taken on trust


def _set_u32(body, off, value, fmt):
    b = bytearray(body)
    struct.pack_into(fmt, b, off, value)
    return bytes(b)


class ArTables(unittest.TestCase):
    """Every special member is parsed completely (owner: parse-or-refuse,
    spec 4.6 rule 1), and they stand in the order their writer uses. Each
    case breaks one thing and asserts the check aimed at it fired."""

    OBJS = [("a_rather_long_object_name.cpp.o", None), ("b.o", None)]

    def gnu(self, **kw):
        return bf.gnu_ar([(n, bf.clean_elf()) for n, _ in self.OBJS], **kw)

    def msvc(self, **kw):
        return bf.msvc_ar([("CMakeFiles\\x.dir\\a.cpp.obj", bf.clean_coff()), ("b.obj", bf.clean_coff())], **kw)

    def refused(self, lib, os_, fragment, rule="1-parse"):
        f = scan(lib, ca.OS_KINDS[os_])
        self.assertTrue(refused_by(f, rule, fragment), [str(x) for x in f])

    # accepted shapes
    def test_real_tables_accepted(self):
        self.assertEqual(scan(self.gnu(), ca.OS_KINDS["linux"]), [])
        self.assertEqual(scan(self.gnu(sym64=True), ca.OS_KINDS["linux"]), [])
        self.assertEqual(scan(self.gnu(symbols=[["f", "g"], []]), ca.OS_KINDS["linux"]), [])
        self.assertEqual(scan(self.msvc(), ca.OS_KINDS["windows"]), [])
        self.assertEqual(scan(self.msvc(symbols=[[], ["f", "g"]]), ca.OS_KINDS["windows"]), [])
        # No symbol table at all (`ar rcS`), and GNU's even padding: a
        # trailing line feed in `//`, NUL bytes after the symbol names.
        no_symtab = bf.ar_raw([("//", b"a_rather_long_object_name.cpp.o/\n\n"), ("/0", bf.clean_elf())])
        self.assertEqual(scan(no_symtab, ca.OS_KINDS["linux"]), [])
        for pad in (b"\0", b"\0" * 7):
            with self.subTest(pad=len(pad)):
                self.assertEqual(scan(self.gnu(name_pad=pad), ca.OS_KINDS["linux"]), [])
                self.assertEqual(scan(self.gnu(sym64=True, name_pad=pad), ca.OS_KINDS["linux"]), [])

    def test_any_kind_takes_either_layout(self):
        self.assertEqual(scan(self.gnu()), [])
        self.assertEqual(scan(self.msvc()), [])

    # the symbol tables
    def test_gnu_count_past_the_member(self):
        lib = self.gnu(edit=lambda n, b: _set_u32(b, 0, 1000, ">I") if n == "/" else b)
        self.refused(lib, "linux", "offsets run past")

    def test_gnu_offset_not_on_a_member_header(self):
        lib = self.gnu(edit=lambda n, b: _set_u32(b, 4, struct.unpack_from(">I", b, 4)[0] + 2, ">I")
                       if n == "/" else b)
        self.refused(lib, "linux", "does not point at an object member header")

    def test_gnu_offset_on_a_special_member(self):
        lib = self.gnu(edit=lambda n, b: _set_u32(b, 4, 8, ">I") if n == "/" else b)
        self.refused(lib, "linux", "does not point at an object member header")

    def test_gnu_names_missing(self):
        # Two offsets but one name: the second name is not terminated.
        lib = self.gnu(edit=lambda n, b: b[:-len(b"sym1\0")] if n == "/" else b)
        self.refused(lib, "linux", "is not NUL-terminated")

    def test_gnu_bytes_after_the_names(self):
        lib = self.gnu(edit=lambda n, b: b + b"payload" if n == "/" else b)
        self.refused(lib, "linux", "after the 2 symbol names")

    def test_gnu_long_nul_padding(self):
        lib = self.gnu(edit=lambda n, b: b + b"\0" * 8 if n == "/" else b)
        self.refused(lib, "linux", "after the 2 symbol names")

    def test_gnu_empty_symbol_name(self):
        lib = self.gnu(symbols=[[""], []])
        self.refused(lib, "linux", "is empty")

    def test_sym64_offset_not_on_a_member_header(self):
        lib = self.gnu(sym64=True, edit=lambda n, b: _set_u32(b, 8, 9, ">Q") if n == "/SYM64/" else b)
        self.refused(lib, "linux", "does not point at an object member header")

    def test_msvc_first_offset_not_on_a_member_header(self):
        lib = self.msvc(edit=lambda k, b: _set_u32(b, 4, 3, ">I") if k == 0 else b)
        self.refused(lib, "windows", "first linker member: offset")

    def test_msvc_second_offset_not_on_a_member_header(self):
        lib = self.msvc(edit=lambda k, b: _set_u32(b, 4, 3, "<I") if k == 1 else b)
        self.refused(lib, "windows", "second linker member: offset")

    def test_msvc_second_index_out_of_range(self):
        # m = 2 objects; symbol indices sit after the symbol count.
        for bad in (0, 3):
            with self.subTest(index=bad):
                lib = self.msvc(edit=lambda k, b: (bytes(b[:16]) + struct.pack("<H", bad) + bytes(b[18:]))
                                if k == 1 else b)
                self.refused(lib, "windows", "member index")

    def test_msvc_second_counts_past_the_member(self):
        lib = self.msvc(edit=lambda k, b: _set_u32(b, 0, 10000, "<I") if k == 1 else b)
        self.refused(lib, "windows", "run past")

    def test_msvc_second_bytes_after_the_names(self):
        lib = self.msvc(edit=lambda k, b: b + b"x" if k == 1 else b)
        self.refused(lib, "windows", "after the 2 symbol names")

    # the long-name table
    def test_unreferenced_long_name_entry(self):
        lib = self.gnu(edit=lambda n, b: b + b"hidden_payload.o/\n" if n == "//" else b)
        self.refused(lib, "linux", "referenced by no member")
        lib = self.msvc(edit=lambda k, b: b + b"hidden\0" if k == 2 else b)
        self.refused(lib, "windows", "referenced by no member")

    def test_long_name_inside_an_entry(self):
        lib = bf.ar_raw([("//", b"abcdefghijklmnop.o/\n"), ("/3", bf.clean_elf())])
        self.refused(lib, "linux", "not the start of an entry")

    def test_gnu_entry_holding_a_nul(self):
        # Read as a C string the name would be "a.o", tested as written it
        # is longer: a NUL inside an entry is refused.
        for entry in (b"a.o\0binlog.lib/\n", b"x\0/\n", b"\0abcdefghijklmnop.o/\n"):
            with self.subTest(entry=entry):
                lib = bf.ar_raw([("//", entry), ("/0", bf.clean_elf())])
                self.refused(lib, "linux", "holds a NUL")

    def test_gnu_entry_without_its_slash(self):
        lib = bf.ar_raw([("//", b"abcdefghijklmnop.o\n"), ("/0", bf.clean_elf())])
        self.refused(lib, "linux", "does not end with")

    def test_gnu_entry_not_terminated(self):
        lib = bf.ar_raw([("//", b"abcdefghijklmnop.o/"), ("/0", bf.clean_elf())])
        self.refused(lib, "linux", "not terminated")

    def test_msvc_entry_not_terminated(self):
        lib = self.msvc(edit=lambda k, b: b[:-1] if k == 2 else b)
        self.refused(lib, "windows", "not terminated")

    # order and count of the special members
    def test_gnu_order(self):
        body = bf.clean_elf()
        cases = {
            "two symbol tables": [("/", b"\0\0\0\0"), ("/", b"\0\0\0\0"), ("a.o/", body)],
            "/ and /SYM64/": [("/", b"\0\0\0\0"), ("/SYM64/", b"\0" * 8), ("a.o/", body)],
            "// before /": [("//", b"abcdefghijklmnop.o/\n"), ("/", b"\0\0\0\0"), ("/0", body)],
            "two //": [("//", b"abcdefghijklmnop.o/\n"), ("//", b"x/\n"), ("/0", body)],
            "/ after an object": [("a.o/", body), ("/", b"\0\0\0\0")],
        }
        for label, members in cases.items():
            with self.subTest(case=label):
                self.refused(bf.ar_raw(members), "linux", "special member")

    def test_msvc_order(self):
        cases = {
            "GNU layout in a Windows lib": bf.gnu_ar([("a.obj", bf.clean_coff())]),
            "one linker member": bf.ar_raw([("/", b"\0\0\0\0"), ("a.obj/", bf.clean_coff())]),
            "three linker members": bf.ar_raw([("/", b"\0\0\0\0"), ("/", b"\0" * 8), ("/", b"\0" * 8),
                                               ("a.obj/", bf.clean_coff())]),
        }
        for label, lib in cases.items():
            with self.subTest(case=label):
                self.refused(lib, "windows", "special member")

    # the archive itself
    def test_no_object_member(self):
        for os_, lib in (("linux", bf.ar_raw([("/", b"\0\0\0\0")])), ("linux", b"!<arch>\n"),
                         ("windows", bf.ar_raw([("/", b"\0\0\0\0"), ("/", b"\0" * 8)]))):
            with self.subTest(os=os_, size=len(lib)):
                self.refused(lib, os_, "no object member")

    def test_padding_byte(self):
        odd = bf.elf_rel(tail=b"\0")
        self.assertEqual(len(odd) % 2, 1)
        with self.subTest(case="not a line feed"):
            lib = bf.ar_raw([("/", b"\0\0\0\0"), ("a.o/", odd), ("b.o/", bf.clean_elf())], pad=b"\0")
            self.refused(lib, "linux", "is not a line feed")
        with self.subTest(case="missing at the end"):
            lib = bf.ar_raw([("/", b"\0\0\0\0"), ("a.o/", odd)], pad=b"")
            self.refused(lib, "linux", "padding byte missing")

    def test_symbol_table_shorter_than_its_count(self):
        self.refused(bf.ar_raw([("/", b"\0\0"), ("a.o/", bf.clean_elf())]), "linux", "shorter than its symbol count")

    def test_msvc_second_symbol_count_past_the_member(self):
        # m = 2: the symbol count sits at byte 12.
        lib = self.msvc(edit=lambda k, b: _set_u32(b, 12, 10000, "<I") if k == 1 else b)
        self.refused(lib, "windows", "symbol indices run past")

    def test_msvc_empty_long_name_entry(self):
        lib = self.msvc(edit=lambda k, b: b"\0" + b if k == 2 else b)
        self.refused(lib, "windows", "is empty")

    def test_long_name_without_a_table(self):
        lib = bf.ar_raw([("/", b"\0\0\0\0"), ("/0", bf.clean_elf())])
        self.refused(lib, "linux", "no long-name table")

    # llvm-lib pads an odd MSVC long-name table to even with one LF inside
    # the member (then no padding byte after it), as binutils does for GNU.
    MSVC_LONG = b"CMakeFiles\\x.dir\\a.cpp.obj\0b.obj\0"

    def test_msvc_long_names_padded_inside_accepted(self):
        self.assertEqual(len(self.MSVC_LONG) % 2, 1)
        lib = self.msvc(edit=lambda k, b: b + b"\n" if k == 2 else b)
        self.assertEqual(scan(lib, ca.OS_KINDS["windows"]), [])

    def test_msvc_two_trailing_line_feeds(self):
        lib = self.msvc(edit=lambda k, b: b + b"\n\n" if k == 2 else b)
        self.refused(lib, "windows", "not terminated by a NUL")

    def test_msvc_line_feed_inside_the_table(self):
        # An LF before the second entry, which its member names at its true
        # start (one byte later): the LF is the only defect.
        lib = self.msvc(edit=lambda k, b: b.replace(b"\0b.obj", b"\0\nb.obj") if k == 2 else b)
        old = b"/27".ljust(16)
        self.assertEqual(lib.count(old), 1)
        lib = lib.replace(old, b"/28".ljust(16))
        self.refused(lib, "windows", "holds a line feed")

    def test_long_name_entry_length_cap(self):
        for os_, build in (("linux", bf.gnu_ar), ("windows", bf.msvc_ar)):
            obj = bf.clean_elf() if os_ == "linux" else bf.clean_coff()
            with self.subTest(os=os_, length=ca.MAX_NAME):
                self.assertEqual(scan(build([("n" * ca.MAX_NAME, obj)]), ca.OS_KINDS[os_]), [])
            with self.subTest(os=os_, length=ca.MAX_NAME + 1):
                self.refused(build([("n" * (ca.MAX_NAME + 1), obj)]), os_, "longer than 4096 bytes")


# --------------------------------------------------------------------------
# Rule 1: every byte of an object belongs to something the parse read


class ObjectCoverage(unittest.TestCase):
    def test_coff_header_only_with_a_payload(self):
        # 0 sections, 0 symbols: the 20-byte header covers nothing after it.
        obj = struct.pack("<HHIIIHH", 0x8664, 0, 0, 0, 0, 0, 0) + b"payload: anything at all"
        f = scan_ar_member(obj, "windows")
        self.assertTrue(refused_by(f, "1-parse", "past the end"), [str(x) for x in f])

    def test_coff_bytes_after_the_string_table(self):
        f = scan_ar_member(bf.clean_coff() + b"payload", "windows")
        self.assertTrue(refused_by(f, "1-parse", "past the end"), [str(x) for x in f])
        f = scan_ar_member(bf.coff(bigobj=True, tail=b"payload!"), "windows")
        self.assertTrue(refused_by(f, "1-parse", "past the end"), [str(x) for x in f])

    def test_coff_gap(self):
        f = scan_ar_member(bf.coff(gap=b"\0\0"), "windows")
        self.assertTrue(refused_by(f, "1-parse", "covered by nothing"), [str(x) for x in f])

    def test_coff_relocations_and_line_numbers_accepted(self):
        self.assertEqual(scan_ar_member(bf.coff(relocs=2, linenums=1), "windows"), [])
        self.assertEqual(scan_ar_member(bf.coff(relocs=3, reloc_ovfl=True), "windows"), [])
        self.assertEqual(scan_ar_member(bf.coff(bigobj=True, relocs=2), "windows"), [])

    def test_coff_relocations_past_the_member(self):
        for kw in (dict(relocs=2, nreloc_override=1000), dict(relocs=3, reloc_ovfl=True, nreloc_override=100000)):
            with self.subTest(**kw):
                f = scan_ar_member(bf.coff(**kw), "windows")
                self.assertTrue(refused_by(f, "2-coff", "relocations run past"), [str(x) for x in f])

    def test_coff_overflow_count_short_of_its_records(self):
        # The count names fewer records than are there: the rest is
        # covered by nothing.
        f = scan_ar_member(bf.coff(relocs=3, reloc_ovfl=True, nreloc_override=2), "windows")
        self.assertTrue(refused_by(f, "1-parse", "covered by nothing"), [str(x) for x in f])

    def test_coff_line_numbers_past_the_member(self):
        f = scan_ar_member(bf.coff(linenums=1, nline_override=1000), "windows")
        self.assertTrue(refused_by(f, "2-coff", "line numbers run past"), [str(x) for x in f])

    def test_coff_optional_header_in_an_object(self):
        b = bytearray(bf.clean_coff())
        struct.pack_into("<H", b, 16, 8)  # SizeOfOptionalHeader
        f = scan_ar_member(bytes(b), "windows")
        self.assertTrue(refused_by(f, "2-coff", "SizeOfOptionalHeader 8"), [str(x) for x in f])

    def test_coff_count_without_a_pointer(self):
        # Section 1 of a clean object has no relocation or line-number
        # records; a count with pointer 0 names records nowhere.
        for off, fragment in ((32, "relocations but PointerToRelocations 0"),
                              (34, "line numbers but PointerToLinenumbers 0")):
            with self.subTest(fragment=fragment):
                b = bytearray(bf.clean_coff())
                struct.pack_into("<H", b, 20 + off, 2)
                f = scan_ar_member(bytes(b), "windows")
                self.assertTrue(refused_by(f, "2-coff", fragment), [str(x) for x in f])

    def test_coff_pointer_without_a_count_accepted(self):
        # An MSVC-built import library's descriptor object has
        # PointerToRelocations with no relocations: a pointer alone covers
        # nothing.
        b = bytearray(bf.clean_coff())
        struct.pack_into("<I", b, 20 + 24, 20)
        self.assertEqual(scan_ar_member(bytes(b), "windows"), [])

    def test_coff_line_number_pointer_without_a_count(self):
        b = bytearray(bf.clean_coff())
        struct.pack_into("<I", b, 20 + 28, 20)  # PointerToLinenumbers of section 1
        f = scan_ar_member(bytes(b), "windows")
        self.assertTrue(refused_by(f, "2-coff", "but no line numbers"), [str(x) for x in f])

    def test_coff_string_table_without_its_final_nul(self):
        # The table's last byte (the NUL of its only entry) is cut off; the
        # symbol's long name would end at the table's end.
        name = "a_long_symbol_name"
        obj = bf.coff(symbols=((name, 1),), strsize_override=4 + len(name), truncate=1)
        f = scan_ar_member(obj, "windows")
        self.assertTrue(refused_by(f, "2-coff", "does not end with a NUL"), [str(x) for x in f])

    def test_coff_long_name_offset_inside_the_size_field(self):
        # A string-table offset below 4 names bytes of the table's size
        # field (PE/COFF spec, COFF String Table), for a symbol and for a
        # section alike.
        for off in (0, 1, 2, 3):
            sym = bytearray(bf.coff(symbols=(("a_long_symbol_name", 1),)))
            (symptr,) = struct.unpack_from("<I", sym, 8)
            struct.pack_into("<I", sym, symptr + 4, off)
            sec = bytearray(bf.coff(sections=((".text$mn_long_section", b"\xc3"),)))
            sec[20:28] = f"/{off}".encode().ljust(8, b"\0")
            for label, obj in (("symbol", sym), ("section", sec)):
                with self.subTest(offset=off, where=label):
                    f = scan_ar_member(bytes(obj), "windows")
                    self.assertTrue(refused_by(f, "2-coff", "string table's size field"), [str(x) for x in f])

    def test_coff_section_data_past_the_member(self):
        obj = bf.coff(sections=((".text$mn", b"\xc3" * 4),))
        b = bytearray(obj)
        struct.pack_into("<I", b, 20 + 16, 100000)  # SizeOfRawData of section 1
        f = scan_ar_member(bytes(b), "windows")
        self.assertTrue(refused_by(f, "2-coff", "raw data runs past"), [str(x) for x in f])

    def test_elf_bytes_after_the_section_table(self):
        f = scan_ar_member(bf.elf_rel(tail=b"payload!"))
        self.assertTrue(refused_by(f, "1-parse", "past the end"), [str(x) for x in f])

    def test_elf_gap_with_data(self):
        f = scan_ar_member(bf.elf_rel(gap=b"payload!"))
        self.assertTrue(refused_by(f, "1-parse", "covered by nothing"), [str(x) for x in f])

    def test_elf_zero_gap_wider_than_the_alignment(self):
        f = scan_ar_member(bf.elf_rel(gap=b"\0" * 8))
        self.assertTrue(refused_by(f, "1-parse", "covered by nothing"), [str(x) for x in f])

    def test_elf_alignment_padding_accepted(self):
        self.assertEqual(scan_ar_member(bf.elf_rel([(".text", 1, b"\xc3"), (".data", 1, b"\1\2\3")])), [])


# --------------------------------------------------------------------------
# Rule 1: a hostile table cannot make the parse quadratic or huge


class ResourceBounds(unittest.TestCase):
    """Names are bounded (MAX_NAME) or compared in place, and table integers
    are held compactly. Each case is small enough that the unbounded code
    is slow or large, never enough to exhaust the machine."""

    def test_elf_section_name_length_cap(self):
        with self.subTest(length=ca.MAX_NAME):
            self.assertEqual(scan_ar_member(bf.elf_rel([("n" * ca.MAX_NAME, 1, b"\xc3")])), [])
        with self.subTest(length=ca.MAX_NAME + 1):
            f = scan_ar_member(bf.elf_rel([("n" * (ca.MAX_NAME + 1), 1, b"\xc3")]))
            self.assertTrue(refused_by(f, "1-parse", "longer than 4096 bytes"), [str(x) for x in f])

    def test_elf_coverage_before_names(self):
        # Uncovered bytes are refused before any name is read.
        f = scan_ar_member(bf.elf_rel([("n" * (ca.MAX_NAME + 1), 1, b"\xc3")], gap=b"payload!"))
        self.assertTrue(refused_by(f, "1-parse", "covered by nothing"), [str(x) for x in f])

    def test_coff_symbols_over_one_long_name(self):
        # 50000 symbols naming one 1 MiB string: each used to be searched
        # and decoded (tens of GB of work); compared in place it is quick.
        one = bf.coff(symbols=[("x" * (1 << 20), 1)])
        (symptr,) = struct.unpack_from("<I", one, 8)
        obj = bytearray(one[:symptr] + one[symptr:symptr + 18] * 50000 + one[symptr + 18:])
        struct.pack_into("<I", obj, 12, 50000)  # NumberOfSymbols
        obj = bytes(obj)
        start = time.monotonic()
        f = scan_ar_member(obj, "windows")
        took = time.monotonic() - start
        self.assertEqual(f, [])
        self.assertLess(took, 5.0)

    def test_drectve_headers_sharing_one_region(self):
        big = bf.drectve("LIBCMT").ljust(4000)
        b = bytearray(bf.coff(sections=((".drectve", big), (".drectve", b""))))
        size, ptr = struct.unpack_from("<II", b, 20 + 16)
        struct.pack_into("<II", b, 20 + 40 + 16, size, ptr)
        f = scan_ar_member(bytes(b), "windows")
        self.assertTrue(refused_by(f, "2-coff", "overlap"), [str(x) for x in f])

    @staticmethod
    def _msvc_lib(first, second):
        """An MSVC archive with the given linker-member builders: each takes
        the object member's header offset and returns the member body (the
        same size for any offset)."""
        obj = bf.clean_coff()
        at = bf.ar_offsets([("/", first(0)), ("/", second(0)), ("x.obj/", obj)])[2]
        return bf.ar_raw([("/", first(at)), ("/", second(at)), ("x.obj/", obj)])

    @staticmethod
    def _peak(lib):
        tracemalloc.start()
        try:
            ca.ar_members(lib, ca.OS_KINDS["windows"])
            return tracemalloc.get_traced_memory()[1]
        finally:
            tracemalloc.stop()

    def test_first_linker_member_offsets_held_compactly(self):
        n = 200_000
        lib = self._msvc_lib(
            lambda at: struct.pack(">I", n) + struct.pack(">I", at) * n + b"a\0" * n,
            lambda at: struct.pack("<II", 1, at) + struct.pack("<IH", 1, 1) + b"a\0")
        self.assertLess(self._peak(lib), 3 * len(lib))

    def test_second_linker_member_held_compactly(self):
        m, n = 100_000, 200_000
        lib = self._msvc_lib(
            lambda at: struct.pack(">II", 1, at) + b"a\0",
            lambda at: (struct.pack("<I", m) + struct.pack("<I", at) * m + struct.pack("<I", n)
                        + struct.pack("<H", 300) * n + b"a\0" * n))
        self.assertLess(self._peak(lib), 3 * len(lib))


# --------------------------------------------------------------------------
# Rule 2: .drectve spellings


class Drectve(unittest.TestCase):
    def obj(self, data, name=".drectve"):
        return bf.coff(sections=((".text$mn", b"\xc3"), (name, data)))

    def test_bom_stripped(self):
        self.assertEqual(ca.drectve_libs("\xef\xbb\xbf/DEFAULTLIB:x.lib"), ["x.lib"])
        self.assertEqual(ca.drectve_libs("\ufeff/DEFAULTLIB:x.lib"), ["x.lib"])

    def test_split_at_nul(self):
        self.assertEqual(ca.drectve_libs("/INCLUDE:f\0/DEFAULTLIB:x.lib\0"), ["x.lib"])

    def test_defaultlib_spellings_refused(self):
        cases = {
            "UTF-8 BOM": self.obj(b"\xef\xbb\xbf/DEFAULTLIB:binlog.lib "),
            "NUL-joined": self.obj(b"/INCLUDE:f\0/DEFAULTLIB:binlog.lib"),
            "upper-case section name": self.obj(b" /DEFAULTLIB:binlog.lib ", ".DRECTVE"),
            "mixed-case section name": self.obj(b" /DEFAULTLIB:binlog.lib ", ".Drectve"),
        }
        for label, obj in cases.items():
            with self.subTest(case=label):
                f = scan_ar_member(obj, "windows")
                self.assertTrue(refused_by(f, "2-drectve", "/DEFAULTLIB:binlog.lib"), [str(x) for x in f])

    def test_directive_sections_by_prefix_or_flag(self):
        # Each case is caught by one disjunct only: a grouped .drectve$x
        # name (bf.coff flags it as code), or another name flagged
        # IMAGE_SCN_LNK_INFO (0x200).
        flagged = bytearray(self.obj(b" /DEFAULTLIB:binlog.lib ", ".info"))
        struct.pack_into("<I", flagged, 20 + 40 + 36, 0x00100A00)
        cases = {
            ".drectve$a, code flags": self.obj(b" /DEFAULTLIB:binlog.lib ", ".drectve$a"),
            ".DRECTVE$A, code flags": self.obj(b" /DEFAULTLIB:binlog.lib ", ".DRECTVE$A"),
            ".info, LNK_INFO": bytes(flagged),
        }
        for label, obj in cases.items():
            with self.subTest(case=label):
                f = scan_ar_member(obj, "windows")
                self.assertTrue(refused_by(f, "2-drectve", "/DEFAULTLIB:binlog.lib"), [str(x) for x in f])

    def test_lnk_info_sections_of_real_objects_accepted(self):
        # MSVC flags .chks64 and .voltbl LNK_INFO (seen in every local MSVC
        # build); their binary contents name no library.
        obj = bytearray(bf.coff(sections=((".text$mn", b"\xc3"), (".chks64", bytes(range(256)) * 2),
                                          (".voltbl", b"\x10\x00\x00\x00\x20\x00\x00\x00"))))
        struct.pack_into("<I", obj, 20 + 40 + 36, 0x00000A00)
        struct.pack_into("<I", obj, 20 + 80 + 36, 0x00101A00)
        self.assertEqual(scan_ar_member(bytes(obj), "windows"), [])

    def test_binlog_anywhere_refused(self):
        cases = {
            "other directive": self.obj(b" /ALTERNATENAME:f=binlog_f "),
            "UTF-16LE": self.obj(" /DEFAULTLIB:BinLog.lib ".encode("utf-16-le")),
            "upper-case name, other directive": self.obj(b" /INCLUDE:BINLOG_x ", ".DRECTVE"),
        }
        for label, obj in cases.items():
            with self.subTest(case=label):
                f = scan_ar_member(obj, "windows")
                self.assertTrue(refused_by(f, "2-drectve", "names binlog"), [str(x) for x in f])


# --------------------------------------------------------------------------
# Accepted fixtures


class Accepted(unittest.TestCase):
    def test_bl_symbols_in_ar(self):
        syms = ["BLCreateFile", "BLCreateFileEx2", "BLReadObjectSecure"]
        self.assertEqual(scan(bf.gnu_ar([("c_abi.cpp.o", bf.clean_elf(syms))]), ca.OS_KINDS["linux"]), [])
        self.assertEqual(scan(bf.msvc_ar([("c_abi.obj", bf.clean_coff(syms))]), ca.OS_KINDS["windows"]), [])

    def test_blfx_dll_exporting_bl_functions(self):
        self.assertEqual(scan(bf.pe(export_name="blfx.dll", exports=["BLCreateFile", "BLCloseHandle"])), [])

    def test_bigobj_with_bss_and_runtime_defaultlibs(self):
        obj = bf.coff(bigobj=True, sections=((".text$mn", b"\xc3"), (".drectve", bf.drectve("LIBCMT", "OLDNAMES"))),
                      bss=[(".bss", 4100)])
        self.assertEqual(scan(bf.msvc_ar([("big.obj", obj)]), ca.OS_KINDS["windows"]), [])

    def test_gnu_and_msvc_shapes(self):
        self.assertEqual(scan(bf.library("linux"), ca.OS_KINDS["linux"]), [])
        self.assertEqual(scan(bf.library("windows"), ca.OS_KINDS["windows"]), [])
        many = bf.gnu_ar([("a_rather_long_object_name.cpp.o", bf.clean_elf()), ("b.o", bf.clean_elf())])
        self.assertEqual(scan(many, ca.OS_KINDS["linux"]), [])


# --------------------------------------------------------------------------
# Rule 3


class CMake(unittest.TestCase):
    def test_refused(self):
        cases = {
            'set(X "binlog.lib")': "3-binlog",
            "set(X oracle)": "3-oracle",
            'set(X "C:/r/x.lib")': "3-path",
            "set(X /home/r/libx.a)": "3-path",
            "set(X $<1:/abs>)": "3-path",
            "set(X -Wl,-rpath,/abs)": "3-path",
            "set(X [[/abs]])": "3-path",
            "set(X //host/share/x)": "3-path",
            "set(X binlog_compat.hpp)": "3-binlog",
        }
        for text, rule in cases.items():
            with self.subTest(text=text):
                self.assertIn(rule, codes(ca.scan_cmake(text + "\n", "t", "blfxTargets.cmake")))

    def test_drive_letter_with_backslashes(self):
        # No `/` follows the colon, so only the drive-letter test sees it.
        f = ca.scan_cmake('set(X "C:\\r\\x.lib")\n', "t", "blfxTargets.cmake")
        self.assertIn("3-path", codes(f))

    def test_accepted(self):
        for text in ('set(X "${_IMPORT_PREFIX}/include/blfx/binlog_compat.h")', 'if(X STREQUAL "/")',
                     "# /abs comment", "set(U https://x/y)"):
            with self.subTest(text=text):
                self.assertEqual(ca.scan_cmake(text + "\n", "t", "blfxTargets.cmake"), [])

    def test_cmake_in_archive(self):
        d = tempfile.TemporaryDirectory()
        self.addCleanup(d.cleanup)
        files = bf.good_tree("linux")
        files["lib/cmake/blfx/blfxTargets.cmake"] = b'set(X "/home/r/libx.a")\n'
        p = bf.write_tar(Path(d.name) / "a.tar.gz", files, TOP)
        self.assertIn("3-path", codes(ca.check_archive(p, VER, "linux")))


# --------------------------------------------------------------------------
# Rules 4 and 5


class Data(Tmp):
    NAMES = ("x.blf", "a.ARXML", "b.asc", "c.mf4", "d.dat", "e.csv", "f.dump")

    def test_archive(self):
        for name in self.NAMES:
            with self.subTest(name=name):
                files = bf.good_tree("linux")
                files["include/blfx/" + name] = b"x"
                self.assertIn("5-data", codes(self.archive(files)))

    def test_source(self):
        for name in self.NAMES:
            with self.subTest(name=name):
                p = bf.write_tar(self.tmp / "s.tar", {"src/a.cpp": b"x", "tests/" + name: b"x"}, mode="w")
                self.assertIn("5-data", codes(ca.check_source(p)))


class Source(Tmp):
    def test_oracle_path(self):
        p = bf.write_tar(self.tmp / "s.tar", {"src/a.cpp": b"x", "tests/oracle/diff.cpp": b"x"}, mode="w")
        self.assertIn("4-oracle", codes(ca.check_source(p)))

    def test_vector_name(self):
        p = bf.write_tar(self.tmp / "s.tar", {"src/a.cpp": b"x", "x/binlog.h": b"x"}, mode="w")
        self.assertIn("1-deny", codes(ca.check_source(p)))

    def test_ordinary_sources_accepted(self):
        p = bf.write_tar(self.tmp / "s.tar", {"src/a.cpp": b"x", "include/blfx/binlog_compat.h": b"x",
                                              "tests/fixtures/x.bin": b"\0", "CMakeLists.txt": b"x"}, mode="w")
        self.assertEqual(ca.check_source(p), [])


# --------------------------------------------------------------------------
# Robustness and CLI


class Robustness(Tmp):
    def test_truncated_zip(self):
        p = bf.write_zip(self.tmp / "a.zip", bf.good_tree("linux"), TOP)
        p.write_bytes(p.read_bytes()[:100])
        self.assertIn("read", codes(ca.check_archive(p, VER, "linux")))

    def test_member_read_raises(self):
        def boom():
            raise OSError("boom")
        members = [ca.Member(f"{TOP}/", "dir", lambda: b""), ca.Member(f"{TOP}/LICENSE", "file", boom)]
        self.assertIn("read", codes(ca.check_members(members, "t", VER, "linux")))

    @unittest.skipIf(os.name == "nt" or (hasattr(os, "geteuid") and os.geteuid() == 0),
                     "POSIX permissions only (not on Windows, not as root)")
    def test_unreadable_subdir(self):
        d = bf.write_dir(self.tmp / "prefix", bf.good_tree("linux"))
        sub = d / "include" / "blfx" / "detail"
        sub.chmod(0)
        try:
            self.assertIn("read", codes(ca.check_archive(d, VER, "linux")))
        finally:
            sub.chmod(stat.S_IRWXU)

    def test_cli_exit_codes(self):
        good = bf.write_tar(self.tmp / "g.tar.gz", bf.good_tree("linux"), TOP)
        bad_files = bf.good_tree("linux")
        bad_files["bin/tool"] = b"x"
        bad = bf.write_tar(self.tmp / "b.tar.gz", bad_files, TOP)

        def run(*args):
            return subprocess.run([sys.executable, "-I", str(SCRIPT), *map(str, args)],
                                  capture_output=True, text=True, stdin=subprocess.DEVNULL)

        self.assertEqual(run("--version", VER, "--os", "linux", good).returncode, 0)
        p = run("--version", VER, "--os", "linux", bad)
        self.assertEqual(p.returncode, 1, p.stdout + p.stderr)
        self.assertIn(": 1-allow: ", p.stdout)
        self.assertNotIn("Traceback", p.stderr)
        trunc = self.tmp / "t.zip"
        trunc.write_bytes(b"PK\x03\x04garbage")
        p = run("--version", VER, "--os", "linux", trunc)
        self.assertEqual(p.returncode, 1, p.stderr)
        self.assertNotIn("Traceback", p.stderr)
        self.assertEqual(run().returncode, 2)
        self.assertEqual(run("--version", VER, good).returncode, 2)
        self.assertEqual(run("--os", "linux", good).returncode, 2)
        self.assertEqual(run("--version", "1.0", "--os", "linux", good).returncode, 2)
        self.assertEqual(run("--scan-binaries", self.tmp / "missing").returncode, 2)
        (self.tmp / "t.txt").write_text("x")
        self.assertEqual(run("--scan-binaries", self.tmp / "t.txt").returncode, 2)
        (self.tmp / "ok.a").write_bytes(bf.library("linux"))
        self.assertEqual(run("--scan-binaries", self.tmp / "ok.a").returncode, 0)
        (self.tmp / "x.so").write_bytes(bf.elf_dyn(runpath="$ORIGIN/../lib"))
        self.assertEqual(run("--scan-binaries", self.tmp / "x.so").returncode, 0)
        (self.tmp / "y.so").write_bytes(bf.elf_dyn(runpath="/opt/x/binlog"))
        self.assertEqual(run("--scan-binaries", self.tmp / "y.so").returncode, 1)
        (self.tmp / "t.cmake").write_text("set(X /abs/x)\n")
        self.assertEqual(run("--scan-cmake", self.tmp / "t.cmake").returncode, 1)
        src = bf.write_tar(self.tmp / "s.tar", {"tests/oracle/x.cpp": b"x"}, mode="w")
        self.assertEqual(run("--source", src).returncode, 1)


# --------------------------------------------------------------------------
# Rule 1: zlib variants


NG = "zlib-ng"
NG_NAMES = {"linux": f"{TOP}-linux-x86_64-gcc13-zlib-ng.tar.gz", "windows": f"{TOP}-windows-x64-msvc-md-zlib-ng.zip"}
ZLIB_NAMES = {"linux": f"{TOP}-linux-x86_64-gcc13.tar.gz", "windows": f"{TOP}-windows-x64-msvc-md.zip"}


class Variants(Tmp):
    """Each archive holds exactly its own variant's library and licence, and
    an archive file's name says which variant it is."""

    def named(self, name, files, os_, zlib, fmt=None):
        fmt = fmt or ("zip" if name.endswith(".zip") else "tar")
        p = self.tmp / name
        if p.exists():
            p.unlink()
        (bf.write_zip if fmt == "zip" else bf.write_tar)(p, files, TOP)
        return ca.check_archive(p, VER, os_, zlib)

    def test_libraries_and_licences(self):
        self.assertEqual(ca.library_paths("linux", NG), ("lib/libblfx.a", "lib/libblfx_zlibng.a"))
        self.assertEqual(ca.library_paths("windows", NG), ("lib/blfx.lib", "lib/blfx_zlibng.lib"))
        self.assertEqual(sorted(ca.archive_required("linux", NG)), sorted([
            "LICENSE", "README.md", "share/licenses/blfx/LICENSE", "share/licenses/blfx/zlib-ng-LICENSE",
            "lib/libblfx.a", "lib/libblfx_zlibng.a", "lib/cmake/blfx/blfxConfig.cmake", "include/blfx/blfx.hpp",
            "include/blfx/binlog_compat.h"]))
        # The default is the zlib variant: today's calls check what they
        # checked before.
        self.assertEqual(ca.archive_required("windows"), ca.archive_required("windows", "zlib"))

    def test_good_zlib_ng_archives_pass(self):
        for os_ in ("linux", "windows"):
            for fmt in ("zip", "tar"):
                with self.subTest(os=os_, fmt=fmt):
                    name = NG_NAMES[os_].replace(".zip", ".tar.gz") if fmt == "tar" else \
                        NG_NAMES[os_].replace(".tar.gz", ".zip")
                    self.assertEqual([str(x) for x in self.named(name, bf.good_tree(os_, NG), os_, NG, fmt)], [])

    def test_zlib_ng_archive_holding_zlib_parts_refused(self):
        for os_ in ("linux", "windows"):
            zlib_lib = ca.library_paths(os_, "zlib")[1]
            for extra in (zlib_lib, "share/licenses/blfx/zlib-LICENSE"):
                with self.subTest(os=os_, extra=extra):
                    files = bf.good_tree(os_, NG)
                    files[extra] = bf.library(os_) if extra.startswith("lib/") else b"zlib licence\n"
                    f = self.named(NG_NAMES[os_], files, os_, NG)
                    self.assertTrue(any(x.rule == "1-allow" and x.member.endswith(extra) for x in f), f)

    def test_zlib_archive_holding_zlib_ng_parts_refused(self):
        for os_ in ("linux", "windows"):
            ng_lib = ca.library_paths(os_, NG)[1]
            for extra in (ng_lib, "share/licenses/blfx/zlib-ng-LICENSE"):
                with self.subTest(os=os_, extra=extra):
                    files = bf.good_tree(os_)
                    files[extra] = bf.library(os_) if extra.startswith("lib/") else b"zlib licence\n"
                    f = self.named(ZLIB_NAMES[os_], files, os_, "zlib")
                    self.assertTrue(any(x.rule == "1-allow" and x.member.endswith(extra) for x in f), f)

    def test_the_other_variants_tree_refused(self):
        # A whole zlib tree checked as zlib-ng (and the reverse): its own
        # parts are unlisted and the required ones missing.
        for os_ in ("linux", "windows"):
            with self.subTest(os=os_):
                f = self.named(NG_NAMES[os_], bf.good_tree(os_), os_, NG)
                self.assertIn(("share/licenses/blfx/zlib-ng-LICENSE", "1-required"), {(x.member, x.rule) for x in f})
                self.assertIn((ca.library_paths(os_, NG)[1], "1-required"), {(x.member, x.rule) for x in f})
                f = self.named(ZLIB_NAMES[os_], bf.good_tree(os_, NG), os_, "zlib")
                self.assertIn(("share/licenses/blfx/zlib-LICENSE", "1-required"), {(x.member, x.rule) for x in f})

    def test_zlib_ng_required_missing_refused(self):
        for os_ in ("linux", "windows"):
            for req in ca.archive_required(os_, NG):
                with self.subTest(os=os_, missing=req):
                    files = bf.good_tree(os_, NG)
                    del files[req]
                    f = self.named(NG_NAMES[os_], files, os_, NG)
                    self.assertIn((req, "1-required"), {(x.member, x.rule) for x in f})

    def test_zlib_ng_library_must_be_ar(self):
        files = bf.good_tree("linux", NG)
        files["lib/libblfx_zlibng.a"] = bf.elf_dyn()
        self.assertIn("1-content", codes(self.named(NG_NAMES["linux"], files, "linux", NG)))

    def test_zlib_ng_headers_refused(self):
        # zlib-ng's installable files: none may ship, whatever the variant.
        for name in ("include/zlib-ng.h", "include/zconf-ng.h", "include/zlib_name_mangling-ng.h",
                     "lib/pkgconfig/zlib-ng.pc", "lib/cmake/zlib-ng/zlib-ng-config.cmake"):
            with self.subTest(name=name):
                files = bf.good_tree("linux", NG)
                files[name] = b"# zlib-ng\n"
                f = self.named(NG_NAMES["linux"], files, "linux", NG)
                self.assertEqual([(x.member, x.rule) for x in f], [(f"{TOP}/{name}", "1-allow")])

    def test_name_must_say_the_variant(self):
        # A correctly filled archive whose name does not match --zlib is
        # refused by the name rule alone.
        for os_ in ("linux", "windows"):
            cases = ((ZLIB_NAMES[os_], bf.good_tree(os_, NG), NG),
                     (NG_NAMES[os_], bf.good_tree(os_), "zlib"),
                     (NG_NAMES[os_].replace("-zlib-ng", "-zlibng"), bf.good_tree(os_, NG), NG),
                     (NG_NAMES[os_].replace("-zlib-ng", "-zlib-ng-x"), bf.good_tree(os_, NG), NG),
                     (NG_NAMES[os_].replace(f"{TOP}-", f"{TOP}-zlib-ng-").replace("-zlib-ng.", "."),
                      bf.good_tree(os_), "zlib"),
                     (NG_NAMES[os_].replace("-zlib-ng", "-ZLIB-NG"), bf.good_tree(os_), "zlib"))
            for name, files, zlib in cases:
                with self.subTest(os=os_, name=name, zlib=zlib):
                    f = self.named(name, files, os_, zlib)
                    self.assertEqual([(x.member, x.rule) for x in f], [("", "1-variant")])

    def test_name_rule_case(self):
        # The suffix is matched without regard to case, as the deny names are.
        self.assertIsNone(ca.variant_name_problem("BLFX-0.1.0-LINUX-ZLIB-NG.TAR.GZ", NG))
        for name in ("a-zlib-ng.tgz", "a-zlib-ng.tar", "a-zlib-ng.zip", "a-zlib-ng.tar.gz"):
            self.assertIsNone(ca.variant_name_problem(name, NG))
            self.assertIsNotNone(ca.variant_name_problem(name, "zlib"))
        self.assertIsNotNone(ca.variant_name_problem("a-zlib-ng.tar.gz.zip", NG))

    def test_directory_checked_by_content_alone(self):
        # A directory has no archive name: its name is never tested, its
        # content is.
        for os_ in ("linux", "windows"):
            with self.subTest(os=os_):
                d = bf.write_dir(self.tmp / f"prefix-{os_}", bf.good_tree(os_, NG))
                self.assertEqual([str(x) for x in ca.check_archive(d, VER, os_, NG)], [])
                self.assertNotIn("1-variant", codes(ca.check_archive(d, VER, os_, "zlib")))
                self.assertIn("1-allow", codes(ca.check_archive(d, VER, os_, "zlib")))
                e = bf.write_dir(self.tmp / f"x-zlib-ng-{os_}", bf.good_tree(os_))
                self.assertEqual([str(x) for x in ca.check_archive(e, VER, os_, "zlib")], [])

    def test_unknown_variant(self):
        d = bf.write_dir(self.tmp / "prefix", bf.good_tree("linux"))
        with self.assertRaises(ca.UsageError):
            ca.check_archive(d, VER, "linux", "zng")

    def test_cli(self):
        def run(*args):
            return subprocess.run([sys.executable, "-I", str(SCRIPT), *map(str, args)],
                                  capture_output=True, text=True, stdin=subprocess.DEVNULL)

        good = self.tmp / NG_NAMES["linux"]
        bf.write_tar(good, bf.good_tree("linux", NG), TOP)
        self.assertEqual(run("--version", VER, "--os", "linux", "--zlib", NG, good).returncode, 0)
        p = run("--version", VER, "--os", "linux", good)
        self.assertEqual(p.returncode, 1, p.stdout + p.stderr)
        self.assertIn(": 1-variant: ", p.stdout)
        for bad in (["--zlib", ""], ["--zlib", "zng"], ["--zli", NG], ["--zlib"]):
            with self.subTest(args=bad):
                self.assertEqual(run("--version", VER, "--os", "linux", *bad, good).returncode, 2)


class RealFiles(unittest.TestCase):
    """Parser sanity on a system file of the running OS."""

    @unittest.skipUnless(sys.platform.startswith("linux") and Path("/bin/ls").is_file(), "Linux only")
    def test_bin_ls_needs_libc(self):
        self.assertIn("libc.so.6", ca.elf_dynamic(Path("/bin/ls").read_bytes())["needed"])

    @unittest.skipUnless(os.name == "nt", "Windows only")
    def test_kernel32_imports(self):
        p = Path(os.environ.get("SystemRoot", r"C:\Windows")) / "System32" / "kernel32.dll"
        self.assertTrue(ca.pe_names(p.read_bytes())["imports"])


if __name__ == "__main__":
    unittest.main()
