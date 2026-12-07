"""Tests for ci/stage_archive.py: the compiler is read from the build and
must be the release compiler, licences must be installed, and what it packs
passes the artifact guard as a zip (Windows) and a tar.gz (Linux), for the
zlib and the zlib-ng variant."""

import os
import shutil
import subprocess
import sys
import tarfile
import tempfile
import unittest
import zipfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))

import binfixtures as bf  # noqa: E402
import check_artifacts as ca  # noqa: E402
import stage_archive as sa  # noqa: E402

VER = "0.1.0"
TOP = f"blfx-{VER}"
SCRIPT = Path(__file__).resolve().parents[1] / "stage_archive.py"
GNU = 'set(CMAKE_CXX_COMPILER "/usr/bin/g++")\nset(CMAKE_CXX_COMPILER_ID "GNU")\nset(CMAKE_CXX_COMPILER_VERSION "13.3.0")\n'
MSVC = 'set(CMAKE_CXX_COMPILER_ID "MSVC")\nset(CMAKE_CXX_COMPILER_VERSION "19.50.35721.0")\n'
ZLIBNG_H = '#ifndef ZNGLIB_H_\n#define ZLIBNG_VERSION "2.3.3"\n#define ZLIBNG_VERNUM 0x020303F0L\n'
SEPARATE = "The zlib and zlib-ng archives unpack to the same directory name:\nunpack them into separate directories.\n"


