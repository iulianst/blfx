"""Tests for the Python package's CI: ci/python_build.py, ci/wheel_smoke.py,
the pinned build tools, and that python/make_typed.py's output is current."""

import contextlib
import hashlib
import io
import os
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile
import tomllib
import unittest
import zipfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import python_build as pb  # noqa: E402
import wheel_smoke as ws  # noqa: E402

REPO = Path(__file__).resolve().parents[2]


class Case(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.dir = Path(tmp.name)


class TypedTable(Case):
    def make(self, *args):
        return subprocess.run([sys.executable, "-I", str(REPO / "python" / "make_typed.py"), *args],
                              stdin=subprocess.DEVNULL, capture_output=True, text=True)

    def test_current(self):
        p = self.make("--check")
        self.assertEqual(p.returncode, 0, p.stdout + p.stderr)


class HeaderNames(Case):
    def test_member_that_would_hide_an_attribute(self):
        sys.path.insert(0, str(REPO / "python"))
        try:
            import make_typed
        finally:
            sys.path.pop(0)
        include = self.dir / "blfx"
        shutil.copytree(REPO / "include" / "blfx", include)
        make_typed.read_model(include)
        header = include / "objects" / "can.hpp"
        text = header.read_text(encoding="utf-8")
        start = text.index("struct can_message2 {")
        changed, n = re.subn(r"\bdlc\b(?= = |;|\{)", "body", text[start:], count=1)
        self.assertEqual(n, 1)
        header.write_text(text[:start] + changed, encoding="utf-8")
        with self.assertRaisesRegex(make_typed.HeaderError, "can_message2: the member body"):
            make_typed.read_model(include)


class Requirements(unittest.TestCase):
    def test_every_line_is_pinned_by_hash(self):
        lines = pb.REQUIREMENTS.read_text(encoding="utf-8").splitlines()
        for line in lines:
            self.assertRegex(line, r"^[A-Za-z0-9_-]+==[0-9.]+( ; [^\n]+)? --hash=sha256:[0-9a-f]{64}$")
        build = tomllib.loads((REPO / "pyproject.toml").read_text(encoding="utf-8"))["build-system"]["requires"]
        names = {re.split(r"[=><]", ln)[0] for ln in lines}
        self.assertLessEqual({re.split(r"[=><]", r)[0] for r in build} | {"build"}, names)


class Build(Case):
    def test_environment(self):
        env = pb.clean_env({"PATH": "p", "PYTHONPATH": "x", "PIP_INDEX_URL": "x", "VCPKG_ROOT": "x",
                            "SKBUILD_CMAKE_DEFINE": "x", "CMAKE_ARGS": "x"})
        self.assertEqual(env, {"PATH": "p", "CMAKE_GENERATOR": "Ninja", "PIP_CONFIG_FILE": os.devnull})

    def test_fetch_checks_the_hash_before_writing(self):
        source, dest = self.dir / "a", self.dir / "b"
        source.write_bytes(b"data")
        good = hashlib.sha256(b"data").hexdigest()
        for sha256, limit in (("0" * 64, 100), (good, 3)):
            with self.assertRaises(pb.BuildError):
                pb.fetch(source.as_uri(), sha256, dest, limit)
            self.assertFalse(dest.exists())
        pb.fetch(source.as_uri(), good, dest)
        self.assertEqual(dest.read_bytes(), b"data")

    def test_headers(self):
        with contextlib.redirect_stdout(io.StringIO()):
            (self.dir / "Python.h").write_bytes(b"")
            self.assertEqual(pb.headers(self.dir, {}, str(self.dir)), {})
            if os.name != "nt":
                with self.assertRaises(pb.BuildError):
                    pb.headers(self.dir, {}, str(self.dir / "none"), (3, 11, 2))

    def sdist(self, names, top="blfx-1.2.3", link=None):
        path = self.dir / "blfx-1.2.3.tar.gz"
        with tarfile.open(path, "w:gz") as tar:
            for n in names:
                tar.addfile(tarfile.TarInfo(f"{top}/{n}"))
            if link:
                info = tarfile.TarInfo(f"{top}/{link}")
                info.type, info.linkname = tarfile.SYMTYPE, "/etc/passwd"
                tar.addfile(info)
        return path

    def test_sdist_content(self):
        tracked = {"LICENSE", "README.md", "pyproject.toml", "vendors/zlib-ng/LICENSE.md", "src/a.cpp", "ci/x.py"}
        good = sorted(tracked - {"ci/x.py"}) + ["PKG-INFO"]
        pb.check_sdist(self.sdist(good), tracked)
        for why, args in {
            "not a file git tracks": (good + ["notes.blf"],),
            "leaves out": (good + ["ci/x.py"],),
            "missing": ([n for n in good if n != "src/a.cpp"],),
            "not a plain file": (good, "blfx-1.2.3", "src/link"),
            "not a plain file under": (good, "other"),
        }.items():
            with self.subTest(why), self.assertRaisesRegex(pb.BuildError, why):
                pb.check_sdist(self.sdist(*args), tracked)

    def test_existing_output_is_refused(self):
        with contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit) as caught:
            pb.main(["--out", str(self.dir)])
        self.assertEqual(caught.exception.code, 2)


