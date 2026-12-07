"""Tests for ci/archive_smoke.py with the commands mocked: the consumer is
configured Release, without a toolchain file, from another directory,
against the extracted archive only (blfx_DIR checked), with VCPKG_ROOT and
CMAKE_TOOLCHAIN_FILE out of its environment; unsafe archives are refused.
The real build against real archives runs in the package job."""

import io
import os
import re
import subprocess
import sys
import tarfile
import tempfile
import unittest
import zipfile
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import archive_smoke as sm  # noqa: E402

VER = "0.1.0"
TOP = f"blfx-{VER}"


def make_tar(path, members):
    with tarfile.open(path, "w:gz") as tf:
        for name, data in members.items():
            ti = tarfile.TarInfo(name)
            ti.size = len(data)
            tf.addfile(ti, io.BytesIO(data))


def make_zip(path, members):
    with zipfile.ZipFile(path, "w") as zf:
        for name, data in members.items():
            zf.writestr(name, data)


class FakeCMake:
    """Stands in for cmake and the consumer: records each command, writes a
    CMakeCache.txt whose blfx_DIR is `found` (None: the prefix's config dir)."""

    def __init__(self, found=None, fail=None):
        self.calls = []
        self.found = found
        self.fail = fail

    def __call__(self, cmd, cwd=None, env=None, stdin=None):
        self.calls.append((cmd, Path(cwd), env))
        if cmd[0] == "cmake" and cmd[1] == "-S":
            build = Path(cmd[cmd.index("-B") + 1])
            build.mkdir(parents=True, exist_ok=True)
            prefix = next(a for a in cmd if a.startswith("-DCMAKE_PREFIX_PATH=")).split("=", 1)[1]
            found = self.found if self.found is not None else f"{prefix}/lib/cmake/blfx"
            (build / "CMakeCache.txt").write_text(f"blfx_DIR:PATH={found}\n", encoding="utf-8")
        rc = 1 if self.fail and self.fail(cmd) else 0
        return subprocess.CompletedProcess(cmd, rc)


