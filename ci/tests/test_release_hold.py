"""Tests for ci/release_hold.py: a release-please head fails while the
repository has a release-hold label, passes when it has none, and fails
when the labels cannot be read; any other head passes without an API call.
The API is a fake in-process fetcher; two cases also run the script as the
workflow does (`-I`, from an unrelated directory) where no call is made."""

import contextlib
import io
import json
import os
import subprocess
import sys
import tempfile
import unittest
from unittest import mock
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import release_hold as rh  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
SCRIPT = ROOT / "ci" / "release_hold.py"
REPO = "owner/repo"
ENV_KEYS = ("HEAD_REF", "REF_NAME", "REPOSITORY", "GH_TOKEN")


def release_branch():
    """release-please's pull request branch for this repository, built the
    way release-please names it from release-please-config.json (target
    branch main, the root package's name as component); PRs 7, 10 and 16
    came from this branch."""
    cfg = json.loads((ROOT / "release-please-config.json").read_text(encoding="utf-8"))
    return "release-please--branches--main--components--" + cfg["packages"]["."]["package-name"]


def page(*names):
    return [{"id": i, "name": n, "color": "ffffff"} for i, n in enumerate(names)]


def slurp(*pages):
    """gh api --paginate --slurp output: a JSON list of the pages."""
    return json.dumps(list(pages)).encode()


FULL = page(*[f"l{i}" for i in range(100)])


class Fake:
    """Answers each call with the next (exit code, stdout); records paths."""

    def __init__(self, *answers):
        self.answers = list(answers)
        self.paths = []

    def __call__(self, path):
        self.paths.append(path)
        if not self.answers:
            raise AssertionError("unexpected extra API call: " + path)
        return self.answers.pop(0)


def env(head="", ref="", repo=REPO, token="t0ken"):
    return {"HEAD_REF": head, "REF_NAME": ref, "REPOSITORY": repo, "GH_TOKEN": token}


def run_main(e, fetch):
    """rh.main with its output captured; a failure must say why."""
    out = io.StringIO()
    with contextlib.redirect_stdout(out):
        rc = rh.main(e, fetch)
    assert rc in (0, 1), rc
    assert (rc == 1) == ("::error::" in out.getvalue()), out.getvalue()
    return rc


