"""Tests for ci/archive_configure.py: the release configure is exactly the
fixed argument list per OS and zlib variant, passes no toolchain file, and
runs with neither VCPKG_ROOT nor CMAKE_TOOLCHAIN_FILE in the child
environment."""

import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import archive_configure as ac  # noqa: E402

SCRIPT = Path(__file__).resolve().parents[1] / "archive_configure.py"

COMMON = ["-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release"]
ZLIB = {"zlib": ["-DBLFX_USE_VENDORED_ZLIB=ON", "-DBLFX_USE_VENDORED_ZLIB_NG=OFF"],
        "zlib-ng": ["-DBLFX_USE_VENDORED_ZLIB=OFF", "-DBLFX_USE_VENDORED_ZLIB_NG=ON"]}


def switches(zlib):
    return ["-DBLFX_BUILD_SHARED=OFF", "-DBLFX_WITH_C_ABI=ON", *ZLIB[zlib],
            "-DBLFX_WARNINGS_AS_ERRORS=ON", "-DBLFX_CXX_STANDARD=20",
            "-DBUILD_TESTING=OFF", "-DBLFX_BUILD_FUZZERS=OFF", "-DBLFX_ORACLE_TESTS=OFF",
            "-DBLFX_REALFILE_TESTS=OFF", "-DCMAKE_INSTALL_LIBDIR=lib"]


def golden(zlib):
    return {
        "windows": ["cmake", "-S", "SRC", "-B", "BUILD", *COMMON,
                    "-DCMAKE_C_COMPILER=cl", "-DCMAKE_CXX_COMPILER=cl", *switches(zlib)],
        "linux": ["cmake", "-S", "SRC", "-B", "BUILD", *COMMON,
                  "-DCMAKE_C_COMPILER=gcc", "-DCMAKE_CXX_COMPILER=g++", *switches(zlib)],
    }


GOLDEN = golden("zlib")


class ConfigureArgs(unittest.TestCase):
    def test_golden_list_per_os(self):
        # The default variant is zlib: today's calls without --zlib build
        # what they built before.
        for os_, want in GOLDEN.items():
            with self.subTest(os=os_):
                self.assertEqual(ac.configure_args(os_, Path("SRC"), Path("BUILD")),
                                 [w if w not in ("SRC", "BUILD") else str(Path(w)) for w in want])

    def test_golden_list_per_variant(self):
        for zlib in ("zlib", "zlib-ng"):
            for os_, want in golden(zlib).items():
                with self.subTest(os=os_, zlib=zlib):
                    self.assertEqual(ac.configure_args(os_, Path("SRC"), Path("BUILD"), zlib),
                                     [w if w not in ("SRC", "BUILD") else str(Path(w)) for w in want])

    def test_variants_differ_only_in_the_zlib_switches(self):
        for os_ in GOLDEN:
            a = ac.configure_args(os_, Path("s"), Path("b"), "zlib")
            b = ac.configure_args(os_, Path("s"), Path("b"), "zlib-ng")
            self.assertEqual([x for x in a if "VENDORED_ZLIB" not in x], [x for x in b if "VENDORED_ZLIB" not in x])
            self.assertEqual([x for x in b if "VENDORED_ZLIB" in x], ZLIB["zlib-ng"])

    def test_unknown_variant(self):
        for zlib in ("", "zng", "ZLIB-NG", "zlib-ng "):
            with self.subTest(zlib=zlib), self.assertRaises(ValueError):
                ac.configure_args("linux", Path("s"), Path("b"), zlib)

    def test_no_toolchain_and_no_vcpkg(self):
        for os_ in GOLDEN:
            args = ac.configure_args(os_, Path("s"), Path("b"))
            self.assertFalse([a for a in args if "TOOLCHAIN" in a.upper() or "VCPKG" in a.upper()])

    def test_every_local_only_switch_is_off(self):
        for os_ in GOLDEN:
            args = ac.configure_args(os_, Path("s"), Path("b"))
            for sw in ("-DBUILD_TESTING=OFF", "-DBLFX_BUILD_FUZZERS=OFF", "-DBLFX_ORACLE_TESTS=OFF",
                       "-DBLFX_REALFILE_TESTS=OFF", "-DBLFX_BUILD_SHARED=OFF"):
                self.assertIn(sw, args)

    def test_unknown_os(self):
        with self.assertRaises(ValueError):
            ac.configure_args("macos", Path("s"), Path("b"))

    def test_commands(self):
        cmds = ac.commands("linux", Path("s"), Path("b"), Path("p"))
        self.assertEqual(cmds[1], ["cmake", "--build", str(Path("b"))])
        self.assertEqual(cmds[2], ["cmake", "--install", str(Path("b")), "--prefix", str(Path("p"))])
        self.assertEqual(ac.commands("linux", Path("s"), Path("b"), Path("p"), "zlib-ng")[0],
                         ac.configure_args("linux", Path("s"), Path("b"), "zlib-ng"))


