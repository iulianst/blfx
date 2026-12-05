"""Run the inline `run:` steps of the workflows (ci-ok's check, pr-title's
title and body checks) under a controlled environment, the way the runner
runs them. The step text is read from the real workflow files through
lint_workflows.run_blocks, so a test cannot pass against a stale copy.

bash steps run with `bash --noprofile --norc -eo pipefail` (the runner's
bash invocation); on Windows only Git for Windows' bash is used (never
System32\\bash.exe, which would run the step inside WSL), else the bash
cases are skipped with a reason. Steps that call python3 are skipped where
that bash has no usable python3 (Git for Windows usually has none); the
Linux run covers them."""

import json
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import lint_workflows  # noqa: E402

WORKFLOWS = Path(__file__).resolve().parents[2] / ".github" / "workflows"
CONTROLLED = ("RESULTS", "PR_TITLE", "PR_BODY", "HEAD_REF", "PR_LABELS", "BASE_SHA", "BASE_REF", "HEAD_SHA",
              "GITHUB_OUTPUT", "RUNNER_TEMP")

# The override markers, built so that no line of this file is a marker line.
BEGIN = "BEGIN" + "_COMMIT_OVERRIDE"
END = "END" + "_COMMIT_OVERRIDE"


def find_bash():
    if os.name != "nt":
        return shutil.which("bash")
    try:
        exec_path = subprocess.run(["git", "--exec-path"], capture_output=True, text=True,
                                   stdin=subprocess.DEVNULL).stdout.strip()
    except OSError:
        return None
    if not exec_path:
        return None
    cand = Path(exec_path).parents[2] / "bin" / "bash.exe"
    return str(cand) if cand.is_file() else None


BASH = find_bash()


def bash_has_python3():
    if BASH is None:
        return False
    probe = subprocess.run([BASH, "--noprofile", "--norc", "-c", "python3 -I -c 'print(1)'"],
                           capture_output=True, text=True, stdin=subprocess.DEVNULL)
    return probe.returncode == 0 and probe.stdout.strip() == "1"


BASH_PY = bash_has_python3()


def step(workflow, job, step_id):
    for b in lint_workflows.run_blocks(WORKFLOWS / workflow):
        if b.job == job and b.step_id == step_id:
            return b
    raise LookupError(f"{workflow}: no step {job}/{step_id}")


class StepRun:
    def __init__(self, tmp, proc):
        self.rc = proc.returncode
        self.stdout = proc.stdout
        self.stderr = proc.stderr
        self.tmp = tmp


def run_step(block, env=None, tmp=None, cwd=None):
    if block.shell != "bash":
        raise ValueError(f"unsupported shell {block.shell!r}")
    if BASH is None:
        raise RuntimeError("no usable bash")
    tmp = Path(tmp or tempfile.mkdtemp(prefix="step-"))
    runner_temp = tmp / "runner_temp"
    runner_temp.mkdir(exist_ok=True)
    e = {k: v for k, v in os.environ.items() if k not in CONTROLLED}
    e["GITHUB_OUTPUT"] = str(tmp / "github_output")
    e["RUNNER_TEMP"] = str(runner_temp)
    e.update(env or {})
    script = tmp / "step.sh"
    script.write_bytes(block.script.encode("utf-8"))
    p = subprocess.run([BASH, "--noprofile", "--norc", "-eo", "pipefail", str(script)], cwd=cwd or tmp, env=e,
                       capture_output=True, stdin=subprocess.DEVNULL)
    p.stdout = p.stdout.decode("utf-8", "replace")
    p.stderr = p.stderr.decode("utf-8", "replace")
    return StepRun(tmp, p)


class _Base(unittest.TestCase):
    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp(prefix="steps-"))

    def tearDown(self):
        shutil.rmtree(self.tmp, ignore_errors=True)

    def run_in(self, block, env=None):
        d = Path(tempfile.mkdtemp(dir=self.tmp))
        return run_step(block, env, d)