class Wheel(Case):
    INFO = "blfx-1.2.3.dist-info"

    def files(self):
        repo = self.dir / "repo"
        for rel in ws.LICENSE_FILES:
            (repo / rel).parent.mkdir(parents=True, exist_ok=True)
            (repo / rel).write_bytes(rel.encode() + b"\n")
        meta = ("Metadata-Version: 2.4\nName: blfx\nVersion: 1.2.3\nLicense-Expression: Apache-2.0 AND Zlib\n"
                + "".join(f"License-File: {rel}\n" for rel in ws.LICENSE_FILES))
        return repo, {
            "blfx/__init__.py": b"", "blfx/_blfx.pyi": b"", "blfx/py.typed": b"",
            "blfx/_blfx.cp312-win_amd64.pyd": b"x", f"{self.INFO}/METADATA": meta.encode(),
            f"{self.INFO}/WHEEL": b"", f"{self.INFO}/RECORD": b"",
            f"{self.INFO}/licenses/LICENSE": b"LICENSE\r\n",
            f"{self.INFO}/licenses/vendors/zlib-ng/LICENSE.md": b"vendors/zlib-ng/LICENSE.md\n"}

    def check(self, repo, files, version="1.2.3"):
        path = self.dir / "w.whl"
        with zipfile.ZipFile(path, "w") as zf:
            for name, data in files.items():
                zf.writestr(name, data)
        ws.check_content(path, version, repo)

    def test_content(self):
        repo, files = self.files()
        self.check(repo, files)
        meta = f"{self.INFO}/METADATA"
        for why, change in {
            "not a file of the package": {"blfx/zlib.dll": b""},
            "one extension module": {"blfx/_blfx.cp313-win_amd64.pyd": b""},
            "is not the text of": {f"{self.INFO}/licenses/LICENSE": b"other"},
            "License-Expression": {meta: files[meta].replace(b" AND Zlib", b"")},
            "Requires-Dist": {meta: files[meta] + b"Requires-Dist: numpy\n"},
        }.items():
            with self.subTest(why), self.assertRaisesRegex(ws.SmokeError, why):
                self.check(repo, {**files, **change})
        for name in files:
            with self.subTest(missing=name), self.assertRaises(ws.SmokeError):
                self.check(repo, {k: v for k, v in files.items() if k != name})
        with self.assertRaises(ws.SmokeError):
            self.check(repo, files, "1.2.4")

    def test_facts(self):
        env = self.dir / "env"
        good = {"version": "1.2.3", "file": str(env / "a.py"), "extension": str(env / "b.so")}
        ws.check_facts(good, "1.2.3", env)
        for change in ({"version": "1.2.4"}, {"file": str(self.dir / "a.py")}, {"extension": str(self.dir / "env2/b")}):
            with self.subTest(change), self.assertRaises(ws.SmokeError):
                ws.check_facts({**good, **change}, "1.2.3", env)

    def test_no_tests_is_an_error(self):
        with self.assertRaises(ws.SmokeError):
            ws.copy_tests(self.dir, self.dir / "out")


if __name__ == "__main__":
    unittest.main()
