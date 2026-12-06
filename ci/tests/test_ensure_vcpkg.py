"""Tests for ci/ensure_vcpkg.py against a local git repository standing in
for vcpkg (fake bootstrap scripts that create the vcpkg executable and count
their runs). No network."""

import contextlib
import io
import os
import shutil
import stat
import subprocess
import sys
import tempfile
import time
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import ensure_vcpkg as ev  # noqa: E402

SCRIPT = Path(__file__).resolve().parents[1] / "ensure_vcpkg.py"
EXE = "vcpkg.exe" if os.name == "nt" else "vcpkg"

BOOTSTRAP_SH = """#!/bin/sh
echo x >> "$FAKE_COUNTER"
if [ -n "$FAKE_BOOTSTRAP_FAIL" ]; then exit 1; fi
: > vcpkg
"""
BOOTSTRAP_BAT = (
    "@echo off\r\n"
    "echo x>>\"%FAKE_COUNTER%\"\r\n"
    "if defined FAKE_BOOTSTRAP_FAIL exit /b 1\r\n"
    "type nul > vcpkg.exe\r\n"
)


def _git(*args, cwd=None):
    env = ev._git_env()
    subprocess.run(["git", "-c", "user.name=t", "-c", "user.email=t@example.invalid",
                    "-c", "commit.gpgsign=false", "-c", "core.autocrlf=false", *args],
                   cwd=cwd, env=env, check=True, stdin=subprocess.DEVNULL,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def _rev(path, ref="HEAD"):
    return subprocess.run(["git", "-C", str(path), "rev-parse", ref], env=ev._git_env(),
                          capture_output=True, text=True, check=True).stdout.strip()


class EnsureVcpkgTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.fixture = Path(tempfile.mkdtemp(prefix="bxv-fix-"))
        work = cls.fixture / "work"
        (work / "scripts" / "buildsystems").mkdir(parents=True)
        (work / ".gitattributes").write_bytes(b"* -text\n")
        (work / "bootstrap-vcpkg.sh").write_bytes(BOOTSTRAP_SH.encode())
        (work / "bootstrap-vcpkg.bat").write_bytes(BOOTSTRAP_BAT.encode())
        (work / "scripts" / "buildsystems" / "vcpkg.cmake").write_bytes(b"# toolchain\n")
        (work / ".gitignore").write_bytes(b"/vcpkg\n/vcpkg.exe\n")
        (work / "ports.txt").write_bytes(b"one\n")
        _git("init", "-q", str(work))
        _git("add", ".", cwd=work)
        _git("commit", "-q", "-m", "a", cwd=work)
        cls.pin = _rev(work)
        (work / "ports.txt").write_bytes(b"two\n")
        _git("commit", "-q", "-am", "b", cwd=work)
        cls.other = _rev(work)
        cls.repo = cls.fixture / "vcpkg.git"
        _git("clone", "-q", "--bare", str(work), str(cls.repo))

    @classmethod
    def tearDownClass(cls):
        ev.force_rmtree(cls.fixture)

    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp(prefix="bxv-"))
        self.cache = self.tmp / "cache"
        self.counter = self.tmp / "counter.txt"
        self.out = self.tmp / "gh_output.txt"
        self.manifest = self.write_manifest(self.pin)
        env = {"BLFX_CI_CACHE": str(self.cache), "FAKE_COUNTER": str(self.counter),
               "GITHUB_OUTPUT": str(self.out)}
        self.env = mock.patch.dict(os.environ, env)
        self.env.start()
        for k in ("GITHUB_EVENT_NAME", "GITHUB_REF", "GITHUB_ACTIONS"):
            os.environ.pop(k, None)
        os.environ.pop("FAKE_BOOTSTRAP_FAIL", None)
        ev.HOOKS["before_rename"] = None
        ev.HOOKS["on_recheck"] = None

    def tearDown(self):
        self.env.stop()
        ev.HOOKS["before_rename"] = None
        ev.HOOKS["on_recheck"] = None
        ev.force_rmtree(self.tmp)

    # helpers
    def write_manifest(self, pin):
        m = self.tmp / f"vcpkg-{abs(hash(pin))}.json"
        m.write_text('{"name": "x", "builtin-baseline": "%s"}\n' % pin, encoding="utf-8")
        return m

    def run_main(self, manifest=None):
        with contextlib.redirect_stdout(io.StringIO()):
            return ev.main(["--manifest", str(manifest or self.manifest), "--repo-url", str(self.repo)])

    @property
    def root(self):
        return self.cache / "blfx-vcpkg" / self.pin[:12]

    def count(self):
        return len(self.counter.read_text().split()) if self.counter.exists() else 0

    def outputs(self):
        lines = self.out.read_text(encoding="utf-8").splitlines()
        return dict(line.split("=", 1) for line in lines[-5:])

    def leftovers(self):
        return [p.name for p in (self.cache / "blfx-vcpkg").iterdir() if p.name.startswith(".tmp-")]

    # cases
    def test_missing_is_provisioned_at_the_pin(self):
        self.assertEqual(self.run_main(), 0)
        self.assertEqual(_rev(self.root), self.pin)
        self.assertTrue((self.root / EXE).is_file())
        self.assertEqual(self.count(), 1)
        out = self.outputs()
        self.assertEqual(out["provisioned"], "true")
        self.assertEqual(out["root"], self.root.as_posix())
        self.assertEqual(out["toolchain"], (self.root / "scripts/buildsystems/vcpkg.cmake").as_posix())
        self.assertEqual(out["binary_cache"], (self.cache / "blfx-vcpkg-bin").as_posix())
        self.assertTrue((self.cache / "blfx-vcpkg-bin").is_dir())
        self.assertEqual(out["binary_sources"], f"clear;files,{(self.cache / 'blfx-vcpkg-bin').as_posix()},read")

    def test_second_run_reuses(self):
        self.assertEqual(self.run_main(), 0)
        self.assertEqual(self.run_main(), 0)
        self.assertEqual(self.count(), 1)
        self.assertEqual(self.outputs()["provisioned"], "false")

    def test_moved_head_is_reprovisioned(self):
        self.assertEqual(self.run_main(), 0)
        _git("-C", str(self.root), "checkout", "-q", "--detach", self.other)
        self.assertEqual(self.run_main(), 0)
        self.assertEqual(_rev(self.root), self.pin)
        self.assertEqual(self.count(), 2)
        self.assertEqual(self.outputs()["provisioned"], "true")

    def test_edited_tracked_file_is_reprovisioned(self):
        self.assertEqual(self.run_main(), 0)
        (self.root / "ports.txt").write_bytes(b"tampered\n")
        self.assertEqual(self.run_main(), 0)
        self.assertEqual((self.root / "ports.txt").read_bytes(), b"one\n")
        self.assertEqual(self.count(), 2)

    def test_missing_executable_is_reprovisioned(self):
        self.assertEqual(self.run_main(), 0)
        (self.root / EXE).unlink()
        self.assertEqual(self.run_main(), 0)
        self.assertTrue((self.root / EXE).is_file())
        self.assertEqual(self.count(), 2)

    def test_plain_directory_inside_another_checkout_is_reprovisioned(self):
        # The cache root sits inside a git checkout at the pin, and the
        # target is a plain directory holding the executable: `rev-parse
        # HEAD` there answers for the outer checkout, so only the toplevel
        # test tells that the target is not a checkout of its own.
        _git("clone", "-q", str(self.repo), str(self.cache))
        _git("-C", str(self.cache), "checkout", "-q", "--detach", self.pin)
        self.root.mkdir(parents=True)
        (self.root / EXE).write_bytes(b"")
        self.assertEqual(ev.reuse_ok(self.root, self.pin), "not the top of its own git checkout")
        self.assertEqual(self.run_main(), 0)
        self.assertEqual(self.outputs()["provisioned"], "true")
        self.assertEqual(self.count(), 1)
        self.assertTrue((self.root / ".git").exists())
        self.assertEqual(_rev(self.root), self.pin)

    def test_failed_bootstrap_leaves_nothing(self):
        os.environ["FAKE_BOOTSTRAP_FAIL"] = "1"
        self.assertNotEqual(self.run_main(), 0)
        self.assertFalse(os.path.lexists(self.root))
        self.assertEqual(self.leftovers(), [])

    def test_pin_absent_from_repo(self):
        pin = "0123456789abcdef0123456789abcdef01234567"
        self.assertNotEqual(self.run_main(self.write_manifest(pin)), 0)
        self.assertFalse(os.path.lexists(self.cache / "blfx-vcpkg" / pin[:12]))
        self.assertEqual(self.leftovers(), [])

    def test_bad_baselines(self):
        for pin in ("abc", self.pin[:39], self.pin.upper(), self.pin + "0"):
            with self.subTest(pin=pin):
                self.assertNotEqual(self.run_main(self.write_manifest(pin)), 0)
        self.assertFalse((self.cache / "blfx-vcpkg").exists())

    def test_relative_cache_root(self):
        os.environ["BLFX_CI_CACHE"] = "relative/cache"
        cwd = os.getcwd()
        os.chdir(self.tmp)
        try:
            self.assertNotEqual(self.run_main(), 0)
            # refused before anything is created, not failed later
            self.assertFalse((self.tmp / "relative").exists())
        finally:
            os.chdir(cwd)

    def test_os_error_is_reported_not_raised(self):
        # A cache root that is a regular file: mkdir fails with an OSError,
        # which must come out as the script's error line and exit 1.
        blocker = self.tmp / "not-a-dir"
        blocker.write_bytes(b"x")
        os.environ["BLFX_CI_CACHE"] = str(blocker)
        err = io.StringIO()
        with contextlib.redirect_stderr(err):
            self.assertEqual(self.run_main(), 1)
        self.assertIn("ensure_vcpkg: error:", err.getvalue())

    def test_no_cache_root(self):
        os.environ.pop("BLFX_CI_CACHE")
        err = io.StringIO()
        with mock.patch.dict(os.environ, {"LOCALAPPDATA": "", "HOME": "", "XDG_CACHE_HOME": ""}), \
                contextlib.redirect_stderr(err):
            self.assertNotEqual(self.run_main(), 0)
        # Refused as "no cache root", not later as a relative path.
        self.assertIn("no cache root", err.getvalue())

    # In a CI job only the registration's own cache root is used.
    def test_ci_job_needs_its_own_cache_root(self):
        os.environ["GITHUB_ACTIONS"] = "true"
        for value in (None, ""):
            with self.subTest(value=value):
                if value is None:
                    os.environ.pop("BLFX_CI_CACHE", None)
                else:
                    os.environ["BLFX_CI_CACHE"] = value
                err = io.StringIO()
                with mock.patch.dict(os.environ, {"XDG_CACHE_HOME": str(self.tmp / "xdg"),
                                                  "LOCALAPPDATA": str(self.tmp / "xdg")}), \
                        contextlib.redirect_stderr(err):
                    self.assertEqual(self.run_main(), 1)
                self.assertIn("BLFX_CI_CACHE is unset or empty in a CI job", err.getvalue())
                self.assertFalse((self.tmp / "xdg").exists())
        os.environ["BLFX_CI_CACHE"] = str(self.cache)
        self.assertEqual(self.run_main(), 0)
        self.assertEqual(self.outputs()["root"], self.root.as_posix())

    def test_collision_with_a_usable_tree(self):
        def other_job(tmp, root):
            shutil.copytree(tmp, root, symlinks=True)
        ev.HOOKS["before_rename"] = other_job
        self.assertEqual(self.run_main(), 0)
        self.assertEqual(_rev(self.root), self.pin)
        self.assertEqual(self.leftovers(), [])
        self.assertEqual(self.outputs()["provisioned"], "false")

    def test_collision_with_an_unusable_tree(self):
        rechecks = []

        def other_job(tmp, root):
            shutil.copytree(tmp, root, symlinks=True)
            (root / EXE).unlink()
        ev.HOOKS["before_rename"] = other_job
        ev.HOOKS["on_recheck"] = lambda root: rechecks.append(root)
        err = self.tmp / "stderr.txt"
        with open(err, "w") as f, mock.patch.object(sys, "stderr", f):
            rc = self.run_main()
        self.assertNotEqual(rc, 0)
        self.assertEqual(len(rechecks), 1)
        self.assertIn(str(self.root), err.read_text())
        self.assertEqual(self.leftovers(), [])

    def test_empty_target_counts_as_missing(self):
        self.root.mkdir(parents=True)
        self.assertEqual(self.run_main(), 0)
        self.assertTrue((self.root / EXE).is_file())
        self.assertEqual(self.outputs()["provisioned"], "true")

    def test_empty_target_appearing_before_the_rename(self):
        # Linux's rename silently replaces an empty directory (this case
        # passes there either way); Windows would collide with it.
        ev.HOOKS["before_rename"] = lambda tmp, root: root.mkdir()
        self.assertEqual(self.run_main(), 0)
        self.assertTrue((self.root / EXE).is_file())
        self.assertEqual(self.outputs()["provisioned"], "true")

    @unittest.skipUnless(os.name == "nt", "Windows only: an open file blocks renaming its directory there")
    def test_rename_aside_blocked_by_open_file(self):
        self.assertEqual(self.run_main(), 0)
        (self.root / "ports.txt").write_bytes(b"tampered\n")
        with open(self.root / "ports.txt", "rb"):
            self.assertNotEqual(self.run_main(), 0)
            self.assertEqual(self.leftovers(), [])
            self.assertEqual(self.count(), 1)
            self.assertEqual([p for p in (self.cache / "blfx-vcpkg").iterdir() if p.name != self.root.name], [])

    @unittest.skipUnless(os.name == "nt", "Windows only: on Linux a read-only file in a writable directory is removable anyway")
    def test_force_rmtree_removes_read_only_files(self):
        d = self.tmp / "ro" / "sub"
        d.mkdir(parents=True)
        f = d / "pack.idx"
        f.write_bytes(b"x")
        os.chmod(f, stat.S_IREAD)
        ev.force_rmtree(self.tmp / "ro")
        self.assertFalse((self.tmp / "ro").exists())

    def test_old_temporary_tree_removed(self):
        base = self.cache / "blfx-vcpkg"
        old = base / ".tmp-x"
        young = base / ".tmp-y"
        old.mkdir(parents=True)
        young.mkdir()
        t = time.time() - 25 * 3600
        os.utime(old, (t, t))
        self.assertEqual(self.run_main(), 0)
        self.assertFalse(old.exists())
        self.assertTrue(young.exists())

    # Cleanup never leaves this script's own subtree: another repository's
    # runner may share the cache root.
    def _sibling(self):
        sib = self.cache / "fs-vcpkg"
        sib.mkdir(parents=True)
        return sib

    def test_sibling_old_temporary_survives(self):
        sib = self._sibling()
        old = sib / ".tmp-1-ab"
        old.mkdir()
        t = time.time() - 25 * 3600
        os.utime(old, (t, t))
        own = self.cache / "blfx-vcpkg" / ".tmp-2-cd"
        own.mkdir(parents=True)
        os.utime(own, (t, t))
        self.assertEqual(self.run_main(), 0)
        self.assertFalse(own.exists())   # its own old temporary is cleaned
        self.assertTrue(old.exists())

    def test_sibling_stale_tree_survives(self):
        sib = self._sibling()
        stale = sib / f"{self.pin[:12]}.stale-20261201T000000Z"
        stale.mkdir()
        own = self.cache / "blfx-vcpkg" / f"{self.pin[:12]}.stale-20261201T000000Z"
        own.mkdir(parents=True)
        self.assertEqual(self.run_main(), 0)
        self.assertFalse(own.exists())
        self.assertTrue(stale.exists())

    # An OSError from anywhere comes out as one error line.
    def test_injected_os_error_is_one_line(self):
        err = io.StringIO()
        with mock.patch.object(ev, "ensure", side_effect=OSError("disk\nfull")), \
                contextlib.redirect_stderr(err):
            rc = self.run_main()
        self.assertNotEqual(rc, 0)
        lines = err.getvalue().splitlines()
        self.assertEqual(len(lines), 1, lines)
        self.assertTrue(lines[0].startswith("ensure_vcpkg: "), lines)

    # The default cache root's directories carry this repository's name.
    def test_default_cache_root_linux(self):
        os.environ.pop("BLFX_CI_CACHE")
        xdg = self.tmp / "xdg"
        with mock.patch.object(ev, "IS_WINDOWS", False), \
                mock.patch.dict(os.environ, {"XDG_CACHE_HOME": str(xdg), "HOME": str(self.tmp / "home")}):
            self.assertEqual(ev.cache_root(), xdg)
            os.environ.pop("XDG_CACHE_HOME")
            self.assertEqual(ev.cache_root(), self.tmp / "home" / ".cache")
        self.assertEqual(ev.BASE_NAME, "blfx-vcpkg")
        self.assertEqual(ev.BIN_NAME, "blfx-vcpkg-bin")

    def test_default_cache_root_run(self):
        os.environ.pop("BLFX_CI_CACHE")
        root = self.tmp / "default-root"
        with mock.patch.dict(os.environ, {"XDG_CACHE_HOME": str(root), "LOCALAPPDATA": str(root)}):
            self.assertEqual(self.run_main(), 0)
        out = self.outputs()
        self.assertEqual(out["root"], (root / "blfx-vcpkg" / self.pin[:12]).as_posix())
        self.assertEqual(out["binary_cache"], (root / "blfx-vcpkg-bin").as_posix())
        self.assertFalse((root / "fs-vcpkg").exists())

    # Only a push to main writes the binary cache.
    def test_binary_sources(self):
        bc = self.tmp / "bc"
        p = bc.as_posix()
        cases = [
            ({"GITHUB_EVENT_NAME": "pull_request", "GITHUB_REF": "refs/pull/1/merge"}, "read"),
            ({"GITHUB_EVENT_NAME": "push", "GITHUB_REF": "refs/heads/feat/x"}, "read"),
            ({"GITHUB_EVENT_NAME": "push", "GITHUB_REF": "refs/tags/v0.1.0"}, "read"),
            ({"GITHUB_EVENT_NAME": "workflow_dispatch", "GITHUB_REF": "refs/heads/main"}, "read"),
            ({}, "read"),
            ({"GITHUB_EVENT_NAME": "push", "GITHUB_REF": "refs/heads/main"}, "readwrite"),
        ]
        for env, mode in cases:
            with self.subTest(env=env):
                self.assertEqual(ev.binary_sources(bc, env), f"clear;files,{p},{mode}")

    def test_binary_sources_written_for_a_main_push(self):
        with mock.patch.dict(os.environ, {"GITHUB_EVENT_NAME": "push", "GITHUB_REF": "refs/heads/main"}):
            self.assertEqual(self.run_main(), 0)
        self.assertTrue(self.outputs()["binary_sources"].endswith(",readwrite"))

    def test_binary_cache_path_with_a_reserved_character(self):
        for bad in ("a,b", "a;b", "a`b"):
            with self.subTest(path=bad):
                with self.assertRaises(ev.ProvisionError):
                    ev.binary_sources(self.tmp / bad, {})

    def test_runs_isolated_from_an_unrelated_cwd(self):
        cwd = self.tmp / "elsewhere"
        cwd.mkdir()
        p = subprocess.run([sys.executable, "-I", str(SCRIPT), "--manifest", str(self.manifest),
                            "--repo-url", str(self.repo)], cwd=cwd, env=dict(os.environ),
                           stdin=subprocess.DEVNULL, capture_output=True, text=True)
        self.assertEqual(p.returncode, 0, p.stderr)
        self.assertIn("provisioned=true", p.stdout)


if __name__ == "__main__":
    unittest.main()