@unittest.skipUnless(BASH_PY, "no bash with a usable python3 here (the Linux run covers it)")
class CiOkTest(_Base):
    block = step("ci.yml", "ci-ok", "check")

    def rc(self, results):
        return self.run_in(self.block, {"RESULTS": json.dumps(results)}).rc

    def test_all_success(self):
        self.assertEqual(self.rc({"gate": {"result": "success", "outputs": {}},
                                  "ci-scripts": {"result": "success", "outputs": {}}}), 0)

    def test_any_other_result_fails(self):
        for bad in ("failure", "skipped", "cancelled"):
            with self.subTest(result=bad):
                self.assertNotEqual(self.rc({"gate": {"result": "success"}, "ci-scripts": {"result": bad}}), 0)

    def test_empty_needs_fails(self):
        self.assertNotEqual(self.rc({}), 0)

    def test_non_object_entry_fails(self):
        self.assertNotEqual(self.rc({"gate": "success"}), 0)
        self.assertNotEqual(self.rc({"gate": {"result": "success"}, "ci-scripts": ["success"]}), 0)


@unittest.skipIf(BASH is None, "no usable bash (on Windows: Git for Windows' bash not found)")
class PrTitleTest(_Base):
    block = step("pr-title.yml", "pr-title", "check")

    def rc(self, title):
        return self.run_in(self.block, {"PR_TITLE": title}).rc

    def test_accepted(self):
        for t in ("feat: x", "fix(cmake): x", "build(zlib)!: x", "chore: release 0.1.0",
                  "ci: bump actions/checkout from 1 to 2", "revert: feat: x"):
            with self.subTest(title=t):
                self.assertEqual(self.rc(t), 0)

    def test_refused(self):
        for t in ("Feat: x", "feat:x", "feat(CMake): x", "Update README", "feat: ", "xfeat: a",
                  'Revert "feat: x"'):
            with self.subTest(title=t):
                self.assertNotEqual(self.rc(t), 0)

    def test_title_is_never_evaluated(self):
        d = Path(tempfile.mkdtemp(dir=self.tmp))
        r = run_step(self.block, {"PR_TITLE": "feat: $(touch PWNED) `touch PWNED2`"}, d)
        self.assertEqual(r.rc, 0, r.stdout + r.stderr)
        self.assertEqual(sorted(p.name for p in d.iterdir() if p.name.startswith("PWNED")), [])


