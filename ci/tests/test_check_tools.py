"""Tests for ci/check_tools.py: every profile names each missing tool, an old
CMake or Python fails, a complete runner passes, and presets map to the
profile their build needs. The docs profile's tree, venv, gh and unshare
checks run on trees and stubs the tests make; the tests that need POSIX
(symlinks, owners, modes, shell stubs) skip elsewhere but fail when
GITHUB_ACTIONS=true, and so does the check of the real installed tools."""

import base64
import gzip
import hashlib
import io
import os
import shutil
import stat
import subprocess
import sys
import tarfile
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import check_tools as ct  # noqa: E402

dtc = ct.dtc

SCRIPT = Path(__file__).resolve().parents[1] / "check_tools.py"
IN_CI = os.environ.get("GITHUB_ACTIONS") == "true"


def needs_posix(test: unittest.TestCase) -> None:
    if os.name != "posix":
        if IN_CI:
            test.fail("this test needs POSIX, and GITHUB_ACTIONS=true")
        test.skipTest("needs POSIX (symlinks, owners, modes, shell stubs)")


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
                 "linux-gcc-tsan-zlib-ng-vendored": "linux-tsan",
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


# --- the docs profile ------------------------------------------------------

def sha(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


H = "ab" * 32
GOOD_LOCK = (b"# pinned 2026-12-10\n"
             b"dir doxygen-1.9.8\n"
             b"deb pool/universe/d/doxygen/doxygen_1.9.8+ds-2ubuntu0.1_amd64.deb 5199976 " + H.encode() + b"\n"
             b"file doxygen " + H.encode() + b"\n"
             b"file usr/bin/doxygen " + H.encode() + b"\n"
             b"link usr/lib/x86_64-linux-gnu/libfmt.so.9 libfmt.so.9.1.0\n")
GOOD_REQUIREMENTS = (b"click==8.5.1 --hash=sha256:" + H.encode() + b"\n"
                     b"pip==26.3.1 --hash=sha256:" + H.encode() + b"\n")


class DocsInputs(unittest.TestCase):
    """The lock and requirements grammar (shared with the install script)."""

    def test_good_lock(self):
        lock = dtc.parse_doxygen_lock(GOOD_LOCK)
        self.assertEqual(lock.dir, "doxygen-1.9.8")
        self.assertEqual(lock.debs, (("pool/universe/d/doxygen/doxygen_1.9.8+ds-2ubuntu0.1_amd64.deb",
                                      5199976, H),))
        self.assertEqual(lock.files, {"doxygen": H, "usr/bin/doxygen": H})
        self.assertEqual(lock.links, {"usr/lib/x86_64-linux-gnu/libfmt.so.9": "libfmt.so.9.1.0"})

    def test_bad_locks(self):
        cases = {
            "carriage return": GOOD_LOCK.replace(b"\n", b"\r\n"),
            "not printable ASCII": GOOD_LOCK.replace(b"file doxygen", b"file\tdoxygen"),
            "does not end with a newline": GOOD_LOCK[:-1],
            "empty line": GOOD_LOCK + b"\n",
            "2 dir lines": GOOD_LOCK + b"dir doxygen-1.9.9\n",
            "0 dir lines": GOOD_LOCK.replace(b"dir doxygen-1.9.8\n", b""),
            "no deb line": b"".join(ln + b"\n" for ln in GOOD_LOCK.splitlines() if not ln.startswith(b"deb")),
            "no file line for the wrapper": GOOD_LOCK.replace(b"file doxygen ", b"file doxygen2 "),
            "listed twice": GOOD_LOCK + b"link usr/bin/doxygen x\n",
            "the same .deb twice": GOOD_LOCK + b"deb pool/main/d/doxygen/doxygen_1.9.8+ds-2ubuntu0.1_amd64.deb 1 "
            + H.encode() + b"\n",
        }
        for line in (b"dir doxygen-1.9.8/x", b"dir ../x", b"dir doxygen-", b"file /usr/x " + H.encode(),
                     b"file usr/../x " + H.encode(), b"file usr//x " + H.encode(), b"file ./x " + H.encode(),
                     b"file usr/x " + H.encode()[:-1], b"file usr/x " + H.upper().encode(),
                     b"link usr/x a b", b"link usr/x", b"file  usr/x " + H.encode(),
                     b"deb pool/x.deb 1 " + H.encode(), b"deb pool/main/d/d/d_1_amd64.deb 0 " + H.encode(),
                     b"deb pool/main/d/d/d_1_amd64.deb 12345678901 " + H.encode(), b"lib usr/x x",
                     b"file usr/x " + H.encode() + b" "):
            cases[f"expected form: {line!r}"] = GOOD_LOCK + line + b"\n"
        for want, data in cases.items():
            with self.subTest(want=want):
                with self.assertRaises(dtc.LockError) as cm:
                    dtc.parse_doxygen_lock(data)
                self.assertIn(want.split(": ")[0], str(cm.exception))

    def test_good_requirements(self):
        self.assertEqual(dtc.parse_requirements(b"# c\n" + GOOD_REQUIREMENTS),
                         {"click": ("click", "8.5.1", H), "pip": ("pip", "26.3.1", H)})

    def test_bad_requirements(self):
        cases = {
            "carriage return": GOOD_REQUIREMENTS.replace(b"\n", b"\r\n"),
            "no pip line": GOOD_REQUIREMENTS.replace(b"pip==", b"pipx=="),
            "listed twice": GOOD_REQUIREMENTS + b"Click==8.5.1 --hash=sha256:" + H.encode() + b"\n",
            "not a name==version": GOOD_REQUIREMENTS + b"six==1.17.0\n",
        }
        for line in (b"six>=1.17.0 --hash=sha256:" + H.encode(), b"six==1.17.0 --hash=sha256:" + H.encode()[:-2],
                     b"six==1.17.0  --hash=sha256:" + H.encode(), b"-e six==1 --hash=sha256:" + H.encode(),
                     b"six==1.17.0 --hash=md5:" + H.encode()):
            cases[f"not a name==version: {line!r}"] = GOOD_REQUIREMENTS + line + b"\n"
        for want, data in cases.items():
            with self.subTest(want=want):
                with self.assertRaises(dtc.LockError) as cm:
                    dtc.parse_requirements(data)
                self.assertIn(want.split(": ")[0], str(cm.exception))

    def test_docs_is_a_profile_but_not_a_preset_target(self):
        with self.assertRaises(ct.UsageError) as cm:
            ct.check("nope")
        self.assertIn("docs", str(cm.exception))
        self.assertNotIn("docs", ct.PROFILES)  # its own checks, not a tool list
        self.assertEqual((dtc.DOCS_BASE, ct.UNSHARE, ct.DOCS_MIN_GH, dtc.DOCS_PYTHON),
                         ("/opt/blfx-docs", "/usr/bin/unshare", (2, 45, 0), (3, 12)))
        self.assertGreater(ct.MIN_GH, ct.DOCS_MIN_GH)


WRAPPER = b'#!/bin/sh\nexec "${0%/*}/usr/bin/doxygen" "$@"\n'


def doxygen_stub(version: str, marker: str = "") -> bytes:
    touch = f'printf x > "{marker}"\n' if marker else ""
    return f"#!/bin/sh\n{touch}echo {version}\n".encode()


def venv_run(freeze, minor="3.12"):
    """`run` for the profile: the venv's interpreter answers as a venv with
    this freeze would (None: no pip); everything else runs for real."""
    def run(argv):
        if argv[0].endswith("/venv/bin/python"):
            if "-c" in argv:
                return 0, minor + "\n", ""
            if freeze is None:
                return 1, "", "/x/venv/bin/python: No module named pip\nNo module named pip"
            return 0, freeze, ""
        return dtc._run(argv)
    return run


def record_hash(data: bytes) -> str:
    return "sha256=" + base64.urlsafe_b64encode(hashlib.sha256(data).digest()).rstrip(b"=").decode()


SITE = "lib/python3.12/site-packages"
VENV_FILES = {f"{SITE}/foo/__init__.py": b"x = 1\n", f"{SITE}/foo-1.0.dist-info/METADATA": b"Name: foo\n",
              "bin/foo": b"#!/opt/blfx-docs/venv/bin/python\nimport foo\n"}


def make_venv(venv: str, files=None) -> None:
    """A venv as the install leaves it, with one package foo: pyvenv.cfg,
    the interpreter links, foo's RECORD (its files, a console script, a
    compiled .pyc listed without a hash) and the completion marker."""
    files = dict(VENV_FILES if files is None else files)
    for d in ("bin", f"{SITE}/foo/__pycache__", f"{SITE}/foo-1.0.dist-info", "include/python3.12"):
        os.makedirs(os.path.join(venv, d), exist_ok=True)
    Path(venv, "pyvenv.cfg").write_bytes(dtc.pyvenv_cfg(venv))
    for rel, target in dtc.VENV_LINKS.items():
        os.symlink(target, os.path.join(venv, rel))
    pyc = f"{SITE}/foo/__pycache__/__init__.cpython-312.pyc"
    files[pyc] = b"\x00pyc"
    rows = [f"{os.path.relpath(rel, SITE)},{record_hash(data)},{len(data)}" for rel, data in files.items()
            if rel != pyc]
    rows += ["foo/__pycache__/__init__.cpython-312.pyc,,", "foo-1.0.dist-info/RECORD,,"]
    files[f"{SITE}/foo-1.0.dist-info/RECORD"] = ("\n".join(rows) + "\n").encode()
    for rel, data in files.items():
        Path(venv, rel).write_bytes(data)
        os.chmod(os.path.join(venv, rel), 0o755 if rel.startswith("bin/") else 0o644)
    Path(venv, dtc.VENV_MARKER).write_bytes(dtc.VENV_MARKER_TEXT)
    os.chmod(os.path.join(venv, dtc.VENV_MARKER), 0o644)
    for dp, dns, _ in os.walk(venv):
        for dn in dns:
            if not os.path.islink(os.path.join(dp, dn)):
                os.chmod(os.path.join(dp, dn), 0o755)
    os.chmod(venv, 0o755)
FREEZE = "click==8.5.1\npip==26.3.1\nzensical==0.1.6\n"
REQUIREMENTS = b"".join(f"{ln} --hash=sha256:{H}\n".encode() for ln in FREEZE.split())


class DocsTree(unittest.TestCase):
    """The doxygen tree against its lock, on a tree the test makes (owner =
    the test's own uid and gid), and the whole docs profile around it."""

    LLVM = "usr/lib/llvm-18/lib/libLLVM.so.1"
    LLVM_LINK = "usr/lib/x86_64-linux-gnu/libLLVM.so.18.1"
    FMT = "usr/lib/x86_64-linux-gnu/libfmt.so.9.1.0"
    FMT_LINK = "usr/lib/x86_64-linux-gnu/libfmt.so.9"

    def setUp(self):
        needs_posix(self)
        self.tmp = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, self.tmp)
        # Nested so that ../../../../etc/x from the library directory lands
        # in the test's own directory, outside the tree.
        self.base = os.path.join(self.tmp, "a", "opt", "blfx-docs")
        self.tree = os.path.join(self.base, "doxygen-1.9.8")
        os.makedirs(self.tree)
        for d in (os.path.join(self.tmp, "a"), os.path.dirname(self.base), self.base, self.tree):
            os.chmod(d, 0o755)
        self.owner = (os.getuid(), os.getgid())
        self.marker = os.path.join(self.tmp, "version-ran")
        self.files = {"doxygen": WRAPPER, "usr/bin/doxygen": doxygen_stub("1.9.8", self.marker),
                      self.LLVM: b"\x7fELF llvm " * 64, self.FMT: b"\x7fELF fmt " * 16}
        self.links = {self.LLVM_LINK: "../llvm-18/lib/libLLVM.so.1", self.FMT_LINK: "libfmt.so.9.1.0"}
        for rel, data in self.files.items():
            self.put(rel, data)
        for rel, target in self.links.items():
            os.symlink(target, self.path(rel))

    def path(self, rel: str) -> str:
        return os.path.join(self.tree, rel)

    def put(self, rel: str, data: bytes, mode: int = 0o755) -> None:
        p = self.path(rel)
        d = os.path.dirname(p)
        while not os.path.isdir(d):
            os.makedirs(d)
        for up in Path(p).parents:
            if str(up) == self.tree:
                break
            os.chmod(up, 0o755)
        Path(p).write_bytes(data)
        os.chmod(p, mode)

    def lock(self, files=None, links=None) -> bytes:
        files = dict(self.files if files is None else files)
        links = dict(self.links if links is None else links)
        out = ["# pinned 2026-12-10", "dir doxygen-1.9.8",
               f"deb pool/universe/d/doxygen/doxygen_1.9.8+ds-2ubuntu0.1_amd64.deb 5199976 {H}"]
        out += [f"file {rel} {sha(data)}" for rel, data in sorted(files.items())]
        out += [f"link {rel} {t}" for rel, t in sorted(links.items())]
        return ("\n".join(out) + "\n").encode()

    def tree_errors(self, lock=None, wrapper=WRAPPER, owner=None):
        return dtc.check_doxygen_tree(dtc.parse_doxygen_lock(lock or self.lock()), wrapper, self.base,
                                     owner or self.owner)

    # The tree rules.

    def test_clean_tree_passes_with_its_0777_symlinks(self):
        for rel in self.links:
            self.assertEqual(stat.S_IMODE(os.lstat(self.path(rel)).st_mode), 0o777)
        self.assertEqual(self.tree_errors(), [])

    def test_flipped_byte_in_a_library(self):
        # Neither --version nor the binary's sha256 reads the library's bytes.
        data = bytearray(self.files[self.LLVM])
        data[10] ^= 1
        Path(self.path(self.LLVM)).write_bytes(bytes(data))
        self.assertEqual(self.tree_errors(), [f"{self.path(self.LLVM)}: sha256 differs from the lock"])

    def test_extra_library(self):
        self.put("usr/lib/x86_64-linux-gnu/libfoo.so", b"foo", 0o644)
        self.assertEqual(self.tree_errors(),
                         [f"{self.path('usr/lib/x86_64-linux-gnu/libfoo.so')}: a file the lock does not list"])

    def test_extra_symlink(self):
        os.symlink("libfmt.so.9.1.0", self.path("usr/lib/x86_64-linux-gnu/libfmt.so"))
        self.assertEqual(self.tree_errors(),
                         [f"{self.path('usr/lib/x86_64-linux-gnu/libfmt.so')}: a symlink the lock does not list"])

    def test_missing_library(self):
        os.unlink(self.path(self.FMT))
        self.assertEqual(self.tree_errors(), [
            f"{self.path(self.FMT_LINK)}: symlink resolves to nothing (libfmt.so.9.1.0)",
            f"{self.tree}/{self.FMT}: missing (the lock lists it)"])

    def test_symlink_retargeted_to_an_absolute_path(self):
        outside = os.path.join(self.tmp, "libLLVM.so.1")  # byte-identical copy outside the tree
        Path(outside).write_bytes(self.files[self.LLVM])
        os.unlink(self.path(self.LLVM_LINK))
        os.symlink(outside, self.path(self.LLVM_LINK))
        p = self.path(self.LLVM_LINK)
        self.assertEqual(self.tree_errors(), [
            f"{p}: symlink to {outside}, the lock says ../llvm-18/lib/libLLVM.so.1",
            f"{p}: symlink to an absolute path ({outside})"])
        # The lock updated to match: the absolute-target rule alone.
        self.assertEqual(self.tree_errors(self.lock(links={**self.links, self.LLVM_LINK: outside})),
                         [f"{p}: symlink to an absolute path ({outside})"])

    def test_symlink_escaping_the_tree(self):
        escape = os.path.join(self.base, "etc", "x")
        os.makedirs(os.path.dirname(escape))
        Path(escape).write_bytes(self.files[self.LLVM])
        os.unlink(self.path(self.LLVM_LINK))
        os.symlink("../../../../etc/x", self.path(self.LLVM_LINK))
        self.assertTrue(os.path.samefile(self.path(self.LLVM_LINK), escape))
        p = self.path(self.LLVM_LINK)
        self.assertEqual(self.tree_errors(), [
            f"{p}: symlink to ../../../../etc/x, the lock says ../llvm-18/lib/libLLVM.so.1",
            f"{p}: symlink resolves outside the tree (../../../../etc/x)"])
        self.assertEqual(self.tree_errors(self.lock(links={**self.links, self.LLVM_LINK: "../../../../etc/x"})),
                         [f"{p}: symlink resolves outside the tree (../../../../etc/x)"])

    def test_group_writable_directory(self):
        d = self.path("usr/lib")
        os.chmod(d, 0o775)
        self.assertEqual(self.tree_errors(), [f"{d}: group or other writable (mode 0775)"])

    def test_other_writable_parent(self):
        os.chmod(self.base, 0o757)
        self.assertEqual(self.tree_errors(), [f"{self.base}: group or other writable (mode 0757)"])

    def test_setuid_bit(self):
        p = self.path("usr/bin/doxygen")
        os.chmod(p, 0o4755)
        if not os.stat(p).st_mode & stat.S_ISUID:
            self.skipTest("this file system drops the setuid bit")
        self.assertEqual(self.tree_errors(), [f"{p}: setuid or setgid bit (mode 4755)"])

    def test_wrapper_changed_by_one_byte(self):
        changed = WRAPPER.replace(b"exec", b"exe ")
        Path(self.path("doxygen")).write_bytes(changed)
        self.assertEqual(self.tree_errors(), [f"{self.path('doxygen')}: sha256 differs from the lock"])
        # The lock updated to the changed wrapper: the tracked wrapper's rule alone.
        self.assertEqual(self.tree_errors(self.lock(files={**self.files, "doxygen": changed})),
                         [f"docs-doxygen.lock: the sha256 of doxygen is not that of docs-doxygen-wrapper.sh "
                          f"({sha(WRAPPER)})"])

    def test_wrong_owner(self):
        uid, gid = self.owner
        errors = self.tree_errors(owner=(uid + 1, gid))
        n_entries = 1 + 2 + len(self.files) + len(self.links) + 6   # tree, 2 parents, entries, 6 dirs
        self.assertEqual(len(errors), n_entries, errors)
        for e in errors:
            self.assertIn(f": owned by {uid}:{gid}, not {uid + 1}:{gid}", e)

    def test_directory_holding_nothing_listed(self):
        os.makedirs(self.path("usr/share/empty"), mode=0o755)
        self.assertEqual(self.tree_errors(), [
            f"{self.tree}/usr/share: a directory that holds nothing the lock lists",
            f"{self.tree}/usr/share/empty: a directory that holds nothing the lock lists"])

    def test_fifo(self):
        os.mkfifo(self.path("usr/bin/fifo"), 0o644)
        self.assertEqual(self.tree_errors(),
                         [f"{self.path('usr/bin/fifo')}: neither a regular file, a directory nor a symlink"])

    def test_not_installed(self):
        shutil.rmtree(self.tree)
        self.assertEqual(self.tree_errors(), [f"{self.tree}: missing"])

    # The whole profile, with a venv stub, gh and unshare.

    def profile(self, freeze=FREEZE, minor="3.12", unshare_rc=0, gh="gh version 2.45.0 (2024-03-04)",
                git="/usr/bin/git", lock=None, requirements=REQUIREMENTS, present=None):
        ci = os.path.join(self.tmp, "ci")
        os.makedirs(ci, exist_ok=True)
        Path(ci, "docs-doxygen.lock").write_bytes(lock or self.lock())
        Path(ci, "docs-doxygen-wrapper.sh").write_bytes(WRAPPER)
        Path(ci, "docs-requirements.txt").write_bytes(requirements)
        venv = os.path.join(self.base, "venv")
        if not os.path.isdir(venv):
            make_venv(venv)
        unshare = os.path.join(self.tmp, "unshare")
        # The sandbox probe: unshare with a network namespace, running true.
        Path(unshare).write_text("#!/bin/sh\ncase \" $* \" in *\" --net \"*\" /usr/bin/true \") ;; *) exit 9 ;; esac\n"
                                 f"exit {unshare_rc}\n")
        os.chmod(unshare, 0o755)
        gh_path = os.path.join(self.tmp, "gh")
        Path(gh_path).write_bytes(b"")
        return ct.check_docs(base=self.base, owner=self.owner, ci_dir=ci, unshare=unshare, gh=gh_path,
                             which=lambda tool: git if tool == "git" else None,
                             version_of=lambda path: gh, run=venv_run(freeze, minor),
                             **({} if present is None else {"present": present}))

    def test_profile_passes(self):
        lines, errors = self.profile()
        self.assertEqual(errors, [])
        self.assertIn(f"doxygen: {self.tree}/doxygen (1.9.8, tree as locked)", lines)
        self.assertIn("venv: 3 packages, exactly docs-requirements.txt, files as their RECORDs", lines)
        self.assertTrue(os.path.exists(self.marker))

    def test_profile_refuses_formula_and_graph_tools(self):
        # doxygen starts latex, dvips and gs by name for a formula, and dot for
        # a graph: a runner that has any of them fails closed.
        for tool in ("/usr/bin/latex", "/bin/dvips", "/usr/bin/gs", "/usr/bin/dot"):
            with self.subTest(tool):
                _, errors = self.profile(present=lambda p, tool=tool: p == tool)
                self.assertTrue(any(tool in e for e in errors), errors)
        self.assertEqual(self.profile(present=lambda p: False)[1], [])

    def test_version_check_fails_alone(self):
        # A doxygen that prints 1.9.7, the lock updated to match it.
        self.files["usr/bin/doxygen"] = doxygen_stub("1.9.7")
        self.put("usr/bin/doxygen", self.files["usr/bin/doxygen"])
        self.assertEqual(self.tree_errors(), [])
        _, errors = self.profile()
        self.assertEqual(errors, [f"{self.tree}/doxygen --version printed '1.9.7', not 1.9.8"])

    def test_version_never_runs_on_a_tree_that_differs(self):
        self.put("usr/lib/x86_64-linux-gnu/libfoo.so", b"foo", 0o644)
        _, errors = self.profile()
        self.assertEqual(errors, [
            f"{self.path('usr/lib/x86_64-linux-gnu/libfoo.so')}: a file the lock does not list",
            f"{self.tree}/doxygen --version: not run on a tree that differs from the lock"])
        self.assertFalse(os.path.exists(self.marker))

    def test_venv_package_at_another_version(self):
        _, errors = self.profile(freeze=FREEZE.replace("zensical==0.1.6", "zensical==0.1.7"))
        self.assertEqual(errors, ["venv: zensical 0.1.7 is installed, docs-requirements.txt pins 0.1.6"])

    def test_venv_extra_package(self):
        _, errors = self.profile(freeze=FREEZE + "six==1.17.0\n")
        self.assertEqual(errors, ["venv: six==1.17.0 is installed but not in docs-requirements.txt"])

    def test_venv_missing_package(self):
        _, errors = self.profile(freeze=FREEZE.replace("click==8.5.1\n", ""))
        self.assertEqual(errors, ["venv: click==8.5.1 is not installed"])

    def test_venv_without_pip(self):
        _, errors = self.profile(freeze=None)
        py = f"{self.base}/venv/bin/python"
        self.assertEqual(errors, [f"{py} -I -B -m pip --isolated --disable-pip-version-check --no-input freeze --all: "
                                  f"exit 1 No module named pip"])

    def test_venv_freeze_line_not_a_pin(self):
        _, errors = self.profile(freeze=FREEZE + "-e git+https://example.invalid/x#egg=x\n")
        self.assertEqual(len(errors), 1, errors)
        self.assertIn("a line that is not name==version", errors[0])

    def test_venv_on_another_python(self):
        _, errors = self.profile(minor="3.11")
        self.assertEqual(errors, [f"{self.base}/venv/bin/python: Python 3.11, not 3.12"])

    def test_unshare_probe_failing(self):
        _, errors = self.profile(unshare_rc=1)
        self.assertEqual(errors, [f"{self.tmp}/unshare: the docs sandbox failed: exit 1"])

    def test_gh_floor(self):
        for ver, ok in (("gh version 2.45.0 (2024-03-04)", True), ("gh version 2.106.1 (2026-12-04)", True),
                        ("gh version 2.44.9 (2024-01-01)", False), ("gh: odd", False)):
            with self.subTest(ver=ver):
                _, errors = self.profile(gh=ver)
                self.assertEqual(errors == [], ok, errors)
        _, errors = self.profile(gh="gh version 2.44.0 (x)")
        self.assertEqual(errors, [f"gh 2.44.0 at {self.tmp}/gh is older than 2.45.0 (the docs profile's floor)"])

    def test_git_missing(self):
        _, errors = self.profile(git=None)
        self.assertEqual(errors, ["git not found on PATH"])

    def test_bad_inputs_fail_before_anything_runs(self):
        lines, errors = self.profile(lock=self.lock().replace(b"\n", b"\r\n"))
        self.assertEqual((lines, errors), ([], ["docs inputs: docs-doxygen.lock holds a carriage return"]))
        self.assertFalse(os.path.exists(self.marker))


