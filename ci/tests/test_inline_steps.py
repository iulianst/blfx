"""Run the inline `run:` steps of the workflows (ci-ok's check, pr-title's
title, body and commit checks, release.yml's plan and attach steps) under a
controlled environment, the way the runner runs them. `gh` is replaced by a
stub on PATH that answers from a fixture and logs every call. The step text is read from the real workflow files through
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
# Every variable a tested step reads: the CI job running these tests sets
# several of them for itself (GITHUB_SHA, GITHUB_REPOSITORY, ...), so none
# may leak in from the environment.
CONTROLLED = ("RESULTS", "PR_TITLE", "PR_BODY", "HEAD_REF", "PR_LABELS", "BASE_SHA", "BASE_REF", "HEAD_SHA",
              "GITHUB_OUTPUT", "RUNNER_TEMP", "EVENT", "REF", "INPUT_TAG", "INPUT_DRY_RUN", "RP_CREATED", "RP_TAG",
              "RP_VERSION", "RP_SHA", "GH_TOKEN", "GH_REPO", "GH_HOST", "GH_ENTERPRISE_TOKEN", "GITHUB_TOKEN",
              "GITHUB_SHA", "GITHUB_REPOSITORY", "TAG", "FAKE_GH_CONFIG", "FAKE_GH_LOG")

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
        marker = "PLANTED-7d1e0f"
        r = self.run_body(WHY + marker + "\n")
        self.assertNotEqual(r.rc, 0)
        self.assertNotIn(marker, r.stdout + r.stderr)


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
        marker = "PLANTED-3f9c21"
        self.commit(f"Update {marker}\n\n{BEGIN}\nRelease-As: 1.0.0 {marker}\n")
        r = self.bad("not a Conventional Commit")
        self.assertNotIn(marker, r.stdout + r.stderr)


# ----------------------------------------------------------------------
# release.yml: plan and attach, with a stub gh.

GH_STUB = r"""
import json, os, sys
cfg = json.load(open(os.environ["FAKE_GH_CONFIG"], encoding="utf-8"))
args = sys.argv[1:]
with open(os.environ["FAKE_GH_LOG"], "a", encoding="utf-8") as f:
    f.write(json.dumps(args) + "\n")
if len(args) == 2 and args[0] == "api":
    err = cfg.get("errors", {}).get(args[1])
    if err is not None:
        sys.stderr.write(err[1] + "\n")
        sys.exit(err[0])
    ans = cfg.get("api", {}).get(args[1])
    if ans is None:
        sys.stderr.write("gh: Not Found (HTTP 404)\n")
        sys.exit(1)
    sys.stdout.write(json.dumps(ans))
    sys.exit(0)
if args[:2] == ["release", "view"] and args[3:] == ["--json", "isDraft", "--jq", ".isDraft"]:
    sys.stdout.write(cfg["draft"] + "\n")
    sys.exit(0)
if args[:2] in (["release", "upload"], ["release", "edit"]):
    sys.exit(cfg.get("rc_" + args[1], 0))