# The task subjects of every library group's PR (the blfx plan's task order
# and the CI tasks inside those groups), as their override blocks list them.
GROUPS = {
    "G1": ["build: add the CMake skeleton, licence text and format-notes outline",
           "ci: build every supported preset and package the release archives in CI"],
    "G2": ["feat: add byte helpers, checked arithmetic, I/O sources and sinks, and result",
           "feat: parse and write the file statistics header and the last-object time",
           "feat: read log containers with payload caps, pad tolerance and recovery"],
    "G3": ["feat: frame objects across containers and add the reader",
           "feat: add the writer with containers, padding and header rewrite at close",
           "feat: add the type table, header decoding, timestamps and the typed-decode framework"],
    "G4": ["feat: decode and encode the fixed-size CAN objects",
           "feat: decode and encode the fixed-size general, AFDX and A429 objects"],
    "G5": ["feat: decode and encode the variable-length general objects",
           "feat: decode and encode the test structure object and wide strings",
           "feat: decode and encode CAN FD 64 messages and error frames"],
    "G6": ["feat: decode and encode the Ethernet objects",
           "feat: decode and encode the FlexRay objects",
           "feat: decode and encode the LIN objects without versioned layouts",
           "feat: decode and encode the versioned LIN objects"],
    "G7": ["feat: decode and encode the fixed-size MOST objects",
           "feat: decode and encode the variable-length MOST and TPDiag objects"],
    "G8": ["feat: validate the closing tail and read tail objects and comment attributes",
           "feat: decode the seek index and seek by time"],
    "G9": ["feat: add the binlog-compatible C header with constants, types and macros",
           "feat: declare the CAN and general C structs with layout tests",
           "ci: require the binlog compatibility header in release archives"],
    "G10": ["feat: declare the Ethernet and FlexRay C structs with layout tests",
            "feat: declare the LIN C structs with layout tests",
            "feat: declare the MOST and TPDiag C structs with layout tests"],
    "G11": ["feat: add C handles, file creation, setters, flushing and statistics",
            "feat: write objects through the C interface with memory-to-disk conversion"],
    "G12": ["feat: peek, skip and read fixed-layout objects through the C interface",
            "feat: read variable-length objects through the C interface with bounded parts",
            "feat: free objects, seek by time and read comment attributes through the C interface"],
    "G13": ["test: add fuzz targets and a synthetic seed corpus",
            "ci: run every fuzz target for a minute on each change"],
    "G14": ["test: add the optional differential test against a licensed library",
            "test: add the local structure check over real logs",
            "ci: prove the oracle test cannot be configured in CI and keep it out of source archives"],
    "G15": ["feat: add BLCreateFileEx2 and the callback interfaces"],
    "G16": ["feat: support 32-bit Windows as an experimental target",
            "ci: build the experimental 32-bit Windows presets without blocking merges"],
    "G17": ["docs: complete the format notes and describe blfx's status and differences"],
}
RELEASE_SUBJECTS = ["ci: release with release-please, draft releases and C++ archives",
                    "docs: describe versioning, releases and contributing"]


def block(lines, spaced=False):
    inner = "\n\n".join(lines) if spaced else "\n".join(lines)
    return f"{BEGIN}\n{inner}\n{END}\n"


def body(prose, blk, crlf=False):
    text = prose + "\n\n" + blk
    return text.replace("\n", "\r\n") if crlf else text


WHY = "## Why\n\nEvery change goes through a PR.\n\n### a task\n\nIts body, verbatim.\n"
R_PROSE = ("## Why\n\nThe release group. Prose may name BREAKING-CHANGE: mid-line here.\n\n"
           "feat: a paragraph that starts like a subject\n")
DEPENDABOT_NOTES = (
    "Bumps [googleapis/release-please-action](https://github.com/googleapis/release-please-action).\n\n"
    "<details>\n<summary>Release notes</summary>\n\n"
    "<blockquote>\n<p>a fix that mentions BREAKING-CHANGE: mid-line</p>\n\n"
    "feat: an upstream paragraph\n</blockquote>\n</details>\n\n"
    "Dependabot commands and options\n<br />\n\n"
    "You can trigger Dependabot actions by commenting on this PR:\n"
    "- `@dependabot rebase` will rebase this PR\n")
ONCE = "exactly once"
DEP_REF = "dependabot/github_actions/googleapis/release-please-action-5.0.1"