class DocsVenv(unittest.TestCase):
    """The venv's files against venv's own layout and the RECORDs."""

    def setUp(self):
        needs_posix(self)
        self.tmp = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, self.tmp)
        self.venv = os.path.join(self.tmp, "venv")
        make_venv(self.venv)
        self.owner = (os.getuid(), os.getgid())
        self.site = os.path.join(self.venv, SITE)

    def errors(self, marker=True):
        return dtc.check_venv_tree(self.venv, self.owner, marker)

    def test_clean_venv_passes(self):
        self.assertEqual(self.errors(), [])

    def test_dropped_in_pth(self):
        Path(self.site, "evil.pth").write_bytes(b"import os\n")
        self.assertEqual(self.errors(), [f"{self.site}/evil.pth: a file no RECORD lists"])

    def test_dropped_in_sitecustomize(self):
        Path(self.site, "sitecustomize.py").write_bytes(b"import os\n")
        self.assertEqual(self.errors(), [f"{self.site}/sitecustomize.py: a file no RECORD lists"])

    def test_unlisted_non_pyc_in_pycache(self):
        Path(self.site, "foo", "__pycache__", "x.py").write_bytes(b"")
        os.chmod(os.path.join(self.site, "foo", "__pycache__", "x.py"), 0o644)
        self.assertEqual(self.errors(), [f"{self.site}/foo/__pycache__/x.py: a file no RECORD lists"])

    def test_unlisted_pyc_is_allowed(self):
        p = os.path.join(self.site, "foo", "__pycache__", "y.cpython-312.pyc")
        Path(p).write_bytes(b"\x00")
        os.chmod(p, 0o644)
        self.assertEqual(self.errors(), [])

    def test_module_edited(self):
        Path(self.site, "foo", "__init__.py").write_bytes(b"x = 2\n")
        self.assertEqual(self.errors(), [f"{self.site}/foo/__init__.py: sha256 or size differs from its RECORD"])

    def test_listed_file_missing(self):
        os.unlink(os.path.join(self.venv, "bin", "foo"))
        self.assertEqual(self.errors(), [f"{self.venv}/bin/foo: missing (a RECORD lists it)"])

    def test_group_writable_file(self):
        p = os.path.join(self.site, "foo", "__init__.py")
        os.chmod(p, 0o664)
        self.assertEqual(self.errors(), [f"{p}: group or other writable (mode 0664)"])

    def test_retargeted_interpreter(self):
        p = os.path.join(self.venv, "bin", "python3")
        os.unlink(p)
        os.symlink("/tmp/python3", p)
        self.assertEqual(self.errors(), [f"{p}: symlink to /tmp/python3, not one venv makes"])

    def test_extra_symlink(self):
        os.symlink("foo", os.path.join(self.site, "bar"))
        self.assertEqual(self.errors(), [f"{self.site}/bar: symlink to foo, not one venv makes"])

    def test_missing_interpreter_link(self):
        os.unlink(os.path.join(self.venv, "lib64"))
        self.assertEqual(self.errors(), [f"{self.venv}/lib64: missing (venv makes it)"])

    def test_missing_marker(self):
        os.unlink(os.path.join(self.venv, dtc.VENV_MARKER))
        self.assertEqual(self.errors(), [f"{self.venv}/{dtc.VENV_MARKER}: missing (the install did not finish)"])
        self.assertEqual(self.errors(marker=False), [])

    def test_marker_wrong_text_or_mode(self):
        p = os.path.join(self.venv, dtc.VENV_MARKER)
        os.chmod(p, 0o444)
        self.assertEqual(self.errors(), [f"{p}: not the completion marker the install writes"])
        os.chmod(p, 0o644)
        Path(p).write_bytes(b"done\n")
        self.assertEqual(self.errors(), [f"{p}: not the completion marker the install writes"])

    def test_pyvenv_cfg_changed(self):
        p = os.path.join(self.venv, "pyvenv.cfg")
        Path(p).write_bytes(dtc.pyvenv_cfg(self.venv).replace(b"false", b"true"))
        self.assertEqual(self.errors(), [f"{p}: not as venv writes it"])

    def test_record_outside_the_venv(self):
        rec = os.path.join(self.site, "foo-1.0.dist-info", "RECORD")
        with open(rec, "ab") as fh:
            fh.write(b"../../../../x," + record_hash(b"").encode() + b",0\n")
        self.assertEqual(self.errors(), [f"{rec}: a path outside the venv: ../../../../x"])

    def test_record_row_without_hash(self):
        rec = os.path.join(self.site, "foo-1.0.dist-info", "RECORD")
        with open(rec, "ab") as fh:
            fh.write(b"foo/other.py,,\n")
        self.assertEqual(self.errors()[0], f"{rec}: a row without a sha256 and size: ['foo/other.py', '', '']")

    def test_wrong_owner(self):
        uid, gid = self.owner
        errors = dtc.check_venv_tree(self.venv, (uid + 1, gid))
        self.assertTrue(errors)
        for e in errors:
            self.assertIn(f"not {uid + 1}:{gid}", e)


