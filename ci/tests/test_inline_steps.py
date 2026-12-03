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
CONTROLLED = ("RESULTS", "PR_TITLE", "PR_BODY", "HEAD_REF", "GITHUB_OUTPUT", "RUNNER_TEMP")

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


def run_step(block, env=None, tmp=None):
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
    p = subprocess.run([BASH, "--noprofile", "--norc", "-eo", "pipefail", str(script)], cwd=tmp, env=e,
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

    def run_body(self, text, head="feat/x"):
        return self.run_in(self.block, {"PR_BODY": text, "HEAD_REF": head})

    def ok(self, text, head="feat/x"):
        r = self.run_body(text, head)
        self.assertEqual(r.rc, 0, r.stdout + r.stderr)

    def bad(self, text, head="feat/x", why="::error::"):
        """Refused, and refused by the rule the case targets (`why` is a
        fragment of that rule's message), so a rule that stops firing turns
        its case red even where another rule would still refuse the body."""
        r = self.run_body(text, head)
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

    def test_body_is_never_echoed(self):
        secret = "PLANTED-7d1e0f"
        r = self.run_body(WHY + secret + "\n")
        self.assertNotEqual(r.rc, 0)
        self.assertNotIn(secret, r.stdout + r.stderr)


if __name__ == "__main__":
    unittest.main()