@unittest.skipUnless(BASH_PY, "no bash with a usable python3 here (the Linux run covers it)")
class PrBodyTest(_Base):
    block = step("pr-title.yml", "pr-title", "pr-body")

    def run_body(self, text, head="feat/x", labels="[]"):
        env = {"PR_BODY": text, "HEAD_REF": head}
        if labels is not None:
            env["PR_LABELS"] = labels
        return self.run_in(self.block, env)

    def ok(self, text, head="feat/x", labels="[]"):
        r = self.run_body(text, head, labels)
        self.assertEqual(r.rc, 0, r.stdout + r.stderr)

    def bad(self, text, head="feat/x", why="::error::", labels="[]"):
        """Refused, and refused by the rule the case targets (`why` is a
        fragment of that rule's message), so a rule that stops firing turns
        its case red even where another rule would still refuse the body."""
        r = self.run_body(text, head, labels)
        self.assertNotEqual(r.rc, 0, r.stdout)
        self.assertIn(why, r.stdout)

    def test_step_is_the_real_one(self):
        self.assertIn("fullmatch", self.block.script)
        self.assertIn("python3 -I - <<'PY'", self.block.script)

    # ---------------------------------------------------------- refused
    def test_r01_no_block(self):
        self.bad(WHY, why=ONCE)
        self.bad("", why=ONCE)

    def test_r02_marker_in_prose_and_block(self):
        self.bad(f"## Why\n\nThe {BEGIN} block below lists the tasks.\n\n" + block(["feat: a"]), why=ONCE)

    def test_r03_marker_followed_by_colon(self):
        self.bad(WHY + f"\n{BEGIN}:\nfeat: a\n{END}\n", why="alone on its line")

    def test_r04_text_after_end(self):
        self.bad(body(WHY, block(["feat: a"])) + "\nthanks\n", why="may follow the end marker")

    def test_r05_non_conventional_line(self):
        self.bad(body(WHY, block(["feat: a", "Update things"])), why="not a Conventional")

    def test_r06_nested_marker(self):
        self.bad(body(WHY, block(["feat: a BEGIN_NESTED_COMMIT"])), why="nested-commit")
        self.bad(body(WHY, block(["feat: a", "fix: END_NESTED_COMMIT"])), why="nested-commit")

    def test_r07_footer_only(self):
        self.bad(body(WHY, block(["Release-As: 0.1.0"])), why="at least one subject before")

    def test_r08_footer_first(self):
        self.bad(body(WHY, block(["Release-As: 0.1.0", "", "feat: a"])), why="not a Conventional")

    def test_r09_footer_without_blank_line(self):
        self.bad(body(WHY, block(["feat: a", "Release-As: 0.1.0"])), why="must follow a blank line")

    def test_r10_footer_with_v(self):
        self.bad(body(WHY, block(["feat: a", "", "Release-As: v0.1.0"])), why="not a Conventional")

    def test_r11_footer_outside_block(self):
        self.bad(WHY + "\nRelease-As: 0.1.0\n\n" + block(["feat: a"]), why="outside the block")

    def test_r12_end_before_begin(self):
        self.bad(WHY + f"\n{END}\nfeat: a\n{BEGIN}\n", why="must come before")

    def test_r13_dependabot_quoting_a_marker_without_block(self):
        self.bad(DEPENDABOT_NOTES + f"\n<p>release-please now reads {BEGIN} blocks</p>\n", DEP_REF, ONCE)

    def test_r14_dependabot_quoting_a_marker_with_block(self):
        self.bad(DEPENDABOT_NOTES + f"\n<p>release-please now reads {BEGIN} blocks</p>\n\n"
                 + block(["ci: bump googleapis/release-please-action from 5.0.0 to 5.0.1"]), DEP_REF, ONCE)

    def test_r15_dependabot_block_with_upstream_footer(self):
        self.bad(DEPENDABOT_NOTES + "\nRelease-As: 9.9.9\n\n"
                 + block(["ci: bump googleapis/release-please-action from 5.0.0 to 5.0.1"]), DEP_REF, "outside the block")

    # --------------------------------------------------------- accepted
    def test_a01_every_group_block(self):
        for name, subjects in GROUPS.items():
            for spaced in (False, True):
                for crlf in (False, True):
                    with self.subTest(group=name, spaced=spaced, crlf=crlf):
                        self.ok(body(WHY, block(subjects, spaced), crlf))

    def test_a02_release_block_under_prose(self):
        for spaced in (False, True):
            for crlf in (False, True):
                with self.subTest(spaced=spaced, crlf=crlf):
                    lines = (("\n\n" if spaced else "\n").join(RELEASE_SUBJECTS)).split("\n")
                    self.ok(body(R_PROSE, block(lines + ["", "Release-As: 0.1.0"]), crlf))

    def test_a03_one_line_hotfix(self):
        self.ok(body(WHY, block(["fix: refuse a truncated container header"])))

    def test_a04_revert(self):
        self.ok(body(WHY, block(["revert: feat: add x"])))

    def test_a05_subjects_naming_footers_mid_line(self):
        self.ok(body(WHY, block(["feat: document the BREAKING-CHANGE: convention",
                                 "docs: say when Release-As: is used"])))

    def test_a06_bots_without_markers(self):
        self.ok(DEPENDABOT_NOTES, DEP_REF)
        self.ok("", DEP_REF)
        self.ok(":robot: I have created a release *beep* *boop*\n\nRelease-As: 9.9.9\n",
                "release-please--branches--main")

    def test_a07_dependabot_with_block(self):
        for crlf in (False, True):
            with self.subTest(crlf=crlf):
                self.ok(body(DEPENDABOT_NOTES,
                             block(["ci: bump googleapis/release-please-action from 5.0.0 to 5.0.1"]), crlf),
                        DEP_REF)

    def test_a08_vertical_tab_does_not_end_a_line(self):
        self.ok(body(WHY, block(["feat: a\vBREAKING CHANGE: x"])))

    def test_a09_whitespace_only_line_inside_the_block(self):
        self.ok(body(WHY, block(["feat: a", "   ", "fix: b"])))

    # ------------------------------------------- rebase-merge label
    REBASE = '["documentation", "rebase-merge"]'

    def test_l01_rebase_label_with_a_block_is_refused(self):
        r = self.run_body(body(WHY, block(["feat: a"])), labels=self.REBASE)
        self.assertNotEqual(r.rc, 0, r.stdout)
        self.assertIn("labelled rebase-merge must hold no", r.stdout)

    def test_l02_rebase_label_with_a_lone_marker_is_refused(self):
        for marker in (BEGIN, END):
            with self.subTest(marker=marker):
                r = self.run_body(WHY + f"\nprose naming {marker} mid-line\n", labels=self.REBASE)
                self.assertNotEqual(r.rc, 0, r.stdout)
                self.assertIn("labelled rebase-merge must hold no", r.stdout)

    def test_l03_rebase_label_without_a_block_passes(self):
        r = self.run_body(WHY, labels=self.REBASE)
        self.assertEqual(r.rc, 0, r.stdout + r.stderr)
        self.assertEqual(self.run_body("", labels='["rebase-merge"]').rc, 0)

    def test_l04_other_labels_keep_the_block_rule(self):
        self.bad(WHY, labels='["rebase", "merge", "Rebase-Merge"]', why=ONCE)
        self.ok(body(WHY, block(["feat: a"])), labels='["documentation"]')

    def test_l06_rebase_label_refuses_instruction_lines(self):
        # Squash-merged by mistake, the body would be the squash commit's
        # body: nothing in it may read as a commit, a breaking change or a
        # release.
        cases = {
            "subject-like line": ("## Why\n\nfeat: a paragraph that starts like a subject\n", "Conventional Commit subject"),
            "indented, scoped, any case": ("x\n  FIX(core)!: y\n", "Conventional Commit subject"),
            "style type": ("x\nstyle: y\n", "Conventional Commit subject"),
            "breaking change mid-line": ("this is not a Breaking Change, really\n", "breaking-change mention"),
            "breaking-change": ("x\nBREAKING-CHANGE x\n", "breaking-change mention"),
            "release-as line": ("x\n  Release-As: 1.0.0\n", "line starting Release-As:"),
        }
        for label, (text, why) in cases.items():
            with self.subTest(case=label):
                r = self.run_body(text, labels=self.REBASE)
                self.assertNotEqual(r.rc, 0, r.stdout)
                self.assertIn(why, r.stdout)
        # Mid-line mentions of a type or of Release-As are prose.
        self.assertEqual(self.run_body("It says feat: x and Release-As: 1 mid-line.\n", labels=self.REBASE).rc, 0)

    def test_l05_unreadable_labels_fail(self):
        for labels in (None, "", "not json", '{"a": 1}', '[1]', 'null'):
            with self.subTest(labels=labels):
                r = self.run_body(body(WHY, block(["feat: a"])), labels=labels)
                self.assertNotEqual(r.rc, 0, r.stdout)
                self.assertIn("labels could not be read", r.stdout)

    def test_body_is_never_echoed(self):
        secret = "PLANTED-7d1e0f"
        r = self.run_body(WHY + secret + "\n")
        self.assertNotEqual(r.rc, 0)
        self.assertNotIn(secret, r.stdout + r.stderr)