class ChildEnv(unittest.TestCase):
    def test_vcpkg_and_toolchain_dropped(self):
        env = ac.child_env({"VCPKG_ROOT": "/v", "vcpkg_root": "/w", "CMAKE_TOOLCHAIN_FILE": "/t.cmake",
                            "PATH": "/bin", "CMAKE_BUILD_PARALLEL_LEVEL": "2"})
        self.assertEqual(env, {"PATH": "/bin", "CMAKE_BUILD_PARALLEL_LEVEL": "2"})

    def test_main_runs_with_the_cleaned_env(self):
        seen = []

        def fake_run(cmd, env=None, stdin=None):
            seen.append((cmd, env))
            return subprocess.CompletedProcess(cmd, 0)

        with tempfile.TemporaryDirectory() as d, \
                mock.patch.dict(os.environ, {"VCPKG_ROOT": "/v", "CMAKE_TOOLCHAIN_FILE": "/t"}), \
                mock.patch.object(ac.subprocess, "run", fake_run):
            Path(d, "CMakeLists.txt").write_text("project(blfx VERSION 0.1.0)\n")
            self.assertEqual(ac.main(["linux", d, str(Path(d) / "b"), str(Path(d) / "p")]), 0)
        self.assertEqual(len(seen), 3)
        for cmd, env in seen:
            self.assertNotIn("VCPKG_ROOT", env)
            self.assertNotIn("CMAKE_TOOLCHAIN_FILE", env)

    def test_main_stops_at_the_first_failure(self):
        seen = []

        def fake_run(cmd, env=None, stdin=None):
            seen.append(cmd)
            return subprocess.CompletedProcess(cmd, 3 if cmd[1] == "--build" else 0)

        with tempfile.TemporaryDirectory() as d, mock.patch.object(ac.subprocess, "run", fake_run):
            Path(d, "CMakeLists.txt").write_text("project(blfx VERSION 0.1.0)\n")
            self.assertEqual(ac.main(["windows", d, str(Path(d) / "b"), str(Path(d) / "p")]), 3)
        self.assertEqual(len(seen), 2)

    def main_configure(self, args):
        """The configure command main() runs for these arguments (the source
        directory is made here and passed as SRC)."""
        seen = []

        def fake_run(cmd, env=None, stdin=None):
            seen.append(cmd)
            return subprocess.CompletedProcess(cmd, 0)

        with tempfile.TemporaryDirectory() as d, mock.patch.object(ac.subprocess, "run", fake_run):
            Path(d, "CMakeLists.txt").write_text("project(blfx VERSION 0.1.0)\n")
            rc = ac.main([d if a == "SRC" else a for a in args])
        return rc, (seen[0] if seen else None)

    def test_main_takes_the_variant_where_the_workflows_put_it(self):
        # release-build.yml passes --zlib right after the OS; before the OS
        # works too; without it the variant is zlib.
        for args, zlib in ((["linux", "--zlib", "zlib-ng", "SRC", "b", "p"], "zlib-ng"),
                           (["windows", "--zlib", "zlib", "SRC", "b", "p"], "zlib"),
                           (["--zlib=zlib-ng", "linux", "SRC", "b", "p"], "zlib-ng"),
                           (["linux", "SRC", "b", "p"], "zlib")):
            with self.subTest(args=args):
                rc, cmd = self.main_configure(args)
                self.assertEqual(rc, 0)
                self.assertEqual([x for x in cmd if "VENDORED_ZLIB" in x], ZLIB[zlib])

    def test_bad_variant_is_a_usage_error(self):
        # Never a fallback to the default: an empty, unknown, abbreviated or
        # repeated-without-value option runs nothing.
        for args in (["linux", "--zlib", "", "SRC", "b", "p"], ["linux", "--zlib", "zng", "SRC", "b", "p"],
                     ["linux", "--zlib=", "SRC", "b", "p"], ["linux", "--zli", "zlib-ng", "SRC", "b", "p"],
                     ["linux", "SRC", "b", "p", "--zlib"], ["linux", "--zlib", "ZLIB-NG", "SRC", "b", "p"]):
            with self.subTest(args=args):
                rc, cmd = self.main_configure(args)
                self.assertEqual(rc, 2)
                self.assertIsNone(cmd)

    def test_usage(self):
        p = subprocess.run([sys.executable, "-I", str(SCRIPT), "linux"], capture_output=True, text=True,
                           stdin=subprocess.DEVNULL)
        self.assertEqual(p.returncode, 2)
        with tempfile.TemporaryDirectory() as d:
            self.assertEqual(ac.main(["linux", d, "b", "p"]), 2)
            self.assertEqual(ac.main(["macos", d, "b", "p"]), 2)


if __name__ == "__main__":
    unittest.main()