def tar_bytes(members) -> bytes:
    """A data archive like `dpkg-deb --fsys-tarfile` prints: (name, kind,
    link target) with kind f, d, l, h (hard link) or c (character device)."""
    buf = io.BytesIO()
    with tarfile.open(fileobj=buf, mode="w", format=tarfile.GNU_FORMAT) as tf:
        for name, kind, target in members:
            ti = tarfile.TarInfo(name)
            ti.type = {"f": tarfile.REGTYPE, "d": tarfile.DIRTYPE, "l": tarfile.SYMTYPE, "h": tarfile.LNKTYPE,
                       "c": tarfile.CHRTYPE}[kind]
            ti.linkname = target
            tf.addfile(ti, io.BytesIO(b"") if kind == "f" else None)
    return buf.getvalue()


CLEAN_DEB = [(".", "d", ""), ("./usr/", "d", ""), ("./usr/lib/", "d", ""), ("./usr/lib/libx.so.1", "f", ""),
             ("./usr/lib/libx.so", "l", "libx.so.1")]


class DocsDebs(unittest.TestCase):
    """The .debs' data archives, before dpkg-deb -x writes anything."""

    def errors(self, *archives):
        with tempfile.TemporaryDirectory() as d:
            paths = []
            for i, members in enumerate(archives):
                p = os.path.join(d, f"{i}.tar")
                Path(p).write_bytes(tar_bytes(members))
                paths.append(p)
            return [e.replace(d + os.sep, "") for e in dtc.check_deb_tars(paths)]

    def test_clean_archives_pass(self):
        self.assertEqual(self.errors(CLEAN_DEB, [(".", "d", ""), ("./usr/", "d", ""), ("./usr/bin/x", "f", "")]),
                         [])

    def test_absolute_member(self):
        self.assertEqual(self.errors(CLEAN_DEB + [("/etc/x", "f", "")]),
                         ["0.tar: member '/etc/x' is not ./<path> without . or .. components"])

    def test_dotdot_member(self):
        self.assertEqual(self.errors(CLEAN_DEB + [("./usr/../../etc/x", "f", "")]),
                         ["0.tar: member './usr/../../etc/x' is not ./<path> without . or .. components"])

    def test_member_under_a_symlink_of_another_archive(self):
        self.assertEqual(self.errors(CLEAN_DEB + [("./usr/share", "l", "/etc")],
                                     [("./usr/share/", "d", ""), ("./usr/share/x", "f", "")]),
                         ["./usr/share/x: lies under ./usr/share, which an archive makes a symlink",
                          "1.tar: member './usr/share' is a dir here and a link in another archive"][::-1])

    def test_member_under_a_symlink_of_the_same_archive(self):
        self.assertEqual(self.errors(CLEAN_DEB + [("./usr/lib/libx.so/evil", "f", "")]),
                         ["./usr/lib/libx.so/evil: lies under ./usr/lib/libx.so, which an archive makes a symlink"])

    def test_hard_link_and_device(self):
        self.assertEqual(self.errors(CLEAN_DEB + [("./usr/lib/h", "h", "./usr/lib/libx.so.1"),
                                                  ("./usr/lib/c", "c", "")]),
                         ["0.tar: member './usr/lib/h' is neither a file, a directory nor a symlink",
                          "0.tar: member './usr/lib/c' is neither a file, a directory nor a symlink"])