def _git(repo, *args):
    """git in a test repository, with an identity and no user or system
    configuration (never on the checkout itself)."""
    env = {k: v for k, v in os.environ.items() if not k.startswith("GIT_")}
    env.update({"GIT_CONFIG_NOSYSTEM": "1", "GIT_CONFIG_GLOBAL": os.devnull, "HOME": str(repo)})
    p = subprocess.run(["git", "-c", "user.name=t", "-c", "user.email=t@example.invalid",
                        "-c", "commit.gpgsign=false", "-c", "core.autocrlf=false",
                        "-c", "init.defaultBranch=main", *args],
                       cwd=repo, env=env, capture_output=True, text=True, stdin=subprocess.DEVNULL, check=True)
    return p.stdout.strip()


@unittest.skipUnless(BASH_PY and shutil.which("git"), "no bash with a usable python3, or no git, here")
class CommitsTest(_Base):
    """The commits step of pr-title.yml on a test repository: main with its
    own history, and a PR branch on top of it."""
    block = step("pr-title.yml", "pr-title", "commits")
    LABEL = '["rebase-merge"]'

    def setUp(self):
        super().setUp()
        self.repo = self.tmp / "repo"
        self.repo.mkdir()
        _git(self.repo, "init", "-q")
        # main's own commits are never checked: one has no Conventional
        # subject, another holds a squash body with an override block.
        self.commit("Initial import")
        self.commit(f"ci: a squashed PR\n\n{BEGIN}\nfeat: a\n{END}\n")
        self.base = _git(self.repo, "rev-parse", "HEAD")
        _git(self.repo, "update-ref", "refs/remotes/origin/main", self.base)
        _git(self.repo, "checkout", "-q", "-b", "pr")

    def commit(self, message):
        n = len(list(self.repo.glob("f*")))
        (self.repo / f"f{n}").write_text(str(n))
        _git(self.repo, "add", f"f{n}")
        msg = self.repo.parent / "msg.txt"
        msg.write_bytes(message.encode("utf-8"))
        _git(self.repo, "commit", "-q", "--cleanup=verbatim", "-F", str(msg))
        return _git(self.repo, "rev-parse", "HEAD")

    def run_commits(self, labels=None, base=None, head=None, base_ref="main"):
        env = {"PR_LABELS": self.LABEL if labels is None else labels,
               "BASE_SHA": self.base if base is None else base,
               "HEAD_SHA": _git(self.repo, "rev-parse", "HEAD") if head is None else head,
               "BASE_REF": base_ref}
        d = Path(tempfile.mkdtemp(dir=self.tmp))
        return run_step(self.block, env, d, cwd=self.repo)

    def ok(self, **kw):
        r = self.run_commits(**kw)
        self.assertEqual(r.rc, 0, r.stdout + r.stderr)
        return r

    def bad(self, why, **kw):
        r = self.run_commits(**kw)
        self.assertNotEqual(r.rc, 0, r.stdout)
        self.assertIn(why, r.stdout)
        return r

    def test_c01_clean_commits_pass(self):
        self.commit("feat: add a thing\n\nWhy it is added.\n")
        self.commit("ci(build)!: change the matrix\n\nA body naming Release-As: mid-line.\n")
        r = self.ok()
        self.assertIn("2 commit(s) checked", r.stdout)

    def test_c02_bad_subject(self):
        self.commit("feat: fine")
        self.commit("Update things\n\nbody\n")
        self.bad("not a Conventional Commit")
        self.ok(labels='["documentation"]')

    def test_c03_marker_in_a_body(self):
        for marker in (BEGIN, END, "BEGIN_NESTED_COMMIT", "END_NESTED_COMMIT"):
            with self.subTest(marker=marker):
                _git(self.repo, "reset", "-q", "--hard", self.base)
                self.commit(f"fix: a\n\nfirst paragraph\n{marker}\nfeat: b\n")
                self.bad("override or nested-commit marker")
        _git(self.repo, "reset", "-q", "--hard", self.base)
        self.commit(f"fix: a\n\nprose naming {BEGIN} mid-line\n")
        self.bad("override or nested-commit marker")

    def test_c04_footers(self):
        for footer in ("Release-As: 1.0.0", "BREAKING CHANGE: x", "BREAKING-CHANGE: x", "  release-as : 2.0.0"):
            with self.subTest(footer=footer):
                _git(self.repo, "reset", "-q", "--hard", self.base)
                self.commit(f"fix: a\n\nbody\n\n{footer}\n")
                self.bad("Release-As or breaking-change footer")

    def test_c10_subject_like_body_line(self):
        for line in ("feat: b", "  fix(x)!: b", "Docs: b", "style: b", "revert: feat: b"):
            with self.subTest(line=line):
                _git(self.repo, "reset", "-q", "--hard", self.base)
                self.commit(f"fix: a\n\nfirst paragraph\n{line}\n")
                self.bad("reads as a Conventional Commit subject")
        _git(self.repo, "reset", "-q", "--hard", self.base)
        self.commit("fix: a\n\nprose that names feat: mid-line\n")
        self.ok()

    def test_c11_breaking_change_anywhere_in_the_body(self):
        for text in ("not a breaking change at all", "a BREAKING-CHANGE here", "Breaking Change"):
            with self.subTest(text=text):
                _git(self.repo, "reset", "-q", "--hard", self.base)
                self.commit(f"fix: a\n\nThis is {text}.\n")
                self.bad("the body mentions a breaking change")

    def test_c05_without_the_label_nothing_is_checked(self):
        self.commit("Update things\n\nRelease-As: 9.9.9\n")
        for labels in ("[]", '["Rebase-Merge", "rebase"]'):
            with self.subTest(labels=labels):
                self.ok(labels=labels)

    def test_c06_stale_base_sha(self):
        # main moved on after the event's base commit and the PR was rebased
        # onto it: main's new squash commit (with its block) is not the PR's.
        stale = self.base
        _git(self.repo, "checkout", "-q", "main")
        self.commit(f"ci: another squash\n\n{BEGIN}\nfix: x\n{END}\n")
        self.base = _git(self.repo, "rev-parse", "HEAD")
        _git(self.repo, "update-ref", "refs/remotes/origin/main", self.base)
        _git(self.repo, "checkout", "-q", "-B", "pr")
        self.commit("feat: the PR's own commit")
        r = self.ok(base=stale)
        self.assertIn("1 commit(s) checked", r.stdout)

    def test_c07_unusable_inputs_fail(self):
        self.commit("feat: a")
        self.bad("labels could not be read", labels="not json")
        self.bad("labels could not be read", labels="[1]")
        self.bad("base and head commits are not known", base="")
        self.bad("base and head commits are not known", head="HEAD")
        self.bad("base branch name cannot be used", base_ref="-x")
        self.bad("base branch name cannot be used", base_ref="a..b")
        self.bad("git rev-list failed", head="0" * 40)

    def test_c08_no_commits(self):
        self.bad("adds no commit")

    def test_c09_commit_text_is_never_echoed(self):
        secret = "PLANTED-3f9c21"
        self.commit(f"Update {secret}\n\n{BEGIN}\nRelease-As: 1.0.0 {secret}\n")
        r = self.bad("not a Conventional Commit")
        self.assertNotIn(secret, r.stdout + r.stderr)


if __name__ == "__main__":
    unittest.main()
