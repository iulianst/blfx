"""Tests for ci/check_tools.py: every profile names each missing tool, an old
CMake or Python fails, a complete runner passes, and presets map to the
profile their build needs."""

import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import check_tools as ct  # noqa: E402

SCRIPT = Path(__file__).resolve().parents[1] / "check_tools.py"


def fake(missing=(), cmake="cmake version 3.28.3", files_missing=(), gh="gh version 2.106.1 (2026-12-04)"):
    def which(tool):
        return None if tool in missing else f"/fake/bin/{tool}"

    def is_file(path):
        return path not in files_missing

    def version_of(path):
        if path.endswith("/gh"):
            return gh
        return cmake if path.endswith("/cmake") else "1.11.1"
    return {"which": which, "is_file": is_file, "version_of": version_of}


class Profiles(unittest.TestCase):
    def test_complete_runner_passes_every_profile(self):
        for profile in ct.PROFILES:
            with self.subTest(profile=profile):
                lines, errors = ct.check(profile, python=(3, 12, 3), **fake())
                self.assertEqual(errors, [])
                if profile == "nightly-scan":
                    self.assertIn("gh: /usr/bin/gh (gh version 2.106.1 (2026-12-04))", lines)
                    continue
                self.assertTrue(any(ln.startswith("cmake: /fake/bin/cmake (cmake version 3.28.3)") for ln in lines))
                self.assertTrue(any(ln.startswith("ninja: /fake/bin/ninja") for ln in lines))
                self.assertTrue(any(ln.startswith("python: ") for ln in lines))

    def test_each_missing_tool_is_named(self):
        for profile, tools in ct.PROFILES.items():
            for tool in tools:
                with self.subTest(profile=profile, tool=tool):
                    if tool.startswith("/"):
                        _, errors = ct.check(profile, python=(3, 12), **fake(files_missing=(tool,)))
                    else:
                        _, errors = ct.check(profile, python=(3, 12), **fake(missing=(tool,)))
                    self.assertEqual(len(errors), 1, errors)
                    self.assertIn(tool, errors[0])

    def test_ninja_missing(self):
        _, errors = ct.check("linux-build", python=(3, 12), **fake(missing=("ninja",)))
        self.assertEqual(errors, ["ninja not found on PATH"])

    def test_old_cmake(self):
        for ver in ("cmake version 3.20.6", "cmake version 2.8.12"):
            with self.subTest(ver=ver):
                _, errors = ct.check("windows-build", python=(3, 12), **fake(cmake=ver))
                self.assertEqual(len(errors), 1, errors)
                self.assertIn("older than 3.21", errors[0])
        _, errors = ct.check("windows-build", python=(3, 12), **fake(cmake="cmake version 3.21.0"))
        self.assertEqual(errors, [])
        _, errors = ct.check("windows-build", python=(3, 12), **fake(cmake="no number here"))
        self.assertEqual(len(errors), 1, errors)

    def test_old_python(self):
        _, errors = ct.check("archive-linux", python=(3, 10, 12), **fake())
        self.assertEqual(len(errors), 1, errors)
        self.assertIn("older than 3.11", errors[0])
        _, errors = ct.check("archive-linux", python=(3, 11, 0), **fake())
        self.assertEqual(errors, [])

    def test_clang_profiles_need_the_symbolizer(self):
        for profile in ("linux-clang", "fuzz"):
            with self.subTest(profile=profile):
                self.assertIn("/usr/bin/llvm-symbolizer-18", ct.PROFILES[profile])
                for tool in ("clang", "clang++"):
                    self.assertIn(tool, ct.PROFILES[profile])
        self.assertIn("clang-cl", ct.PROFILES["windows-clang-cl"])

    def test_scan_profile_needs_a_gh_with_the_escape_flag(self):
        # gh api --allow-escape-sequences first ships in cli/cli v2.97.0.
        for ver, ok in (("gh version 2.97.0 (2026-01-01)", True), ("gh version 2.106.1 (2026-12-04)", True),
                        ("gh version 2.96.9 (2025-12-01)", False), ("gh version 2.9 (x)", False),
                        ("gh version 3.0.0 (x)", True), ("", False), ("gh: odd", False)):
            with self.subTest(ver=ver):
                _, errors = ct.check("nightly-scan", python=(3, 12, 3), **fake(gh=ver))
                self.assertEqual(errors == [], ok, errors)
        _, errors = ct.check("nightly-scan", python=(3, 12, 3), **fake(files_missing=("/usr/bin/gh",)))
        self.assertEqual(errors, ["/usr/bin/gh is missing"])
        self.assertEqual(ct.GH, "/usr/bin/gh")
        sys.path.insert(0, str(SCRIPT.parent))
        import nightly_scan as ns
        self.assertEqual(ns.GH, ct.GH)

    def test_tsan_profile_needs_setarch(self):
        # The ThreadSanitizer legs build and test under setarch -R.
        self.assertIn("setarch", ct.PROFILES["linux-tsan"])
        self.assertTrue(set(ct.PROFILES["linux-build"]) <= set(ct.PROFILES["linux-tsan"]))

    def test_vcpkg_prerequisites_on_linux_build_profiles(self):
        for profile in ("linux-build", "linux-clang", "fuzz", "linux-tsan"):
            for tool in ("curl", "zip", "unzip", "tar", "pkg-config", "git"):
                self.assertIn(tool, ct.PROFILES[profile])

    def test_preset_mapping(self):
        cases = {"linux-gcc-debug": "linux-build", "linux-gcc-vendored": "linux-build",
                 "linux-clang-asan": "linux-clang", "linux-clang-fuzz": "linux-clang",
                 "linux-gcc-tsan-vendored": "linux-tsan",
                 "win-msvc-debug": "windows-build", "win-msvc-asan": "windows-build",
                 "win-clang-cl-debug": "windows-clang-cl", "win-msvc-x86": "windows-build"}
        for preset, profile in cases.items():
            with self.subTest(preset=preset):
                self.assertEqual(ct.profile_for_preset(preset), profile)
        with self.assertRaises(ct.UsageError):
            ct.profile_for_preset("mac-clang-debug")

    def test_unknown_profile(self):
        with self.assertRaises(ct.UsageError):
            ct.check("nope", **fake())


class Cli(unittest.TestCase):
    def run_cli(self, *args, path=None):
        env = dict(os.environ)
        if path is not None:
            env["PATH"] = path
        return subprocess.run([sys.executable, "-I", str(SCRIPT), *args], capture_output=True, text=True,
                              stdin=subprocess.DEVNULL, env=env, cwd=tempfile.gettempdir())

    def test_usage_errors(self):
        for args in ((), ("a", "b"), ("--for-preset",), ("--for-preset", "nope"), ("nope",)):
            with self.subTest(args=args):
                self.assertEqual(self.run_cli(*args).returncode, 2)

    def test_empty_path_fails_naming_tools(self):
        with tempfile.TemporaryDirectory() as d:
            p = self.run_cli("archive-linux", path=d)
        self.assertEqual(p.returncode, 1, p.stdout + p.stderr)
        self.assertIn("::error::cmake not found on PATH", p.stdout)
        self.assertIn("::error::ninja not found on PATH", p.stdout)


if __name__ == "__main__":
    unittest.main()