class DocsCheckCli(unittest.TestCase):
    """docs_tools_check.py run as the install script runs it."""

    CHECK = Path(__file__).resolve().parents[1] / "docs_tools_check.py"

    def run_check(self, *args):
        return subprocess.run([sys.executable, "-I", "-B", str(self.CHECK), *args], capture_output=True, text=True,
                              stdin=subprocess.DEVNULL)

    def test_usage(self):
        for args in ((), ("nope",), ("venv", "a", "b", "--maybe"), ("tree", "a")):
            with self.subTest(args=args):
                self.assertEqual(self.run_check(*args).returncode, 2)

    def test_parse_prints_the_plan(self):
        with tempfile.TemporaryDirectory() as d:
            wrapper = Path(d, "w")
            wrapper.write_bytes(WRAPPER)
            Path(d, "l").write_bytes(GOOD_LOCK.replace(b"file doxygen " + H.encode(),
                                                       b"file doxygen " + sha(WRAPPER).encode()))
            Path(d, "r").write_bytes(GOOD_REQUIREMENTS)
            p = self.run_check("parse", str(Path(d, "l")), str(Path(d, "r")), str(wrapper))
            self.assertEqual((p.returncode, p.stdout), (0, "dir doxygen-1.9.8\n"
                             f"deb pool/universe/d/doxygen/doxygen_1.9.8+ds-2ubuntu0.1_amd64.deb 5199976 {H}\n"
                             f"pip 26.3.1 {H}\n"), p.stderr)
            wrapper.write_bytes(WRAPPER + b"#\n")
            p = self.run_check("parse", str(Path(d, "l")), str(Path(d, "r")), str(wrapper))
            self.assertEqual(p.returncode, 1)
            self.assertIn("the lock's sha256 of doxygen is not the wrapper's", p.stderr)