class Smoke(unittest.TestCase):
    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp(prefix="smoke-test-"))
        self.addCleanup(lambda: __import__("shutil").rmtree(self.tmp, ignore_errors=True))
        self.tar = self.tmp / f"{TOP}-linux.tar.gz"
        make_tar(self.tar, {f"{TOP}/lib/cmake/blfx/blfxConfig.cmake": b"x\n", f"{TOP}/LICENSE": b"l\n"})

    def run_smoke(self, fake, archive=None, os_="linux", extra=None):
        with mock.patch.object(sm.subprocess, "run", fake), \
                mock.patch.dict(os.environ, {"VCPKG_ROOT": "/v", "CMAKE_TOOLCHAIN_FILE": "/t"}):
            sm.smoke(os_, archive or self.tar, VER, extra)

    def test_configure_build_run(self):
        fake = FakeCMake()
        self.run_smoke(fake)
        cmds = [c for c, _, _ in fake.calls]
        self.assertEqual([c[:2] for c in cmds[:2]], [["cmake", "-S"], ["cmake", "--build"]])
        self.assertTrue(cmds[2][0].endswith("blfx_consumer"))
        conf = cmds[0]
        self.assertEqual(Path(conf[conf.index("-S") + 1]), sm.CONSUMER)
        for want in ("-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_C_COMPILER=gcc",
                     "-DCMAKE_CXX_COMPILER=g++", f"-DBLFX_EXPECTED_VERSION={VER}", "-DBLFX_CONSUMER_C_ABI=ON"):
            self.assertIn(want, conf)
        self.assertFalse([a for a in conf if "TOOLCHAIN" in a.upper() or "VCPKG" in a.upper()])
        for cmd, cwd, env in fake.calls:
            self.assertNotIn("VCPKG_ROOT", env)
            self.assertNotIn("CMAKE_TOOLCHAIN_FILE", env)
            self.assertNotEqual(cwd.resolve(), sm.CONSUMER.resolve())
            self.assertNotEqual(cwd.resolve(), Path(conf[conf.index("-B") + 1]).resolve())

    def test_windows_compiler_and_zip(self):
        z = self.tmp / f"{TOP}.zip"
        make_zip(z, {f"{TOP}/lib/cmake/blfx/blfxConfig.cmake": b"x\n"})
        fake = FakeCMake()
        self.run_smoke(fake, z, "windows")
        conf = fake.calls[0][0]
        self.assertIn("-DCMAKE_C_COMPILER=cl", conf)
        self.assertIn("-DCMAKE_CXX_COMPILER=cl", conf)
        self.assertTrue(fake.calls[2][0][0].endswith("blfx_consumer.exe"))

    def test_extra_args_reach_the_configure(self):
        fake = FakeCMake()
        self.run_smoke(fake, extra=["-DX=1"])
        self.assertEqual(fake.calls[0][0][-1], "-DX=1")

    def test_blfx_found_elsewhere_is_refused(self):
        with self.assertRaisesRegex(sm.SmokeError, "not in the extracted archive"):
            self.run_smoke(FakeCMake(found="/usr/lib/cmake/blfx"))

    def test_each_failing_step_fails(self):
        for step in ("-S", "--build", "consumer"):
            with self.subTest(step=step):
                def fail(cmd, step=step):
                    return (cmd[0].endswith("blfx_consumer") if step == "consumer"
                            else len(cmd) > 1 and cmd[1] == step)
                with self.assertRaises(sm.SmokeError):
                    self.run_smoke(FakeCMake(fail=fail))

    def test_wrong_top_directory(self):
        with self.assertRaisesRegex(sm.SmokeError, "no top directory"):
            with mock.patch.object(sm.subprocess, "run", FakeCMake()):
                sm.smoke("linux", self.tar, "0.2.0")

    def test_unsafe_members_refused(self):
        for name in ("../evil", "/abs/x", f"{TOP}/../../x", "C:/x"):
            with self.subTest(name=name):
                t = self.tmp / "bad.tar.gz"
                make_tar(t, {name: b"x"})
                with self.assertRaises(sm.SmokeError):
                    self.run_smoke(FakeCMake(), t)

    def test_link_member_refused(self):
        t = self.tmp / "link.tar.gz"
        with tarfile.open(t, "w:gz") as tf:
            ti = tarfile.TarInfo(f"{TOP}/l")
            ti.type = tarfile.SYMTYPE
            ti.linkname = "/etc/passwd"
            tf.addfile(ti)
        with self.assertRaisesRegex(sm.SmokeError, "not a regular file"):
            self.run_smoke(FakeCMake(), t)

    def test_main_takes_the_variant(self):
        # --zlib only names the variant: both variants run the same consumer
        # build against the same top directory.
        calls = {}
        for zlib in ("zlib", "zlib-ng"):
            fake = FakeCMake()
            with mock.patch.object(sm.subprocess, "run", fake):
                self.assertEqual(sm.main(["--os", "linux", "--zlib", zlib, str(self.tar), VER]), 0)
            # The temporary directory's name differs per run.
            calls[zlib] = [[re.sub(r"blfx-smoke-[^\\/]+", "T", a) for a in c] for c, _, _ in fake.calls]
        self.assertEqual(calls["zlib"], calls["zlib-ng"])
        self.assertEqual(len(calls["zlib"]), 3)

    def test_bad_variant_is_a_usage_error(self):
        for bad in (["--zlib", ""], ["--zlib", "zng"], ["--zli", "zlib-ng"], ["--zlib"]):
            with self.subTest(args=bad):
                fake = FakeCMake()
                with mock.patch.object(sm.subprocess, "run", fake):
                    self.assertEqual(sm.main(["--os", "linux", *bad, str(self.tar), VER]), 2)
                self.assertEqual(fake.calls, [])

    def test_main_exit_codes(self):
        self.assertEqual(sm.main(["--os", "linux", str(self.tmp / "missing.tar.gz"), VER]), 1)
        self.assertEqual(sm.main(["--os", "linux", str(self.tar), "v0.1.0"]), 1)
        self.assertEqual(sm.main(["--os", "macos", str(self.tar), VER]), 2)


if __name__ == "__main__":
    unittest.main()