class ReleaseHold(unittest.TestCase):
    def test_constants(self):
        self.assertEqual(rh.LABEL, "release-hold")
        self.assertEqual(rh.RELEASE_PREFIX, "release-please--")
        # One deadline for the whole API call, below ci-ok's 10 minutes.
        self.assertLessEqual(rh.TIMEOUT_S, 300)

    def test_release_branch_from_config_is_held(self):
        self.assertEqual(release_branch(), "release-please--branches--main--components--blfx")
        self.assertTrue(rh.is_release_branch(release_branch()))

    def test_gh_call(self):
        # One gh call, every page slurped, under the one deadline.
        seen = {}

        def fake_run(args, **kw):
            seen["args"], seen["timeout"] = args, kw.get("timeout")
            return subprocess.CompletedProcess(args, 0, slurp(page("bug")), b"")
        with mock.patch.object(rh.subprocess, "run", fake_run):
            self.assertEqual(rh.gh_fetch("repos/o/r/labels?per_page=100"), (0, slurp(page("bug"))))
        self.assertEqual(rh.GH, "/usr/bin/gh")
        self.assertEqual(seen["args"][:4], ["/usr/bin/gh", "api", "--paginate", "--slurp"])
        self.assertEqual(seen["args"][-1], "repos/o/r/labels?per_page=100")
        self.assertEqual(seen["timeout"], rh.TIMEOUT_S)

    def test_gh_timeout_or_missing_fails(self):
        for exc in (subprocess.TimeoutExpired(["gh"], rh.TIMEOUT_S), FileNotFoundError("gh")):
            def boom(*a, _e=exc, **kw):
                raise _e
            with self.subTest(exc=type(exc).__name__), mock.patch.object(rh.subprocess, "run", boom), \
                    contextlib.redirect_stdout(io.StringIO()):
                self.assertEqual(rh.gh_fetch("x")[0], 1)
                self.assertEqual(rh.main(env(head=release_branch())), 1)

    # A release-please head with the label present: held.
    def test_release_head_with_label_fails(self):
        f = Fake((0, slurp(page("bug", "release-hold", "enhancement"))))
        self.assertEqual(run_main(env(head=release_branch()), f), 1)
        self.assertEqual(f.paths, [f"repos/{REPO}/labels?per_page=100"])

    def test_label_compared_case_folded(self):
        self.assertEqual(run_main(env(head=release_branch()), Fake((0, slurp(page("Release-Hold"))))), 1)

    def test_label_on_a_later_page_fails(self):
        self.assertEqual(run_main(env(head=release_branch()), Fake((0, slurp(FULL, page("release-hold"))))), 1)

    def test_dispatch_on_release_branch_fails_with_label(self):
        # workflow_dispatch: no head ref, the branch is the ref name.
        self.assertEqual(run_main(env(ref=release_branch()), Fake((0, slurp(page("release-hold"))))), 1)

    # A release-please head with the label absent: passes.
    def test_release_head_without_label_passes(self):
        f = Fake((0, slurp(page("bug", "release-hold-x", "rebase-merge"))))
        self.assertEqual(run_main(env(head=release_branch()), f), 0)
        self.assertEqual(len(f.paths), 1)

    def test_no_labels_at_all_passes(self):
        self.assertEqual(run_main(env(head=release_branch()), Fake((0, slurp(page())))), 0)

    def test_several_pages_without_label_pass(self):
        self.assertEqual(run_main(env(head=release_branch()), Fake((0, slurp(FULL, FULL, page("x"))))), 0)

    # Any other head (or a push: no head ref): passes, no API call at all.
    def test_other_heads_pass_without_a_call(self):
        for e in (env(head="feat/x"), env(head="fix/release-please--x"), env(ref="main"),
                  env(), env(head="Release-Please--branches--main"), env(ref="16/merge"),
                  env(ref="gh-readonly-queue/main/pr-16-" + "0" * 40),
                  env(head="dependabot/github_actions/x", token="", repo="")):
            with self.subTest(e=e):
                f = Fake()
                self.assertEqual(run_main(e, f), 0)
                self.assertEqual(f.paths, [])

    # A release-please head where the labels cannot be read: fails closed.
    def test_api_failure_fails(self):
        not_found = b'[{"message":"Not Found","status":"404"}]'
        for answer in ((1, b""), (1, not_found), (0, not_found), (4, slurp(page("x"))), (0, b"not json"),
                       (0, b'{"message": "Not Found"}'), (0, b"[]"), (0, json.dumps(page("x")).encode()),
                       (0, slurp([{"label": "release-hold"}])), (0, slurp([{"name": 7}])),
                       (0, slurp(page("x"), {"name": "y"})), (0, b"null"), (0, b"[null]"), (0, b"\xff\xfe")):
            with self.subTest(answer=answer):
                self.assertEqual(run_main(env(head=release_branch()), Fake(answer)), 1)

    def test_missing_branch_variable_fails_without_a_call(self):
        for drop in ("HEAD_REF", "REF_NAME"):
            e = env(head="feat/x", ref="main")
            del e[drop]
            with self.subTest(drop=drop):
                f = Fake()
                self.assertEqual(run_main(e, f), 1)
                self.assertEqual(f.paths, [])

    def test_missing_token_or_repository_fails_without_a_call(self):
        for e in (env(head=release_branch(), token=""), env(head=release_branch(), repo=""),
                  env(head=release_branch(), repo="a/b/../c"), env(head=release_branch(), repo="a/b?x=1"),
                  env(head=release_branch(), repo="a/.."), env(head=release_branch(), repo="../b")):
            with self.subTest(e=e):
                f = Fake()
                self.assertEqual(run_main(e, f), 1)
                self.assertEqual(f.paths, [])


class AsTheWorkflowRunsIt(unittest.TestCase):
    """The script itself, isolated, outside the checkout; neither case may
    reach the API (a non-release head needs none, a release head without a
    token fails before calling)."""

    def run_script(self, extra):
        base = {k: v for k, v in os.environ.items() if k.upper() not in ENV_KEYS + ("GITHUB_TOKEN",)}
        base.update(extra)
        with tempfile.TemporaryDirectory() as d:
            return subprocess.run([sys.executable, "-I", str(SCRIPT)], cwd=d, env=base, capture_output=True,
                                  text=True, stdin=subprocess.DEVNULL)

    def test_non_release_head_passes(self):
        p = self.run_script({"HEAD_REF": "feat/x", "REF_NAME": "17/merge", "REPOSITORY": REPO})
        self.assertEqual(p.returncode, 0, p.stdout + p.stderr)

    def test_push_without_head_ref_value_passes(self):
        # A push sets HEAD_REF to the empty string.
        p = self.run_script({"HEAD_REF": "", "REF_NAME": "main", "REPOSITORY": REPO})
        self.assertEqual(p.returncode, 0, p.stdout + p.stderr)

    def test_missing_head_ref_fails(self):
        # HEAD_REF absent (its env key renamed): the branch is unknown, so the
        # step fails even though REF_NAME is an ordinary branch.
        p = self.run_script({"REF_NAME": "main", "REPOSITORY": REPO})
        self.assertEqual(p.returncode, 1, p.stdout + p.stderr)

    def test_release_head_without_token_fails(self):
        p = self.run_script({"HEAD_REF": release_branch(), "REF_NAME": "16/merge", "REPOSITORY": REPO})
        self.assertEqual(p.returncode, 1, p.stdout + p.stderr)
        self.assertIn("::error::", p.stdout)


if __name__ == "__main__":
    unittest.main()
