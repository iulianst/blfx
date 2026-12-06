"""Tests for ci/dist_slots.py: a release's dist directory holds exactly its
two archives, each slot filled once, and nothing else."""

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


class DistSlots(unittest.TestCase):
    def setUp(self):
        self.dist = Path(tempfile.mkdtemp(prefix="dist-"))

    def tearDown(self):
        shutil.rmtree(self.dist, ignore_errors=True)

    def put(self, *names):
        for n in names:
            (self.dist / n).write_bytes(b"x")

    def refused(self, why):
        findings, _ = ds.check(self.dist, "0.1.0")
        self.assertTrue(any(why in f for f in findings), findings)

    def test_exact_pair(self):
        self.put(WIN, LINUX)
        self.assertEqual(ds.check(self.dist, "0.1.0"), ([], [WIN, LINUX]))

    def test_slot_missing(self):
        self.put(WIN)
        self.refused("no linux archive")
        (self.dist / WIN).unlink()
        self.put(LINUX)
        self.refused("no windows archive")

    def test_slot_twice(self):
        self.put(WIN, LINUX, "blfx-0.1.0-linux-x86_64-gcc12.tar.gz")
        self.refused("2 linux archives")

    def test_extra_file(self):
        for extra in ("SHA256SUMS", "blfx-0.1.1-windows-x64-msvc-md.zip", "blfx-0.1.0-source.tar.gz",
                      WIN + ".sig", "x" + LINUX):
            with self.subTest(extra=extra):
                shutil.rmtree(self.dist)
                self.dist.mkdir()
                self.put(WIN, LINUX, extra)
                self.refused("is not one of the release's two archives")

    def test_gcc_needs_digits(self):
        for name in ("blfx-0.1.0-linux-x86_64-gcc.tar.gz", "blfx-0.1.0-linux-x86_64-gccx.tar.gz",
                     "blfx-0.1.0-linux-x86_64-clang18.tar.gz"):
            with self.subTest(name=name):
                shutil.rmtree(self.dist)
                self.dist.mkdir()
                self.put(WIN, name)
                self.refused("is not one of the release's two archives")

    def test_version_is_literal(self):
        # The version's dots are not wildcards.
        self.put("blfx-0x1x0-windows-x64-msvc-md.zip", LINUX)
        self.refused("is not one of the release's two archives")

    def test_directory_in_a_slot(self):
        self.put(LINUX)
        (self.dist / WIN).mkdir()
        self.refused("not a regular file")

    @unittest.skipIf(os.name == "nt", "symlinks need a privilege on Windows")
    def test_link_in_a_slot(self):
        self.put(LINUX)
        target = self.dist.parent / (self.dist.name + "-target")
        target.write_bytes(b"x")
        self.addCleanup(target.unlink)
        (self.dist / WIN).symlink_to(target)
        self.refused("not a regular file")

    def test_missing_directory(self):
        findings, _ = ds.check(self.dist / "nope", "0.1.0")
        self.assertTrue(findings)

    def test_cli(self):
        self.put(WIN, LINUX)
        ok = subprocess.run([sys.executable, "-I", str(SCRIPT), "--version", "0.1.0", str(self.dist)],
                            capture_output=True, text=True)
        self.assertEqual(ok.returncode, 0, ok.stdout + ok.stderr)
        self.assertEqual(ok.stdout.split(), [WIN, LINUX])
        bad = subprocess.run([sys.executable, "-I", str(SCRIPT), "--version", "0.2.0", str(self.dist)],
                             capture_output=True, text=True)
        self.assertEqual(bad.returncode, 1)
        for args in (["--version", "v0.1.0", str(self.dist)], [str(self.dist)]):
            with self.subTest(args=args):
                r = subprocess.run([sys.executable, "-I", str(SCRIPT), *args], capture_output=True, text=True)
                self.assertEqual(r.returncode, 2)


if __name__ == "__main__":
    unittest.main()
