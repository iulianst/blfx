"""Tests for ci/dist_slots.py: a release's dist directory holds exactly its
four archives (two platforms, two zlib variants), each slot filled once,
and nothing else."""

import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import dist_slots as ds  # noqa: E402

SCRIPT = Path(__file__).resolve().parents[1] / "dist_slots.py"
WIN = "blfx-0.1.0-windows-x64-msvc-md.zip"
LINUX = "blfx-0.1.0-linux-x86_64-gcc13.tar.gz"
WIN_NG = "blfx-0.1.0-windows-x64-msvc-md-zlib-ng.zip"
LINUX_NG = "blfx-0.1.0-linux-x86_64-gcc13-zlib-ng.tar.gz"
ALL = (WIN, LINUX, WIN_NG, LINUX_NG)
NOT_ONE = "is not one of the release's four archives"


class DistSlots(unittest.TestCase):
    def setUp(self):
        self.dist = Path(tempfile.mkdtemp(prefix="dist-"))

    def tearDown(self):
        shutil.rmtree(self.dist, ignore_errors=True)

    def put(self, *names):
        for n in names:
            (self.dist / n).write_bytes(b"x")

    def fresh(self, *names):
        shutil.rmtree(self.dist)
        self.dist.mkdir()
        self.put(*names)

    def refused(self, why):
        findings, _ = ds.check(self.dist, "0.1.0")
        self.assertTrue(any(why in f for f in findings), findings)

    def test_slots(self):
        self.assertEqual([name for name, _ in ds.slots("0.1.0")],
                         ["windows", "linux", "windows zlib-ng", "linux zlib-ng"])

    def test_exact_set(self):
        self.put(*ALL)
        self.assertEqual(ds.check(self.dist, "0.1.0"), ([], list(ALL)))

    def test_slot_missing(self):
        for missing, slot in zip(ALL, ("windows", "linux", "windows zlib-ng", "linux zlib-ng")):
            with self.subTest(missing=missing):
                self.fresh(*[n for n in ALL if n != missing])
                findings, _ = ds.check(self.dist, "0.1.0")
                self.assertEqual(findings, [f"no {slot} archive"])

    def test_slot_twice(self):
        for extra, why in (("blfx-0.1.0-linux-x86_64-gcc12.tar.gz", "2 linux archives"),
                           ("blfx-0.1.0-linux-x86_64-gcc12-zlib-ng.tar.gz", "2 linux zlib-ng archives")):
            with self.subTest(extra=extra):
                self.fresh(*ALL, extra)
                self.refused(why)

    def test_extra_file(self):
        for extra in ("SHA256SUMS", "blfx-0.1.1-windows-x64-msvc-md.zip", "blfx-0.1.0-source.tar.gz",
                      WIN + ".sig", "x" + LINUX, "blfx-0.1.1-linux-x86_64-gcc13-zlib-ng.tar.gz",
                      "blfx-0.1.1-windows-x64-msvc-md-zlib-ng.zip", "blfx-0.1.0-linux-x86_64-gcc13-zlib.tar.gz",
                      "blfx-0.1.0-linux-x86_64-gcc13-zlib-ng-zlib-ng.tar.gz",
                      "blfx-0.1.0-linux-x86_64-gcc13-zlib-ng.zip", "blfx-0.1.0-windows-x64-msvc-md-zlib-ng.tar.gz",
                      "blfx-0.1.0-windows-x64-msvc-md-zlibng.zip", "blfx-0.1.0-zlib-ng-linux-x86_64-gcc13.tar.gz"):
            with self.subTest(extra=extra):
                self.fresh(*ALL, extra)
                self.refused(NOT_ONE)

    def test_gcc_needs_digits(self):
        for good, name in ((LINUX, "blfx-0.1.0-linux-x86_64-gcc.tar.gz"),
                           (LINUX, "blfx-0.1.0-linux-x86_64-gccx.tar.gz"),
                           (LINUX, "blfx-0.1.0-linux-x86_64-clang18.tar.gz"),
                           (LINUX_NG, "blfx-0.1.0-linux-x86_64-gcc-zlib-ng.tar.gz"),
                           (LINUX_NG, "blfx-0.1.0-linux-x86_64-clang18-zlib-ng.tar.gz")):
            with self.subTest(name=name):
                self.fresh(*[n for n in ALL if n != good], name)
                self.refused(NOT_ONE)

    def test_version_is_literal(self):
        # The version's dots are not wildcards.
        for good, name in ((WIN, "blfx-0x1x0-windows-x64-msvc-md.zip"),
                           (WIN_NG, "blfx-0x1x0-windows-x64-msvc-md-zlib-ng.zip")):
            with self.subTest(name=name):
                self.fresh(*[n for n in ALL if n != good], name)
                self.refused(NOT_ONE)

    def test_directory_in_a_slot(self):
        self.put(LINUX, WIN, LINUX_NG)
        (self.dist / WIN_NG).mkdir()
        self.refused("not a regular file")

    @unittest.skipIf(os.name == "nt", "symlinks need a privilege on Windows")
    def test_link_in_a_slot(self):
        self.put(LINUX, LINUX_NG, WIN_NG)
        target = self.dist.parent / (self.dist.name + "-target")
        target.write_bytes(b"x")
        self.addCleanup(target.unlink)
        (self.dist / WIN).symlink_to(target)
        self.refused("not a regular file")

    def test_missing_directory(self):
        findings, _ = ds.check(self.dist / "nope", "0.1.0")
        self.assertTrue(findings)

    def test_cli(self):
        self.put(*ALL)
        ok = subprocess.run([sys.executable, "-I", str(SCRIPT), "--version", "0.1.0", str(self.dist)],
                            capture_output=True, text=True)
        self.assertEqual(ok.returncode, 0, ok.stdout + ok.stderr)
        self.assertEqual(ok.stdout.split(), list(ALL))
        bad = subprocess.run([sys.executable, "-I", str(SCRIPT), "--version", "0.2.0", str(self.dist)],
                             capture_output=True, text=True)
        self.assertEqual(bad.returncode, 1)
        for args in (["--version", "v0.1.0", str(self.dist)], [str(self.dist)]):
            with self.subTest(args=args):
                r = subprocess.run([sys.executable, "-I", str(SCRIPT), *args], capture_output=True, text=True)
                self.assertEqual(r.returncode, 2)


if __name__ == "__main__":
    unittest.main()