sys.stderr.write("gh stub: unexpected call\n")
sys.exit(97)
"""

REPO_NAME = "owner/blfx"
MAIN_SHA = "1" * 40
COMMIT = "c" * 40
TAG_OBJ = "a" * 40
RP_SHA = "5" * 40


def _outputs(tmp):
    p = Path(tmp) / "github_output"
    if not p.exists():
        return {}
    return dict(ln.split("=", 1) for ln in p.read_text(encoding="utf-8").splitlines() if ln)


class _GhBase(_Base):
    def gh_env(self, d, config):
        stub = d / "stub"
        stub.mkdir()
        (stub / "gh.py").write_text(GH_STUB, encoding="utf-8")
        gh = stub / "gh"
        gh.write_text('#!/bin/sh\nexec python3 -I "$(dirname "$0")/gh.py" "$@"\n', encoding="utf-8")
        gh.chmod(0o755)
        (d / "gh.json").write_text(json.dumps(config), encoding="utf-8")
        self.log = d / "gh.log"
        self.log.write_text("", encoding="utf-8")
        return {"PATH": str(stub) + os.pathsep + os.environ.get("PATH", ""), "FAKE_GH_CONFIG": str(d / "gh.json"),
                "FAKE_GH_LOG": str(self.log)}

    def calls(self):
        return [json.loads(ln) for ln in self.log.read_text(encoding="utf-8").splitlines() if ln]


def _ref(tag, typ, sha):
    return {"ref": f"refs/tags/{tag}", "object": {"type": typ, "sha": sha}}


# The release steps run on the Linux release runner; the stub gh is a shell
# script, which Python's subprocess cannot start on Windows.
STUB_GH_OK = BASH_PY and os.name != "nt"


@unittest.skipUnless(STUB_GH_OK, "release steps are Linux-only (the Linux run covers them)")
class ReleasePlanTest(_GhBase):
    block = step("release.yml", "plan", "plan")

    def plan(self, api=None, errors=None, **env):
        d = Path(tempfile.mkdtemp(dir=self.tmp))
        e = {"EVENT": "workflow_dispatch", "REF": "refs/heads/main", "INPUT_TAG": "", "INPUT_DRY_RUN": "false",
             "RP_CREATED": "", "RP_TAG": "", "RP_VERSION": "", "RP_SHA": "", "GH_TOKEN": "t", "GH_REPO": REPO_NAME,
             "GITHUB_SHA": MAIN_SHA, "GITHUB_REPOSITORY": REPO_NAME}
        e.update(self.gh_env(d, {"api": api or {}, "errors": errors or {}}))
        e.update(env)
        r = run_step(self.block, e, d)
        r.out = _outputs(d)
        return r

    def ok(self, mode, ref, tag, version, **kw):
        r = self.plan(**kw)
        self.assertEqual(r.rc, 0, r.stdout + r.stderr)
        self.assertEqual(r.out, {"mode": mode, "ref": ref, "tag": tag, "version": version})
        return r

    def bad(self, why, **kw):
        r = self.plan(**kw)
        self.assertNotEqual(r.rc, 0, r.stdout)
        self.assertIn(why, r.stdout)
        self.assertNotIn("mode", r.out)
        return r

    def rebuild_api(self, status="behind", tag="v0.1.0"):
        return {f"repos/{REPO_NAME}/git/ref/tags/{tag}": _ref(tag, "commit", COMMIT),
                f"repos/{REPO_NAME}/compare/main...{COMMIT}": {"status": status}}

    def test_step_is_the_real_one(self):
        self.assertIn("refs/heads/main", self.block.script)
        self.assertEqual(self.block.shell, "bash")

    def test_push_with_a_release(self):
        self.ok("release", RP_SHA, "v0.1.0", "0.1.0", EVENT="push", RP_CREATED="true", RP_TAG="v0.1.0",
                RP_VERSION="0.1.0", RP_SHA=RP_SHA)
        self.assertEqual(self.calls(), [])

    def test_push_without_a_release(self):
        for created in ("", "false"):
            with self.subTest(created=created):
                self.ok("none", "", "", "", EVENT="push", RP_CREATED=created)

    def test_push_with_an_inconsistent_release(self):
        base = {"EVENT": "push", "RP_CREATED": "true", "RP_TAG": "v0.1.0", "RP_VERSION": "0.1.0", "RP_SHA": RP_SHA}
        for k, v in (("RP_TAG", "0.1.0"), ("RP_VERSION", "0.2.0"), ("RP_SHA", ""), ("RP_SHA", "HEAD")):
            with self.subTest(**{k: v}):
                self.bad("release-please reported", **{**base, k: v})

    def test_only_main(self):
        # Checked before any input is read: malformed inputs do not change
        # the answer, and nothing is looked up.
        for ref in ("refs/heads/feature", "refs/tags/v0.1.0", "", "refs/heads/main2"):
            for inputs in ({"INPUT_TAG": "v0.1.0"}, {"INPUT_DRY_RUN": "true"},
                           {"INPUT_TAG": "x;y", "INPUT_DRY_RUN": "maybe"}):
                with self.subTest(ref=ref, inputs=inputs):
                    self.bad("from main only", REF=ref, api=self.rebuild_api(), **inputs)
                    self.assertEqual(self.calls(), [])
        self.bad("from main only", EVENT="push", REF="refs/heads/feature", RP_CREATED="true", RP_TAG="v0.1.0",
                 RP_VERSION="0.1.0", RP_SHA=RP_SHA)

    def test_dry_run(self):
        self.ok("dry_run", MAIN_SHA, "", "", INPUT_DRY_RUN="true")
        self.assertEqual(self.calls(), [])

    def test_rebuild(self):
        for status in ("behind", "identical"):
            with self.subTest(status=status):
                self.ok("rebuild", COMMIT, "v0.1.0", "0.1.0", INPUT_TAG="v0.1.0", api=self.rebuild_api(status))
        self.assertEqual(self.calls()[-3:], [["api", f"repos/{REPO_NAME}/git/ref/tags/v0.1.0"],
                                             ["api", f"repos/{REPO_NAME}/compare/main...{COMMIT}"],
                                             ["api", f"repos/{REPO_NAME}/releases/tags/v0.1.0"]])

    def test_rebuild_of_a_tag_not_on_main(self):
        for status in ("ahead", "diverged", None):
            with self.subTest(status=status):
                self.bad("is not on main", INPUT_TAG="v0.1.0", api=self.rebuild_api(status))

    def test_rebuild_of_a_published_release_is_refused(self):
        # Refused in plan, before anything is built.
        rel = f"repos/{REPO_NAME}/releases/tags/v0.1.0"
        api = {**self.rebuild_api(), rel: {"tag_name": "v0.1.0", "draft": False}}
        self.bad("a published release is never changed", INPUT_TAG="v0.1.0", api=api)
        self.assertEqual(self.calls()[-1], ["api", rel])

    def test_rebuild_when_the_release_is_invisible(self):
        # A read token cannot see a draft: a 404 goes on to the rebuild.
        rel = f"repos/{REPO_NAME}/releases/tags/v0.1.0"
        self.ok("rebuild", COMMIT, "v0.1.0", "0.1.0", INPUT_TAG="v0.1.0", api=self.rebuild_api())
        self.assertEqual(self.calls()[-1], ["api", rel])

    def test_release_lookup_errors_fail_closed(self):
        rel = f"repos/{REPO_NAME}/releases/tags/v0.1.0"
        for err in ([1, "gh: Server Error (HTTP 500)"], [1, "gh: Forbidden (HTTP 403)"], [4, "error connecting"],
                    [1, "gh: Not Found (HTTP 4040)"]):
            with self.subTest(err=err):
                self.bad(f"gh api {rel} failed", INPUT_TAG="v0.1.0", api=self.rebuild_api(), errors={rel: err})
        for answer in ({"draft": True}, {"tag_name": "v0.1.0"}, ["x"]):
            with self.subTest(answer=answer):
                self.bad("could not be read", INPUT_TAG="v0.1.0", api={**self.rebuild_api(), rel: answer})

    def test_annotated_tag_is_peeled(self):
        api = {f"repos/{REPO_NAME}/git/ref/tags/v1.2.3": _ref("v1.2.3", "tag", TAG_OBJ),
               f"repos/{REPO_NAME}/git/tags/{TAG_OBJ}": {"object": {"type": "commit", "sha": COMMIT}},
               f"repos/{REPO_NAME}/compare/main...{COMMIT}": {"status": "behind"}}
        self.ok("rebuild", COMMIT, "v1.2.3", "1.2.3", INPUT_TAG="v1.2.3", api=api)

    def test_tag_lookup_failures(self):
        tag = "v0.1.0"
        cases = {
            "no such tag": {},
            "another ref": {f"repos/{REPO_NAME}/git/ref/tags/{tag}": _ref("v0.1.00", "commit", COMMIT)},
            "a tree": {f"repos/{REPO_NAME}/git/ref/tags/{tag}": _ref(tag, "tree", COMMIT)},
            "a bad sha": {f"repos/{REPO_NAME}/git/ref/tags/{tag}": _ref(tag, "commit", "HEAD")},
            "a tag loop": {f"repos/{REPO_NAME}/git/ref/tags/{tag}": _ref(tag, "tag", TAG_OBJ),
                           f"repos/{REPO_NAME}/git/tags/{TAG_OBJ}": {"object": {"type": "tag", "sha": TAG_OBJ}}},
        }
        for name, api in cases.items():
            with self.subTest(case=name):
                r = self.plan(INPUT_TAG=tag, api=api)
                self.assertNotEqual(r.rc, 0, r.stdout)
                self.assertNotIn("mode", r.out)

    def test_tag_format(self):
        for tag in ("0.1.0", "v01.0.0", "v0.1", "v0.1.0-rc.1", "v0.1.0 ", "V0.1.0", "v0.01.0"):
            with self.subTest(tag=tag):
                self.bad("tag must be vX.Y.Z", INPUT_TAG=tag, api=self.rebuild_api(tag=tag))
                self.assertEqual(self.calls(), [])

    def test_both_or_neither(self):
        self.bad("not both", INPUT_TAG="v0.1.0", INPUT_DRY_RUN="true", api=self.rebuild_api())
        self.bad("give either", INPUT_TAG="", INPUT_DRY_RUN="false")
        self.bad("true or false", INPUT_TAG="v0.1.0", INPUT_DRY_RUN="")

    def test_other_events(self):
        self.bad("unexpected event", EVENT="pull_request", INPUT_DRY_RUN="true")


WIN_ZIP = "blfx-0.1.0-windows-x64-msvc-md.zip"
LINUX_TGZ = "blfx-0.1.0-linux-x86_64-gcc13.tar.gz"
WIN_NG_ZIP = "blfx-0.1.0-windows-x64-msvc-md-zlib-ng.zip"
LINUX_NG_TGZ = "blfx-0.1.0-linux-x86_64-gcc13-zlib-ng.tar.gz"
# The four archives a release ships.
ARCHIVES = (WIN_ZIP, LINUX_TGZ, WIN_NG_ZIP, LINUX_NG_TGZ)


@unittest.skipUnless(STUB_GH_OK and shutil.which("sha256sum"),
                     "release steps are Linux-only (the Linux run covers them)")
class ReleaseAttachTest(_GhBase):
    draft = step("release.yml", "attach", "draft")
    verify = step("release.yml", "attach", "verify")
    publish = step("release.yml", "attach", "publish")

    def setUp(self):
        super().setUp()
        self.d = Path(tempfile.mkdtemp(dir=self.tmp))
        self.dist = self.d / "runner_temp" / "attach" / "dist"
        self.dist.mkdir(parents=True)
        for name in ARCHIVES:
            (self.dist / name).write_bytes(name.encode() + b" bytes")
        sums = subprocess.run(["sha256sum", "--", *ARCHIVES], cwd=self.dist, capture_output=True, text=True,
                              check=True).stdout
        (self.dist.parent / "SHA256SUMS").write_text(sums, encoding="utf-8")

    def run_attach(self, block, draft="true", tag="v0.1.0"):
        env = {"TAG": tag, "GH_TOKEN": "t", "GH_REPO": REPO_NAME}
        env.update(self.gh_env(Path(tempfile.mkdtemp(dir=self.tmp)), {"draft": draft}))
        return run_step(block, env, self.d)

    def test_draft_required(self):
        self.assertEqual(self.run_attach(self.draft).rc, 0)
        for draft in ("false", "", "null"):
            with self.subTest(draft=draft):
                r = self.run_attach(self.draft, draft=draft)
                self.assertNotEqual(r.rc, 0)
                self.assertIn("not a draft", r.stdout)

    def test_draft_needs_a_tag(self):
        for tag in ("", "0.1.0", "v0.1.0;x"):
            with self.subTest(tag=tag):
                r = self.run_attach(self.draft, tag=tag)
                self.assertNotEqual(r.rc, 0)
                self.assertEqual(self.calls(), [])

    def test_good_set_is_attached_then_published(self):
        self.assertEqual(self.run_attach(self.verify).rc, 0)
        r = self.run_attach(self.publish)
        self.assertEqual(r.rc, 0, r.stdout + r.stderr)
        calls = self.calls()
        self.assertEqual(len(calls), 2, calls)
        self.assertEqual(calls[0][:3], ["release", "upload", "v0.1.0"])
        self.assertEqual(sorted(calls[0][3:7]), sorted(f"dist/{n}" for n in ARCHIVES))
        self.assertEqual(calls[0][7:], ["SHA256SUMS", "--clobber"])
        self.assertEqual(calls[1], ["release", "edit", "v0.1.0", "--draft=false"])

    def test_failed_upload_does_not_publish(self):
        env = {"TAG": "v0.1.0"}
        env.update(self.gh_env(Path(tempfile.mkdtemp(dir=self.tmp)), {"draft": "true", "rc_upload": 1}))
        r = run_step(self.publish, env, self.d)
        self.assertNotEqual(r.rc, 0)
        self.assertEqual([c[:2] for c in self.calls()], [["release", "upload"]])

    def test_tampered_archive(self):
        for name in ARCHIVES:
            with self.subTest(name=name):
                good = (self.dist / name).read_bytes()
                (self.dist / name).write_bytes(b"other bytes")
                self.assertNotEqual(self.run_attach(self.verify).rc, 0)
                (self.dist / name).write_bytes(good)
        self.assertEqual(self.run_attach(self.verify).rc, 0)

    def test_extra_file(self):
        (self.dist / "notes.txt").write_bytes(b"x")
        r = self.run_attach(self.verify)
        self.assertNotEqual(r.rc, 0)
        self.assertIn("not exactly the ones", r.stdout)

    def test_extra_directory(self):
        (self.dist / "sub").mkdir()
        self.assertNotEqual(self.run_attach(self.verify).rc, 0)

    def test_missing_file(self):
        for name in ARCHIVES:
            with self.subTest(name=name):
                good = (self.dist / name).read_bytes()
                (self.dist / name).unlink()
                self.assertNotEqual(self.run_attach(self.verify).rc, 0)
                (self.dist / name).write_bytes(good)

    def test_malformed_checksum_line(self):
        sums = self.dist.parent / "SHA256SUMS"
        sums.write_text(sums.read_text(encoding="utf-8") + "not a checksum line\n", encoding="utf-8")
        self.assertNotEqual(self.run_attach(self.verify).rc, 0)

    def test_empty_checksums(self):
        (self.dist.parent / "SHA256SUMS").write_text("", encoding="utf-8")
        for p in self.dist.iterdir():
            p.unlink()
        self.assertNotEqual(self.run_attach(self.verify).rc, 0)


@unittest.skipUnless(BASH_PY, "no bash with a usable python3 here (the Linux run covers it)")
class RunPrBodyTest(_Base):
    """ci/tests/run_pr_body.py feeds a body file to the real pr-body step."""

    def run_tool(self, text, *args):
        f = self.tmp / "body.md"
        f.write_bytes(text.encode("utf-8"))
        tool = Path(__file__).resolve().parent / "run_pr_body.py"
        return subprocess.run([sys.executable, "-I", str(tool), "--head-ref", "ci/x", *args, str(f)],
                              capture_output=True, text=True, stdin=subprocess.DEVNULL)

    def test_squash_body(self):
        r = self.run_tool(body(WHY, block(RELEASE_SUBJECTS + ["", "Release-As: 0.1.0"])))
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertNotEqual(self.run_tool(WHY).returncode, 0)

    def test_labels(self):
        self.assertEqual(self.run_tool(WHY, "--labels", '["rebase-merge"]').returncode, 0)
        self.assertNotEqual(self.run_tool(body(WHY, block(["feat: a"])), "--labels", '["rebase-merge"]').returncode, 0)


if __name__ == "__main__":
    unittest.main()
