"""Tests for ci/version_consistency.py: the repository's own files pass, and
each way a second or drifting version source could appear is refused, on a
copy of the four files in a temporary directory."""

import json
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import version_consistency as vc  # noqa: E402

REPO = Path(__file__).resolve().parents[2]
SCRIPT = REPO / "ci" / "version_consistency.py"
FILES = ("CMakeLists.txt", ".release-please-manifest.json", "release-please-config.json", "vcpkg.json",
         "Doxyfile", "zensical.toml", "pyproject.toml")


class VersionConsistency(unittest.TestCase):
    def setUp(self):
        self.root = Path(tempfile.mkdtemp(prefix="vc-"))
        for f in FILES:
            shutil.copyfile(REPO / f, self.root / f)

    def tearDown(self):
        shutil.rmtree(self.root, ignore_errors=True)

    def edit_json(self, name, change):
        p = self.root / name
        data = json.loads(p.read_text(encoding="utf-8"))
        change(data)
        p.write_text(json.dumps(data, indent=2), encoding="utf-8")

    def edit_cmake(self, old, new):
        p = self.root / "CMakeLists.txt"
        text = p.read_text(encoding="utf-8")
        self.assertIn(old, text)
        p.write_text(text.replace(old, new, 1), encoding="utf-8")

    def refused(self, why):
        findings = vc.check(self.root)
        self.assertTrue(findings, "no finding")
        self.assertTrue(any(why in f for f in findings), findings)

    def test_repository_passes(self):
        self.assertEqual(vc.check(REPO), [])
        self.assertEqual(vc.check(self.root), [])

    def test_pyproject(self):
        p = self.root / "pyproject.toml"
        text = p.read_text(encoding="utf-8")
        for old, new, why in (('dynamic = ["version"]', 'version = "0.1.0"', "second version source"),
                              ('dynamic = ["version"]', 'dynamic = []', "second version source"),
                              ('input = "CMakeLists.txt"', 'input = "README.md"', "not read from CMakeLists.txt"),
                              ("project\\(blfx", "project\\(other", "not read from CMakeLists.txt"),
                              ("regex =", "pattern =", "no version read"),
                              ("[project]", "[project", "no version read")):
            with self.subTest(new=new):
                self.assertIn(old, text)
                p.write_text(text.replace(old, new, 1), encoding="utf-8")
                self.refused(why)

    def test_manifest_differs(self):
        # A version that differs from the repository's own, whatever that is:
        # a fixed value would match the repository once it reaches that version.
        current = json.loads((REPO / ".release-please-manifest.json").read_text(encoding="utf-8"))["."]
        major, minor, patch = (int(x) for x in current.split("."))
        other = f"{major}.{minor}.{patch + 1}"
        self.edit_json(".release-please-manifest.json", lambda d: d.update({".": other}))
        self.refused("CMakeLists.txt says")

    def test_manifest_shape(self):
        for change in (lambda d: d.update({"sub": "0.1.0"}), lambda d: d.pop("."),
                       lambda d: d.update({".": "v0.1.0"}), lambda d: d.update({".": 1})):
            with self.subTest():
                shutil.copyfile(REPO / ".release-please-manifest.json", self.root / ".release-please-manifest.json")
                self.edit_json(".release-please-manifest.json", change)
                self.refused(".release-please-manifest.json")

    def test_annotation_removed(self):
        self.edit_cmake(" # x-release-please-version", "")
        self.refused("must end with")

    def test_annotation_on_another_line(self):
        self.edit_cmake("cmake_minimum_required(VERSION 3.21)",
                        "cmake_minimum_required(VERSION 3.21) # x-release-please-version")
        self.refused("a line other than project()")

    def test_version_txt(self):
        (self.root / "version.txt").write_text("0.1.0\n", encoding="utf-8")
        self.refused("version.txt")

    def test_vcpkg_version_fields(self):
        for key in ("version", "version-string", "version-semver", "version-date", "Version"):
            with self.subTest(key=key):
                shutil.copyfile(REPO / "vcpkg.json", self.root / "vcpkg.json")
                self.edit_json("vcpkg.json", lambda d: d.update({key: "0.1.0"}))
                self.refused(f"field {key!r}")

    def test_bootstrap_sha(self):
        good = json.loads((REPO / "release-please-config.json").read_text(encoding="utf-8"))["bootstrap-sha"]
        for bad in (good[:39], good.upper(), good + "0", "", None, 1):
            with self.subTest(sha=bad):
                self.edit_json("release-please-config.json", lambda d: d.update({"bootstrap-sha": bad}))
                self.refused("bootstrap-sha")

    def test_cmake_not_an_extra_file(self):
        self.edit_json("release-please-config.json", lambda d: d["packages"]["."].update({"extra-files": []}))
        self.refused("generic extra file")

    def test_unreadable_files(self):
        (self.root / "vcpkg.json").write_text("{", encoding="utf-8")
        self.refused("vcpkg.json: cannot be read")
        (self.root / "CMakeLists.txt").unlink()
        self.refused("CMakeLists.txt: cannot be read")

    def edit_text(self, name, old, new):
        p = self.root / name
        text = p.read_text(encoding="utf-8")
        self.assertIn(old, text)
        p.write_text(text.replace(old, new, 1), encoding="utf-8")

    def test_docs_project_number(self):
        self.edit_text("Doxyfile", "$(BLFX_DOCS_VERSION)", "0.3.0")
        self.refused("Doxyfile: PROJECT_NUMBER")

    def test_docs_project_number_twice(self):
        self.edit_text("Doxyfile", "PROJECT_NAME", "PROJECT_NUMBER = $(BLFX_DOCS_VERSION)\nPROJECT_NAME")
        self.refused("Doxyfile: PROJECT_NUMBER")

    def test_docs_toml_version_string(self):
        self.edit_text("zensical.toml", 'site_name = "blfx"', 'site_name = "blfx 0.3.0"')
        self.refused("zensical.toml: project.site_name holds a version number")

    def test_docs_toml_version_before_a_dot(self):
        for text in ('site_name = "blfx 0.3.0."', 'site_name = "x 0.3.0.1"'):
            with self.subTest(text):
                p = self.root / "zensical.toml"
                orig = p.read_text(encoding="utf-8")
                self.edit_text("zensical.toml", 'site_name = "blfx"', text)
                self.refused("holds a version number")
                p.write_text(orig, encoding="utf-8")

    def test_docs_toml_second_version_key(self):
        self.edit_text("zensical.toml", "[project.theme]", "[project.theme]\nversion = \"x\"")
        self.refused("zensical.toml: key project.theme.version")

    def test_docs_toml_version_table(self):
        self.edit_text("zensical.toml", 'default = "latest"', 'default = "latest"\nalias = true')
        self.refused("project.extra.version may hold only")

    def test_docs_toml_crlf(self):
        p = self.root / "zensical.toml"
        p.write_bytes(p.read_bytes().replace(b"\r\n", b"\n").replace(b"\n", b"\r\n"))
        self.assertEqual(vc.check(self.root), [])

    def test_cli(self):
        ok = subprocess.run([sys.executable, "-I", str(SCRIPT), str(self.root)], capture_output=True, text=True)
        self.assertEqual(ok.returncode, 0, ok.stdout + ok.stderr)
        (self.root / "version.txt").write_text("0.1.0\n", encoding="utf-8")
        bad = subprocess.run([sys.executable, "-I", str(SCRIPT), str(self.root)], capture_output=True, text=True)
        self.assertEqual(bad.returncode, 1)
        self.assertIn("::error::", bad.stdout)
        usage = subprocess.run([sys.executable, "-I", str(SCRIPT), "a", "b"], capture_output=True, text=True)
        self.assertEqual(usage.returncode, 2)


if __name__ == "__main__":
    unittest.main()