class Stage(unittest.TestCase):
    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp(prefix="stage-test-"))
        self.addCleanup(shutil.rmtree, self.tmp, True)

    def build_dir(self, text, versions=("3.28.3",), zlibng_h=None):
        b = self.tmp / "build"
        for v in versions:
            d = b / "CMakeFiles" / v
            d.mkdir(parents=True)
            (d / "CMakeCXXCompiler.cmake").write_text(text, encoding="utf-8")
        if zlibng_h is not None:
            h = b / "vendors" / "zlib-ng" / "zlib-ng.h"
            h.parent.mkdir(parents=True)
            h.write_text(zlibng_h, encoding="utf-8")
        return b

    def install(self, os_, drop=(), zlib="zlib"):
        """An install tree as cmake --install leaves it (no top-level LICENSE
        or README.md: staging adds those)."""
        files = {k: v for k, v in bf.good_tree(os_, zlib).items() if k not in ("LICENSE", "README.md", *drop)}
        bf.write_dir(self.tmp / "stage" / TOP, files)
        return self.tmp / "stage"

    def stage(self, os_, build, stage_dir=None, version=VER, **kw):
        return sa.stage(os_, self.tmp / "out", stage_dir or self.install(os_, zlib=kw.get("zlib", "zlib")),
                        version, build, glibc="2.39" if os_ == "linux" else None, **kw)

    def reset(self):
        for d in ("build", "stage", "out"):
            shutil.rmtree(self.tmp / d, ignore_errors=True)

    def test_linux_tar_passes_the_guard(self):
        res = self.stage("linux", self.build_dir(GNU))
        self.assertEqual(res["name"], f"{TOP}-linux-x86_64-gcc13.tar.gz")
        self.assertEqual(res["compiler_major"], "13")
        path = Path(res["archive"])
        self.assertTrue(path.is_file())
        self.assertEqual([str(f) for f in ca.check_archive(path, VER, "linux")], [])
        with tarfile.open(path) as tf:
            names = tf.getnames()
            readme = tf.extractfile(f"{TOP}/README.md").read().decode()
            licence = tf.extractfile(f"{TOP}/LICENSE").read()
        self.assertIn(f"{TOP}/LICENSE", names)
        self.assertEqual(licence, (sa.REPO / "LICENSE").read_bytes())
        for want in (f"# blfx {VER}", "GCC 13.3.0", "glibc: 2.39", "C++20", "static only", "Z_PREFIX",
                     "share/licenses/blfx/zlib-LICENSE", "blfx/binlog_compat.h",
                     "find_package(blfx CONFIG REQUIRED)", "32-bit Windows builds are not included"):
            self.assertIn(want, readme)

    def test_windows_zip_passes_the_guard(self):
        res = self.stage("windows", self.build_dir(MSVC))
        self.assertEqual(res["name"], f"{TOP}-windows-x64-msvc-md.zip")
        path = Path(res["archive"])
        self.assertEqual([str(f) for f in ca.check_archive(path, VER, "windows")], [])
        with zipfile.ZipFile(path) as zf:
            readme = zf.read(f"{TOP}/README.md").decode()
        self.assertIn("MSVC 19.50.35721.0", readme)
        self.assertIn("/MD", readme)
        self.assertNotIn("glibc", readme)

    def test_zlib_ng_linux_tar_passes_the_guard(self):
        res = self.stage("linux", self.build_dir(GNU, zlibng_h=ZLIBNG_H), zlib="zlib-ng")
        self.assertEqual(res["name"], f"{TOP}-linux-x86_64-gcc13-zlib-ng.tar.gz")
        path = Path(res["archive"])
        self.assertEqual([str(f) for f in ca.check_archive(path, VER, "linux", "zlib-ng")], [])
        # The same archive is not a zlib archive.
        self.assertIn("1-variant", {f.rule for f in ca.check_archive(path, VER, "linux", "zlib")})
        with tarfile.open(path) as tf:
            names = tf.getnames()
            readme = tf.extractfile(f"{TOP}/README.md").read().decode()
        # The top directory is the same as the zlib variant's.
        self.assertEqual({n.split("/")[0] for n in names}, {TOP})
        for want in ("zlib-ng 2.3.3 is built in", "native API", "zng_", "static zlib-ng",
                     "share/licenses/blfx/zlib-ng-LICENSE", "use the zlib archive or a shared build"):
            self.assertIn(want, readme)
        for unwanted in ("Z_PREFIX", "zlib-LICENSE"):
            self.assertNotIn(unwanted, readme)

    def test_zlib_ng_windows_zip_passes_the_guard(self):
        res = self.stage("windows", self.build_dir(MSVC, zlibng_h=ZLIBNG_H), zlib="zlib-ng")
        self.assertEqual(res["name"], f"{TOP}-windows-x64-msvc-md-zlib-ng.zip")
        path = Path(res["archive"])
        self.assertEqual([str(f) for f in ca.check_archive(path, VER, "windows", "zlib-ng")], [])
        with zipfile.ZipFile(path) as zf:
            readme = zf.read(f"{TOP}/README.md").decode()
        self.assertIn("zlib-ng 2.3.3 is built in", readme)

    def test_both_readmes_say_unpack_separately(self):
        for os_, text in (("linux", GNU), ("windows", MSVC)):
            for zlib in ("zlib", "zlib-ng"):
                with self.subTest(os=os_, zlib=zlib):
                    comp = sa.compiler(self.build_dir(text))
                    self.reset()
                    got = sa.readme(os_, VER, comp, "2.39", zlib, "2.3.3" if zlib == "zlib-ng" else None)
                    self.assertTrue(got.endswith("\n\n" + SEPARATE), got)

    def test_zlib_ng_version_is_read_from_the_build(self):
        for bad, why in ((None, "cannot read"), ("/* nothing */\n", "found 0"),
                         (ZLIBNG_H + '#define ZLIBNG_VERSION "2.3.4"\n', "found 2"),
                         ('#define ZLIBNG_VERSION "two"\n', "found 0")):
            with self.subTest(header=bad):
                with self.assertRaisesRegex(sa.StageError, why):
                    self.stage("linux", self.build_dir(GNU, zlibng_h=bad), zlib="zlib-ng")
                self.reset()
        self.stage("linux", self.build_dir(GNU, zlibng_h='#define ZLIBNG_VERSION "2.4.0.1-x"\n'), zlib="zlib-ng")
        self.reset()
        self.assertEqual(sa.zlibng_version(self.build_dir(GNU, zlibng_h=ZLIBNG_H)), "2.3.3")

    def test_zlib_ng_licence_required(self):
        # A zlib-ng install without zlib-ng's licence, or one holding only
        # zlib's, is refused before anything is packed.
        for stage_dir in (lambda: self.install("linux", drop=("share/licenses/blfx/zlib-ng-LICENSE",),
                                               zlib="zlib-ng"),
                          lambda: self.install("linux", zlib="zlib")):
            with self.assertRaisesRegex(sa.StageError, "holds no share/licenses/blfx/zlib-ng-LICENSE"):
                self.stage("linux", self.build_dir(GNU, zlibng_h=ZLIBNG_H), stage_dir(), zlib="zlib-ng")
            self.assertFalse((self.tmp / "out").exists())
            self.reset()

    def test_unknown_variant_refused(self):
        with self.assertRaisesRegex(sa.StageError, "unknown zlib variant"):
            self.stage("linux", self.build_dir(GNU), self.install("linux"), zlib="zng")

    def test_staged_zlib_ng_header_is_refused_by_the_guard(self):
        for header in ("include/zlib-ng.h", "include/zconf-ng.h", "include/zlib_name_mangling-ng.h"):
            with self.subTest(header=header):
                stage_dir = self.install("linux", zlib="zlib-ng")
                (stage_dir / TOP / header).write_bytes(b"/* zlib-ng */\n")
                res = self.stage("linux", self.build_dir(GNU, zlibng_h=ZLIBNG_H), stage_dir, zlib="zlib-ng")
                self.assertIn("1-allow", {f.rule for f in ca.check_archive(Path(res["archive"]), VER, "linux",
                                                                            "zlib-ng")})
                self.reset()

    def test_staged_zlib_header_is_refused_by_the_guard(self):
        stage_dir = self.install("linux")
        (stage_dir / TOP / "include" / "zlib.h").write_bytes(b"/* zlib */\n")
        res = self.stage("linux", self.build_dir(GNU), stage_dir)
        self.assertIn("1-allow", {f.rule for f in ca.check_archive(Path(res["archive"]), VER, "linux")})

    def test_wrong_compiler_refused(self):
        for os_, text in (("linux", MSVC), ("windows", GNU),
                          ("linux", GNU.replace('"GNU"', '"Clang"'))):
            with self.subTest(os=os_, text=text):
                with self.assertRaisesRegex(sa.StageError, "is required on"):
                    self.stage(os_, self.build_dir(text))
                shutil.rmtree(self.tmp / "build")
                shutil.rmtree(self.tmp / "stage")

    def test_compiler_file_count(self):
        with self.assertRaisesRegex(sa.StageError, "found 2"):
            self.stage("linux", self.build_dir(GNU, ("3.28.3", "3.30.0")))
        shutil.rmtree(self.tmp / "build")
        shutil.rmtree(self.tmp / "stage")
        (self.tmp / "build").mkdir()
        with self.assertRaisesRegex(sa.StageError, "found 0"):
            self.stage("linux", self.tmp / "build")

    def test_missing_installed_licence_refused(self):
        for name in ("share/licenses/blfx/zlib-LICENSE", "share/licenses/blfx/LICENSE"):
            with self.subTest(name=name):
                with self.assertRaisesRegex(sa.StageError, "holds no"):
                    self.stage("linux", self.build_dir(GNU), self.install("linux", drop=(name,)))
                shutil.rmtree(self.tmp / "build")
                shutil.rmtree(self.tmp / "stage")

    def test_missing_repository_licence_refused(self):
        with self.assertRaisesRegex(sa.StageError, "is missing"):
            self.stage("linux", self.build_dir(GNU), licence=self.tmp / "no-LICENSE")

    def test_stage_shape(self):
        stage_dir = self.install("linux")
        build = self.build_dir(GNU)
        (stage_dir / "other").mkdir()
        with self.assertRaisesRegex(sa.StageError, "must hold only"):
            self.stage("linux", build, stage_dir)
        with self.assertRaisesRegex(sa.StageError, "version must be"):
            self.stage("linux", build, stage_dir, version="0.1")

    @unittest.skipUnless(sys.platform.startswith("linux"), "glibc is read on Linux only")
    def test_glibc_is_read(self):
        self.assertRegex(sa.glibc_version(), r"^\d+\.\d+")

    def test_cli_writes_outputs(self):
        build = self.build_dir(GNU)
        stage_dir = self.install("linux")
        out = self.tmp / "gh_output"
        env = dict(os.environ, GITHUB_OUTPUT=str(out))
        p = subprocess.run([sys.executable, "-I", str(SCRIPT), "--os", "windows", "--out",
                            str(self.tmp / "dist"), str(stage_dir), VER, str(build)],
                           capture_output=True, text=True, stdin=subprocess.DEVNULL, env=env)
        self.assertEqual(p.returncode, 1, p.stdout + p.stderr)   # a GNU build is not a Windows archive
        self.assertIn("MSVC is required", p.stdout)
        self.assertFalse(out.exists())

    def test_cli_variant(self):
        build = self.build_dir(GNU, zlibng_h=ZLIBNG_H)
        stage_dir = self.install("linux", zlib="zlib-ng")
        out = self.tmp / "gh_output"
        env = dict(os.environ, GITHUB_OUTPUT=str(out))
        base = [sys.executable, "-I", str(SCRIPT), "--os", "linux", "--out", str(self.tmp / "dist")]
        tail = [str(stage_dir), VER, str(build)]
        for bad in (["--zlib", ""], ["--zlib", "zng"], ["--zli", "zlib-ng"]):
            with self.subTest(args=bad):
                p = subprocess.run(base + bad + tail, capture_output=True, text=True, stdin=subprocess.DEVNULL,
                                   env=env)
                self.assertEqual(p.returncode, 2, p.stdout + p.stderr)
                self.assertFalse(out.exists())
        if not sys.platform.startswith("linux"):
            self.skipTest("the glibc version is read on Linux only")
        p = subprocess.run(base + ["--zlib", "zlib-ng"] + tail, capture_output=True, text=True,
                           stdin=subprocess.DEVNULL, env=env)
        self.assertEqual(p.returncode, 0, p.stdout + p.stderr)
        self.assertIn(f"name={TOP}-linux-x86_64-gcc13-zlib-ng.tar.gz\n", out.read_text(encoding="utf-8"))


if __name__ == "__main__":
    unittest.main()
