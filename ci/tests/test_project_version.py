"""Tests for ci/project_version.py: the one project(blfx VERSION ...) call is
read in its single- and multi-line forms, comments are ignored, anything
else is refused, and --expect must match."""

import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import project_version as pv  # noqa: E402

REPO = Path(__file__).resolve().parents[2]
SCRIPT = REPO / "ci" / "project_version.py"


class ReadVersion(unittest.TestCase):
    def test_forms(self):
        cases = {
            "cmake_minimum_required(VERSION 3.21)\nproject(blfx VERSION 0.1.0 LANGUAGES C CXX)\n": "0.1.0",
            "project(blfx VERSION 1.2.3) # x-release-please-version\n": "1.2.3",
            "project(\n  blfx\n  VERSION 10.20.30\n  LANGUAGES CXX\n)\n": "10.20.30",
            "PROJECT( blfx VERSION 2.0.0 )\n": "2.0.0",
            "# project(other VERSION 9.9.9)\nproject(blfx VERSION 0.2.0)\n": "0.2.0",
            "#[[ project(other VERSION 9.9.9) ]]\nproject(blfx VERSION 0.3.0)\n": "0.3.0",
            'message("project(x)")\nproject(blfx VERSION 0.4.0)\n': "0.4.0",
            "set(X ${PROJECT_SOURCE_DIR})\nproject(blfx VERSION 0.5.0)\n": "0.5.0",
        }
        for text, want in cases.items():
            with self.subTest(text=text):
                self.assertEqual(pv.read_version(text), want)

    def test_refused(self):
        cases = {
            "no call": "cmake_minimum_required(VERSION 3.21)\n",
            "two calls": "project(blfx VERSION 0.1.0)\nproject(blfx VERSION 0.2.0)\n",
            "two calls, other first": "project(other VERSION 0.1.0)\nproject(blfx VERSION 0.2.0)\n",
            "no version": "project(blfx LANGUAGES CXX)\n",
            "other project": "project(other VERSION 0.1.0)\n",
            "two-part version": "project(blfx VERSION 0.1)\n",
            "four-part version": "project(blfx VERSION 0.1.0.4)\n",
            "suffix": "project(blfx VERSION 0.1.0-rc1)\n",
        }
        for label, text in cases.items():
            with self.subTest(case=label):
                with self.assertRaises(pv.VersionError):
                    pv.read_version(text)

    def test_the_repository_file(self):
        v = pv.read_version((REPO / "CMakeLists.txt").read_text(encoding="utf-8"))
        self.assertRegex(v, r"^\d+\.\d+\.\d+$")


class Cli(unittest.TestCase):
    def run_cli(self, text, *args, output=None):
        with tempfile.TemporaryDirectory() as d:
            f = Path(d) / "CMakeLists.txt"
            f.write_text(text, encoding="utf-8")
            env = {k: v for k, v in os.environ.items() if k != "GITHUB_OUTPUT"}
            if output is not None:
                env["GITHUB_OUTPUT"] = str(output)
            return subprocess.run([sys.executable, "-I", str(SCRIPT), *args, str(f)], capture_output=True,
                                  text=True, stdin=subprocess.DEVNULL, env=env, cwd=d)

    def test_prints_and_writes_the_version(self):
        with tempfile.TemporaryDirectory() as d:
            out = Path(d) / "out"
            p = self.run_cli("project(blfx VERSION 0.1.0)\n", output=out)
            self.assertEqual(p.returncode, 0, p.stdout + p.stderr)
            self.assertEqual(p.stdout, "version=0.1.0\n")
            self.assertEqual(out.read_text(encoding="utf-8"), "version=0.1.0\n")

    def test_expect(self):
        self.assertEqual(self.run_cli("project(blfx VERSION 0.1.0)\n", "--expect", "0.1.0").returncode, 0)
        self.assertEqual(self.run_cli("project(blfx VERSION 0.1.0)\n", "--expect", "").returncode, 0)
        p = self.run_cli("project(blfx VERSION 0.1.0)\n", "--expect", "0.1.1")
        self.assertEqual(p.returncode, 1, p.stdout)
        self.assertIn("0.1.1 was asked for", p.stdout)
        self.assertEqual(self.run_cli("project(blfx VERSION 0.1.0)\n", "--expect", "v0.1.0").returncode, 2)

    def test_expect_joined_form(self):
        # What the workflows pass: an empty value is no expectation.
        for arg, rc in (("--expect=", 0), ("--expect=0.1.0", 0), ("--expect=0.1.1", 1), ("--expect=v0.1.0", 2)):
            with self.subTest(arg=arg):
                p = self.run_cli("project(blfx VERSION 0.1.0)\n", arg)
                self.assertEqual(p.returncode, rc, p.stdout + p.stderr)
        self.assertEqual(self.run_cli("project(blfx VERSION 0.1.0)\n", "--expect=").stdout, "version=0.1.0\n")

    def test_refusal_exit(self):
        p = self.run_cli("project(blfx)\n")
        self.assertEqual(p.returncode, 1, p.stdout)


if __name__ == "__main__":
    unittest.main()