def gz64(data: bytes) -> str:
    return base64.b64encode(gzip.compress(data, mtime=0)).decode()


class DocsInstallScript(unittest.TestCase):
    """ci/docs_tools_install.sh's input decoding, as an unprivileged user
    (its install mode is rehearsed as root outside the tests)."""

    SCRIPT = Path(__file__).resolve().parents[1] / "docs_tools_install.sh"

    def setUp(self):
        needs_posix(self)

    def run_script(self, *args):
        return subprocess.run(["/bin/sh", str(self.SCRIPT), *args], capture_output=True, text=True,
                              stdin=subprocess.DEVNULL)

    def test_hashes_are_of_the_decompressed_bytes(self):
        inputs = [GOOD_LOCK, WRAPPER, b"x" * 70000]
        p = self.run_script("hashes", *map(gz64, inputs))
        self.assertEqual((p.returncode, p.stdout), (0, "".join(sha(d) + "\n" for d in inputs)), p.stderr)

    def test_refused_inputs(self):
        cases = {"not base64": "a b", "does not decode as base64": "QUJD=",
                 "does not decompress": base64.b64encode(b"not gzip").decode(),
                 "1048576 bytes or more": gz64(b"\0" * 1048576),
                 "over 1048576 bytes": gz64(b"\0" * 4 * 1048576)}
        for want, arg in cases.items():
            with self.subTest(want=want):
                p = self.run_script("hashes", gz64(b"ok\n"), arg)
                self.assertEqual(p.returncode, 1, p.stdout + p.stderr)
                self.assertIn(want, p.stderr)

    def test_clean_environment(self):
        # The script re-executes itself under env -i with a fixed PATH: a
        # planted sha256sum first on the caller's PATH is never run.
        with tempfile.TemporaryDirectory() as d:
            Path(d, "sha256sum").write_text("#!/bin/sh\necho planted\n")
            os.chmod(os.path.join(d, "sha256sum"), 0o755)
            p = subprocess.run(["/bin/sh", str(self.SCRIPT), "hashes", gz64(b"x\n")], capture_output=True,
                               text=True, stdin=subprocess.DEVNULL,
                               env={**os.environ, "PATH": d + os.pathsep + os.environ.get("PATH", "")})
        self.assertEqual((p.returncode, p.stdout), (0, sha(b"x\n") + "\n"), p.stderr)

    def test_install_needs_root_and_its_arguments(self):
        if os.getuid() == 0:
            self.skipTest("runs as root")
        p = self.run_script("install", *["QUJD"] * 4, *[H] * 4)
        self.assertEqual((p.returncode, p.stderr), (1, "docs_tools_install: install runs as root\n"))
        p = self.run_script("install", "a")
        self.assertEqual(p.returncode, 1)
        self.assertIn("usage: install", p.stderr)


class DocsInstalled(unittest.TestCase):
    """The docs profile on the real /opt/blfx-docs: skipped where it is not
    installed (a developer machine), a failure when GITHUB_ACTIONS=true."""

    def test_docs_profile_passes(self):
        if not os.path.isdir(dtc.DOCS_BASE):
            if IN_CI:
                self.fail(f"{dtc.DOCS_BASE} is not installed on this runner")
            self.skipTest(f"{dtc.DOCS_BASE} is not installed here")
        p = subprocess.run([sys.executable, "-I", str(SCRIPT), "docs"], capture_output=True, text=True,
                           stdin=subprocess.DEVNULL, cwd=tempfile.gettempdir())
        self.assertEqual(p.returncode, 0, p.stdout + p.stderr)

    def test_docs_profile_fails_closed_without_the_install(self):
        if os.path.isdir(dtc.DOCS_BASE):
            self.skipTest(f"{dtc.DOCS_BASE} is installed here")
        p = subprocess.run([sys.executable, "-I", str(SCRIPT), "docs"], capture_output=True, text=True,
                           stdin=subprocess.DEVNULL, cwd=tempfile.gettempdir())
        self.assertEqual(p.returncode, 1, p.stdout + p.stderr)
        self.assertIn("::error::", p.stdout)
        # The tracked inputs parse (LF, as .gitattributes checks them out).
        self.assertNotIn("docs inputs:", p.stdout)


if __name__ == "__main__":
    unittest.main()
