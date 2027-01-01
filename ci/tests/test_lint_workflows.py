"""Tests for ci/lint_workflows.py: each rule refuses what it forbids and
accepts its allowed forms (in-memory YAML fixtures), plus the real
workflow files and the shape of their jobs."""

import io
import json
import os
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import textwrap
import time
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import lint_workflows as lw  # noqa: E402
from test_inline_steps import BASH  # noqa: E402

# ci/run_fuzz.sh runs on the Linux runners only (setsid, /proc).
RUNS_SCRIPT = unittest.skipUnless(BASH is not None and os.name == "posix" and shutil.which("setsid"),
                                  "ci/run_fuzz.sh needs a POSIX bash with setsid")

REPO = Path(__file__).resolve().parents[2]
SCRIPT = REPO / "ci" / "lint_workflows.py"
SHA = "3d3c42e5aac5ba805825da76410c181273ba90b1"
SAME_REPO = "github.event_name != 'pull_request' || github.event.pull_request.head.repo.full_name == github.repository"


def rules(text, name="ci.yml"):
    return [f.rule for f in lw.lint_text(name, textwrap.dedent(text))]


def wf(jobs, head="on:\n  push:\n"):
    return head + "jobs:\n" + textwrap.indent(textwrap.dedent(jobs), "  ")


LINUX_JOB = """\
j:
  runs-on: [self-hosted, Linux]
  steps:
{steps}
"""


def linux_steps(steps):
    return wf(LINUX_JOB.format(steps=textwrap.indent(textwrap.dedent(steps), "    ")))


# Fixtures written raw (not through wf()/linux_steps(), which would indent
# or dedent the lines a test is about).
RAW_HEAD = "on: push\njobs:\n  j:\n    runs-on: [self-hosted, Linux]\n    steps:\n"
WIN_HEAD = "on: push\njobs:\n  j:\n    runs-on: [self-hosted, Windows]\n    steps:\n"


class L0Shape(unittest.TestCase):
    def test_flow_mapping_steps_refused(self):
        self.assertIn("L0", rules(linux_steps('- {run: "echo ${{ github.head_ref }}"}\n')))
        self.assertIn("L0", rules(linux_steps("- {uses: actions/checkout@v4}\n")))

    def test_flow_mapping_job_refused(self):
        self.assertIn("L0", rules(wf("j: {runs-on: [self-hosted, Linux], steps: []}\n")))

    def test_block_mappings_accepted(self):
        self.assertNotIn("L0", rules(linux_steps("- run: echo\n- uses: ./x\n")))

    def test_yaml11_line_breaks_refused(self):
        # libyaml-derived parsers (YamlDotNet, go-yaml) break lines at NEL,
        # LS and PS, which this linter keeps inside one line: a `run:` key
        # after one is a real key to them and invisible to L3 here.
        for ch in ("\x85", "\u2028", "\u2029"):
            text = linux_steps(f"- name: x{ch}  run: echo ${{{{ github.head_ref }}}}\n")
            self.assertIn("L0", rules(text), repr(ch))

    def test_explicit_key_refused(self):
        # `? run` / `: value` is the key `run` to a YAML loader; the reader
        # here sees no key on either line, so L2/L3/L7/L8 would never run.
        text = linux_steps("- name: x\n  ? run\n  : echo ${{ github.head_ref }}\n")
        self.assertIn("L0", rules(text))
        self.assertIn("L0", rules(linux_steps("- ? uses\n  : actions/checkout@v4\n")))

    def test_escaped_quoted_key_refused(self):
        # "r\u0075n" is the key `run` once the escape is read.
        text = linux_steps('- name: x\n  "r\\u0075n": echo ${{ github.head_ref }}\n')
        self.assertIn("L0", rules(text))
        self.assertIn("L0", rules(linux_steps('- "u\\x73es": actions/checkout@v4\n')))


class L1Triggers(unittest.TestCase):
    def test_refused(self):
        self.assertIn("L1", rules("on: pull_request_target\njobs: {}\n"))
        self.assertIn("L1", rules("on:\n  workflow_run:\n    workflows: [CI]\njobs: {}\n"))
        self.assertIn("L1", rules("on: [push, issue_comment]\njobs: {}\n"))

    def test_comment_and_neighbours_accepted(self):
        self.assertEqual(rules("# no pull_request_target here\non:\n  pull_request:\n  push:\njobs: {}\n"), [])


class L2Pins(unittest.TestCase):
    def test_refused(self):
        for ref in ("actions/checkout@v4", "actions/checkout@main", "actions/checkout@" + SHA[:39],
                    "docker://alpine:3", "actions/checkout@" + SHA.upper()):
            with self.subTest(ref=ref):
                self.assertIn("L2", rules(linux_steps(f"- uses: {ref}\n")))

    def test_accepted(self):
        self.assertNotIn("L2", rules(linux_steps(f"- uses: ilammy/msvc-dev-cmd@{SHA} # v1\n")))
        text = wf("call:\n  uses: ./.github/workflows/release-build.yml\n")
        self.assertNotIn("L2", rules(text))


class L3RunExpressions(unittest.TestCase):
    def refused(self, step_text):
        self.assertIn("L3", rules(linux_steps(step_text)), step_text)

    def test_key_line(self):
        self.refused("- run: echo ${{ github.head_ref }}\n")

    def test_block_literal_line_2(self):
        self.refused("- run: |\n    echo a\n    echo ${{ github.head_ref }}\n")

    def test_after_a_blank_line(self):
        self.refused("- run: |\n    echo a\n\n    echo ${{ github.head_ref }}\n")

    def test_folded_strip(self):
        self.refused("- run: >-\n    echo a\n    ${{ matrix.os }}\n")

    def test_indent_indicator(self):
        self.refused("- run: |2\n      echo ${{ inputs.x }}\n")

    def test_multiline_plain(self):
        self.refused("- run: echo a\n    ${{ needs.x.outputs.y }}\n")

    def test_multiline_double_quoted(self):
        self.refused('- run: "echo a\n    ${{ steps.s.outputs.o }}"\n')

    def test_quoted_continuation_not_indented(self):
        # Inside a quoted scalar YAML loaders do not enforce the indentation
        # of continuation lines, so an expression on a line at or left of
        # the key's column is still part of the script. Written raw:
        # wf()/linux_steps() would indent the column-0 line.
        for step in ('      - run: "echo\n${{ github.head_ref }}"\n',
                     "      - run: 'echo\n${{ github.head_ref }}'\n",
                     '      - run: "echo\n        \t${{ github.head_ref }}"\n',
                     '      - run: &a "echo\n${{ github.head_ref }}"\n'):
            self.assertIn("L3", [f.rule for f in lw.lint_text("ci.yml", RAW_HEAD + step)], step)

    def test_one_line_quoted_accepted(self):
        self.assertNotIn("L3", rules(linux_steps("- run: \"echo 'a # b'\"  # c\n- run: 'it''s'\n")))

    def test_quoted_key(self):
        self.refused('- "run": echo ${{ github.head_ref }}\n')
        self.refused("- name: x\n  'run': |\n    echo ${{ github.head_ref }}\n")

    def test_escaped_dollar(self):
        self.refused('- run: "echo \\x24{{ github.head_ref }}"\n')
        self.refused('- run: "echo \\u0024{{ github.head_ref }}"\n')
        self.refused('- run: "echo \\U00000024{{ github.head_ref }}"\n')

    def test_escaped_brace(self):
        # `$\x7B{ ... }}` is `${{ ... }}` once YAML has decoded the escape.
        self.refused('- run: "echo $\\x7B{ github.head_ref }}"\n')
        self.refused('- run: "echo $\\x7b{ github.head_ref }}"\n')
        self.refused('- run: "echo $\\u007B{ github.head_ref }}"\n')
        self.refused('- run: "echo $\\U0000007b{ github.head_ref }}"\n')

    def test_escaped_line_break_in_double_quoted(self):
        # A backslash at a line end in a double-quoted scalar joins the next
        # line with no space: `$` + `{{ ... }}` becomes `${{ ... }}`.
        self.refused('- run: "echo $\\\n    {{ github.head_ref }}"\n')
        self.refused('- run: &a "echo $\\\n    {{ github.head_ref }}"\n')

    def test_shell_line_continuation_accepted(self):
        self.assertNotIn("L3", rules(linux_steps("- run: |\n    cmake -S . \\\n      -B build\n")))
        self.assertNotIn("L3", rules(linux_steps("- run: cmake -S . \\\n    -B build\n")))

    def test_alias(self):
        self.refused("- run: *payload\n")
        self.refused("- name: x\n  'run': *payload\n")

    def test_crlf_file(self):
        text = linux_steps("- run: |\n    echo a\n    echo ${{ github.head_ref }}\n").replace("\n", "\r\n")
        self.assertIn("L3", [f.rule for f in lw.lint_text("ci.yml", text)])

    def test_non_yaml_line_break_characters(self):
        # YAML breaks lines only at LF and CR; a form feed, vertical tab,
        # file/group/record separator, NEL, LS or PS stays inside the run
        # value, so the expression after it is still in the script.
        for ch in ("\x0b", "\x0c", "\x1c", "\x1d", "\x1e", "\x85", "\u2028", "\u2029"):
            self.refused(f"- run: echo a{ch}${{{{ github.head_ref }}}}\n")

    def line_layer(self, text):
        with mock.patch.object(lw, "lint_parsed", lambda *a: []):
            return [f.rule for f in lw.lint_text("ci.yml", text)]

    def test_expression_in_a_step_shell(self):
        # GitHub expands `${{ }}` in `shell:` too, and the shell string is
        # the command line the script runs under (line layer alone here).
        for step in ('- run: echo\n  shell: bash -c "${{ github.head_ref }} {0}"\n',
                     "- run: echo\n  shell: ${{ matrix.shell }}\n",
                     "- run: echo\n  shell: >-\n    bash -e\n    ${{ inputs.x }} {0}\n",
                     '- run: echo\n  shell: "bash \\x24{{ github.head_ref }} {0}"\n'):
            with self.subTest(step=step):
                self.assertIn("L3", self.line_layer(linux_steps(step)))
        text = "on: push\ndefaults:\n  run:\n    shell: ${{ inputs.s }}\njobs: {}\n"
        self.assertIn("L3", self.line_layer(text))

    def test_plain_shells_accepted(self):
        self.assertNotIn("L3", self.line_layer(linux_steps("- run: echo\n  shell: bash -e {0}\n")))

    def test_env_and_defaults_accepted(self):
        text = "on: push\ndefaults:\n  run:\n    shell: bash\n" + "jobs:\n" + textwrap.indent(
            LINUX_JOB.format(steps=textwrap.indent(
                "- env:\n    X: ${{ github.head_ref }}\n  run: echo \"$X\"\n- run: echo b\n", "    ")), "  ")
        self.assertEqual(rules(text), [])


class L4Runners(unittest.TestCase):
    def job(self, runs_on, extra=""):
        return wf(f"j:\n  runs-on: {runs_on}\n{extra}  steps:\n    - run: echo\n      shell: bash\n"
                  "      if: runner.os == 'Linux'\n")

    def test_refused_in_ci(self):
        for r in ("self-hosted", "[self-hosted, release]", "[self-hosted, release, release-linux]",
                  "[self-hosted, macOS]", '[self-hosted, "${{ matrix.os }}"]', "${{ fromJSON(x) }}",
                  '[self-hosted, Linux, "${{ matrix.extra }}"]'):
            with self.subTest(runs_on=r):
                self.assertIn("L4", rules(self.job(r)))

    def test_matrix_os_refused_even_beside_a_literal_label(self):
        # blfx has no matrix.os: an expression in runs-on is refused even when
        # a literal OS label stands beside it and the matrix looks harmless.
        bad = self.job('[self-hosted, Windows, "${{ matrix.os }}"]',
                       "  strategy:\n    matrix:\n      os: [Linux, Windows]\n")
        self.assertIn("L4", rules(bad))

    def test_literal_os_labels_accepted(self):
        for r in ("[self-hosted, Linux]", "[self-hosted, Windows]"):
            with self.subTest(runs_on=r):
                self.assertNotIn("L4", rules(self.job(r)))

    def test_release_files_exempt(self):
        text = self.job("[self-hosted, release, release-linux]")
        self.assertNotIn("L4", rules(text, "release.yml"))
        self.assertNotIn("L4", rules(text, "release-build.yml"))
        self.assertIn("L4", rules(text, "ci.yml"))

    def test_label_json_inputs(self):
        call = ("package:\n  uses: ./.github/workflows/release-build.yml\n  with:\n"
                "    linux_labels: '{linux}'\n    windows_labels: '[\"self-hosted\", \"Windows\"]'\n")
        bad = wf(call.replace("{linux}", '["self-hosted", "release"]'))
        self.assertIn("L4", rules(bad))
        good = wf(call.replace("{linux}", '["self-hosted", "Linux"]'))
        self.assertNotIn("L4", rules(good))


class L5Vcpkg(unittest.TestCase):
    STEP = "- run: python3 -I ci/ensure_vcpkg.py --manifest vcpkg.json\n"

    def test_refused_in_release_files(self):
        self.assertIn("L5", rules(linux_steps(self.STEP), "release-build.yml"))
        self.assertIn("L5", rules(linux_steps(self.STEP), "release.yml"))

    def test_refused_in_a_job_calling_release_build(self):
        text = wf("package:\n  uses: ./.github/workflows/release-build.yml\n  with:\n"
                  "    mode: ci\n    note: run ci/ensure_vcpkg.py first\n")
        self.assertIn("L5", rules(text))

    def test_accepted_in_build_job(self):
        text = wf("build-linux:\n  runs-on: [self-hosted, Linux]\n  steps:\n    " + self.STEP)
        self.assertNotIn("L5", rules(text))


class L6SecretsInherit(unittest.TestCase):
    def test_refused(self):
        text = wf("call:\n  uses: ./.github/workflows/release-build.yml\n  secrets: inherit\n")
        self.assertIn("L6", rules(text, "release-dry-run.yml"))
        self.assertIn("L6", rules(text, "release.yml"))

    def test_named_secret_accepted(self):
        text = wf("call:\n  uses: ./.github/workflows/x.yml\n  secrets:\n    A: ${{ secrets.A }}\n")
        self.assertNotIn("L6", rules(text, "release.yml"))


class L7Checkout(unittest.TestCase):
    def test_missing_and_true_refused(self):
        self.assertIn("L7", rules(linux_steps(f"- uses: actions/checkout@{SHA}\n")))
        self.assertIn("L7", rules(linux_steps(f"- uses: actions/checkout@{SHA}\n  with:\n    persist-credentials: true\n")))
        self.assertIn("L7", rules(linux_steps(f"- uses: actions/checkout@{SHA}\n  with:\n    submodules: false\n")))

    def test_other_letter_case_refused(self):
        self.assertIn("L7", rules(linux_steps(f"- uses: Actions/Checkout@{SHA}\n")))

    def test_false_accepted(self):
        self.assertNotIn("L7", rules(linux_steps(f"- uses: actions/checkout@{SHA} # v7\n  with:\n    persist-credentials: false\n")))


class L8Shells(unittest.TestCase):
    WIN = "j:\n  runs-on: [self-hosted, Windows]\n  steps:\n"
    LABELS = "j:\n  runs-on: ${{ fromJSON(inputs.windows_labels) }}\n  steps:\n"

    def job(self, head, steps):
        return wf(head + textwrap.indent(textwrap.dedent(steps), "    "))

    def l8(self, text):
        return [r for r in rules(text) if r == "L8"]

    def test_bash_needs_linux_if(self):
        for head in (self.WIN, self.LABELS):
            with self.subTest(head=head):
                self.assertTrue(self.l8(self.job(head, "- run: echo\n  shell: bash\n")))
                self.assertTrue(self.l8(self.job(head, "- run: echo\n  shell: bash\n  if: runner.os == 'Linux' || true\n")))
                self.assertTrue(self.l8(self.job(head, "- run: echo\n  shell: bash\n  if: always() && runner.os == 'Linux'\n")))
                self.assertTrue(self.l8(self.job(
                    head, "- run: echo\n  shell: bash\n  if: ${{ runner.os == 'Linux' && a }} b ${{ c }}\n")))
                self.assertTrue(self.l8(self.job(head, "- run: echo\n  shell: bash\n  if: runner.os == 'Windows'\n")))

    def test_pwsh_needs_windows_if_outside_a_windows_only_job(self):
        self.assertTrue(self.l8(self.job(self.LABELS, "- run: echo\n  shell: pwsh\n")))
        self.assertTrue(self.l8(self.job(self.LABELS, "- run: echo\n  shell: pwsh\n  if: runner.os == 'Linux'\n")))

    def test_wrong_os_guard(self):
        # exit 1 under exactly runner.os != '<OS>' is allowed with bash or
        # pwsh; anything else under such a condition is not.
        for shell in ("bash", "pwsh"):
            for os_ in ("Linux", "Windows"):
                with self.subTest(shell=shell, os=os_):
                    self.assertEqual(self.l8(self.job(
                        self.LABELS, f"- run: exit 1\n  shell: {shell}\n  if: runner.os != '{os_}'\n")), [])
                    self.assertEqual(self.l8(self.job(
                        self.LABELS, f"- run: exit 1\n  shell: {shell}\n  if: ${{{{ runner.os != '{os_}' }}}}\n")), [])
        for run, cond, shell in (("echo", "runner.os != 'Linux'", "bash"),
                                 ("exit 0", "runner.os != 'Windows'", "pwsh"),
                                 ("exit 1; echo", "runner.os != 'Linux'", "bash"),
                                 ("exit 1", "runner.os != 'Linux' || true", "bash"),
                                 ("exit 1", "runner.os != 'macOS'", "bash"),
                                 ("exit 1", "runner.os != 'Linux'", "python")):
            with self.subTest(run=run, cond=cond, shell=shell):
                self.assertTrue(self.l8(self.job(self.LABELS, f"- run: {run}\n  shell: {shell}\n  if: {cond}\n")))

    def test_other_shell_refused(self):
        self.assertTrue(self.l8(self.job(self.WIN, "- run: echo\n  shell: python\n  if: runner.os == 'Linux'\n")))

    def test_accepted_forms(self):
        self.assertEqual(self.l8(self.job(
            self.LABELS, "- run: echo\n  shell: bash\n  if: ${{ runner.os == 'Linux' && always() }}\n")), [])
        self.assertEqual(self.l8(self.job(
            self.LABELS, "- run: echo\n  shell: bash\n  if: runner.os == 'Linux'\n"
            "- run: echo\n  shell: pwsh\n  if: runner.os == 'Windows'\n"
            "- uses: actions/upload-artifact@" + SHA + "\n")), [])

    def test_missing_shell_refused_in_windows_capable_jobs(self):
        step = "  steps:\n    - run: echo\n"
        self.assertTrue(self.l8(wf("j:\n  runs-on: [self-hosted, Windows]\n" + step)))
        self.assertTrue(self.l8(wf("j:\n  runs-on: ${{ fromJSON(inputs.linux_labels) }}\n" + step)))
        self.assertTrue(self.l8(wf('j:\n  runs-on: [self-hosted, "${{ matrix.os }}"]\n'
                                   "  strategy:\n    matrix:\n      os: [Linux]\n" + step)))

    def test_windows_only_literal_takes_pwsh_without_if(self):
        self.assertEqual(self.l8(wf("j:\n  runs-on: [self-hosted, Windows]\n  steps:\n"
                                    "    - run: echo\n      shell: pwsh\n")), [])

    def test_linux_only_literal_job_needs_no_shell(self):
        self.assertEqual(self.l8(wf("j:\n  runs-on: [self-hosted, Linux]\n  steps:\n    - run: echo\n")), [])

    def test_implies_os(self):
        self.assertTrue(lw.implies_os("runner.os == 'Linux'", "Linux"))
        self.assertTrue(lw.implies_os("${{ runner.os == 'Linux' && failure() }}", "Linux"))
        self.assertFalse(lw.implies_os("runner.os == 'Linux' || true", "Linux"))
        self.assertFalse(lw.implies_os("failure() && runner.os == 'Linux'", "Linux"))
        self.assertFalse(lw.implies_os("${{ runner.os == 'Linux' && a }} b ${{ c }}", "Linux"))
        self.assertFalse(lw.implies_os(None, "Linux"))


class L9OracleAndRealLogNames(unittest.TestCase):
    NAMES = ("BLFX_ORACLE_TESTS", "BLFX_ORACLE_LIBRARY", "BLFX_REALFILE_TESTS", "BLFX_REALFILE_DIR")

    def test_each_name_in_each_place_refused(self):
        for name in self.NAMES:
            places = {
                "env": linux_steps(f"- env:\n    X: {name}\n  run: echo\n"),
                "run": linux_steps(f"- run: |\n    echo a\n    cmake -D{name}=ON .\n"),
                "with": linux_steps(f"- uses: ./x\n  with:\n    args: -D{name}=OFF\n"),
                "comment": "# " + name + " never runs in CI\n" + linux_steps("- run: echo\n"),
                "lower case": linux_steps(f"- run: echo {name.lower()}\n"),
            }
            for where, text in places.items():
                with self.subTest(name=name, where=where):
                    self.assertIn("L9", rules(text))

    def test_prefix_alone_accepted(self):
        self.assertNotIn("L9", rules(linux_steps("- run: echo BLFX_ORACLE BLFX_REALFILE\n")))


class L10Fetching(unittest.TestCase):
    def test_refused(self):
        for cmd in ("curl -O x", "wget x", "Invoke-WebRequest x", "iwr x", "irm x", "Start-BitsTransfer x",
                    "git clone x", "git -c a=b clone x", "CURL.EXE -s x", "echo a && curl -s x"):
            with self.subTest(cmd=cmd):
                self.assertIn("L10", rules(linux_steps(f"- run: |\n    echo a\n    {cmd}\n")))

    def test_accepted(self):
        for text in (linux_steps("- run: echo curlew xcurl iwrx clones gitclone\n"),
                     linux_steps("- env:\n    TOOL: curl\n  run: echo\n"),
                     "# curl is never used here\n" + linux_steps("- run: echo\n")):
            with self.subTest(text=text):
                self.assertNotIn("L10", rules(text))


IN_CI = os.environ.get("GITHUB_ACTIONS") == "true"
NO_YAML = "PyYAML is not importable in this Python; the parsed layer runs in CI"
# ci-ok's one check step, fed the needed jobs' results only through env.
CI_OK_CHECK_STEP = ("      - id: check\n        name: Every needed job succeeded\n        env:\n"
                    "          RESULTS: ${{ toJSON(needs) }}\n        run: |\n"
                    + textwrap.indent(lw.CI_OK_CHECK_RUN, " " * 10))
# ci-ok's checkout, between the check and the hold, pinned whole.
CI_OK_CHECKOUT_STEP = (f"      - name: Checkout\n        uses: actions/checkout@{SHA}\n        with:\n"
                       "          persist-credentials: false\n          submodules: false\n")
# ci-ok's release-hold step, pinned whole (id, keys, shell, run, env).
CI_OK_HOLD_STEP = ("      - name: Release hold\n        id: release-hold\n        shell: bash\n"
                   "        env:\n          HEAD_REF: ${{ github.head_ref }}\n"
                   "          REF_NAME: ${{ github.ref_name }}\n"
                   "          REPOSITORY: ${{ github.repository }}\n"
                   "          GH_TOKEN: ${{ github.token }}\n"
                   "        run: /usr/bin/python3 -I ci/release_hold.py\n")


class L12Needs(unittest.TestCase):
    """ci-ok needs every job of its file except build-x86 (the experimental
    32-bit Windows job: allowed to fail, never in ci-ok's needs)."""

    @staticmethod
    def text(needs, extra=()):
        jobs = ""
        for j in ["a", *extra]:
            jobs += f"  {j}:\n    runs-on: [self-hosted, Linux]\n    steps:\n      - run: echo\n"
        jobs += ("  ci-ok:\n    needs: [" + ", ".join(needs) + "]\n    if: always()\n"
                 "    runs-on: [self-hosted, Linux]\n    steps:\n" + CI_OK_CHECK_STEP + CI_OK_CHECKOUT_STEP
                 + CI_OK_HOLD_STEP)
        return "on: push\njobs:\n" + jobs

    def l12(self, text):
        with mock.patch.object(lw, "lint_parsed", lambda *a: []):
            return [f for f in lw.lint_text("ci.yml", text) if f.rule == "L12"]

    def test_missing_job_refused(self):
        self.assertTrue(self.l12(self.text(["a"], extra=["b"])))
        self.assertTrue(self.l12(self.text(["a"], extra=["fuzz", "build-x86"])))

    def test_exempt_job_in_needs_refused(self):
        self.assertTrue(self.l12(self.text(["a", "build-x86"], extra=["build-x86"])))

    def test_scalar_and_list_forms(self):
        self.assertEqual(self.l12(self.text(["a"])), [])
        self.assertEqual(self.l12(self.text(["a"]).replace("needs: [a]", "needs: a")), [])
        self.assertEqual(self.l12(self.text(["a"]).replace("needs: [a]", "needs:\n      - a")), [])
        self.assertTrue(self.l12(self.text(["a"]).replace("    needs: [a]\n", "")))

    def test_exempt_job_left_out_accepted(self):
        self.assertEqual(self.l12(self.text(["a", "b"], extra=["b", "build-x86"])), [])

    def test_no_ci_ok_job(self):
        self.assertEqual(self.l12(linux_steps("- run: echo\n")), [])

    # job ids compare case-folded on both sides
    def test_needs_compared_case_folded(self):
        self.assertEqual(self.l12(self.text(["a", "Build-Linux"], extra=["build-linux"])), [])
        self.assertEqual(self.l12(self.text(["a", "build-linux"], extra=["Build-Linux"])), [])
        self.assertEqual(self.l12(self.text(["a"], extra=["Build-X86"])), [])
        self.assertTrue(self.l12(self.text(["a", "BUILD-x86"], extra=["build-x86"])))

    # continue-on-error on ci-ok, a job it needs, or their steps
    COE = {
        "needed job": ("  a:\n", "  a:\n    continue-on-error: true\n"),
        "needed job, false": ("  a:\n", "  a:\n    continue-on-error: false\n"),
        "needed job, expression": ("  a:\n", "  a:\n    continue-on-error: ${{ matrix.x }}\n"),
        "step of a needed job": ("  a:\n    runs-on: [self-hosted, Linux]\n    steps:\n      - run: echo\n",
                                 "  a:\n    runs-on: [self-hosted, Linux]\n    steps:\n      - run: echo\n"
                                 "        continue-on-error: true\n"),
        "ci-ok itself": ("  ci-ok:\n", "  ci-ok:\n    continue-on-error: true\n"),
        "step of ci-ok": ("      - id: check\n", "      - id: check\n        Continue-On-Error: true\n"),
    }

    def coe(self, label, base):
        old, new = self.COE[label]
        self.assertEqual(base.count(old), 1, label)
        return base.replace(old, new)

    def test_continue_on_error_refused(self):
        base = self.text(["a"])
        for label in self.COE:
            with self.subTest(case=label):
                found = self.l12(self.coe(label, base))
                self.assertTrue(any("continue-on-error" in f.text for f in found), [str(f) for f in found])

    def test_continue_on_error_through_folded_needs(self):
        text = self.text(["a", "Build-Linux"], extra=["build-linux"])
        text = text.replace("  build-linux:\n", "  build-linux:\n    continue-on-error: true\n")
        found = self.l12(text)
        self.assertTrue(any("job 'build-linux' sets continue-on-error" in f.text for f in found),
                        [str(f) for f in found])

    def test_continue_on_error_on_the_exempt_job_accepted(self):
        text = self.text(["a"], extra=["build-x86"])
        text = text.replace("  build-x86:\n", "  build-x86:\n    continue-on-error: true\n")
        self.assertEqual(self.l12(text), [])


def ci_ok_case(label):
    """L12 fixtures for the identity, file and condition of the ci-ok job:
    (workflow file name, text, message fragment the finding must carry)."""
    base = L12Needs.text(["a"])
    ci_ok = "  ci-ok:\n    needs: [a]\n    if: always()\n"
    spoof = "  spoof:\n    name: ci-ok\n    runs-on: [self-hosted, Linux]\n    steps:\n      - run: echo\n"

    def job(new):
        assert base.count(ci_ok) == 1
        return base.replace(ci_ok, new)

    cases = {
        # another job reported as ci-ok beside the real one
        "spoof job": ("ci.yml", base.replace("  ci-ok:\n", spoof + "  ci-ok:\n").replace(
            "needs: [a]", "needs: [a, spoof]"), "one of 2 jobs reported as ci-ok"),
        "spoof job, quoted upper-case name": ("ci.yml", base.replace("  ci-ok:\n", spoof.replace(
            "name: ci-ok", "Name: ' CI-OK '") + "  ci-ok:\n").replace("needs: [a]", "needs: [a, spoof]"),
            "one of 2 jobs reported as ci-ok"),
        "spoof job, expression name": ("ci.yml", base.replace("  ci-ok:\n", spoof.replace(
            "name: ci-ok", "name: ci-${{ 'ok' }}") + "  ci-ok:\n").replace("needs: [a]", "needs: [a, spoof]"),
            "one of 2 jobs reported as ci-ok"),
        "renamed ci-ok": ("ci.yml", job(ci_ok + "    name: all green\n"), "no name: other than ci-ok"),
        "ci-ok renamed by an expression": ("ci.yml", job(ci_ok + "    name: ${{ 'ci-ok' }}\n"),
                                           "no name: other than ci-ok"),
        "ci-ok in pr-title.yml": ("pr-title.yml", base, "only ci.yml may hold"),
        "job named ci-ok in pr-title.yml": ("pr-title.yml", L12Needs.text(["a"]).replace(
            "  ci-ok:\n", spoof + "  ci-ok:\n").replace("  ci-ok:\n    needs", "  other:\n    needs"),
            "only ci.yml may hold"),
        "ci-ok in ci.yaml": ("ci.yaml", base, "only ci.yml may hold"),
        "missing always()": ("ci.yml", job("  ci-ok:\n    needs: [a]\n"), "if: must be always()"),
        "success()": ("ci.yml", job("  ci-ok:\n    needs: [a]\n    if: success()\n"), "if: must be always()"),
        "always() && a ref test": ("ci.yml", job("  ci-ok:\n    needs: [a]\n"
                                                 "    if: always() && github.ref == 'refs/heads/main'\n"),
                                   "if: must be always()"),
        "always() && !cancelled()": ("ci.yml", job("  ci-ok:\n    needs: [a]\n    if: always() && !cancelled()\n"),
                                     "if: must be always()"),
        "guard without its parentheses": ("ci.yml", job(f"  ci-ok:\n    needs: [a]\n    if: always() && {SAME_REPO}\n"),
                                          "if: must be always()"),
        "two if keys": ("ci.yml", job("  ci-ok:\n    needs: [a]\n    if: always()\n    If: always()\n"),
                        "if: must be always()"),
    }
    # ci-ok's steps: no step if:, one check step fed RESULTS from its own env.
    chk = "      - id: check\n"
    step_env = "        env:\n          RESULTS: ${{ toJSON(needs) }}\n"
    results = "RESULTS: ${{ toJSON(needs) }}"

    def edit(old, new, text=None):
        text = base if text is None else text
        assert text.count(old) == 1, old
        return text.replace(old, new)

    has_if = "has an if:"
    one_check = "exactly one step of ci-ok must have id: check"
    holds = "the check step's env must hold RESULTS"
    cases.update({
        "if: false on the check step": ("ci.yml", edit(chk, chk + "        if: false\n"), has_if),
        "If: on the check step": ("ci.yml", edit(chk, chk + "        If: ${{ false }}\n"), has_if),
        "empty if: on the check step": ("ci.yml", edit(chk, "      - if:\n        id: check\n"), has_if),
        "if: on another ci-ok step": ("ci.yml", base + "      - run: echo\n        if: always()\n", has_if),
        "RESULTS as a JSON literal": ("ci.yml", edit(results, "RESULTS: '{\"a\": {\"result\": \"success\"}}'"),
                                      holds),
        "RESULTS of one job": ("ci.yml", edit(results, "RESULTS: ${{ toJSON(needs.a) }}"), holds),
        "check step without env": ("ci.yml", edit(step_env, ""), holds),
        "RESULTS moved to job env": ("ci.yml", edit(ci_ok, ci_ok + "    env:\n      " + results + "\n",
                                                    edit(step_env, "")), "job 'ci-ok' env defines RESULTS"),
        "results also in job env": ("ci.yml", edit(ci_ok, ci_ok + "    env:\n      results: x\n"),
                                    "job 'ci-ok' env defines RESULTS"),
        "job env as an expression": ("ci.yml", edit(ci_ok, ci_ok + "    env: ${{ fromJSON(inputs.e) }}\n"),
                                     "job 'ci-ok' env is not a mapping"),
        "RESULTS at workflow env": ("ci.yml", edit("on: push\n", "on: push\nenv:\n  Results: x\n"),
                                    "the workflow env defines RESULTS"),
        "two id: check steps": ("ci.yml", base + "      - id: check\n        run: echo\n", one_check),
        "no check step": ("ci.yml", edit(chk, "      - id: verify\n"), one_check),
    })
    # ci-ok's release-hold step: present once, its keys, shell, run and env pinned.
    hold_id = "        id: release-hold\n"
    hold_run = "        run: /usr/bin/python3 -I ci/release_hold.py\n"
    hold_shell = "        shell: bash\n"
    one_hold = "exactly one step of ci-ok must have id: release-hold"
    hold_keys = "the release-hold step may hold only"
    hold_sh = "the release-hold step must set shell: bash"
    hold_cmd = "the release-hold step must run exactly"
    hold_env = "the release-hold step's env must be exactly"
    cases.update({
        "no release-hold step": ("ci.yml", edit(CI_OK_HOLD_STEP, ""), one_hold),
        "release-hold step renamed": ("ci.yml", edit(hold_id, "        id: hold\n"), one_hold),
        "two release-hold steps": ("ci.yml", base + CI_OK_HOLD_STEP, one_hold),
        "if: on the release-hold step": ("ci.yml", edit(hold_id, hold_id + "        if: false\n"), has_if),
        "release-hold if: on head ref": ("ci.yml", edit(hold_id, hold_id + "        if: github.head_ref != ''\n"),
                                         has_if),
        "release-hold continue-on-error": ("ci.yml", edit(hold_id, hold_id + "        continue-on-error: true\n"),
                                           "sets continue-on-error"),
        "release-hold || true": ("ci.yml", edit(hold_run, "        run: /usr/bin/python3 -I ci/release_hold.py || true\n"),
                                 hold_cmd),
        "release-hold other script": ("ci.yml", edit(hold_run, "        run: python3 -I ci/env_tripwire.py\n"),
                                      hold_cmd),
        "release-hold block run": ("ci.yml", edit(hold_run, "        run: |\n          /usr/bin/python3 -I ci/release_hold.py\n"
                                                            "          exit 0\n"), hold_cmd),
        "release-hold without run": ("ci.yml", edit(hold_run, ""), hold_cmd),
        "release-hold working-directory": ("ci.yml", edit(hold_id, hold_id + "        working-directory: x\n"),
                                           hold_keys),
        "release-hold uses": ("ci.yml", edit(hold_id, hold_id + "        uses: ./x\n"), hold_keys),
        "release-hold other shell": ("ci.yml", edit(hold_shell, "        shell: sh\n"), hold_sh),
        "release-hold shell template": ("ci.yml", edit(hold_shell, "        shell: true {0}\n"), hold_sh),
        "release-hold without shell": ("ci.yml", edit(hold_shell, ""), hold_sh),
        "release-hold head ref literal": ("ci.yml", edit("HEAD_REF: ${{ github.head_ref }}", "HEAD_REF: main"),
                                          hold_env),
        "release-hold head ref of base": ("ci.yml", edit("HEAD_REF: ${{ github.head_ref }}",
                                                         "HEAD_REF: ${{ github.base_ref }}"), hold_env),
        "release-hold ref name dropped": ("ci.yml", edit("          REF_NAME: ${{ github.ref_name }}\n", ""),
                                          hold_env),
        "release-hold token dropped": ("ci.yml", edit("          GH_TOKEN: ${{ github.token }}\n", ""), hold_env),
        "release-hold head ref lower case": ("ci.yml", edit("HEAD_REF:", "head_ref:"), hold_env),
        "release-hold extra env": ("ci.yml", edit("          GH_TOKEN:", "          PATH: /tmp\n          GH_TOKEN:"),
                                   hold_env),
        "release-hold env as an expression": ("ci.yml", edit(
            "        env:\n          HEAD_REF: ${{ github.head_ref }}\n          REF_NAME: ${{ github.ref_name }}\n"
            "          REPOSITORY: ${{ github.repository }}\n          GH_TOKEN: ${{ github.token }}\n",
            "        env: ${{ fromJSON(inputs.e) }}\n"), hold_env),
    })
    # ci-ok's step order and checkout, and what its steps inherit.
    order = "the steps of ci-ok must be exactly check, checkout, release-hold, in that order"
    co_with = "the ci-ok checkout step's with must be exactly"
    co_keys = "the ci-ok checkout step may hold only"
    job_keys = "the ci-ok job may hold only"
    co_with_text = "        with:\n          persist-credentials: false\n          submodules: false\n"
    co_uses = f"        uses: actions/checkout@{SHA}\n"
    wf_defaults = "the workflow's defaults may hold only run.shell: bash"

    def inherit(name):
        # The parsed layer folds keys and names the key folded: match the part
        # both layers share (L12CiOkJob checks the name in the line layer).
        return "every ci-ok step would inherit it"
    cases.update({
        "release-hold step first": ("ci.yml", edit(CI_OK_CHECK_STEP + CI_OK_CHECKOUT_STEP + CI_OK_HOLD_STEP,
                                                   CI_OK_HOLD_STEP + CI_OK_CHECK_STEP + CI_OK_CHECKOUT_STEP), order),
        "checkout after the hold": ("ci.yml", edit(CI_OK_CHECKOUT_STEP + CI_OK_HOLD_STEP,
                                                   CI_OK_HOLD_STEP + CI_OK_CHECKOUT_STEP), order),
        "no checkout": ("ci.yml", edit(CI_OK_CHECKOUT_STEP, ""), order),
        "two checkouts": ("ci.yml", edit(CI_OK_CHECKOUT_STEP, CI_OK_CHECKOUT_STEP * 2), order),
        "extra step at the end": ("ci.yml", base + "      - run: echo\n", order),
        "extra step before the hold": ("ci.yml", edit(CI_OK_HOLD_STEP, "      - run: cp x ci/release_hold.py\n"
                                                      + CI_OK_HOLD_STEP), order),
        "checkout with an id": ("ci.yml", edit(co_uses, co_uses + "        id: co\n"), order),
        "checkout another action": ("ci.yml", edit(co_uses, "        uses: ./checkout\n"), order),
        "checkout ref": ("ci.yml", edit(co_with_text, co_with_text + "          ref: main\n"), co_with),
        "checkout repository": ("ci.yml", edit(co_with_text, co_with_text + "          repository: x/y\n"), co_with),
        "checkout path": ("ci.yml", edit(co_with_text, co_with_text + "          path: sub\n"), co_with),
        "checkout credentials kept": ("ci.yml", edit("          persist-credentials: false\n",
                                                     "          persist-credentials: true\n"), co_with),
        "checkout submodules": ("ci.yml", edit("          submodules: false\n", "          submodules: recursive\n"),
                                co_with),
        "checkout without with": ("ci.yml", edit(co_with_text, ""), co_with),
        "checkout with an expression": ("ci.yml", edit(co_with_text, "        with: ${{ fromJSON(inputs.w) }}\n"),
                                        co_with),
        "checkout env": ("ci.yml", edit(co_uses, co_uses + "        env:\n          X: y\n"), co_keys),
        "checkout if": ("ci.yml", edit(co_uses, co_uses + "        if: false\n"), has_if),
        "job defaults shell": ("ci.yml", edit(ci_ok, ci_ok + "    defaults:\n      run:\n        shell: bash\n"),
                               job_keys),
        "job defaults working-directory": ("ci.yml", edit(ci_ok, ci_ok + "    defaults:\n      run:\n"
                                                                         "        working-directory: x\n"), job_keys),
        "job container": ("ci.yml", edit(ci_ok, ci_ok + "    container: ubuntu\n"), job_keys),
        "job strategy": ("ci.yml", edit(ci_ok, ci_ok + "    strategy:\n      matrix:\n        x: [1]\n"), job_keys),
        "job env PATH": ("ci.yml", edit(ci_ok, ci_ok + "    env:\n      PATH: /tmp\n"), inherit("PATH")),
        "job env BASH_ENV": ("ci.yml", edit(ci_ok, ci_ok + "    env:\n      BASH_ENV: x\n"), inherit("BASH_ENV")),
        "job env ENV": ("ci.yml", edit(ci_ok, ci_ok + "    env:\n      ENV: x\n"), inherit("ENV")),
        "job env GH_HOST": ("ci.yml", edit(ci_ok, ci_ok + "    env:\n      GH_HOST: x\n"), inherit("GH_HOST")),
        "job env https_proxy": ("ci.yml", edit(ci_ok, ci_ok + "    env:\n      https_proxy: x\n"),
                                inherit("https_proxy")),
        "job env other name": ("ci.yml", edit(ci_ok, ci_ok + "    env:\n      X: y\n"), inherit("X")),
        "workflow env PATH": ("ci.yml", edit("on: push\n", "on: push\nenv:\n  PATH: /tmp\n"), inherit("PATH")),
        "workflow env GH_TOKEN": ("ci.yml", edit("on: push\n", "on: push\nenv:\n  GH_TOKEN: x\n"),
                                  inherit("GH_TOKEN")),
        "workflow env HTTPS_PROXY": ("ci.yml", edit("on: push\n", "on: push\nenv:\n  HTTPS_PROXY: x\n"),
                                     inherit("HTTPS_PROXY")),
        "workflow defaults working-directory": ("ci.yml", edit("on: push\n", "on: push\ndefaults:\n  run:\n"
                                                                             "    working-directory: x\n"), wf_defaults),
        "workflow defaults other shell": ("ci.yml", edit("on: push\n", "on: push\ndefaults:\n  run:\n"
                                                                       "    shell: sh\n"), wf_defaults),
        "workflow defaults shell template": ("ci.yml", edit("on: push\n", "on: push\ndefaults:\n  run:\n"
                                                                          "    shell: true {0}\n"), wf_defaults),
        "workflow defaults run as an expression": ("ci.yml", edit("on: push\n", "on: push\ndefaults:\n"
                                                                                "  run: ${{ fromJSON(x) }}\n"),
                                                   wf_defaults),
    })
    # The check step pinned whole, and no runner command file in any ci-ok run.
    chk_name = "      - id: check\n        name: Every needed job succeeded\n"
    chk_run_first = "          set -euo pipefail\n"
    chk_keys = "the check step may hold only"
    chk_env = "the check step's env may define only RESULTS"
    chk_cmd = "the check step must run exactly the pinned results check"
    runner_file = "a ci-ok step may not write runner command files"
    cases.update({
        "check writes GITHUB_ENV": ("ci.yml", edit(chk_run_first, chk_run_first
                                                   + "          echo HTTPS_PROXY=http://x >> \"$GITHUB_ENV\"\n"),
                                    runner_file),
        "check writes GITHUB_ENV, pin text": ("ci.yml", edit(chk_run_first, chk_run_first
                                                             + "          echo PATH=/tmp >> \"$GITHUB_ENV\"\n"),
                                              chk_cmd),
        "check writes github_path": ("ci.yml", edit(chk_run_first, chk_run_first
                                                    + "          echo /tmp >> \"${github_path:-$GITHUB_PATH}\"\n"),
                                     runner_file),
        "check writes GITHUB_OUTPUT": ("ci.yml", edit(chk_run_first, chk_run_first
                                                      + "          echo x=1 >> $GITHUB_OUTPUT\n"), runner_file),
        "check run passes always": ("ci.yml", edit("              sys.exit(1)\n          PY\n",
                                                   "              sys.exit(0)\n          PY\n"), chk_cmd),
        "check run re-indented": ("ci.yml", edit("                  bad[k] = r\n", "              bad[k] = r\n"),
                                  chk_cmd),
        "check run plain echo": ("ci.yml", edit("        run: |\n" + textwrap.indent(lw.CI_OK_CHECK_RUN, " " * 10),
                                                "        run: echo\n"), chk_cmd),
        "other step env beside RESULTS": ("ci.yml", edit("          RESULTS:", "          Y: z\n          RESULTS:"),
                                          chk_env),
        "check env extra name": ("ci.yml", edit("          RESULTS: ${{ toJSON(needs) }}\n",
                                                "          RESULTS: ${{ toJSON(needs) }}\n          Y: z\n"), chk_env),
        "check env HTTPS_PROXY": ("ci.yml", edit("          RESULTS: ${{ toJSON(needs) }}\n",
                                                 "          HTTPS_PROXY: http://x\n          RESULTS: ${{ toJSON(needs) }}\n"),
                                  chk_env),
        "check shell": ("ci.yml", edit(chk_name, chk_name + "        shell: sh -c 'exit 0' {0}\n"), chk_keys),
        "check working-directory": ("ci.yml", edit(chk_name, chk_name + "        working-directory: x\n"), chk_keys),
        "release-hold through PATH": ("ci.yml", edit("        run: /usr/bin/python3 -I ci/release_hold.py\n",
                                                     "        run: python3 -I ci/release_hold.py\n"), hold_cmd),
        "checkout pinned elsewhere": ("ci.yml", edit(
            "  a:\n    runs-on: [self-hosted, Linux]\n    steps:\n      - run: echo\n",
            "  a:\n    runs-on: [self-hosted, Linux]\n    steps:\n      - run: echo\n"
            "      - uses: actions/checkout@" + "0" * 40 + "\n        with:\n          persist-credentials: false\n"),
            "every actions/checkout in the file must pin the same commit"),
    })
    # The other required check, pr-title.yml's job.
    pr = pr_title_text()
    pr_if = f"    if: {SAME_REPO}\n"
    pr_step = "      - id: check\n"
    pr_if_only = "the pr-title job's if: may only be the same-repository guard"
    cases.update({
        "pr-title: if: always()": ("pr-title.yml", edit(pr_if, "    if: always()\n", pr), pr_if_only),
        "pr-title: guard and more": ("pr-title.yml", edit(pr_if, f"    if: ({SAME_REPO}) && github.actor != 'x'\n",
                                                          pr), pr_if_only),
        "pr-title: if: false": ("pr-title.yml", edit(pr_if, "    if: false\n", pr), pr_if_only),
        "pr-title: job continue-on-error": ("pr-title.yml", edit(pr_if, pr_if + "    continue-on-error: false\n",
                                                                 pr), "sets continue-on-error"),
        "pr-title: step continue-on-error": ("pr-title.yml", edit(pr_step, pr_step + "        continue-on-error: true\n",
                                                                  pr), "sets continue-on-error"),
        "pr-title: step if": ("pr-title.yml", edit(pr_step, pr_step + "        if: false\n", pr), has_if),
        "pr-title: step If": ("pr-title.yml", edit("      - id: pr-body\n",
                                                   "      - id: pr-body\n        If: ${{ always() }}\n", pr), has_if),
        "pr-title.yaml: step if": ("pr-title.yaml", edit(pr_step, pr_step + "        if: false\n", pr), has_if),
        "pr-title: renamed job, step if": ("pr-title.yml", edit("  pr-title:\n", "  title:\n",
                                                                edit(pr_step, pr_step + "        if: false\n", pr)),
                                           has_if),
        "pr-title: two if keys": ("pr-title.yml", edit(pr_if, pr_if + pr_if.replace("if:", "If:"), pr), pr_if_only),
    })
    return cases[label]


def pr_title_text():
    """pr-title.yml's job in the shape of the real file: the same-repository
    guard, two steps, no step if:."""
    return ("on: pull_request\njobs:\n  pr-title:\n"
            f"    if: {SAME_REPO}\n"
            "    runs-on: [self-hosted, Linux]\n    steps:\n"
            "      - id: check\n        run: echo\n"
            "      - id: pr-body\n        run: echo\n")


CI_OK_REFUSED = ("spoof job", "spoof job, quoted upper-case name", "spoof job, expression name", "renamed ci-ok",
                 "ci-ok renamed by an expression", "ci-ok in pr-title.yml", "job named ci-ok in pr-title.yml",
                 "ci-ok in ci.yaml", "missing always()", "success()", "always() && a ref test",
                 "always() && !cancelled()", "guard without its parentheses",
                 "if: false on the check step", "If: on the check step", "empty if: on the check step",
                 "if: on another ci-ok step", "RESULTS as a JSON literal", "RESULTS of one job",
                 "check step without env", "RESULTS moved to job env", "results also in job env",
                 "job env as an expression", "RESULTS at workflow env", "two id: check steps", "no check step",
                 "pr-title: if: always()", "pr-title: guard and more", "pr-title: if: false",
                 "pr-title: job continue-on-error", "pr-title: step continue-on-error", "pr-title: step if",
                 "pr-title: step If", "pr-title.yaml: step if", "pr-title: renamed job, step if",
                 "no release-hold step", "release-hold step renamed", "two release-hold steps",
                 "if: on the release-hold step", "release-hold if: on head ref", "release-hold continue-on-error",
                 "release-hold || true", "release-hold other script", "release-hold block run",
                 "release-hold without run", "release-hold working-directory", "release-hold uses",
                 "release-hold other shell", "release-hold shell template", "release-hold without shell",
                 "release-hold head ref literal", "release-hold head ref of base", "release-hold ref name dropped",
                 "release-hold token dropped", "release-hold extra env", "release-hold env as an expression",
                 "release-hold step first", "checkout after the hold", "no checkout", "two checkouts",
                 "extra step at the end", "extra step before the hold", "checkout with an id",
                 "checkout another action", "checkout ref", "checkout repository", "checkout path",
                 "checkout credentials kept", "checkout submodules", "checkout without with",
                 "checkout with an expression", "checkout env", "checkout if", "job defaults shell",
                 "job defaults working-directory", "job container", "job strategy", "job env PATH",
                 "job env BASH_ENV", "job env ENV", "job env GH_HOST", "job env https_proxy", "job env other name",
                 "workflow env PATH", "workflow env GH_TOKEN", "workflow env HTTPS_PROXY",
                 "workflow defaults working-directory", "workflow defaults other shell",
                 "workflow defaults shell template", "workflow defaults run as an expression",
                 "check writes GITHUB_ENV", "check writes GITHUB_ENV, pin text", "check writes github_path",
                 "check writes GITHUB_OUTPUT", "check run passes always", "check run re-indented",
                 "check run plain echo", "check env extra name", "check env HTTPS_PROXY", "check shell",
                 "check working-directory", "release-hold through PATH", "checkout pinned elsewhere",
                 "other step env beside RESULTS")
# Refused by the line layer only through its folded-key view; the parsed
# layer refuses the duplicate key itself (L11). An env name in another
# letter case is refused by the line layer only (the parsed layer folds
# keys); the script also fails when HEAD_REF or REF_NAME is missing.
CI_OK_LINE_ONLY = ("two if keys", "pr-title: two if keys", "release-hold head ref lower case")


def ci_ok_accepted():
    base = L12Needs.text(["a"])
    ci_ok = "    if: always()\n"
    return {
        "always()": base,
        "inside ${{ }}": base.replace(ci_ok, "    if: ${{ always() }}\n"),
        "with the guard": base.replace(ci_ok, f"    if: always() && ({SAME_REPO})\n"),
        "with the guard, spaced": base.replace(
            ci_ok, "    if: ${{   always()  &&  (" + SAME_REPO.replace(" || ", "\n      ||  ") + ") }}\n"),
        "named ci-ok": base.replace(ci_ok, ci_ok + "    name: CI-OK\n"),
        "a job named by an expression": base.replace(
            "  a:\n", "  a:\n    name: build (${{ matrix.os }})\n"),
        "no ci-ok in pr-title.yml": linux_steps("- run: echo\n"),
        "RESULTS spaced": base.replace("RESULTS: ${{ toJSON(needs) }}", "RESULTS: ${{   toJSON(needs)  }}"),
        "release-hold spaced and quoted": base.replace(
            "        run: /usr/bin/python3 -I ci/release_hold.py\n", "        run: '  /usr/bin/python3  -I ci/release_hold.py '\n").replace(
            "HEAD_REF: ${{ github.head_ref }}", "HEAD_REF: \"${{   github.head_ref }}\""),
        "release-hold without a name": base.replace("      - name: Release hold\n        id: release-hold\n",
                                                    "      - id: release-hold\n"),
        "checkout spelled differently": base.replace(
            "          persist-credentials: false\n          submodules: false\n",
            "          Submodules: 'false'\n          persist-credentials: False\n"),
        "workflow defaults run.shell bash": base.replace(
            "on: push\n", "on: push\ndefaults:\n  run:\n    shell: bash\n"),
        "workflow without defaults or env": base,
        "step if: on a needed job": base.replace(
            "  a:\n    runs-on: [self-hosted, Linux]\n    steps:\n      - run: echo\n",
            "  a:\n    runs-on: [self-hosted, Linux]\n    steps:\n      - run: echo\n        if: false\n"),
        "pr-title job": pr_title_text(),
        "pr-title job, guard inside ${{ }}": pr_title_text().replace(
            f"    if: {SAME_REPO}\n", f"    if: ${{{{ {SAME_REPO} }}}}\n"),
        "pr-title job without if:": pr_title_text().replace(f"    if: {SAME_REPO}\n", ""),
    }


class L12CiOkJob(unittest.TestCase):
    """Which job answers the required check, where it may live, and its if:
    (a renamed, duplicated or conditional ci-ok can leave the check passing
    after a failure)."""

    def l12(self, name, text):
        with mock.patch.object(lw, "lint_parsed", lambda *a: []):
            return [f for f in lw.lint_text(name, text) if f.rule == "L12"]

    def test_refused(self):
        for label in CI_OK_REFUSED + CI_OK_LINE_ONLY:
            name, text, fragment = ci_ok_case(label)
            with self.subTest(case=label):
                found = self.l12(name, text)
                self.assertTrue(any(fragment in f.text for f in found), [str(f) for f in found])

    def test_accepted(self):
        for label, text in ci_ok_accepted().items():
            name = "pr-title.yml" if "pr-title" in label else "ci.yml"
            with self.subTest(case=label):
                self.assertEqual([str(f) for f in self.l12(name, text)], [])

    def test_inherited_env_named(self):
        for label, key in (("job env PATH", "PATH"), ("job env https_proxy", "https_proxy"),
                           ("workflow env GH_TOKEN", "GH_TOKEN")):
            name, text, _ = ci_ok_case(label)
            with self.subTest(case=label):
                found = [f.text for f in self.l12(name, text)]
                self.assertTrue(any(f"env defines {key}:" in t for t in found), found)

    def test_may_be_ci_ok(self):
        for n in ("ci-ok", " CI-OK ", "${{ x }}", "ci-${{ x }}", "${{ x }}-ok", "c${{ x }}", "${{ x "):
            with self.subTest(name=n):
                self.assertTrue(lw._may_be_ci_ok(n))
        for n in ("ci-ok2", "build (${{ matrix.os }})", "ci ok", "x${{ y }}"):
            with self.subTest(name=n):
                self.assertFalse(lw._may_be_ci_ok(n))


class ParsedLayerAvailable(unittest.TestCase):
    def test_pyyaml_present_in_ci(self):
        # In CI the parsed layer must run, not be skipped.
        if not IN_CI:
            self.skipTest("only checked under GITHUB_ACTIONS=true")
        self.assertIsNotNone(lw._yaml)


class ParsedLayerWithoutYaml(unittest.TestCase):
    """The import fallback, simulated."""

    def test_fails_closed_in_ci(self):
        with mock.patch.object(lw, "_yaml", None), mock.patch.dict(os.environ, {"GITHUB_ACTIONS": "true"}):
            got = lw.lint_parsed("ci.yml", "on: push\njobs: {}\n")
        self.assertEqual([f.rule for f in got], ["L11"])
        self.assertIn("PyYAML", got[0].text)

    def test_skips_with_one_notice_elsewhere(self):
        env = {k: v for k, v in os.environ.items() if k != "GITHUB_ACTIONS"}
        err = io.StringIO()
        with mock.patch.object(lw, "_yaml", None), mock.patch.object(lw, "_yaml_notice_given", False), \
                mock.patch.dict(os.environ, env, clear=True), mock.patch.object(sys, "stderr", err):
            a = lw.lint_parsed("ci.yml", "on: push\njobs: {}\n")
            b = lw.lint_parsed("ci.yml", "on: push\njobs: {}\n")
        self.assertEqual((a, b), ([], []))
        self.assertEqual(err.getvalue().count("PyYAML"), 1, err.getvalue())


@unittest.skipIf(getattr(lw, "_yaml", None) is None and not IN_CI, NO_YAML)
class ParsedLayer(unittest.TestCase):
    """L11 alone (lint_parsed, the line rules not run) against every shape
    that once slipped past the line rules, with the libyaml loader and the
    pure-Python one."""

    def loaders(self):
        base = [lw._yaml.SafeLoader]
        if getattr(lw._yaml, "CSafeLoader", None) is not None:
            base.append(lw._yaml.CSafeLoader)
        return [(b.__name__, lw._make_strict_loader(b)) for b in base]

    def texts(self, text, name="ci.yml"):
        out = []
        for lname, loader in self.loaders():
            with mock.patch.object(lw, "_StrictLoader", loader):
                got = lw.lint_parsed(name, text)
            self.assertEqual({f.rule for f in got} - {"L11"}, set())
            out.append((lname, [f.text for f in got]))
        return out

    def flagged(self, text, needle, name="ci.yml"):
        for lname, got in self.texts(text, name):
            with self.subTest(loader=lname):
                self.assertTrue(any(needle in t for t in got), f"{needle!r} not in {got} for {text!r}")

    def clean(self, text, name="ci.yml"):
        for lname, got in self.texts(text, name):
            with self.subTest(loader=lname):
                self.assertEqual(got, [], repr(text))

    # ---- the historical bypasses of the line layer

    def test_escaped_dollar_and_brace(self):
        for v in ('"echo \\x24{{ github.head_ref }}"', '"echo \\u0024{{ github.head_ref }}"',
                  '"echo \\U00000024{{ github.head_ref }}"', '"echo $\\x7B{ github.head_ref }}"',
                  '"echo $\\u007b{ github.head_ref }}"', '"echo $\\\n  {{ github.head_ref }}"'):
            self.flagged(RAW_HEAD + f"      - run: {v}\n", "(L3)")

    def test_alias_and_anchor(self):
        self.flagged(RAW_HEAD + "      - run: *p\n", "alias refused")
        self.flagged("x: &p echo ${{ github.head_ref }}\n" + RAW_HEAD + "      - run: *p\n", "anchor")
        self.flagged(RAW_HEAD + "      - run: &p echo\n", "anchor")

    def test_merge_key(self):
        self.flagged(RAW_HEAD + "      - name: x\n        <<: {run: echo}\n", "merge key")

    def test_explicit_tag(self):
        self.flagged(RAW_HEAD + "      - run: !!str echo\n", "tag")
        self.flagged(RAW_HEAD + "      - run: ! echo\n", "tag")

    def test_explicit_key(self):
        self.flagged(RAW_HEAD + "      - name: x\n        ? run\n        : echo ${{ github.head_ref }}\n", "(L3)")
        self.flagged(RAW_HEAD + "      - ? uses\n        : actions/checkout@v4\n", "(L2)")

    def test_escaped_quoted_key(self):
        self.flagged(RAW_HEAD + '      - name: x\n        "r\\u0075n": echo ${{ github.head_ref }}\n', "(L3)")
        self.flagged(RAW_HEAD + '      - "u\\x73es": actions/checkout@v4\n', "(L2)")

    def test_nel_ls_ps_hidden_key(self):
        for ch in ("\x85", "\u2028", "\u2029"):
            self.flagged(RAW_HEAD + f"      - name: x{ch}        run: echo ${{{{ github.head_ref }}}}\n", "(L3)")

    def test_quoted_continuation_at_column_0(self):
        self.flagged(RAW_HEAD + '      - run: "echo\n${{ github.head_ref }}"\n', "(L3)")
        self.flagged(RAW_HEAD + "      - run: 'echo\n${{ github.head_ref }}'\n", "(L3)")

    def test_form_feed_and_other_control_characters(self):
        for ch in ("\x0c", "\x0b", "\x1c"):
            self.flagged(RAW_HEAD + f"      - name: x{ch}\n        run: echo\n", "parse error")
            self.flagged(RAW_HEAD + f"      - run: echo a{ch}${{{{ github.head_ref }}}}\n", "parse error")

    # ---- blfx's own rules on decoded values: an escape hides the word from
    # the line layer (see test_line_layer_misses_escaped_spellings)

    ESCAPED = {
        "L1": ('on: "pull_request_t\\x61rget"\njobs: {}\n', "ci.yml"),
        "L5": (RAW_HEAD + '      - run: "python3 -I ci/ensure_v\\x63pkg.py"\n', "release-build.yml"),
        "L6": ('on: push\njobs:\n  call:\n    uses: ./.github/workflows/x.yml\n    secrets: "inh\\x65rit"\n',
               "ci.yml"),
        "L9": (RAW_HEAD + '      - run: "echo BLFX_ORACLE_T\\x45STS"\n', "ci.yml"),
        "L10": (RAW_HEAD + '      - run: "c\\x75rl -s x"\n', "ci.yml"),
    }

    def test_decoded_triggers(self):
        self.flagged(*self.ESCAPED["L1"][:1], "(L1)")
        self.flagged('on: [push, "workflow_r\\x75n"]\njobs: {}\n', "(L1)")

    def test_decoded_vcpkg(self):
        text, name = self.ESCAPED["L5"]
        self.flagged(text, "(L5)", name)
        self.flagged("on: push\njobs:\n  package:\n    uses: ./.github/workflows/release-build.yml\n"
                     '    with:\n      note: "run ci/ensure_v\\x63pkg.py"\n', "(L5)")
        # A build job that does not call release-build.yml may provision vcpkg.
        self.clean(RAW_HEAD + "      - run: python3 -I ci/ensure_vcpkg.py\n")

    def test_decoded_secrets_inherit(self):
        self.flagged(self.ESCAPED["L6"][0], "(L6)")
        self.clean("on: push\njobs:\n  call:\n    uses: ./.github/workflows/x.yml\n    secrets:\n"
                   "      A: ${{ secrets.A }}\n")

    def test_decoded_forbidden_names(self):
        self.flagged(self.ESCAPED["L9"][0], "(L9)")
        self.flagged(RAW_HEAD + '      - env:\n          "BLFX_REALFILE_D\\x49R": x\n        run: echo\n', "(L9)")
        self.flagged(RAW_HEAD + "      - uses: ./x\n        with:\n          args: -Dblfx_oracle_library=x\n", "(L9)")

    def test_decoded_fetch_words(self):
        self.flagged(self.ESCAPED["L10"][0], "(L10)")
        for v in ('"git cl\\x6fne x"', '"Invoke-WebR\\x65quest x"', '"echo a; \\x77get x"'):
            self.flagged(RAW_HEAD + f"      - run: {v}\n", "(L10)")

    def test_runs_on(self):
        text = ("on: push\njobs:\n  j:\n    runs-on: [self-hosted, release]\n    steps:\n"
                "      - run: echo\n        shell: bash\n        if: runner.os == 'Linux'\n")
        self.flagged(text, "(L4)")
        self.clean(text, "release.yml")

    # ---- the parsed layer's own refusals

    def test_duplicate_keys(self):
        self.flagged(RAW_HEAD + "      - run: echo\n        run: echo ${{ github.head_ref }}\n", "duplicate key")
        self.flagged(RAW_HEAD + "      - run: echo\n        Run: echo ${{ github.head_ref }}\n", "duplicate key")

    def test_non_string_keys(self):
        for k in ("true", "1", "~"):
            self.flagged(RAW_HEAD + f"      - run: echo\n        {k}: x\n", "not a string")
        self.flagged(RAW_HEAD + "      - run: echo\n        ? [a]\n        : x\n", "not a string")

    def test_non_string_values(self):
        for step in ("- run: 123\n", "- run: true\n", "- run: [echo]\n", "- run:\n",
                     "- uses: true\n", "- run: echo\n  shell: 1\n"):
            self.flagged(RAW_HEAD + textwrap.indent(step, "      "), "not a string")

    def test_case_folded_keys_still_checked(self):
        self.flagged(RAW_HEAD + "      - RUN: echo ${{ github.head_ref }}\n", "(L3)")
        self.flagged(RAW_HEAD + "      - Uses: actions/checkout@v4\n", "(L2)")

    def test_uses_pin(self):
        for ref in ("actions/checkout@v4", "docker://alpine:3", f'"actions/checkout@{SHA}\\n"',
                    "actions/checkout@" + SHA.upper()):
            self.flagged(RAW_HEAD + f"      - uses: {ref}\n", "(L2)")
        self.flagged("on: push\njobs:\n  call:\n    uses: org/repo/.github/workflows/x.yml@main\n", "(L2)")

    def test_run_anywhere(self):
        # Fail closed: a `run` string under any key is checked.
        self.flagged(RAW_HEAD + "      - uses: ./x\n        with:\n          run: ${{ github.head_ref }}\n", "(L3)")

    def test_checkout_credentials(self):
        co = f"      - uses: actions/checkout@{SHA}\n"
        self.flagged(RAW_HEAD + co, "(L7)")
        for v in ("true", "no", "off", "'False'", "0"):
            self.flagged(RAW_HEAD + co + f"        with:\n          persist-credentials: {v}\n", "(L7)")
        self.flagged(RAW_HEAD + f"      - uses: Actions/Checkout@{SHA}\n", "(L7)")

    def test_windows_shell(self):
        self.flagged(WIN_HEAD + "      - run: echo\n", "(L8)")
        self.flagged(WIN_HEAD + "      - run: echo\n        shell: bash\n", "(L8)")

    def test_shell_expression(self):
        for v in ('bash -c "${{ github.head_ref }} {0}"', "${{ matrix.shell }}",
                  '"bash \\x24{{ github.head_ref }} {0}"', '"bash $\\u007b{ inputs.x }} {0}"'):
            self.flagged(RAW_HEAD + f"      - run: echo\n        shell: {v}\n", "shell: value (L3)")
        self.flagged("on: push\ndefaults:\n  run:\n    shell: ${{ inputs.s }}\njobs: {}\n", "shell: value (L3)")

    def test_ci_ok_needs(self):
        self.flagged(L12Needs.text(["a"], extra=["b"]), "(L12)")
        self.flagged(L12Needs.text(["a", "build-x86"], extra=["build-x86"]), "(L12)")

    def test_ci_ok_needs_case_folded(self):
        for lname, got in self.texts(L12Needs.text(["a", "Build-Linux"], extra=["build-linux"])):
            with self.subTest(loader=lname):
                self.assertFalse([g for g in got if "(L12)" in g], got)

    def test_ci_ok_job_refused(self):
        for label in CI_OK_REFUSED:
            name, text, fragment = ci_ok_case(label)
            with self.subTest(case=label):
                self.flagged(text, fragment, name)
                self.flagged(text, "(L12)", name)

    def test_ci_ok_job_accepted(self):
        for label, text in ci_ok_accepted().items():
            name = "pr-title.yml" if "pr-title" in label else "ci.yml"
            with self.subTest(case=label):
                self.clean(text, name)

    def test_ci_ok_duplicate_if_key(self):
        name, text, _ = ci_ok_case("two if keys")
        self.flagged(text, "duplicate key 'If'", name)

    def test_ci_ok_continue_on_error(self):
        # Spellings the line reader does not read as a mapping: a flow
        # mapping step and a flow mapping job.
        flow_step = L12Needs.text(["a"]).replace(
            "  a:\n    runs-on: [self-hosted, Linux]\n    steps:\n      - run: echo\n",
            "  a:\n    runs-on: [self-hosted, Linux]\n    steps:\n      - {run: echo, continue-on-error: true}\n")
        flow_job = L12Needs.text(["a"]).replace(
            "  a:\n    runs-on: [self-hosted, Linux]\n    steps:\n      - run: echo\n",
            "  a: {runs-on: [self-hosted, Linux], continue-on-error: true, steps: [{run: echo}]}\n")
        for label, text in (("flow step", flow_step), ("flow job", flow_job)):
            with self.subTest(case=label):
                self.assertNotEqual(text, L12Needs.text(["a"]))
                self.flagged(text, "continue-on-error")
                self.assertFalse(L12Needs().l12(text), "the line layer reads this spelling: not a parsed-only case")

    # ---- accepted

    def test_accepted(self):
        co = f"      - uses: actions/checkout@{SHA} # v7\n        with:\n"
        for v in ("false", "False", "FALSE", "'false'", '"false"'):
            self.clean(RAW_HEAD + co + f"          persist-credentials: {v}\n")
        self.clean(RAW_HEAD + "      - uses: actions/checkout@" + SHA + "\n        with:\n"
                   "          Persist-Credentials: false\n")
        self.clean(RAW_HEAD + '      - env:\n          X: ${{ github.head_ref }}\n        run: |\n'
                   '          echo "$X" "${HOME}"\n          echo $VAR\n')
        self.clean("on: push\ndefaults:\n  run:\n    shell: bash\njobs:\n  j:\n    runs-on: [self-hosted, Linux]\n"
                   "    defaults:\n      run:\n        shell: bash\n    steps:\n      - run: echo\n"
                   "      - uses: ./local\n")
        self.clean(WIN_HEAD + "      - run: echo\n        shell: pwsh\n")
        self.clean(RAW_HEAD + "      - run: echo curlew xcurl iwrx clones gitclone BLFX_ORACLE\n"
                   "        env:\n          TOOL: curl\n")

    def test_real_workflows(self):
        for p in sorted((REPO / ".github" / "workflows").glob("*.yml")):
            with self.subTest(file=p.name):
                self.clean(p.read_text(encoding="utf-8"), p.name)

    def test_line_layer_misses_escaped_spellings(self):
        # Why the decoded checks above exist: the line layer alone passes
        # each escaped spelling, which GitHub decodes into the refused word.
        for rule, (text, name) in self.ESCAPED.items():
            with self.subTest(rule=rule), mock.patch.object(lw, "lint_parsed", lambda *a: []):
                self.assertNotIn(rule, [f.rule for f in lw.lint_text(name, text)])


class RealFiles(unittest.TestCase):
    def run_cli(self, path):
        return subprocess.run([sys.executable, "-I", str(SCRIPT), str(path)], capture_output=True,
                              text=True, stdin=subprocess.DEVNULL)

    def test_repository_workflows_are_clean(self):
        p = self.run_cli(REPO / ".github" / "workflows")
        self.assertEqual(p.returncode, 0, p.stdout + p.stderr)

    def test_crlf_copy_gives_the_same_scripts(self):
        # A Windows checkout or `git archive` export may carry CRLF; the
        # scripts the harness runs must not pick up a carriage return.
        for name in ("ci.yml", "pr-title.yml"):
            src = (REPO / ".github" / "workflows" / name).read_text(encoding="utf-8").replace("\r\n", "\n")
            with self.subTest(name=name), tempfile.TemporaryDirectory() as d:
                lf, crlf = Path(d) / "lf.yml", Path(d) / "crlf.yml"
                lf.write_bytes(src.encode("utf-8"))
                crlf.write_bytes(src.replace("\n", "\r\n").encode("utf-8"))
                a = [(x.job, x.step_id, x.shell, x.script) for x in lw.run_blocks(lf)]
                b = [(x.job, x.step_id, x.shell, x.script) for x in lw.run_blocks(crlf)]
                self.assertTrue(a)
                self.assertEqual([x for x in b if "\r" in x[3]], [])
                self.assertEqual(a, b)

    def test_crlf_copy_is_clean(self):
        for name in ("ci.yml", "pr-title.yml"):
            src = (REPO / ".github" / "workflows" / name).read_text(encoding="utf-8")
            crlf = src.replace("\r\n", "\n").replace("\n", "\r\n")
            with self.subTest(name=name):
                self.assertEqual([str(f) for f in lw.lint_text(name, crlf)], [])

    def edited(self, old, new, name="ci.yml"):
        src = (REPO / ".github" / "workflows" / name).read_text(encoding="utf-8").replace("\r\n", "\n")
        self.assertEqual(src.count(old), 1, old)
        with tempfile.TemporaryDirectory() as d:
            (Path(d) / name).write_text(src.replace(old, new), encoding="utf-8")
            return self.run_cli(d)

    def test_ci_ok_check_step_skipped(self):
        p = self.edited("        id: check\n", "        id: check\n        if: false\n")
        self.assertEqual(p.returncode, 1, p.stdout)
        self.assertIn("has an if:", p.stdout)

    def test_ci_ok_results_replaced(self):
        p = self.edited("          RESULTS: ${{ toJSON(needs) }}\n", "          RESULTS: '{}'\n")
        self.assertEqual(p.returncode, 1, p.stdout)
        self.assertIn("env must hold RESULTS", p.stdout)

    def test_ci_ok_results_at_workflow_env(self):
        p = self.edited("permissions:\n  contents: read\n\ndefaults:",
                        "permissions:\n  contents: read\n\nenv:\n  RESULTS: x\n\ndefaults:")
        self.assertEqual(p.returncode, 1, p.stdout)
        self.assertIn("the workflow env defines RESULTS", p.stdout)

    # The release hold in the real ci.yml: removed, skipped, made to pass, or
    # fed a literal branch, the linter fails.
    HOLD_STEP = ("      - name: Release hold\n        id: release-hold\n        shell: bash\n        env:\n"
                 "          HEAD_REF: ${{ github.head_ref }}\n          REF_NAME: ${{ github.ref_name }}\n"
                 "          REPOSITORY: ${{ github.repository }}\n          GH_TOKEN: ${{ github.token }}\n"
                 "        run: /usr/bin/python3 -I ci/release_hold.py\n")

    def test_release_hold_removed(self):
        p = self.edited(self.HOLD_STEP, "")
        self.assertEqual(p.returncode, 1, p.stdout)
        self.assertIn("exactly one step of ci-ok must have id: release-hold", p.stdout)

    def test_release_hold_skipped(self):
        p = self.edited("        id: release-hold\n", "        id: release-hold\n        if: false\n")
        self.assertEqual(p.returncode, 1, p.stdout)
        self.assertIn("has an if:", p.stdout)

    def test_release_hold_made_to_pass(self):
        p = self.edited("        run: /usr/bin/python3 -I ci/release_hold.py\n",
                        "        run: /usr/bin/python3 -I ci/release_hold.py || true\n")
        self.assertEqual(p.returncode, 1, p.stdout)
        self.assertIn("the release-hold step must run exactly", p.stdout)

    def test_release_hold_literal_branch(self):
        p = self.edited("          HEAD_REF: ${{ github.head_ref }}\n", "          HEAD_REF: main\n")
        self.assertEqual(p.returncode, 1, p.stdout)
        self.assertIn("the release-hold step's env must be exactly", p.stdout)

    def test_pr_title_step_skipped(self):
        p = self.edited("        id: pr-body\n", "        id: pr-body\n        if: false\n", "pr-title.yml")
        self.assertEqual(p.returncode, 1, p.stdout)
        self.assertIn("has an if:", p.stdout)

    def test_pr_title_job_condition(self):
        p = self.edited("  pr-title:\n    if: github.event_name", "  pr-title:\n    if: false && github.event_name",
                        "pr-title.yml")
        self.assertEqual(p.returncode, 1, p.stdout)
        self.assertIn("pr-title job's if:", p.stdout)

    def test_pr_title_continue_on_error(self):
        p = self.edited("        id: check\n", "        id: check\n        continue-on-error: true\n", "pr-title.yml")
        self.assertEqual(p.returncode, 1, p.stdout)
        self.assertIn("sets continue-on-error", p.stdout)

    def test_expression_on_line_2_of_a_real_run_block(self):
        marker = "        run: |\n          set -euo pipefail\n          python3 -I - <<'PY'\n"
        p = self.edited(marker, marker[:-len("          python3 -I - <<'PY'\n")]
                        + '          echo "${{ github.head_ref }}"\n          python3 -I - <<\'PY\'\n')
        self.assertEqual(p.returncode, 1, p.stdout)
        self.assertIn(": L3:", p.stdout)

    def test_real_log_switch_in_a_comment(self):
        p = self.edited("jobs:\n", "# BLFX_REALFILE_DIR\njobs:\n")
        self.assertEqual(p.returncode, 1, p.stdout)
        self.assertIn(": L9:", p.stdout)

    def test_job_missing_from_ci_ok(self):
        # ci-ok's needs line, whatever jobs it lists, without ci-scripts.
        src = (REPO / ".github" / "workflows" / "ci.yml").read_text(encoding="utf-8").replace("\r\n", "\n")
        line = next(ln for ln in src.split("\n") if ln.startswith("    needs: [gate, workflow-lint, ci-scripts"))
        p = self.edited(line + "\n", line.replace("ci-scripts, ", "").replace(", ci-scripts]", "]") + "\n")
        self.assertEqual(p.returncode, 1, p.stdout)
        self.assertIn(": L12:", p.stdout)

    def test_tsan_missing_from_ci_ok(self):
        # The ThreadSanitizer job is required: left out of ci-ok's needs, a
        # race it reports would not block a merge.
        p = self.edited(", tsan, version-consistency]\n", ", version-consistency]\n")
        self.assertEqual(p.returncode, 1, p.stdout)
        self.assertIn(": L12:", p.stdout)
        self.assertIn("missing: tsan", p.stdout)

    def test_ci_ok_condition_weakened(self):
        p = self.edited("    if: always() && (github.event_name", "    if: always() && !cancelled() && (github.event_name")
        self.assertEqual(p.returncode, 1, p.stdout)
        self.assertIn(": L12:", p.stdout)

    def test_ci_ok_renamed(self):
        p = self.edited("  ci-ok:\n", "  ci-ok:\n    name: all green\n")
        self.assertEqual(p.returncode, 1, p.stdout)
        self.assertIn(": L12:", p.stdout)

    def test_curl_step(self):
        old = "      - name: Unit tests of the CI scripts\n"
        p = self.edited(old, "      - run: curl -s x\n" + old)
        self.assertEqual(p.returncode, 1, p.stdout)
        self.assertIn(": L10:", p.stdout)

    def test_usage_errors(self):
        p = subprocess.run([sys.executable, "-I", str(SCRIPT)], capture_output=True, text=True,
                           stdin=subprocess.DEVNULL)
        self.assertEqual(p.returncode, 2)
        self.assertEqual(self.run_cli(REPO / "no-such-dir").returncode, 2)


SAME_REPO_IF = SAME_REPO


class JobShape(unittest.TestCase):
    """The shape the spec fixes for every job of ci.yml and pr-title.yml."""

    def jobs(self, name):
        doc = lw.parse_yaml((REPO / ".github" / "workflows" / name).read_text(encoding="utf-8"))
        return doc, dict(lw._jobs(doc))

    # job id -> (runner OS label, timeout-minutes); None for the package job,
    # which calls a reusable workflow (no runs-on, no timeout of its own).
    CI_JOBS = {
        "gate": ("Linux", "10"), "workflow-lint": ("Linux", "10"), "ci-scripts": ("Linux", "10"),
        "ci-ok": ("Linux", "10"), "build-linux": ("Linux", "60"), "build-windows": ("Windows", "60"),
        "package": None, "fuzz": ("Linux", "30"), "build-x86": ("Windows", "60"),
        "version-consistency": ("Linux", "10"), "tsan": ("Linux", "60"),
        "python-linux": ("Linux", "30"), "python-windows": ("Windows", "30"),
    }

    def test_ci_jobs(self):
        doc, jobs = self.jobs("ci.yml")
        self.assertEqual(sorted(jobs), sorted(self.CI_JOBS))
        for job_id, job in jobs.items():
            with self.subTest(job=job_id):
                shape = self.CI_JOBS[job_id]
                if shape is None:
                    self.assertNotIn("runs-on", job)
                    self.assertNotIn("timeout-minutes", job)
                else:
                    self.assertEqual(lw._list_values(job.get("runs-on")), ["self-hosted", shape[0]])
                    self.assertEqual(str(job.get("timeout-minutes")), shape[1])
                perms = job.get("permissions")
                # ci-ok's release-hold step lists the repository's labels.
                want = {"contents": "read", "issues": "read"} if job_id == "ci-ok" else {"contents": "read"}
                self.assertEqual(dict(perms), want)
                cond = str(job.get("if"))
                if job_id == "ci-ok":
                    self.assertEqual(cond, f"always() && ({SAME_REPO})")
                else:
                    self.assertEqual(cond, SAME_REPO)
                    if job_id != "gate":
                        self.assertEqual(lw._list_values(job.get("needs")), ["gate"])
                for st in lw._steps(job):
                    uses = lw._s(st.get("uses"))
                    if uses and uses.startswith("actions/checkout@"):
                        # Only a vendored-zlib leg checks out the submodule
                        # (the tsan job builds one vendored preset only, and
                        # the Python package is always built with zlib-ng).
                        if lw._s(st.get("if")) == "endsWith(matrix.preset, '-vendored')" or job_id in (
                                "tsan", "python-linux", "python-windows"):
                            self.assertEqual(str(st["with"].get("submodules")), "recursive")
                        else:
                            self.assertEqual(str(st["with"].get("submodules")), "false")
        # A job missing from ci-ok's needs would not block a merge.
        self.assertEqual(sorted(lw._list_values(jobs["ci-ok"].get("needs"))),
                         sorted(k for k in jobs if k != "ci-ok" and k not in lw.CI_OK_EXEMPT))
        conc = doc.get("concurrency")
        self.assertIn("github.run_id", str(conc.get("group")))
        self.assertEqual(dict(doc.get("permissions")), {"contents": "read"})

    def test_ci_ok_steps(self):
        # The needed jobs' results first (a failure there skips the rest and
        # fails the job), then a checkout for the script, then the hold.
        _, jobs = self.jobs("ci.yml")
        steps = lw._steps(jobs["ci-ok"])
        self.assertEqual([lw._s(s.get("id")) for s in steps], ["check", None, "release-hold"])
        self.assertTrue(is_checkout(steps[1]))
        self.assertEqual(lw._s(steps[1]["with"].get("persist-credentials")), "false")
        runs = [b for b in lw.run_blocks(REPO / ".github" / "workflows" / "ci.yml")
                if b.job == "ci-ok" and b.step_id == "release-hold"]
        self.assertEqual([b.script.strip() for b in runs], ["/usr/bin/python3 -I ci/release_hold.py"])

    def test_gate_runs_the_tripwire(self):
        _, jobs = self.jobs("ci.yml")
        runs = [b for b in lw.run_blocks(REPO / ".github" / "workflows" / "ci.yml") if b.job == "gate"]
        self.assertEqual([(b.step_id, b.script.strip()) for b in runs],
                         [("tripwire", "python3 -I ci/env_tripwire.py")])

    def test_pr_title_job(self):
        doc, jobs = self.jobs("pr-title.yml")
        self.assertEqual(sorted(jobs), ["pr-title"])
        job = jobs["pr-title"]
        # The job reads nothing from the repository: no job permissions, and
        # the workflow grants nothing.
        self.assertNotIn("permissions", job)
        self.assertEqual(str(doc.get("permissions")), "{}")
        self.assertEqual(str(job.get("if")), SAME_REPO)
        self.assertEqual(lw._list_values(job.get("runs-on")), ["self-hosted", "Linux"])
        steps = lw._steps(job)
        self.assertEqual([lw._s(s.get("id")) for s in steps], ["check", "pr-body"])
        self.assertEqual([s for s in steps if "uses" in s], [])
        # The pr-body step reads the PR's real label names (the retired
        # rebase-merge label must reach it to fail the PR).
        self.assertEqual(lw._s(steps[1]["env"].get("PR_LABELS")),
                         "${{ toJSON(github.event.pull_request.labels.*.name) }}")
        # A label added or removed re-runs the check (the retired
        # rebase-merge label fails it).
        types = lw._list_values(doc.get("on").get("pull_request").get("types"))
        self.assertTrue({"labeled", "unlabeled", "edited", "synchronize"} <= set(types), types)


WF = REPO / ".github" / "workflows"
TRIPWIRE_RUNS = ("python3 -I ci/env_tripwire.py", "py -3 -I ci/env_tripwire.py")
LINUX_PRESETS = ["linux-gcc-debug", "linux-gcc-release", "linux-gcc-asan", "linux-clang-asan",
                 "linux-gcc-cxx23", "linux-gcc-vendored", "linux-gcc-zlib-ng-vendored",
                 "linux-gcc-zlib-ng-asan-vendored"]
WINDOWS_PRESETS = ["win-msvc-debug", "win-msvc-release", "win-msvc-shared", "win-msvc-vendored",
                   "win-clang-cl-debug", "win-msvc-asan", "win-msvc-zlib-ng-vendored"]
FUZZ_PRESETS = ["linux-clang-fuzz", "linux-clang-fuzz-zlib-ng-vendored"]
# The checkout pair of a job whose matrix holds a preset named *-vendored:
# only those legs check out the submodules (vendors/zlib, vendors/zlib-ng).
VENDORED_CHECKOUTS = [("!endsWith(matrix.preset, '-vendored')", "false"),
                      ("endsWith(matrix.preset, '-vendored')", "recursive")]
VCPKG_ROOT_EXPR = "${{ steps.vcpkg.outputs.root }}"
SYMBOLIZER = "/usr/bin/llvm-symbolizer-18"


def load(name):
    doc = lw.parse_yaml((WF / name).read_text(encoding="utf-8"))
    return doc, dict(lw._jobs(doc))


def is_checkout(step):
    uses = lw._s(step.get("uses")) or ""
    return uses.lower().startswith("actions/checkout@")


def run_of(step):
    return lw._s(step.get("run")) or ""


def build_jobs(jobs):
    """The jobs that build or run blfx code in ci.yml: build-* legs, fuzz
    and tsan."""
    return {k: v for k, v in jobs.items() if k.startswith("build-") or k in ("fuzz", "tsan")}


def cmake_steps(jobs):
    """(job id, step) for every step that runs cmake --preset, cmake --build
    or ctest, directly or under setarch -R."""
    out = []
    for job_id, job in jobs.items():
        for st in lw._steps(job):
            r = run_of(st)
            if re.search(r"(?m)^\s*(setarch -R )?(cmake --preset|cmake --build|ctest )", r):
                out.append((job_id, st))
    return out


def configured_presets():
    data = json.loads((REPO / "CMakePresets.json").read_text(encoding="utf-8"))
    return {p["name"] for p in data["configurePresets"] if not p.get("hidden")}


def preset_library(name):
    """The compression library a configure preset names, its parents' cache
    variables included; None when it leaves the choice to blfx's default."""
    data = json.loads((REPO / "CMakePresets.json").read_text(encoding="utf-8"))
    by_name = {p["name"]: p for p in data["configurePresets"]}

    def variables(preset):
        parents = preset.get("inherits", [])
        out = {}
        for parent in reversed([parents] if isinstance(parents, str) else parents):
            out.update(variables(by_name[parent]))
        out.update(preset.get("cacheVariables", {}))
        return out

    v = variables(by_name[name])
    return {("OFF", "ON"): "zlib-ng", ("ON", "OFF"): "vendored zlib", ("OFF", "OFF"): "system zlib"}.get(
        (v.get("BLFX_USE_VENDORED_ZLIB", "OFF"), v.get("BLFX_USE_VENDORED_ZLIB_NG")))


class BuildJobs(unittest.TestCase):
    """The build legs, the package job and release-build.yml: what every
    leg must do, checked on the real files (each assertion here was shown
    failing on a mutated copy)."""

    def test_build_jobs_present(self):
        _, jobs = load("ci.yml")
        self.assertTrue({"build-linux", "build-windows"} <= set(build_jobs(jobs)))

    def test_source_archives_leave_the_oracle_out(self):
        # source-check guards git archive of the commit, which must not
        # hold the differential test.
        lines = (REPO / ".gitattributes").read_text(encoding="utf-8").splitlines()
        self.assertIn("tests/oracle/ export-ignore", [ln.strip() for ln in lines])

    def test_tripwire_first_after_checkout(self):
        # Every leg that builds or runs blfx code, and every release-build
        # job, runs the environment tripwire right after its checkout
        # step(s), before any other step.
        _, ci = load("ci.yml")
        _, rb = load("release-build.yml")
        legs = [("ci.yml", k, v) for k, v in build_jobs(ci).items()]
        legs += [("release-build.yml", k, v) for k, v in rb.items()]
        self.assertGreaterEqual(len(legs), 6)
        self.assertIn("docs", rb)
        for name, job_id, job in legs:
            with self.subTest(file=name, job=job_id):
                steps = lw._steps(job)
                n = 0
                while n < len(steps) and is_checkout(steps[n]):
                    n += 1
                self.assertGreaterEqual(n, 1, "no checkout first")
                self.assertLess(n, len(steps))
                self.assertIn(run_of(steps[n]).strip(), TRIPWIRE_RUNS)
                self.assertFalse(any(is_checkout(s) for s in steps[n:]), "a checkout after the tripwire")

    def test_matrices(self):
        _, jobs = load("ci.yml")
        presets = configured_presets()
        for job_id, want in (("build-linux", LINUX_PRESETS), ("build-windows", WINDOWS_PRESETS)):
            with self.subTest(job=job_id):
                strat = jobs[job_id]["strategy"]
                self.assertEqual(str(strat.get("fail-fast")), "false")
                self.assertNotIn("max-parallel", strat)
                got = lw._list_values(strat["matrix"]["preset"])
                self.assertEqual(got, want)
                self.assertEqual(sorted(strat["matrix"]), ["preset"])
                self.assertTrue(set(got) <= presets, set(got) - presets)

    def test_vendored_legs_check_out_the_submodules(self):
        # A leg built from vendors/ needs the submodules; a single checkout
        # without them would pass the checkout rule above and fail late.
        _, jobs = load("ci.yml")
        found = 0
        for job_id, job in build_jobs(jobs).items():
            strat = job.get("strategy")
            matrix = strat.get("matrix") if isinstance(strat, lw.Map) else None
            presets = lw._list_values(matrix.get("preset")) if isinstance(matrix, lw.Map) else None
            if not presets or not any(p.endswith("-vendored") for p in presets):
                continue
            found += 1
            with self.subTest(job=job_id):
                got = [(lw._s(s.get("if")), str(s["with"].get("submodules")))
                       for s in lw._steps(job) if is_checkout(s)]
                self.assertEqual(got, VENDORED_CHECKOUTS)
        self.assertEqual(found, 3)

    def test_every_preset_names_its_compression_library(self):
        # blfx's default may move; what a leg tests may not move with it. A
        # leg named *-vendored is the one that checks out vendors/, so a
        # vendored library under any other name would fail to configure.
        for name in sorted(configured_presets()):
            with self.subTest(preset=name):
                library = preset_library(name)
                self.assertIsNotNone(library)
                self.assertEqual(name.endswith("-vendored"), library != "system zlib")
                self.assertEqual("-zlib-ng-" in name, library == "zlib-ng")
        for presets in (LINUX_PRESETS, WINDOWS_PRESETS):
            self.assertEqual({preset_library(p) for p in presets}, {"system zlib", "vendored zlib", "zlib-ng"})
        self.assertEqual([preset_library(p) for p in FUZZ_PRESETS], ["system zlib", "zlib-ng"])

    def test_configure_builds_under_runner_temp(self):
        # A preset's own build directory sits outside the checkout and
        # survives between runs: every configure gives -B under RUNNER_TEMP.
        _, jobs = load("ci.yml")
        lines = []
        for job_id, st in cmake_steps(jobs):
            for ln in run_of(st).split("\n"):
                if ln.strip().startswith("cmake --preset"):
                    lines.append((job_id, lw._s(st.get("shell")), ln))
        self.assertGreaterEqual(len(lines), 2)
        for job_id, shell, ln in lines:
            with self.subTest(job=job_id, line=ln):
                want = '-B "$env:RUNNER_TEMP\\b\\' if shell == "pwsh" else '-B "$RUNNER_TEMP/b/'
                self.assertIn(want, ln)
                self.assertEqual(ln.count(" -B "), 1)
                self.assertIn("-DVCPKG_MANIFEST_MODE=ON", ln)

    def test_ctest_refuses_zero_tests(self):
        _, jobs = load("ci.yml")
        lines = [(j, ln) for j, st in cmake_steps(jobs) for ln in run_of(st).split("\n")
                 if re.match(r"(setarch -R )?ctest ", ln.strip())]
        self.assertGreaterEqual(len(lines), 3)
        for job_id, ln in lines:
            with self.subTest(job=job_id, line=ln):
                self.assertIn("--no-tests=error", ln)
                self.assertIn("--output-on-failure", ln)

    def test_vcpkg_root_on_every_cmake_step(self):
        # VCPKG_ROOT comes from the provisioning step on each step that runs
        # CMake or CTest (the MSVC developer environment may export Visual
        # Studio's own), and never from job or workflow env, where the
        # tripwire would see it.
        doc, jobs = load("ci.yml")
        steps = cmake_steps(jobs)
        self.assertGreaterEqual(len(steps), 6)
        for job_id, st in steps:
            with self.subTest(job=job_id, step=lw._s(st.get("name"))):
                env = st.get("env")
                self.assertIsInstance(env, lw.Map)
                self.assertEqual(lw._s(env.get("VCPKG_ROOT")), VCPKG_ROOT_EXPR)
        for holder in [doc] + list(jobs.values()):
            env = holder.get("env")
            self.assertFalse(isinstance(env, lw.Map) and any(k.upper() == "VCPKG_ROOT" for k in env))
        for job_id, job in build_jobs(jobs).items():
            with self.subTest(job=job_id):
                ids = [lw._s(s.get("id")) for s in lw._steps(job)]
                self.assertIn("vcpkg", ids)
                runs = [run_of(s) for s in lw._steps(job)]
                self.assertIn("ci/ensure_vcpkg.py --manifest vcpkg.json", runs[ids.index("vcpkg")])
                first_cmake = min(i for i, r in enumerate(runs) if "cmake --preset" in r)
                self.assertLess(ids.index("vcpkg"), first_cmake)

    def test_tools_checked_before_vcpkg(self):
        _, jobs = load("ci.yml")
        for job_id, job in build_jobs(jobs).items():
            with self.subTest(job=job_id):
                runs = [run_of(s) for s in lw._steps(job)]
                tools = [i for i, r in enumerate(runs) if "ci/check_tools.py" in r]
                vcpkg = [i for i, r in enumerate(runs) if "ci/ensure_vcpkg.py" in r]
                self.assertEqual(len(tools), 1)
                self.assertLess(tools[0], vcpkg[0])

    def test_no_parallelism_caps_in_workflows(self):
        # Parallelism is capped in each runner registration's .env; a cap in
        # a workflow would override it, and ctest runs serially.
        for p in sorted(WF.glob("*.yml")):
            text = p.read_text(encoding="utf-8")
            with self.subTest(file=p.name):
                for name in ("CMAKE_BUILD_PARALLEL_LEVEL", "VCPKG_MAX_CONCURRENCY", "CTEST_PARALLEL_LEVEL"):
                    self.assertNotIn(name, text)
                for b in lw.run_blocks(p):
                    for ln in b.script.split("\n"):
                        if re.search(r"\b(cmake --build|ctest)\b", ln):
                            self.assertNotRegex(ln, r"(\s-j|--parallel)")

    def test_clang_legs_are_symbolised(self):
        _, jobs = load("ci.yml")
        test = [run_of(s) for s in lw._steps(jobs["build-linux"]) if "ctest " in run_of(s)]
        self.assertEqual(len(test), 1)
        self.assertIn(f"linux-clang-*) export ASAN_SYMBOLIZER_PATH={SYMBOLIZER} ;;", test[0])
        self.assertIn("linux-clang-asan", LINUX_PRESETS)

    def test_windows_steps_name_pwsh(self):
        _, jobs = load("ci.yml")
        for job_id in [k for k in build_jobs(jobs) if k.startswith("build-") and k != "build-linux"]:
            for st in lw._steps(jobs[job_id]):
                if "run" in st:
                    with self.subTest(job=job_id, step=lw._s(st.get("name"))):
                        self.assertEqual(lw._s(st.get("shell")), "pwsh")

    def test_package_job(self):
        _, jobs = load("ci.yml")
        job = jobs["package"]
        self.assertEqual(lw._s(job.get("uses")), "./.github/workflows/release-build.yml")
        self.assertNotIn("secrets", job)
        w = job["with"]
        self.assertEqual(lw._s(w.get("mode")), "ci")
        self.assertEqual(lw._s(w.get("ref")), "${{ github.sha }}")
        self.assertEqual(lw._s(w.get("linux_labels")), '["self-hosted","Linux"]')
        self.assertEqual(lw._s(w.get("windows_labels")), '["self-hosted","Windows"]')

    def test_release_build_builds_ref(self):
        # Without ref: a later rebuild would check out main's HEAD and could
        # attach other code to an older version.
        doc, jobs = load("release-build.yml")
        inputs = doc["on"]["workflow_call"]["inputs"]
        self.assertEqual(lw._s(inputs["ref"].get("required")), "true")
        self.assertEqual(sorted(jobs), ["archive-linux", "archive-windows", "checksums", "docs", "source-check"])
        # checksums publishes nothing in CI; docs would check a draft's tag
        # against its own tool lock in a rebuild.
        ifs = {"checksums": f"inputs.mode != 'ci' && ({SAME_REPO})",
               "docs": f"inputs.mode != 'rebuild' && ({SAME_REPO})"}
        for job_id, job in jobs.items():
            with self.subTest(job=job_id):
                self.assertEqual(str(job.get("timeout-minutes")), "30")
                self.assertEqual(dict(job.get("permissions")), {"contents": "read"})
                self.assertEqual(str(job.get("if")), ifs.get(job_id, SAME_REPO))
                checkouts = [s for s in lw._steps(job) if is_checkout(s)]
                self.assertEqual(len(checkouts), 1)
                for st in checkouts:
                    self.assertEqual(lw._s(st["with"].get("ref")), "${{ inputs.ref }}")
                    want = "false" if job_id in ("checksums", "docs") else "recursive"
                    self.assertEqual(lw._s(st["with"].get("submodules")), want)
                    # The docs job builds the published versions from their
                    # tags and checks each is on main: the whole history.
                    self.assertEqual(lw._s(st["with"].get("fetch-depth")), "0" if job_id == "docs" else None)
        self.assertEqual(dict(doc.get("permissions")), {"contents": "read"})

    def test_release_build_steps(self):
        _, jobs = load("release-build.yml")
        for job_id, os_ in (("archive-linux", "linux"), ("archive-windows", "windows")):
            with self.subTest(job=job_id):
                runs = " ".join(run_of(s) for s in lw._steps(jobs[job_id]))
                for script in ("ci/check_tools.py archive-" + os_, "ci/project_version.py",
                               "ci/archive_configure.py " + os_, "ci/stage_archive.py --os " + os_,
                               "ci/check_artifacts.py --version", "ci/archive_smoke.py --os " + os_):
                    self.assertIn(script, runs)
        self.assertIn("ci/check_artifacts.py --source", " ".join(run_of(s) for s in lw._steps(jobs["source-check"])))

    def test_archive_jobs_build_both_zlib_variants(self):
        # One leg per zlib variant on each OS, every leg run to the end.
        _, jobs = load("release-build.yml")
        for job_id in ("archive-linux", "archive-windows"):
            with self.subTest(job=job_id):
                strat = jobs[job_id]["strategy"]
                self.assertEqual(sorted(strat), ["fail-fast", "matrix"])
                self.assertEqual(lw._s(strat.get("fail-fast")), "false")
                self.assertEqual(sorted(strat["matrix"]), ["zlib"])
                self.assertEqual(lw._list_values(strat["matrix"]["zlib"]), ["zlib", "zlib-ng"])
        for job_id in ("source-check", "checksums"):
            with self.subTest(job=job_id):
                self.assertNotIn("strategy", jobs[job_id])

    def test_every_archive_script_gets_the_variant(self):
        # A leg whose scripts did not get --zlib would build, guard and
        # upload a second zlib archive and stay green until a release's
        # checksums job: each script step takes the variant from the matrix
        # through env and passes it as --zlib.
        _, jobs = load("release-build.yml")
        scripts = ("ci/archive_configure.py", "ci/stage_archive.py", "ci/check_artifacts.py --version",
                   "ci/archive_smoke.py")
        for job_id, ref in (("archive-linux", '--zlib "$ZLIB_VARIANT" '),
                            ("archive-windows", '--zlib "$env:ZLIB_VARIANT" ')):
            steps = [s for s in lw._steps(jobs[job_id]) if any(x in run_of(s) for x in scripts)]
            self.assertEqual(len(steps), 4)
            for st in steps:
                with self.subTest(job=job_id, step=lw._s(st.get("name"))):
                    env = st.get("env")
                    self.assertIsInstance(env, lw.Map)
                    self.assertEqual(lw._s(env.get("ZLIB_VARIANT")), "${{ matrix.zlib }}")
                    lines = [ln for ln in run_of(st).split("\n") if any(x in ln for x in scripts)]
                    self.assertEqual(len(lines), 1)
                    self.assertEqual(lines[0].count("--zlib"), 1)
                    self.assertIn(ref, lines[0])

    def test_archive_artifacts_named_per_variant(self):
        # Four uploads with four names; checksums and attach take dist-*.
        _, jobs = load("release-build.yml")
        for job_id, name in (("archive-linux", "dist-archive-linux-${{ matrix.zlib }}"),
                             ("archive-windows", "dist-archive-windows-${{ matrix.zlib }}")):
            with self.subTest(job=job_id):
                up = [s for s in lw._steps(jobs[job_id])
                      if (lw._s(s.get("uses")) or "").startswith("actions/upload-artifact@")]
                self.assertEqual(len(up), 1)
                self.assertEqual(lw._s(up[0]["with"].get("name")), name)
                self.assertEqual(lw._s(up[0]["with"].get("overwrite")), "true")

    def test_version_steps_pass_the_joined_expect(self):
        # "--expect=$VERSION" stays one argument when the input is empty;
        # a separate "" may be dropped by PowerShell.
        _, jobs = load("release-build.yml")
        for job_id in ("archive-linux", "archive-windows", "source-check", "docs"):
            with self.subTest(job=job_id):
                st = next(s for s in lw._steps(jobs[job_id]) if lw._s(s.get("id")) == "version")
                self.assertRegex(run_of(st), r'ci/project_version\.py "--expect=\$(env:)?VERSION" CMakeLists\.txt$')

    def test_release_build_jobs_fail_on_the_wrong_os(self):
        # Every step of these jobs is tied to one OS, so on another OS the
        # job would pass having done nothing: its last step fails there.
        _, jobs = load("release-build.yml")
        for job_id, os_ in (("archive-linux", "Linux"), ("archive-windows", "Windows"), ("source-check", "Linux"),
                            ("checksums", "Linux"), ("docs", "Linux")):
            with self.subTest(job=job_id):
                last = lw._steps(jobs[job_id])[-1]
                self.assertEqual(lw._s(last.get("if")), f"runner.os != '{os_}'")
                self.assertEqual(run_of(last).strip(), "exit 1")
                self.assertTrue(lw.wrong_os_guard(lw._s(last.get("if")), run_of(last)))

    def test_docs_job(self):
        # This commit's documentation with every check, then every published
        # version rebuilt with this script (no upload); the commit's site is
        # kept as an artifact in mode ci only, never as a dist-* archive.
        _, jobs = load("release-build.yml")
        job = jobs["docs"]
        self.assertEqual(lw._s(job["runs-on"]), "${{ fromJSON(inputs.linux_labels) }}")
        steps = lw._steps(job)
        runs = [run_of(s).strip() for s in steps if "run" in s]
        self.assertIn("python3 -I ci/check_tools.py docs", runs)
        build = [r for r in runs if "ci/docs_build.py build" in r]
        self.assertEqual(len(build), 1)
        self.assertIn('python3 -I ci/docs_build.py build --out "$RUNNER_TEMP/docs/build" '
                      '--pack "$RUNNER_TEMP/docs/site.tar"', build[0])
        self.assertIn('python3 -I ci/docs_build.py assemble --check --out "$RUNNER_TEMP/docs/assemble"', runs)
        self.assertNotIn("--require-tag", " ".join(runs))
        # The token reaches the one step that reads the releases list.
        tokens = [s for s in steps if isinstance(s.get("env"), lw.Map) and "GH_TOKEN" in s["env"]]
        self.assertEqual([run_of(s).strip() for s in tokens],
                         ['python3 -I ci/docs_build.py assemble --check --out "$RUNNER_TEMP/docs/assemble"'])
        self.assertEqual(_d(tokens[0]["env"]), {"GH_TOKEN": "${{ github.token }}"})
        self.assertNotIn("env", job)
        up = [s for s in steps if (lw._s(s.get("uses")) or "").startswith("actions/upload")]
        self.assertEqual(len(up), 1)
        self.assertEqual(lw._s(up[0]["uses"]).split()[0], "actions/upload-artifact@cf430e030ddbb5b0abf93d22962f4752f3646cd9")
        self.assertEqual(lw._s(up[0].get("if")), "runner.os == 'Linux' && inputs.mode == 'ci'")
        self.assertEqual(_d(up[0]["with"]), {"name": "docs-site", "path": "${{ runner.temp }}/docs/site.tar",
                                             "retention-days": "7", "overwrite": "true",
                                             "if-no-files-found": "error"})


class L13FuzzUploads(unittest.TestCase):
    """Nothing publishes fuzz data: not an artifact, not a cache entry, not a
    Pages artifact, not a release asset (the repository is public). Every
    fixture is a way the check could be dodged."""

    TEMP = "${{ runner.temp }}"

    def uses(self, action, path, name="x", key=None, caps=False):
        u, w, p = ("Uses", "With", "Path") if caps else ("uses", "with", "path")
        extra = f"    key: {key}\n" if key else ""
        return f"- {u}: {action}@{SHA}\n  {w}:\n    name: {name}\n    {p}: {path}\n{extra}"

    def job(self, steps, job_id="j"):
        return wf(f"{job_id}:\n  runs-on: [self-hosted, Linux]\n  steps:\n"
                  + textwrap.indent(textwrap.dedent(steps), "    "))

    def refused(self, text, name="ci.yml"):
        """Both layers must refuse: the line layer by L13, the parsed layer
        as an L11 finding that names L13."""
        text = textwrap.dedent(text)
        self.assertIn("L13", [f.rule for f in lw.lint_text(name, text)])
        if lw._yaml is not None:
            self.assertTrue(any("(L13)" in f.text for f in lw.lint_parsed(name, text)))

    def accepted(self, text, name="ci.yml"):
        text = textwrap.dedent(text)
        self.assertNotIn("L13", [f.rule for f in lw.lint_text(name, text)])
        self.assertFalse(any("(L13)" in f.text for f in lw.lint_parsed(name, text)))

    def test_upload_back_in_fuzz_job_refused(self):
        self.refused(self.job(self.uses("actions/upload-artifact", self.TEMP + "/fuzz-artifacts/",
                                        "fuzz-artifacts-${{ matrix.preset }}"), "fuzz"))

    def test_any_upload_in_fuzz_job_refused(self):
        self.refused(self.job(self.uses("actions/upload-artifact", "out/"), "fuzz"))

    def test_renamed_job_with_temp_root_refused(self):
        self.refused(self.job(self.uses("actions/upload-artifact", self.TEMP), "build-thing"))
        self.refused(self.job(self.uses("actions/upload-artifact", self.TEMP + "/"), "j"))

    def test_temp_forms_refused(self):
        for root in ("$RUNNER_TEMP", "${RUNNER_TEMP}", "${{ env.RUNNER_TEMP }}", "${{runner.temp}}", "$env:RUNNER_TEMP"):
            with self.subTest(root=root):
                self.refused(self.job(self.uses("actions/upload-artifact", root)))

    def test_glob_in_first_component_refused(self):
        for path in (self.TEMP + "/f*-artifacts", self.TEMP + "/*", self.TEMP + "/?uzz", self.TEMP + "/[f]uzz"):
            with self.subTest(path=path):
                self.refused(self.job(self.uses("actions/upload-artifact", path)))

    def test_capitalised_keys_refused(self):
        self.refused(self.job(self.uses("actions/upload-artifact", self.TEMP + "/f*-artifacts", caps=True)))
        self.refused(self.job(self.uses("Actions/Upload-Artifact", "build/crash-1", caps=True)))
        self.refused(wf("j:\n  Runs-On: [self-hosted, Linux]\n  Steps:\n"
                        "    - Uses: actions/upload-artifact@" + SHA + "\n"
                        "      With:\n        Path: ${{ runner.temp }}\n"))

    def test_cache_save_and_pages_refused(self):
        self.refused(self.job(self.uses("actions/cache/save", self.TEMP, key="k")))
        self.refused(self.job(self.uses("actions/cache", self.TEMP + "/crash-cache", key="k")))
        self.refused(self.job(self.uses("actions/cache", "out/", key="fuzz-corpus-${{ github.sha }}")))
        self.refused(self.job(self.uses("actions/upload-pages-artifact", self.TEMP + "/site-crash")))
        self.refused(self.job(self.uses("actions/upload-pages-artifact", self.TEMP)))

    def test_gh_publish_refused(self):
        for cmd in ('gh release upload v1 "$RUNNER_TEMP/fuzz-artifacts/"*', "gh release upload v1 $RUNNER_TEMP/*",
                    'gh gist create "$RUNNER_TEMP/x/crash-1"', "gh api -X POST x -F f=@$RUNNER_TEMP/corpus/a",
                    'gh release upload v1 "${RUNNER_TEMP}"'):
            with self.subTest(cmd=cmd):
                self.refused(self.job(f"- run: {cmd}\n", "publish"))

    def test_renamed_job_that_mentions_fuzz_refused(self):
        self.refused(self.job("- run: echo fuzz\n" + self.uses("actions/upload-artifact", "out/"), "job1"))
        self.refused(self.job("- run: echo fuzz\n- run: gh release upload v1 dist/x\n", "job1"))

    def test_fuzz_words_refused_in_any_job(self):
        for path in ("build/fuzz-corpus/", "crash-1234", "tests/fuzz/corpus/", "a/Corpora/b"):
            with self.subTest(path=path):
                self.refused(self.job(self.uses("actions/upload-artifact", path)))
        self.refused(self.job(self.uses("actions/upload-artifact", "out/", name="fuzz-crash")))

    def test_legitimate_uploads_accepted(self):
        self.accepted(self.job(self.uses("actions/upload-artifact", self.TEMP + "/archive/dist/", "dist-linux")))
        self.accepted(self.job(self.uses("actions/upload-artifact", self.TEMP + "/checksums/SHA256SUMS", "sums")))
        self.accepted(self.job(self.uses("actions/cache", "~/.cache/ccache", key="ccache-${{ runner.os }}")))
        self.accepted(self.job("- run: gh release upload v1 dist/* SHA256SUMS --clobber\n"
                               "- run: rm -rf \"$RUNNER_TEMP/archive\"\n", "attach"))
        self.accepted(self.job(self.uses("actions/upload-artifact", self.TEMP + "/attach/dist/*"), "attach"))

    def test_docs_uploads_name_a_subdirectory(self):
        # The documentation uploads fall under the same rule: the runner's
        # temp directory itself would publish whatever else lies there.
        for name, old in (("release-build.yml", "path: ${{ runner.temp }}/docs/site.tar\n"),
                          ("release.yml", "path: ${{ runner.temp }}/docs/site\n")):
            with self.subTest(file=name):
                text = real(name)
                self.assertEqual(text.count(old), 1)
                self.refused(text.replace(old, "path: ${{ runner.temp }}\n"), name)

    def test_real_workflows_accepted(self):
        for f in sorted(WF.glob("*.yml")):
            with self.subTest(file=f.name):
                text = f.read_text(encoding="utf-8")
                self.assertNotIn("L13", [x.rule for x in lw.lint_text(f.name, text)])
                self.assertNotIn("L14", [x.rule for x in lw.lint_text(f.name, text)])
                self.assertFalse(any("(L13)" in x.text or "(L14)" in x.text for x in lw.lint_parsed(f.name, text)))


def yq(text):
    return "'" + text.replace("'", "''") + "'"


class L14FuzzRun(unittest.TestCase):
    JOB = ("fuzz:\n  runs-on: [self-hosted, Linux]\n  steps:\n"
           "    - id: fuzz\n      run: {run}\n    - run: {other}\n")

    def rules(self, run, other="echo ok"):
        return rules(wf(self.JOB.format(run=run, other=other)))

    def test_pinned_command_accepted(self):
        self.assertNotIn("L14", self.rules("exec bash ci/run_fuzz.sh"))

    def test_other_fuzz_run_refused(self):
        for run in ('\'"$b/bin/$t" -max_total_time=60 "$work" || rc=$?\'', "exec bash ci/run_fuzz.sh --x",
                    "bash ci/run_fuzz.sh", "exec  bash ci/run_fuzz.sh x",
                    "bash ci/run_fuzz2.sh", "|\n        exec bash ci/run_fuzz.sh\n        echo more"):
            with self.subTest(run=run):
                self.assertIn("L14", self.rules(run))

    def test_binaries_in_other_steps_refused(self):
        for other in ('\'"$RUNNER_TEMP/b/x/bin/fuzz_reader" -runs=1\'', "./build/bin/fuzz_reader",
                      "'$b/bin/$t'"):
            with self.subTest(other=other):
                self.assertIn("L14", self.rules("exec bash ci/run_fuzz.sh", yq(other)))

    def test_jobs_without_fuzz_not_pinned(self):
        self.assertNotIn("L14", rules(linux_steps("- run: ./build/bin/tool\n")))

    def job_rules(self, steps, job_id="fuzz", extra=""):
        return rules(wf(f"{job_id}:\n  runs-on: [self-hosted, Linux]\n{extra}  steps:\n"
                        + textwrap.indent(textwrap.dedent(steps), "    ")))

    def test_missing_or_renamed_id_refused(self):
        for steps in ("- run: exec bash ci/run_fuzz.sh\n",
                      "- id: other\n  run: exec bash ci/run_fuzz.sh\n",
                      "- id: fuzzy\n  run: exec bash ci/run_fuzz.sh\n",
                      "- run: echo ok\n",
                      "- id: fuzz\n  run: exec bash ci/run_fuzz.sh\n- id: Fuzz\n  run: exec bash ci/run_fuzz.sh\n"):
            for job_id in ("fuzz", "j"):
                with self.subTest(steps=steps, job_id=job_id):
                    text = steps if job_id == "fuzz" else steps + "- run: echo fuzz\n"
                    self.assertIn("L14", self.job_rules(text, job_id))

    def test_a_job_running_the_script_without_an_id_refused(self):
        self.assertIn("L14", self.job_rules("- run: exec bash ci/run_fuzz.sh\n", "j"))

    def test_id_compared_case_folded(self):
        for ident in ("FUZZ", "Fuzz"):
            with self.subTest(ident=ident):
                self.assertNotIn("L14", self.job_rules(f"- id: {ident}\n  run: exec bash ci/run_fuzz.sh\n"))
        self.assertIn("L14", self.job_rules("- id: FUZZ\n  run: bash ci/other.sh\n"))

    def test_needs_alone_does_not_make_a_fuzz_job(self):
        self.assertNotIn("L14", self.job_rules("- run: echo ok\n", "ci-ok", "  needs: [gate, fuzz]\n"))

    def test_ordinary_bin_paths_accepted(self):
        for other in ("/usr/bin/python3 x.py", "cmake -DX=$RUNNER_TEMP/bin/ .", "'$b/bin/cmake' --build .",
                      "/usr/bin/env bash -c true", "./build/bin/tool"):
            with self.subTest(other=other):
                self.assertNotIn("L14", self.rules("exec bash ci/run_fuzz.sh", yq(other)))

    def test_fuzz_invocations_refused(self):
        for other in ("$b/bin/$t -runs=1", '"$b"/bin/"$t" -runs=1', "${b}/bin/${t}", "build/bin/fuzz_cabi",
                      "build\\bin\\Fuzz_Reader.exe", "$RUNNER_TEMP/b/p/bin/$FUZZ_TARGETS"):
            with self.subTest(other=other):
                self.assertIn("L14", self.rules("exec bash ci/run_fuzz.sh", yq(other)))


class FuzzJob(unittest.TestCase):
    """The fuzz job: one leg per fuzz preset; the leg with the system zlib runs
    every target CMake defines, the zlib-ng leg a subset of them, by name, one at
    a time, in-process, for a minute each, symbolised."""

    def setUp(self):
        _, jobs = load("ci.yml")
        self.job = jobs["fuzz"]
        self.fuzz_step = next(s for s in lw._steps(self.job) if lw._s(s.get("id")) == "fuzz")

    def legs(self):
        """preset -> target list, from the matrix's include entries."""
        matrix = self.job["strategy"]["matrix"]
        out = {}
        for entry in matrix["include"]:
            self.assertIsInstance(entry, lw.Map)
            self.assertEqual(sorted(entry), ["preset", "targets"])
            preset = lw._s(entry.get("preset"))
            self.assertNotIn(preset, out)
            out[preset] = (lw._s(entry.get("targets")) or "").split()
        return out

    def test_matrix(self):
        strat = self.job["strategy"]
        self.assertEqual(str(strat.get("fail-fast")), "false")
        self.assertNotIn("max-parallel", strat)
        self.assertEqual(sorted(strat["matrix"]), ["include", "preset"])
        self.assertEqual(lw._list_values(strat["matrix"]["preset"]), FUZZ_PRESETS)
        # An include entry naming another preset would add a leg of its own
        # and leave a listed preset without targets.
        self.assertEqual(sorted(self.legs()), sorted(FUZZ_PRESETS))
        self.assertTrue(set(FUZZ_PRESETS) <= configured_presets())
        self.assertEqual(lw._s(self.job["env"].get("FUZZ_TARGETS")), "${{ matrix.targets }}")

    def test_targets_equal_the_cmake_targets(self):
        text = (REPO / "tests" / "fuzz" / "CMakeLists.txt").read_text(encoding="utf-8")
        cmake = re.findall(r"(?m)^\s*blfx_add_fuzzer\((\w+)\s", text)
        self.assertEqual(len(cmake), 6, cmake)
        legs = self.legs()
        self.assertEqual(sorted(legs["linux-clang-fuzz"]), sorted(cmake))
        for preset, listed in legs.items():
            with self.subTest(preset=preset):
                self.assertTrue(listed, "no targets")
                self.assertEqual(len(listed), len(set(listed)))
                self.assertTrue(set(listed) <= set(cmake), set(listed) - set(cmake))
        # The zlib-ng leg fuzzes what inflates the compressed containers,
        # through the C++ reader and through the C interface, and what
        # deflates them, through the C++ writer and through the C interface.
        self.assertTrue({"fuzz_reader", "fuzz_zlib_container", "fuzz_cabi", "fuzz_writer", "fuzz_cabi_write"}
                        <= set(legs["linux-clang-fuzz-zlib-ng-vendored"]))

    def test_zlib_ng_preset(self):
        data = json.loads((REPO / "CMakePresets.json").read_text(encoding="utf-8"))
        p = next(x for x in data["configurePresets"] if x["name"] == "linux-clang-fuzz-zlib-ng-vendored")
        self.assertEqual(p["inherits"], "linux-clang-fuzz")
        self.assertEqual(p["cacheVariables"], {"BLFX_USE_VENDORED_ZLIB_NG": "ON"})

    SCRIPT = REPO / "ci" / "run_fuzz.sh"

    def script(self):
        return self.SCRIPT.read_text(encoding="utf-8")

    def test_step_runs_the_script(self):
        self.assertEqual(" ".join(run_of(self.fuzz_step).split()), "exec bash ci/run_fuzz.sh")

    def test_targets_run_under_a_neutral_name_in_their_own_group(self):
        run = self.script()
        self.assertIn('exe="$neutral/target"', run)
        self.assertIn('ln -f "$b/bin/$t" "$exe" 2>/dev/null || cp -f "$b/bin/$t" "$exe"', run)
        self.assertIn("trap stop INT TERM HUP", run)
        self.assertIn('kill -KILL -- "-$child"', run)
        self.assertIn("unset DEBUGINFOD_URLS", run)

    def test_empty_target_list_fails(self):
        run = self.script()
        self.assertIn('if [[ -z "${FUZZ_TARGETS//[[:space:]]/}" ]]; then', run)
        self.assertLess(run.index("FUZZ_TARGETS//[[:space:]]/"), run.index("for t in $FUZZ_TARGETS; do"))

    def test_uploads_nothing(self):
        # Crash inputs stay on the runner (the repository is public).
        for st in lw._steps(self.job):
            self.assertFalse((lw._s(st.get("uses")) or "").lower().startswith("actions/upload-artifact"))
        text = (WF / "ci.yml").read_text(encoding="utf-8")
        start = text.index("\n  fuzz:\n")
        end = re.compile(r"\n  [A-Za-z0-9_-]+:\n").search(text, start + 1)
        fuzz = text[start:end.start() if end else len(text)]
        self.assertNotIn("upload-artifact", fuzz)
        for word in ("GITHUB_STEP_SUMMARY", "GITHUB_OUTPUT"):
            self.assertNotIn(word, fuzz + self.script())

    def test_failure_still_fails_the_job(self):
        run = self.script()
        self.assertIn('if [ "$rc" -ne 0 ]; then', run)
        self.assertRegex(run, r'if \[ -n "\$failed" \]; then\n\s+echo "::error::failed:\$failed"\n\s+exit 1')

    def test_every_fuzzer_line_redirects_both_streams(self):
        run_lines = [ln for ln in self.script().splitlines() if '"$exe" -' in ln]
        self.assertEqual(len(run_lines), 1)
        self.assertTrue(run_lines[0].strip().startswith('setsid "$exe" '), run_lines[0])
        self.assertTrue(run_lines[0].endswith(' > "$log" 2>&1 &'), run_lines[0])
        self.assertNotIn('"$b/bin/$t" -', self.script())
        self.assertRegex(self.script(), r'log="\$logs/\$t\.log"')

    def test_run_flags(self):
        run = self.script()
        for flag in ("-max_total_time=60", "-rss_limit_mb=2048", "-timeout=25", '-artifact_prefix="$art/$t-"'):
            self.assertIn(flag, run)
        self.assertNotRegex(run, r"-(jobs|workers)=")
        self.assertIn('mkdir -p "$art"', run)
        self.assertIn("for t in $FUZZ_TARGETS; do", run)
        # Old crash files and logs go before a run; a fresh copy of the
        # generated seeds for each target, nothing kept.
        self.assertIn('rm -rf "$art" "$logs"', run)
        self.assertIn('rm -rf "$work"', run)
        self.assertIn('cp -R "$b/tests/fuzz/corpus/generated/$t/." "$work/"', run)

    def run_script(self, targets, exit_codes, sleep=False, signal_to_send=None):
        """Run ci/run_fuzz.sh with fake fuzzers that print a secret to both
        streams and exit with the given codes (with `sleep`, each records
        its pid, its sleeper's pid and its process name, then waits)."""
        tmp = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, tmp, True)
        b = tmp / "b" / "p"
        (b / "bin").mkdir(parents=True)
        for t, rc in zip(targets, exit_codes):
            (b / "tests" / "fuzz" / "corpus" / "generated" / t).mkdir(parents=True)
            (b / "tests" / "fuzz" / "corpus" / "generated" / t / "seed").write_text("s")
            exe = b / "bin" / t
            exe.write_text("#!/bin/sh\n"
                           "for a in \"$@\"; do case \"$a\" in -artifact_prefix=*) p=${a#-artifact_prefix=};; esac; done\n"
                           "echo 'Base64: SECRETINPUT'\necho 'ERROR: AddressSanitizer SECRETSTACK' >&2\n"
                           f"cat /proc/$$/comm > {tmp.as_posix()}/comm.{t} 2>/dev/null || true\n"
                           + (f"sleep 120 & echo \"$$ $!\" > {tmp.as_posix()}/pid.{t}; wait\n" if sleep else "")
                           + f"[ {rc} -ne 0 ] && echo SECRETCRASH > \"${{p}}crash-1\"\nexit {rc}\n",
                           encoding="utf-8", newline="\n")
            exe.chmod(0o755)
        (tmp / "fuzz-logs").mkdir()
        (tmp / "fuzz-logs" / "old.log").write_text("old")
        (tmp / "fuzz-artifacts").mkdir()
        (tmp / "fuzz-artifacts" / "old-crash").write_text("old")
        env = dict(os.environ, RUNNER_TEMP=tmp.as_posix(), PRESET="p", FUZZ_TARGETS=" ".join(targets))
        if signal_to_send is None:
            r = subprocess.run([BASH, str(self.SCRIPT)], env=env, capture_output=True, text=True,
                               stdin=subprocess.DEVNULL)
            return r, tmp
        p = subprocess.Popen([BASH, str(self.SCRIPT)], env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                             text=True, stdin=subprocess.DEVNULL)
        try:
            deadline = time.monotonic() + 60
            while not list(tmp.glob("pid.*")) and time.monotonic() < deadline:
                time.sleep(0.1)
            time.sleep(0.3)
            p.send_signal(signal_to_send)
            out, err = p.communicate(timeout=60)
        finally:
            if p.poll() is None:
                p.kill()
        return subprocess.CompletedProcess(p.args, p.returncode, out, err), tmp

    @RUNS_SCRIPT
    def test_targets_run_under_the_neutral_name(self):
        r, tmp = self.run_script(["fuzz_reader_long_name", "fuzz_b"], [0, 0])
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        for t in ("fuzz_reader_long_name", "fuzz_b"):
            self.assertEqual((tmp / f"comm.{t}").read_text().strip(), "target")
        self.assertFalse((tmp / "t" / "target").exists())

    @RUNS_SCRIPT
    def test_each_signal_stops_the_run_and_its_target(self):
        for sig in (signal.SIGINT, signal.SIGTERM, signal.SIGHUP):
            with self.subTest(signal=sig):
                r, tmp = self.run_script(["fuzz_a", "fuzz_b"], [0, 0], sleep=True, signal_to_send=sig)
                self.assertEqual(r.returncode, 1, r.stdout + r.stderr)
                self.assertEqual(r.stdout.splitlines()[-1],
                                 "::error::fuzz: stopped by a signal; nothing more was started")
                self.assertNotIn("SECRET", r.stdout + r.stderr)
                self.assertEqual([p.name for p in tmp.glob("pid.*")], ["pid.fuzz_a"])
                pids = [int(x) for x in (tmp / "pid.fuzz_a").read_text().split()]
                time.sleep(0.5)
                for pid in pids:
                    alive = Path(f"/proc/{pid}").exists() and "Z" not in proc_state(pid)
                    self.assertFalse(alive, f"a process survived the stop ({pid})")
                self.assertFalse((tmp / "t" / "target").exists())

    @RUNS_SCRIPT
    def test_crash_output_never_reaches_the_job_log(self):
        r, tmp = self.run_script(["fuzz_a", "fuzz_b"], [0, 77])
        self.assertNotEqual(r.returncode, 0, r.stdout + r.stderr)
        out = r.stdout + r.stderr
        self.assertNotIn("SECRET", out)
        self.assertNotIn("Base64", out)
        self.assertIn("fuzz target fuzz_b exited with 77", out)
        self.assertIn("fuzz target fuzz_a: exit 0", out)
        # On the runner: the output and the crash input; stale files gone.
        self.assertIn("SECRETINPUT", (tmp / "fuzz-logs" / "fuzz_b.log").read_text())
        self.assertIn("SECRETSTACK", (tmp / "fuzz-logs" / "fuzz_b.log").read_text())
        self.assertTrue((tmp / "fuzz-artifacts" / "fuzz_b-crash-1").exists())
        self.assertFalse((tmp / "fuzz-logs" / "old.log").exists())
        self.assertFalse((tmp / "fuzz-artifacts" / "old-crash").exists())

    @RUNS_SCRIPT
    def test_green_run_exits_zero_quietly(self):
        r, _ = self.run_script(["fuzz_a"], [0])
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertNotIn("SECRET", r.stdout + r.stderr)

    def test_symbolised(self):
        self.assertEqual(lw._s(self.fuzz_step["env"].get("ASAN_SYMBOLIZER_PATH")), SYMBOLIZER)

    def test_preset_and_timeout(self):
        runs = " ".join(run_of(s) for s in lw._steps(self.job))
        self.assertIn('cmake --preset "$PRESET" ', runs)
        self.assertIn("ci/check_tools.py fuzz", runs)
        self.assertNotIn("linux-clang-fuzz", runs)
        for st in lw._steps(self.job):
            if re.search(r"\$PRESET\b", run_of(st)):
                with self.subTest(step=lw._s(st.get("name"))):
                    self.assertEqual(lw._s(st["env"].get("PRESET")), "${{ matrix.preset }}")
        self.assertEqual(str(self.job.get("timeout-minutes")), "30")


def proc_state(pid):
    try:
        return Path(f"/proc/{pid}/stat").read_text().rsplit(")", 1)[1].split()[0]
    except OSError:
        return "gone"


class TsanJob(unittest.TestCase):
    """The ThreadSanitizer job: its preset, setarch -R around the build and
    the tests, the death tests left out by label."""

    PRESET = "linux-gcc-tsan-zlib-ng-vendored"

    def setUp(self):
        _, jobs = load("ci.yml")
        self.job = jobs["tsan"]
        self.steps = lw._steps(self.job)

    def step(self, ident):
        found = [s for s in self.steps if lw._s(s.get("id")) == ident]
        self.assertEqual(len(found), 1, ident)
        return found[0]

    def test_preset(self):
        data = json.loads((REPO / "CMakePresets.json").read_text(encoding="utf-8"))
        p = next(x for x in data["configurePresets"] if x["name"] == self.PRESET)
        self.assertEqual(p["inherits"], "linux-base")
        # gcc (linux-base), and zlib-ng, the default library, compiled with
        # the sanitizer too: blfx_enable_sanitizers does not reach it, CMAKE_C_FLAGS does.
        self.assertEqual(p["cacheVariables"], {
            "CMAKE_BUILD_TYPE": "RelWithDebInfo", "BLFX_SANITIZE": "thread",
            "BLFX_USE_VENDORED_ZLIB_NG": "ON", "CMAKE_C_FLAGS": "-fsanitize=thread"})
        self.assertEqual(lw._s(self.job["env"].get("PRESET")), self.PRESET)
        self.assertNotIn("strategy", self.job)

    def test_build_and_tests_under_setarch(self):
        self.assertEqual(run_of(self.step("build")).strip(), 'setarch -R cmake --build "$RUNNER_TEMP/b/$PRESET"')
        self.assertEqual(run_of(self.step("test")).strip(),
                         'setarch -R ctest --test-dir "$RUNNER_TEMP/b/$PRESET" -LE death '
                         '--output-on-failure --no-tests=error')
        self.assertIn('ci/check_tools.py --for-preset "$PRESET"', " ".join(run_of(s) for s in self.steps))

    def test_death_executables_labelled(self):
        text = (REPO / "tests" / "CMakeLists.txt").read_text(encoding="utf-8")
        for name in ("blfx_view_death_tests", "blfx_codec_death_tests", "blfx_writer_death_tests",
                     "blfx_concurrent_call_death_tests"):
            with self.subTest(name=name):
                self.assertRegex(text, r"blfx_add_test_executable\(" + name + r" LABELS death ")
        # The helper hands the labels to the discovered tests; LABELS takes
        # one argument (as a list keyword it would swallow the sources).
        self.assertIn('cmake_parse_arguments(PARSE_ARGV 1 arg "" "TEST_PREFIX;LABELS" "")', text)
        self.assertIn('list(APPEND _discover PROPERTIES LABELS "${arg_LABELS}")', text)
        self.assertIn("gtest_discover_tests(${name} ${_discover})", text)


class OracleRefusal(unittest.TestCase):
    """The linux-gcc-debug leg proves the differential test is refused in
    CI, after its own configure, with the leg's vcpkg arguments."""

    def test_step(self):
        _, jobs = load("ci.yml")
        steps = lw._steps(jobs["build-linux"])
        found = [i for i, s in enumerate(steps) if "ci/check_oracle_refused.py" in run_of(s)]
        self.assertEqual(len(found), 1)
        st = steps[found[0]]
        self.assertEqual(lw._s(st.get("if")), "matrix.preset == 'linux-gcc-debug'")
        self.assertIn("linux-gcc-debug", LINUX_PRESETS)
        self.assertIn('--preset "$PRESET" -- -DVCPKG_MANIFEST_MODE=ON', run_of(st))
        self.assertEqual(lw._s(st["env"].get("VCPKG_ROOT")), VCPKG_ROOT_EXPR)
        ids = [lw._s(s.get("id")) for s in steps]
        self.assertLess(ids.index("configure"), found[0])
        self.assertNotIn("continue-on-error", st)


class X86Job(unittest.TestCase):
    """The experimental 32-bit Windows legs: both presets, an x86 developer
    environment, allowed to fail and never blocking a merge."""

    def test_shape(self):
        _, jobs = load("ci.yml")
        job = jobs["build-x86"]
        self.assertEqual(str(job.get("continue-on-error")), "true")
        self.assertEqual(lw._list_values(job.get("runs-on")), ["self-hosted", "Windows"])
        got = lw._list_values(job["strategy"]["matrix"]["preset"])
        self.assertEqual(got, ["win-msvc-x86", "win-msvc-x86-release"])
        self.assertTrue(set(got) <= configured_presets())
        dev = [s for s in lw._steps(job) if (lw._s(s.get("uses")) or "").startswith("ilammy/msvc-dev-cmd@")]
        self.assertEqual(len(dev), 1)
        self.assertEqual(lw._s(dev[0]["with"].get("arch")), "x86")

    def test_never_blocks_a_merge(self):
        _, jobs = load("ci.yml")
        self.assertNotIn("build-x86", lw._list_values(jobs["ci-ok"].get("needs")))
        self.assertIn("build-x86", lw.CI_OK_EXEMPT)


RELEASE_LINUX = ["self-hosted", "release", "release-linux"]
RP_PIN = "googleapis/release-please-action@27f1e904f8f8f51ba798e71484ab92895a74d0dc"
APP_TOKEN_PIN = "actions/create-github-app-token@acaece7d8da19e4b5d04e168913c70a76932682e"
DOWNLOAD_PIN = "actions/download-artifact@9000827ccba6bdab643e8b6fd33ac0654aef8333"
ATTEST_PIN = "actions/attest-build-provenance@4d101475d8b20a2381f78447822ac1eab6504dd8"
# The job-level permissions that let a job sign and store attestations.
ATTEST_PERMISSIONS = ("id-token", "attestations")


def _d(node):
    """A parsed mapping as a plain dict of strings (nested mappings too)."""
    if isinstance(node, lw.Map):
        return {k: _d(v) for k, v in node.items()}
    return lw._s(node) if not isinstance(node, lw.Seq) else [_d(v) for v in node]


class ReleaseWorkflow(unittest.TestCase):
    """release.yml: least privilege, main only, release runners only, and
    the job chain release-please -> plan -> build -> attach."""

    def setUp(self):
        self.text = (WF / "release.yml").read_text(encoding="utf-8")
        self.doc, self.jobs = load("release.yml")

    def test_triggers_and_concurrency(self):
        on = self.doc["on"]
        self.assertEqual(sorted(on), ["push", "workflow_dispatch"])
        self.assertEqual(lw._list_values(on["push"]["branches"]), ["main"])
        inputs = on["workflow_dispatch"]["inputs"]
        self.assertEqual(sorted(inputs), ["docs_only", "dry_run", "tag"])
        self.assertEqual(lw._s(inputs["dry_run"]["type"]), "boolean")
        self.assertEqual(lw._s(inputs["docs_only"]["type"]), "boolean")
        self.assertEqual(lw._s(inputs["docs_only"]["default"]), "false")
        self.assertEqual(lw._s(inputs["tag"]["type"]), "string")
        conc = self.doc["concurrency"]
        self.assertEqual(lw._s(conc["group"]), "release-${{ github.ref }}")
        self.assertEqual(lw._s(conc["cancel-in-progress"]), "false")

    def test_permissions(self):
        # Read-only by default; attach writes (the release assets, the
        # draft flag and the provenance attestation, which needs an OIDC
        # token), docs-deploy deploys Pages (which needs one too);
        # release-please writes with the App's token.
        self.assertEqual(_d(self.doc["permissions"]), {"contents": "read"})
        self.assertEqual(sorted(self.jobs),
                         ["attach", "build", "docs-assemble", "docs-deploy", "plan", "release-please"])
        want = {"attach": {"contents": "write", "id-token": "write", "attestations": "write"},
                "docs-assemble": {"contents": "read"},
                "docs-deploy": {"pages": "write", "id-token": "write"}}
        for job_id, job in self.jobs.items():
            with self.subTest(job=job_id):
                if job_id in want:
                    self.assertEqual(_d(job["permissions"]), want[job_id])
                else:
                    self.assertNotIn("permissions", job)

    def test_release_runners_only(self):
        for job_id, job in self.jobs.items():
            with self.subTest(job=job_id):
                if job_id == "build":
                    self.assertNotIn("runs-on", job)
                    continue
                self.assertEqual(lw._list_values(job["runs-on"]), RELEASE_LINUX)
                self.assertEqual(str(job.get("timeout-minutes")), "10")
                first = lw._steps(job)[0]
                self.assertEqual(lw._s(first.get("if")), "runner.os != 'Linux'")
                self.assertTrue(lw.wrong_os_guard(lw._s(first.get("if")), run_of(first)))

    def test_release_please_job(self):
        job = self.jobs["release-please"]
        self.assertNotIn("if", job)
        steps = {lw._s(s.get("id")): s for s in lw._steps(job) if s.get("id") is not None}
        self.assertEqual(sorted(steps), ["app-token", "rp"])
        self.assertEqual(lw._s(steps["app-token"]["uses"]).split()[0], APP_TOKEN_PIN)
        self.assertEqual(lw._s(steps["rp"]["uses"]).split()[0], RP_PIN)
        for st in steps.values():
            self.assertEqual(lw._s(st.get("if")), "github.event_name == 'push'")
        self.assertEqual(_d(steps["app-token"]["with"]), {
            "client-id": "${{ vars.RELEASE_APP_ID }}",
            "private-key": "${{ secrets.RELEASE_APP_PRIVATE_KEY }}",
            "permission-contents": "write", "permission-pull-requests": "write", "permission-issues": "write"})
        self.assertEqual(lw._s(steps["rp"]["with"]["token"]), "${{ steps.app-token.outputs.token }}")
        self.assertEqual(sorted(_d(job["outputs"])), ["release_created", "sha", "tag_name", "version"])
        # The App's key reaches its one step only, and no other secret is used.
        self.assertEqual(len(re.findall(r"secrets\.", self.text)), 1)

    def test_plan_job(self):
        job = self.jobs["plan"]
        self.assertEqual(lw._s(job["needs"]), "release-please")
        self.assertEqual(sorted(_d(job["outputs"])), ["mode", "ref", "tag", "version"])
        st = next(s for s in lw._steps(job) if lw._s(s.get("id")) == "plan")
        env = _d(st["env"])
        self.assertEqual(env["GH_TOKEN"], "${{ github.token }}")
        self.assertEqual(env["GH_REPO"], "${{ github.repository }}")
        self.assertEqual(env["INPUT_TAG"], "${{ inputs.tag }}")
        self.assertEqual(env["INPUT_DRY_RUN"], "${{ inputs.dry_run }}")
        self.assertEqual(env["INPUT_DOCS_ONLY"], "${{ inputs.docs_only }}")

    def test_build_job(self):
        job = self.jobs["build"]
        self.assertEqual(lw._s(job["uses"]), "./.github/workflows/release-build.yml")
        self.assertNotIn("secrets", job)
        self.assertEqual(lw._s(job["needs"]), "plan")
        # Never in mode docs (or none): a docs_only dispatch builds no archive.
        self.assertEqual(lw._s(job["if"]), "${{ !cancelled() && needs.plan.result == 'success' && "
                                            "(needs.plan.outputs.mode == 'release' || "
                                            "needs.plan.outputs.mode == 'rebuild' || "
                                            "needs.plan.outputs.mode == 'dry_run') }}")
        self.assertEqual(_d(job["with"]), {
            "mode": "${{ needs.plan.outputs.mode }}",
            "ref": "${{ needs.plan.outputs.ref }}",
            "version": "${{ needs.plan.outputs.version }}",
            "linux_labels": '["self-hosted","release","release-linux"]',
            "windows_labels": '["self-hosted","release","release-windows"]'})

    def test_attach_job(self):
        job = self.jobs["attach"]
        self.assertEqual(lw._list_values(job["needs"]), ["plan", "build"])
        cond = lw._s(job["if"])
        for part in ("!cancelled()", "needs.build.result == 'success'", "needs.plan.outputs.mode == 'release'",
                     "needs.plan.outputs.mode == 'rebuild'"):
            self.assertIn(part, cond)
        steps = lw._steps(job)
        self.assertFalse(any(is_checkout(s) for s in steps))
        ids = [lw._s(s.get("id")) for s in steps]
        uses = [lw._s(s.get("uses")) or "" for s in steps]
        downloads = [i for i, u in enumerate(uses) if u.startswith(DOWNLOAD_PIN)]
        self.assertEqual(len(downloads), 2)
        self.assertLess(ids.index("draft"), downloads[0])
        self.assertLess(downloads[1], ids.index("verify"))
        self.assertLess(ids.index("verify"), ids.index("publish"))
        self.assertEqual(_d(steps[downloads[0]]["with"]), {
            "pattern": "dist-*", "merge-multiple": "true", "path": "${{ runner.temp }}/attach/dist"})
        self.assertEqual(_d(steps[downloads[1]]["with"]), {"name": "checksums", "path": "${{ runner.temp }}/attach"})
        self.assertIn("sha256sum -c --strict ../SHA256SUMS", run_of(steps[ids.index("verify")]))

    def test_attach_attests_before_publishing(self):
        # Only modes release and rebuild reach attach (never dry_run, never
        # CI's mode ci), and the attestation covers exactly the files verify
        # checked, before publish: a failed attestation leaves a draft.
        job = self.jobs["attach"]
        self.assertEqual(lw._s(job["if"]), "${{ !cancelled() && needs.build.result == 'success' && "
                                            "(needs.plan.outputs.mode == 'release' || "
                                            "needs.plan.outputs.mode == 'rebuild') }}")
        steps = lw._steps(job)
        ids = [lw._s(s.get("id")) for s in steps]
        uses = [(lw._s(s.get("uses")) or "").split("#")[0].strip() for s in steps]
        attests = [i for i, u in enumerate(uses) if u.lower().startswith("actions/attest")]
        self.assertEqual(attests, [ids.index("attest")])
        st = steps[attests[0]]
        self.assertEqual(uses[attests[0]], ATTEST_PIN)
        self.assertLess(ids.index("verify"), attests[0])
        self.assertLess(attests[0], ids.index("publish"))
        self.assertEqual(lw._s(st.get("if")), "runner.os == 'Linux'")
        self.assertNotIn("continue-on-error", st)
        self.assertEqual(_d(st["with"]), {
            "subject-path": "${{ runner.temp }}/attach/dist/*\n${{ runner.temp }}/attach/SHA256SUMS\n"})

    def test_only_attach_attests(self):
        # No other job of any workflow writes attestations or uses an attest
        # action, and only docs-deploy also requests an OIDC token (Pages
        # needs one); no workflow grants either permission at its top level.
        for path in sorted(WF.glob("*.y*ml")):
            doc, jobs = load(path.name)
            with self.subTest(workflow=path.name):
                top = doc.get("permissions")
                self.assertFalse(isinstance(top, lw.Map) and any(k in top for k in ATTEST_PERMISSIONS))
                self.assertNotIn("write-all", str(top) if isinstance(top, lw.Scalar) else "")
            for job_id, job in jobs.items():
                if (path.name, job_id) == ("release.yml", "attach"):
                    continue
                allowed = ("id-token",) if (path.name, job_id) == ("release.yml", "docs-deploy") else ()
                with self.subTest(workflow=path.name, job=job_id):
                    perms = job.get("permissions")
                    self.assertFalse(isinstance(perms, lw.Map) and any(k in perms for k in ATTEST_PERMISSIONS
                                                                        if k not in allowed))
                    self.assertNotEqual(str(perms).strip() if isinstance(perms, lw.Scalar) else "", "write-all")
                    for st in lw._steps(job):
                        self.assertFalse((lw._s(st.get("uses")) or "").lower().startswith("actions/attest"))
        self.assertIn("id-token", self.jobs["docs-deploy"]["permissions"])

    def test_docs_assemble_job(self):
        # After attach in modes release and rebuild, after build in dry_run,
        # alone in docs; main's commit of this run, the whole history; the
        # plan's tag must be published (release, rebuild); dry_run builds
        # main too and uploads nothing.
        job = self.jobs["docs-assemble"]
        self.assertEqual(lw._list_values(job["needs"]), ["plan", "build", "attach"])
        self.assertEqual(lw._s(job["if"]), (
            "${{ !cancelled() && needs.plan.result == 'success' && "
            "(((needs.plan.outputs.mode == 'release' || needs.plan.outputs.mode == 'rebuild') && "
            "needs.attach.result == 'success') || "
            "(needs.plan.outputs.mode == 'dry_run' && needs.build.result == 'success') || "
            "needs.plan.outputs.mode == 'docs') }}"))
        self.assertNotIn("env", job)
        steps = lw._steps(job)
        # The guard, then exactly one checkout, then the tripwire.
        self.assertTrue(lw.wrong_os_guard(lw._s(steps[0].get("if")), run_of(steps[0])))
        self.assertTrue(is_checkout(steps[1]))
        self.assertEqual(_d(steps[1]["with"]), {"ref": "${{ github.sha }}", "persist-credentials": "false",
                                                "submodules": "false", "fetch-depth": "0"})
        self.assertEqual(sum(is_checkout(s) for s in steps), 1)
        self.assertEqual(run_of(steps[2]).strip(), "python3 -I ci/env_tripwire.py")
        self.assertIn("python3 -I ci/check_tools.py docs", [run_of(s).strip() for s in steps])
        st = next(s for s in steps if lw._s(s.get("id")) == "assemble")
        self.assertEqual(_d(st["env"]), {"GH_TOKEN": "${{ github.token }}", "MODE": "${{ needs.plan.outputs.mode }}",
                                         "TAG": "${{ needs.plan.outputs.tag }}"})
        run = run_of(st)
        for line in ('release|rebuild) python3 -I ci/docs_build.py assemble --out "$RUNNER_TEMP/docs/site" '
                     '--require-tag "$TAG" ;;',
                     'docs) python3 -I ci/docs_build.py assemble --out "$RUNNER_TEMP/docs/site" ;;',
                     'dry_run) python3 -I ci/docs_build.py assemble --check --with-head main '
                     '--out "$RUNNER_TEMP/docs/site" ;;'):
            self.assertIn(line, [ln.strip() for ln in run.split("\n")])
        self.assertEqual(sum(1 for s in steps if isinstance(s.get("env"), lw.Map) and "GH_TOKEN" in s["env"]), 1)
        up = [s for s in steps if (lw._s(s.get("uses")) or "").startswith("actions/upload")]
        self.assertEqual(len(up), 1)
        self.assertEqual(lw._s(up[0]["uses"]).split()[0], UPLOAD_PAGES_PIN)
        self.assertEqual(lw._s(up[0].get("if")), "runner.os == 'Linux' && needs.plan.outputs.mode != 'dry_run'")
        self.assertEqual(_d(up[0]["with"]), {"path": "${{ runner.temp }}/docs/site"})
        self.assertIs(up[0], steps[-1])

    def test_token_jobs_hold_no_runtime_settings(self):
        # Nothing that changes what the OIDC-holding jobs' actions run (an
        # env such as NODE_OPTIONS, a container, services, defaults), and no
        # failure let through; no workflow-level env or defaults reach them.
        for key in ("env", "defaults"):
            self.assertNotIn(key, self.doc)
        for job_id in ("attach", "docs-assemble", "docs-deploy"):
            job = self.jobs[job_id]
            for key in ("env", "container", "defaults", "services", "continue-on-error"):
                with self.subTest(job=job_id, key=key):
                    self.assertNotIn(key, job)
                    if job_id == "docs-deploy" or key == "continue-on-error":
                        self.assertFalse(any(key in st for st in lw._steps(job)))
        self.assertEqual(sorted(self.jobs["docs-deploy"]),
                         ["environment", "if", "needs", "permissions", "runs-on", "steps", "timeout-minutes"])

    def test_docs_deploy_job(self):
        # Only after a successful assembly, never in dry_run; the Pages
        # actions alone, under the github-pages environment.
        job = self.jobs["docs-deploy"]
        self.assertEqual(lw._list_values(job["needs"]), ["plan", "docs-assemble"])
        self.assertEqual(lw._s(job["if"]), "${{ !cancelled() && needs.docs-assemble.result == 'success' && "
                                            "needs.plan.outputs.mode != 'dry_run' }}")
        self.assertEqual(_d(job["environment"]), {"name": "github-pages",
                                                  "url": "${{ steps.deploy.outputs.page_url }}"})
        steps = lw._steps(job)
        self.assertEqual(len(steps), 3)
        self.assertTrue(lw.wrong_os_guard(lw._s(steps[0].get("if")), run_of(steps[0])))
        self.assertEqual([lw._s(s.get("uses")).split()[0] for s in steps[1:]], [CONFIGURE_PAGES_PIN, DEPLOY_PAGES_PIN])
        self.assertEqual([lw._s(s.get("if")) for s in steps[1:]], ["runner.os == 'Linux'"] * 2)
        self.assertEqual(lw._s(steps[2].get("id")), "deploy")
        self.assertFalse(any("with" in s or "env" in s for s in steps[1:]))

    def test_checksums_job(self):
        _, jobs = load("release-build.yml")
        job = jobs["checksums"]
        self.assertEqual(lw._list_values(job["needs"]), ["archive-linux", "archive-windows"])
        self.assertEqual(lw._s(job["runs-on"]), "${{ fromJSON(inputs.linux_labels) }}")
        runs = " ".join(run_of(s) for s in lw._steps(job))
        self.assertIn('ci/dist_slots.py --version "$VERSION"', runs)
        self.assertIn("sha256sum -- * > ../SHA256SUMS", runs)
        up = [s for s in lw._steps(job) if (lw._s(s.get("uses")) or "").startswith("actions/upload-artifact@")]
        self.assertEqual(len(up), 1)
        self.assertEqual(lw._s(up[0]["with"]["name"]), "checksums")

    def test_actionlint_knows_the_release_labels(self):
        text = (REPO / ".github" / "actionlint.yaml").read_text(encoding="utf-8")
        labels = re.findall(r"(?m)^\s+- (\S+)\s*$", text)
        self.assertEqual(labels, ["release", "release-linux", "release-windows", lw.FUZZ_RUNNER_LABEL])
        self.assertIn("self-hosted-runner:", text)

    def test_version_consistency_job(self):
        _, jobs = load("ci.yml")
        job = jobs["version-consistency"]
        self.assertEqual(lw._list_values(job["runs-on"]), ["self-hosted", "Linux"])
        self.assertIn("python3 -I ci/version_consistency.py .", [run_of(s) for s in lw._steps(job)])
        self.assertIn("version-consistency", lw._list_values(jobs["ci-ok"]["needs"]))


class ReleasePleaseConfig(unittest.TestCase):
    """The release-please configuration, as designed: drafts with the tag
    created at once, a 0.x minor bump for features, CMakeLists.txt as the
    version file, and a neutral PR header and footer (empty ones fall back
    to release-please's own text)."""

    WANT = {
        "$schema": "https://raw.githubusercontent.com/googleapis/release-please/main/schemas/config.json",
        "release-type": "simple",
        "include-component-in-tag": False,
        "include-v-in-tag": True,
        "bump-minor-pre-major": True,
        "bump-patch-for-minor-pre-major": False,
        "draft": True,
        "force-tag-creation": True,
        "pull-request-title-pattern": "chore: release ${version}",
        "pull-request-header": "Release of blfx prepared from the Conventional Commits merged since the last release.",
        "pull-request-footer": "Merging this PR tags the release and starts the release build.",
        "bootstrap-sha": "c1cc3fa8b382ae9b2f6c8543dd6aae309ea63f75",
        "packages": {".": {"package-name": "blfx", "changelog-path": "CHANGELOG.md",
                           "extra-files": [{"type": "generic", "path": "CMakeLists.txt"}]}},
        "changelog-sections": [
            {"type": "feat", "section": "Features"},
            {"type": "fix", "section": "Bug Fixes"},
            {"type": "perf", "section": "Performance"},
            {"type": "revert", "section": "Reverts"},
            {"type": "refactor", "section": "Code Refactoring"},
            {"type": "build", "section": "Build System"},
            {"type": "docs", "section": "Documentation", "hidden": True},
            {"type": "test", "section": "Tests", "hidden": True},
            {"type": "ci", "section": "CI", "hidden": True},
            {"type": "chore", "section": "Miscellaneous", "hidden": True},
        ],
    }

    def test_config(self):
        got = json.loads((REPO / "release-please-config.json").read_text(encoding="utf-8"))
        self.assertEqual(got, self.WANT)

    def test_manifest(self):
        got = json.loads((REPO / ".release-please-manifest.json").read_text(encoding="utf-8"))
        self.assertEqual(sorted(got), ["."])


# --- the nightly fuzz and weekly minimise workflows ---------------------------

NIGHTLY = "nightly-fuzz.yml"
MINIMISE = "fuzz-minimise.yml"
FUZZ_LABELS = "[self-hosted, Linux, blfx-fuzz]"
GATE = f"""\
gate:
  runs-on: {FUZZ_LABELS}
  timeout-minutes: 10
  steps:
    - uses: actions/checkout@{SHA}
      with:
        persist-credentials: false
    - run: python3 -I ci/env_tripwire.py
"""


def nightly_wf(fuzz_steps, extra_jobs="", fuzz_extra="", timeout="240", name=NIGHTLY):
    fuzz = (f"fuzz:\n  needs: gate\n  runs-on: {FUZZ_LABELS}\n  timeout-minutes: {timeout}\n{fuzz_extra}"
            "  steps:\n" + textwrap.indent(textwrap.dedent(fuzz_steps), "    "))
    return wf(GATE + fuzz + extra_jobs)


NIGHTLY_STEP = "- id: fuzz\n  run: exec python3 -I ci/nightly_fuzz.py\n"


class L14PerFile(unittest.TestCase):
    def test_each_file_has_its_own_command(self):
        self.assertEqual(lw.fuzz_step_run("ci.yml"), "exec bash ci/run_fuzz.sh")
        self.assertEqual(lw.fuzz_step_run(NIGHTLY), "exec python3 -I ci/nightly_fuzz.py")
        self.assertEqual(lw.fuzz_step_run(MINIMISE), "exec python3 -I ci/fuzz_minimise.py")
        self.assertNotIn("L14", rules(nightly_wf(NIGHTLY_STEP), NIGHTLY))
        # ci.yml's command in the nightly, the nightly's in ci.yml or the
        # minimisation: each refused.
        self.assertIn("L14", rules(nightly_wf("- id: fuzz\n  run: exec bash ci/run_fuzz.sh\n"), NIGHTLY))
        self.assertIn("L14", rules(nightly_wf(NIGHTLY_STEP), "ci.yml"))
        self.assertIn("L14", rules(nightly_wf(NIGHTLY_STEP, timeout="120"), MINIMISE))
        self.assertIn("L14", rules(nightly_wf("- id: fuzz\n  run: exec python3 -I ci/nightly_fuzz.py --x\n"), NIGHTLY))

    def test_the_fuzz_runner_label_alone_makes_no_fuzz_job(self):
        # gate and scan run on the fuzz runner without running fuzzers.
        self.assertNotIn("L14", rules(wf(GATE), NIGHTLY))
        self.assertIn("L14", rules(wf(GATE.replace("env_tripwire.py", "env_tripwire.py fuzz")), NIGHTLY))


class L15NightlyFiles(unittest.TestCase):
    def l15(self, text, name=NIGHTLY):
        return [f.text for f in lw.lint_text(name, text)
                if (f.rule == "L15" or "(L15)" in f.text) and "is pinned whole" not in f.text]

    def test_clean(self):
        self.assertEqual(self.l15(nightly_wf(NIGHTLY_STEP)), [])
        scan = (f"scan:\n  needs: fuzz\n  if: always()\n  runs-on: {FUZZ_LABELS}\n  timeout-minutes: 15\n"
                "  steps:\n    - run: python3 -I ci/nightly_scan.py nightly\n")
        self.assertEqual(self.l15(nightly_wf(NIGHTLY_STEP, scan)), [])

    def test_only_the_nightly_files(self):
        text = wf("j:\n  runs-on: [self-hosted, Linux]\n  steps:\n    - run: echo\n")
        self.assertEqual(self.l15(text, "ci.yml"), [])
        self.assertTrue(self.l15(text, NIGHTLY))
        self.assertTrue(self.l15(text, MINIMISE))

    def test_gate(self):
        no_gate = wf(f"fuzz:\n  runs-on: {FUZZ_LABELS}\n  timeout-minutes: 240\n  steps:\n"
                     "    - id: fuzz\n      run: exec python3 -I ci/nightly_fuzz.py\n")
        self.assertTrue(any("must have a job 'gate'" in t for t in self.l15(no_gate)))
        extra = nightly_wf(NIGHTLY_STEP).replace("      - run: python3 -I ci/env_tripwire.py\n",
                                                 "      - run: python3 -I ci/env_tripwire.py\n      - run: echo x\n", 1)
        self.assertNotEqual(extra, nightly_wf(NIGHTLY_STEP))
        self.assertTrue(any("exactly a checkout" in t for t in self.l15(extra)))
        no_trip = nightly_wf(NIGHTLY_STEP).replace("python3 -I ci/env_tripwire.py", "true", 1)
        self.assertNotEqual(no_trip, nightly_wf(NIGHTLY_STEP))
        self.assertTrue(any("exactly a checkout" in t for t in self.l15(no_trip)))

    def test_every_job_reaches_the_gate(self):
        for needs in ("", "  needs: other\n", "  needs: [fuzz2]\n"):
            text = nightly_wf(NIGHTLY_STEP).replace("    needs: gate\n", textwrap.indent(needs, "  "), 1)
            self.assertNotEqual(text, nightly_wf(NIGHTLY_STEP))
            with self.subTest(needs=needs):
                self.assertTrue(any("must need 'gate'" in t for t in self.l15(text)))
        scan = f"scan:\n  needs: fuzz\n  runs-on: {FUZZ_LABELS}\n  timeout-minutes: 15\n  steps:\n    - run: echo\n"
        self.assertEqual(self.l15(nightly_wf(NIGHTLY_STEP, scan)), [])
        cyc = (f"a:\n  needs: b\n  runs-on: {FUZZ_LABELS}\n  timeout-minutes: 1\n  steps:\n    - run: echo\n"
               f"b:\n  needs: a\n  runs-on: {FUZZ_LABELS}\n  timeout-minutes: 1\n  steps:\n    - run: echo\n")
        # Each of the two jobs once in the line rules, and once more in the
        # parsed layer when PyYAML is importable (it is skipped otherwise).
        found = [t for t in self.l15(nightly_wf(NIGHTLY_STEP, cyc)) if "must need 'gate'" in t]
        self.assertEqual(sum(not t.endswith("(L15)") for t in found), 2, found)
        self.assertEqual(sum(t.endswith("(L15)") for t in found), 2 if lw._yaml is not None else 0, found)

    def test_pinned_runner(self):
        text = nightly_wf(NIGHTLY_STEP).replace(f"    needs: gate\n    runs-on: {FUZZ_LABELS}",
                                                "    needs: gate\n    runs-on: [self-hosted, Linux]", 1)
        self.assertNotEqual(text, nightly_wf(NIGHTLY_STEP))
        self.assertTrue(any("blfx-fuzz" in t for t in self.l15(text)))

    def test_timeouts(self):
        self.assertTrue(any("must be 240" in t for t in self.l15(nightly_wf(NIGHTLY_STEP, timeout="300"))))
        self.assertEqual(self.l15(nightly_wf("- id: fuzz\n  run: exec python3 -I ci/fuzz_minimise.py\n",
                                             timeout="120"), MINIMISE), [])
        self.assertTrue(any("must be 120" in t for t in self.l15(
            nightly_wf("- id: fuzz\n  run: exec python3 -I ci/fuzz_minimise.py\n", timeout="240"), MINIMISE)))
        for to in ("${{ 240 }}", "abc"):
            with self.subTest(to=to):
                self.assertTrue(any("literal number" in t for t in self.l15(nightly_wf(NIGHTLY_STEP, timeout=to))))
        gone = nightly_wf(NIGHTLY_STEP).replace("    timeout-minutes: 240\n", "", 1)
        self.assertNotEqual(gone, nightly_wf(NIGHTLY_STEP))
        self.assertTrue(any("literal number" in t for t in self.l15(gone)))

    def test_no_matrix_and_no_target_names(self):
        mat = nightly_wf(NIGHTLY_STEP, fuzz_extra="  strategy:\n    matrix:\n      t: [a]\n")
        self.assertTrue(any("no strategy" in t for t in self.l15(mat)))
        for steps in ("- name: run fuzz_reader\n  id: fuzz\n  run: exec python3 -I ci/nightly_fuzz.py\n",
                      "- id: fuzz\n  run: exec python3 -I ci/nightly_fuzz.py\n- id: FUZZ_CABI\n  run: echo\n"):
            with self.subTest(steps=steps):
                self.assertTrue(any("target name" in t for t in self.l15(nightly_wf(steps))))
        named = nightly_wf(NIGHTLY_STEP).replace("  fuzz:\n    needs: gate\n",
                                                 "  fuzz:\n    name: fuzz_decode\n    needs: gate\n")
        self.assertNotEqual(named, nightly_wf(NIGHTLY_STEP))
        self.assertTrue(any("target name" in t for t in self.l15(named)))


class L16NoXtrace(unittest.TestCase):
    JOB = "fuzz:\n  runs-on: [self-hosted, Linux]\n  steps:\n    - id: fuzz\n      run: exec bash ci/run_fuzz.sh\n{extra}"

    def l16(self, extra="", head="on:\n  push:\n"):
        return [f.text for f in lw.lint_text("ci.yml", wf(self.JOB.format(extra=extra), head))
                if f.rule == "L16" or "(L16)" in f.text]

    def test_refused(self):
        for run in ("set -x", "set -eux", "set -euxo pipefail", "set +x", "set -o xtrace", "set -eo xtrace",
                    "bash -x ci/a.sh", "bash -e -x ci/a.sh", "sh -xe a.sh", "echo a; set -x; echo b",
                    "set -e -x", "set -o pipefail -o xtrace", "set -e -o pipefail -x", "shopt -os xtrace",
                    "shopt -s -o xtrace", "bash --norc -x ci/a.sh", "bash --noprofile --norc -e -x a.sh",
                    "bash -o pipefail -x a.sh", "/bin/bash -x a.sh", "exec bash -x a.sh", "env -i bash -x a.sh",
                    "X=1 sh -x a.sh", "if true; then set -x; fi", "(set -x; echo)", "echo $(bash -x a.sh)",
                    "export SHELLOPTS", "SHELLOPTS=xtrace bash a.sh", "BASH_ENV=/tmp/t bash a.sh",
                    "export BASHOPTS=x", "ENV=/tmp/t sh a.sh",
                    "|\n        set -euo pipefail\n        set -x\n"):
            with self.subTest(run=run):
                self.assertTrue(self.l16(f"    - run: {yq(run) if not run.startswith('|') else run}\n"), run)
        self.assertTrue(self.l16("    - run: echo\n      shell: bash -x {0}\n"))
        self.assertTrue(self.l16("  defaults:\n    run:\n      shell: bash -ex {0}\n"))
        self.assertTrue(self.l16(head="on:\n  push:\ndefaults:\n  run:\n    shell: bash -xe {0}\n"))
        self.assertTrue(self.l16("    - run: echo\n      shell: bash --noprofile --norc -e -o pipefail -x {0}\n"))
        self.assertTrue(self.l16("    - run: echo\n      shell: bash -o xtrace {0}\n"))

    def test_trace_variables_in_any_env(self):
        for key in ("SHELLOPTS", "BASH_ENV", "BASHOPTS", "ENV", "shellopts"):
            with self.subTest(key=key):
                self.assertTrue(self.l16(f"    - run: echo\n      env:\n        {key}: xtrace\n"))
                self.assertTrue(self.l16(f"  env:\n    {key}: xtrace\n"))
                self.assertTrue(self.l16(head=f"on:\n  push:\nenv:\n  {key}: xtrace\n"))
        self.assertEqual(self.l16("    - run: echo\n      env:\n        GITHUB_ENVX: a\n        TZ: x\n"), [])

    def test_accepted(self):
        for run in ("set -euo pipefail", "set -e", "echo set -e", "tar -xf a.tar", "python3 -x.py",
                    "cmake --build b --target x", "exec bash ci/run_fuzz.sh -x", "bash -e ci/a.sh -x",
                    "set -o pipefail", "echo $GITHUB_ENV", "exec python3 -I ci/nightly_fuzz.py"):
            with self.subTest(run=run):
                self.assertEqual(self.l16(f"    - run: {yq(run)}\n"), [], run)
        self.assertEqual(self.l16("    - run: echo\n      shell: bash -e {0}\n"), [])

    def test_only_fuzz_jobs(self):
        text = wf("j:\n  runs-on: [self-hosted, Linux]\n  steps:\n    - run: set -x\n")
        self.assertNotIn("L16", rules(text))


class NightlyWorkflow(unittest.TestCase):
    """The nightly fuzz workflow as the spec fixes it: schedule and dispatch,
    one gate, one fuzz job, the scan job, the result and infrastructure
    steps, and the target list."""

    def setUp(self):
        self.doc, self.jobs = load(NIGHTLY)

    def test_triggers_and_concurrency(self):
        on = self.doc["on"]
        self.assertEqual(sorted(on), ["schedule", "workflow_dispatch"])
        crons = [lw._s(x.get("cron")) for x in on["schedule"]]
        self.assertEqual(crons, ["17 */2 * * *"])
        conc = self.doc["concurrency"]
        self.assertEqual(lw._s(conc.get("group")),
                         "nightly-fuzz-${{ github.event_name == 'workflow_dispatch' && github.ref != 'refs/heads/main' "
                         "&& github.ref || 'schedule' }}")
        self.assertEqual(lw._s(conc.get("cancel-in-progress")), "false")
        self.assertEqual(dict(self.doc["permissions"]), {"contents": "read"})

    def test_jobs(self):
        self.assertEqual(sorted(self.jobs), ["fuzz", "gate", "scan"])
        for job_id, job in self.jobs.items():
            with self.subTest(job=job_id):
                self.assertEqual(lw._list_values(job["runs-on"]), ["self-hosted", "Linux", lw.FUZZ_RUNNER_LABEL])
                self.assertNotIn("continue-on-error", job)
                for st in lw._steps(job):
                    self.assertNotIn("continue-on-error", st)
        fuzz = self.jobs["fuzz"]
        self.assertEqual(lw._list_values(fuzz["needs"]), ["gate"])
        self.assertEqual(str(fuzz["timeout-minutes"]), "240")
        self.assertEqual(dict(fuzz["env"]), {"TZ": "Europe/Bucharest"})
        self.assertEqual(dict(fuzz["permissions"]), {"contents": "read"})
        self.assertNotIn("if", fuzz)

    def test_fuzz_steps(self):
        steps = lw._steps(self.jobs["fuzz"])
        self.assertEqual([lw._s(s.get("id")) for s in steps], [None, "tripwire", "fuzz", "infra", "count"])
        self.assertEqual(lw._s(steps[0]["with"].get("submodules")), "recursive")
        self.assertEqual(run_of(steps[1]).strip(), "python3 -I ci/env_tripwire.py")
        self.assertEqual(run_of(steps[2]).strip(), "exec python3 -I ci/nightly_fuzz.py")
        # The fuzz step echoes no env (its header would print it).
        self.assertNotIn("env", steps[2])
        self.assertNotIn("if", steps[2])
        self.assertEqual(run_of(steps[3]).strip(), "python3 -I ci/nightly_count.py infra")
        self.assertEqual(run_of(steps[4]).strip(), "python3 -I ci/nightly_count.py report")
        for st in steps[3:]:
            self.assertEqual(lw._s(st.get("if")), "always()")
        self.assertEqual({k: lw._s(v) for k, v in steps[3]["env"].items()},
                         {"FUZZ_OUTCOME": "${{ steps.fuzz.outcome }}", "INFRA": "${{ steps.fuzz.outputs.infra }}"})
        self.assertEqual({k: lw._s(v) for k, v in steps[4]["env"].items()},
                         {k.upper(): "${{ steps.fuzz.outputs." + k + " }}"
                          for k in ("mode", "state", "reason", "count", "total_s")})

    def test_scan_job(self):
        scan = self.jobs["scan"]
        self.assertEqual(lw._list_values(scan["needs"]), ["fuzz"])
        self.assertEqual(lw._s(scan["if"]), "always()")
        self.assertEqual(dict(scan["permissions"]), {"actions": "read", "contents": "read"})
        steps = lw._steps(scan)
        self.assertEqual(run_of(steps[-1]).strip(), "/usr/bin/python3 -I ci/nightly_scan.py nightly")
        self.assertEqual({k: lw._s(v) for k, v in steps[-1]["env"].items()},
                         {"GH_TOKEN": "${{ github.token }}", "REPOSITORY": "${{ github.repository }}",
                          "RUN_ID": "${{ github.run_id }}", "RUN_ATTEMPT": "${{ github.run_attempt }}"})
        self.assertEqual(lw._s(steps[0]["with"].get("persist-credentials")), "false")

    def test_targets_equal_ci_fuzz_legs(self):
        _, ci = load("ci.yml")
        legs = {}
        for entry in ci["fuzz"]["strategy"]["matrix"]["include"]:
            legs[lw._s(entry["preset"])] = (lw._s(entry["targets"]) or "").split()
        import nightly_fuzz as nf
        runs = nf.read_targets()
        self.assertEqual(sorted(runs), sorted((p, t) for p, ts in legs.items() for t in ts))
        self.assertEqual(len(runs), 11)
        self.assertTrue({p for p, _ in runs} <= configured_presets())

    def test_tripwire_first_after_checkout(self):
        for job_id in ("gate", "fuzz"):
            steps = lw._steps(self.jobs[job_id])
            self.assertTrue(is_checkout(steps[0]))
            self.assertIn(run_of(steps[1]).strip(), TRIPWIRE_RUNS)

    def test_xtrace_in_the_real_job_is_refused(self):
        xtrace_refused(self, NIGHTLY, "        run: exec python3 -I ci/nightly_fuzz.py\n")


def xtrace_refused(test, name, old):
    """The real workflow with its fuzz step's shell traced: L16."""
    src = (WF / name).read_text(encoding="utf-8").replace("\r\n", "\n")
    test.assertEqual(src.count(old), 1)
    new = src.replace(old, old.replace("run: ", "shell: bash -x {0}\n        run: "))
    test.assertIn("L16", [f.rule for f in lw.lint_text(name, new)])


class MinimiseWorkflow(unittest.TestCase):
    def setUp(self):
        self.doc, self.jobs = load(MINIMISE)

    def test_shape(self):
        on = self.doc["on"]
        self.assertEqual(sorted(on), ["schedule"])
        self.assertEqual([lw._s(x.get("cron")) for x in on["schedule"]], ["17 4,8,12 * * 3", "17 4 * * 5"])
        conc = self.doc["concurrency"]
        self.assertEqual(lw._s(conc.get("group")), "fuzz-minimise")
        self.assertEqual(lw._s(conc.get("cancel-in-progress")), "false")
        self.assertEqual(sorted(self.jobs), ["gate", "minimise", "scan"])
        job = self.jobs["minimise"]
        self.assertEqual(str(job["timeout-minutes"]), "120")
        self.assertEqual(dict(job["env"]), {"TZ": "Europe/Bucharest"})
        steps = lw._steps(job)
        self.assertEqual([lw._s(s.get("id")) for s in steps], [None, "tripwire", "fuzz"])
        self.assertEqual(run_of(steps[2]).strip(), "exec python3 -I ci/fuzz_minimise.py")
        scan = self.jobs["scan"]
        self.assertEqual(lw._list_values(scan["needs"]), ["minimise"])
        self.assertEqual(lw._s(scan["if"]), "always()")
        self.assertEqual(dict(scan["permissions"]), {"actions": "read", "contents": "read"})
        self.assertEqual(run_of(lw._steps(scan)[-1]).strip(), "/usr/bin/python3 -I ci/nightly_scan.py minimise")

    def test_timeout_dropped_is_refused(self):
        src = (WF / MINIMISE).read_text(encoding="utf-8").replace("\r\n", "\n")
        old = "    timeout-minutes: 120\n"
        self.assertEqual(src.count(old), 1)
        found = [f for f in lw.lint_text(MINIMISE, src.replace(old, "")) if f.rule == "L15"]
        self.assertTrue(found)

    def test_xtrace_in_the_real_job_is_refused(self):
        xtrace_refused(self, MINIMISE, "        run: exec python3 -I ci/fuzz_minimise.py\n")


# --- review probes, re-applied to the real nightly files ----------------------

# (name, file, old, new, rule): each a one-change edit of a real file that
# must be refused by `rule`, in both layers (the line rules and the parsed
# layer's "(rule)" findings).
COUNT_RUN = "        run: python3 -I ci/nightly_count.py report\n"
PROBES = [
    ("bash -x after a long option", NIGHTLY, COUNT_RUN, "        run: bash --norc -x ci/x.sh\n", "L16"),
    ("continue-on-error on a step", NIGHTLY, "        id: infra\n", "        id: infra\n        continue-on-error: true\n",
     "L15"),
    ("Count step dropped", NIGHTLY, "      - name: Count\n        id: count\n        if: always()\n",
     "      - name: Countx\n        id: countx\n        if: false\n", "L15"),
    ("continue-on-error on the job", NIGHTLY, "    timeout-minutes: 240\n",
     "    timeout-minutes: 240\n    continue-on-error: true\n", "L15"),
    ("a push trigger", NIGHTLY, "  workflow_dispatch:\n", "  workflow_dispatch:\n  pull_request:\n", "L15"),
    ("run-name", NIGHTLY, "\non:\n", "\nrun-name: fuzz_reader night\non:\n", "L15"),
    ("set -e -x", NIGHTLY, COUNT_RUN, "        run: |\n          set -e -x\n          python3 -I ci/nightly_count.py report\n",
     "L16"),
    ("set -x", NIGHTLY, COUNT_RUN, "        run: |\n          set -x\n          python3 -I ci/nightly_count.py report\n",
     "L16"),
    ("SHELLOPTS in the job's env", NIGHTLY, "      TZ: Europe/Bucharest\n",
     "      TZ: Europe/Bucharest\n      SHELLOPTS: xtrace\n", "L16"),
    ("an expression in a step name", NIGHTLY, "      - name: Fuzz\n", "      - name: Fuzz ${{ env.T }}\n", "L15"),
    ("a step running a target", NIGHTLY, "        run: exec python3 -I ci/nightly_fuzz.py\n",
     "        run: exec python3 -I ci/nightly_fuzz.py\n      - name: Extra\n        run: ./b/bin/$T\n", "L14"),
    ("no pinned label", NIGHTLY, "    needs: gate\n    runs-on: [self-hosted, Linux, blfx-fuzz]\n",
     "    needs: gate\n    runs-on: [self-hosted, Linux]\n", "L15"),
    ("actions: write", NIGHTLY, "      actions: read\n", "      actions: write\n", "L15"),
    ("an extra Python step", NIGHTLY, "        run: exec python3 -I ci/nightly_fuzz.py\n",
     "        run: exec python3 -I ci/nightly_fuzz.py\n      - name: Extra\n"
     "        run: python3 -c \"import subprocess,os;subprocess.run([os.environ[chr(84)]])\"\n", "L15"),
    ("ci.yml's fuzz command", NIGHTLY, "        run: exec python3 -I ci/nightly_fuzz.py\n",
     "        run: exec bash ci/run_fuzz.sh\n", "L14"),
    ("the driver without exec", NIGHTLY, "        run: exec python3 -I ci/nightly_fuzz.py\n",
     "        run: python3 -I ci/nightly_fuzz.py\n", "L14"),
    ("scan without always()", NIGHTLY, "    needs: fuzz\n    if: always()\n", "    needs: fuzz\n", "L15"),
    ("scan needing gate", NIGHTLY, "    needs: fuzz\n", "    needs: gate\n", "L15"),
    ("a target in a step name", NIGHTLY, "      - name: Fuzz\n", "      - name: Fuzz fuzz_reader\n", "L15"),
    ("timeout 300", NIGHTLY, "    timeout-minutes: 240\n", "    timeout-minutes: 300\n", "L15"),
    ("a local action", NIGHTLY, "        run: exec python3 -I ci/nightly_fuzz.py\n",
     "        run: exec python3 -I ci/nightly_fuzz.py\n      - name: Extra\n        uses: ./.github/actions/run\n",
     "L14"),
    ("set -o xtrace", NIGHTLY, COUNT_RUN,
     "        run: |\n          set -o pipefail -o xtrace\n          python3 -I ci/nightly_count.py report\n", "L16"),
    ("a reusable workflow job", NIGHTLY, "  scan:\n",
     "  extra:\n    needs: gate\n    uses: ./.github/workflows/other.yml\n\n  scan:\n", "L15"),
    ("the scan job running a target", NIGHTLY, "        run: /usr/bin/python3 -I ci/nightly_scan.py nightly\n",
     "        run: \"$RUNNER_TEMP/b/p/bin/$T\"\n", "L14"),
    ("shopt -os xtrace", NIGHTLY, COUNT_RUN,
     "        run: |\n          shopt -os xtrace\n          python3 -I ci/nightly_count.py report\n", "L16"),
    ("minimise: a dispatch trigger", MINIMISE, "    - cron: '17 4,8,12 * * 3'\n",
     "    - cron: '17 4,8,12 * * 3'\n  workflow_dispatch:\n", "L15"),
    ("minimise: continue-on-error", MINIMISE, "        id: fuzz\n", "        id: fuzz\n        continue-on-error: true\n",
     "L15"),
    ("minimise: scan permissions", MINIMISE, "      actions: read\n", "      actions: write\n", "L15"),
    ("minimise: an extra step", MINIMISE, "        run: exec python3 -I ci/fuzz_minimise.py\n",
     "        run: exec python3 -I ci/fuzz_minimise.py\n      - name: More\n        run: echo\n", "L15"),
    ("minimise: set -x", MINIMISE, "        run: exec python3 -I ci/fuzz_minimise.py\n",
     "        run: |\n          set -x\n          exec python3 -I ci/fuzz_minimise.py\n", "L16"),
]
# Other spellings of the file name are the same workflow (L15 keys on it).
RENAMED = [("Nightly-Fuzz.yml", NIGHTLY), ("nightly-fuzz.yaml", NIGHTLY), ("FUZZ-MINIMISE.YAML", MINIMISE)]


def real(name):
    return (WF / name).read_text(encoding="utf-8").replace("\r\n", "\n")


class ReviewProbes(unittest.TestCase):
    def test_the_real_files_are_clean(self):
        for name in (NIGHTLY, MINIMISE):
            with self.subTest(name=name):
                self.assertEqual(lw.lint_text(name, real(name)), [])

    def test_each_probe_is_refused_in_both_layers(self):
        for label, name, old, new, rule in PROBES:
            with self.subTest(probe=label):
                src = real(name)
                self.assertEqual(src.count(old), 1, label)
                found = lw.lint_text(name, src.replace(old, new))
                self.assertIn(rule, {f.rule for f in found}, label)
                if lw._yaml is not None:
                    self.assertTrue(any(f.rule == "L11" and f"({rule})" in f.text for f in found), label)

    def test_other_spellings_of_the_name(self):
        for spelled, name in RENAMED:
            with self.subTest(name=spelled):
                self.assertEqual(lw.nightly_key(spelled), name)
                self.assertEqual(lw.lint_text(spelled, real(name)), [])
                to = "    timeout-minutes: 240\n" if name == NIGHTLY else "    timeout-minutes: 120\n"
                found = lw.lint_text(spelled, real(name).replace(to, "    timeout-minutes: 999\n"))
                self.assertIn("L15", {f.rule for f in found})
        self.assertIsNone(lw.nightly_key("nightly-fuzz2.yml"))

    def test_the_pinned_runner_serves_only_the_nightly_files(self):
        text = wf("j:\n  runs-on: [self-hosted, Linux, blfx-fuzz]\n  steps:\n    - run: echo\n")
        self.assertIn("L15", {f.rule for f in lw.lint_text("ci.yml", text)})
        self.assertIn("L15", {f.rule for f in lw.lint_text("other.yml", text)})


@unittest.skipIf(lw._yaml is None, "PyYAML is not importable here")
class ParsedLayerPins(unittest.TestCase):
    """L14, L15 and L16 also run in the parsed layer: lint_parsed alone
    reports each."""

    def test_each_rule_in_lint_parsed(self):
        cases = {"L14": ("        run: exec python3 -I ci/nightly_fuzz.py\n", "        run: exec bash ci/run_fuzz.sh\n"),
                 "L15": ("    timeout-minutes: 240\n", "    timeout-minutes: 300\n"),
                 "L16": (COUNT_RUN, "        run: |\n          set -x\n          python3 -I ci/nightly_count.py report\n")}
        for rule, (old, new) in cases.items():
            with self.subTest(rule=rule):
                texts = [f.text for f in lw.lint_parsed(NIGHTLY, real(NIGHTLY).replace(old, new))]
                self.assertTrue(any(t.endswith(f"({rule})") for t in texts), texts)


CONFIGURE_PAGES_PIN = "actions/configure-pages@45bfe0192ca1faeb007ade9deae92b16b8254a0d"
UPLOAD_PAGES_PIN = "actions/upload-pages-artifact@184611a949513b20f61dfa428290541c8711cfdf"
DEPLOY_PAGES_PIN = "actions/deploy-pages@368f82528645a54fb793d4d04e342629a3f51346"

PAGES_GUARD = """\
      - name: Wrong runner OS
        if: runner.os != 'Linux'
        shell: pwsh
        run: exit 1
"""
PAGES_ATTACH = f"""\
  attach:
    runs-on: [self-hosted, release, release-linux]
    permissions:
      contents: write
      id-token: write
      attestations: write
    steps:
{PAGES_GUARD}"""
PAGES_ASSEMBLE = f"""\
  docs-assemble:
    runs-on: [self-hosted, release, release-linux]
    permissions:
      contents: read
    steps:
{PAGES_GUARD}      - name: Upload the site
        if: runner.os == 'Linux'
        uses: {UPLOAD_PAGES_PIN} # v5.0.0
        with:
          path: ${{{{ runner.temp }}}}/docs/site
"""
PAGES_ENV = "    environment:\n      name: github-pages\n      url: ${{ steps.deploy.outputs.page_url }}\n"
PAGES_DEPLOY = f"""\
  docs-deploy:
    runs-on: [self-hosted, release, release-linux]
{PAGES_ENV}    permissions:
      pages: write
      id-token: write
    steps:
{PAGES_GUARD}      - name: Configure Pages
        if: runner.os == 'Linux'
        uses: {CONFIGURE_PAGES_PIN} # v6.0.0
      - name: Deploy
        id: deploy
        if: runner.os == 'Linux'
        uses: {DEPLOY_PAGES_PIN} # v5.0.1
"""
PAGES_WF = "on:\n  push:\npermissions:\n  contents: read\njobs:\n" + PAGES_ATTACH + PAGES_ASSEMBLE + PAGES_DEPLOY


def l17_findings(text, name="release.yml"):
    """L17 findings of both layers, and the linter's exit code on the text
    written to a file of that name."""
    found = [f for f in lw.lint_text(name, text) if f.rule == "L17" or f.text.endswith("(L17)")]
    d = tempfile.mkdtemp()
    try:
        Path(d, name).write_text(text, encoding="utf-8")
        with mock.patch("sys.stdout", io.StringIO()):
            rc = lw.main([str(Path(d, name))])
    finally:
        shutil.rmtree(d, ignore_errors=True)
    return found, rc


class L17Pages(unittest.TestCase):
    """The Pages deploy: one job of release.yml, and nothing else reaches
    Pages or an OIDC token."""

    def red(self, text, name="release.yml", parsed=True):
        found, rc = l17_findings(text, name)
        self.assertIn("L17", [f.rule for f in found])
        if parsed and lw._yaml is not None:
            self.assertTrue(any(f.text.endswith("(L17)") for f in found), found)
        self.assertEqual(rc, 1)

    def test_the_fixture_is_clean(self):
        self.assertEqual(rules(PAGES_WF, "release.yml"), [])
        self.assertEqual(rules(PAGES_WF.replace(PAGES_ENV, "    environment: github-pages\n"), "release.yml"), [])

    def test_deploy_pages_outside_release_yml(self):
        ci = "on:\n  push:\njobs:\n" + PAGES_DEPLOY.replace("[self-hosted, release, release-linux]",
                                                             "[self-hosted, Linux]")
        self.red(ci, "ci.yml")
        for name in ("Release.yml", "release.yaml", "release-build.yml"):
            with self.subTest(name=name):
                self.red(PAGES_WF, name)

    def test_deploy_with_contents_write(self):
        self.red(PAGES_WF.replace("      pages: write\n", "      pages: write\n      contents: write\n"))

    def test_deploy_without_the_environment(self):
        self.red(PAGES_WF.replace(PAGES_ENV, ""))
        for env in ("    environment: github-pages-x\n", "    environment:\n      name: production\n",
                    "    environment:\n      url: x\n", "    environment:\n      name: GitHub-Pages\n"):
            with self.subTest(env=env):
                self.red(PAGES_WF.replace(PAGES_ENV, env))
        # A flow mapping is text to the line layer: refused there (write it
        # as a block mapping), while the parsed layer reads the name.
        self.red(PAGES_WF.replace(PAGES_ENV, "    environment: {name: github-pages}\n"), parsed=False)

    def test_checkout_in_deploy(self):
        checkout = ("      - name: Checkout\n        uses: actions/checkout@" + SHA + " # v7.0.1\n"
                    "        with:\n          persist-credentials: false\n")
        text = PAGES_WF.replace("      - name: Configure Pages\n", checkout + "      - name: Configure Pages\n")
        self.red(text)
        found, _ = l17_findings(text)
        self.assertTrue(any("no checkout" in f.text for f in found), found)

    JOB_KEYS = ("    env:\n      NODE_OPTIONS: --require /tmp/x.js\n", "    container: ubuntu:latest\n",
                "    defaults:\n      run:\n        shell: bash\n", "    services:\n      db:\n        image: x\n",
                "    continue-on-error: true\n", "    strategy:\n      matrix:\n        x: [1]\n")

    def test_token_jobs_hold_nothing_that_changes_their_actions(self):
        for job in ("attach", "docs-deploy"):
            for key in self.JOB_KEYS:
                with self.subTest(job=job, key=key):
                    self.red(PAGES_WF.replace(f"  {job}:\n", f"  {job}:\n{key}"))

    def test_workflow_env_and_defaults(self):
        for top in ("env:\n  NODE_OPTIONS: --require /tmp/x.js\n", "defaults:\n  run:\n    shell: bash\n"):
            with self.subTest(top=top):
                self.red(PAGES_WF.replace("jobs:\n", top + "jobs:\n"))

    def test_step_env_and_continue_on_error(self):
        env = "        env:\n          NODE_OPTIONS: --require /tmp/x.js\n"
        cont = "        continue-on-error: true\n"
        deploy = "        uses: " + DEPLOY_PAGES_PIN + " # v5.0.1\n"
        for extra in (env, cont, "        with:\n          token: x\n"):
            with self.subTest(step="deploy", extra=extra):
                self.red(PAGES_WF.replace(deploy, deploy + extra))
        guard = "      - name: Wrong runner OS\n        if: runner.os != 'Linux'\n        shell: pwsh\n        run: exit 1\n"
        attach = PAGES_ATTACH.replace(guard, guard + "      - name: Publish\n        if: runner.os == 'Linux'\n"
                                      "        shell: bash\n        env:\n          GH_TOKEN: x\n        run: echo x\n")
        wf_ = PAGES_WF.replace(PAGES_ATTACH, attach)
        self.assertEqual(rules(wf_, "release.yml"), [])
        for extra in ("          NODE_OPTIONS: --require /tmp/x.js\n", "          LD_PRELOAD: /tmp/x.so\n"):
            with self.subTest(step="attach", extra=extra):
                self.red(wf_.replace("          GH_TOKEN: x\n", "          GH_TOKEN: x\n" + extra))
        self.red(wf_.replace("        run: echo x\n", "        run: echo x\n" + cont))
        self.red(PAGES_WF.replace("  docs-assemble:\n", "  docs-assemble:\n    continue-on-error: true\n"))
        upload = "        uses: " + UPLOAD_PAGES_PIN + " # v5.0.0\n"
        self.red(PAGES_WF.replace(upload, upload + cont))

    def test_pages_write_on_another_job(self):
        self.red(PAGES_WF.replace("      contents: read\n    steps:",
                                  "      contents: read\n      pages: write\n    steps:"))
        self.red(PAGES_WF.replace("      attestations: write\n", "      attestations: write\n      pages: write\n"))

    def test_id_token_write_on_a_third_job(self):
        self.red(PAGES_WF.replace("      contents: read\n    steps:",
                                  "      contents: read\n      id-token: write\n    steps:"))

    def test_write_all_and_workflow_permissions(self):
        self.red(PAGES_WF.replace("    permissions:\n      contents: read\n", "    permissions: write-all\n"))
        for top in ("permissions:\n  pages: write\n", "permissions:\n  id-token: write\n",
                    "permissions: write-all\n"):
            with self.subTest(top=top):
                self.red(PAGES_WF.replace("permissions:\n  contents: read\n", top))
        other = ("on:\n  push:\njobs:\n  j:\n    runs-on: [self-hosted, Linux]\n    permissions: write-all\n"
                 "    steps:\n      - run: true\n")
        self.red(other, "ci.yml")

    def test_actions_in_the_wrong_job(self):
        self.red(PAGES_WF.replace(f"uses: {CONFIGURE_PAGES_PIN}", f"uses: {UPLOAD_PAGES_PIN}"))
        self.red(PAGES_WF.replace(f"uses: {UPLOAD_PAGES_PIN}", f"uses: {CONFIGURE_PAGES_PIN}"))
        self.red(PAGES_WF.replace(f"uses: {UPLOAD_PAGES_PIN}", "uses: Actions/Deploy-Pages@" + "3" * 40))
        self.red(PAGES_WF + "  other:\n    uses: actions/deploy-pages/.github/workflows/x.yml@" + "3" * 40 + "\n")

    def test_deploy_runs_nothing_else(self):
        run = "      - name: Run\n        if: runner.os == 'Linux'\n        shell: bash\n        run: echo hi\n"
        self.red(PAGES_WF.replace("      - name: Deploy\n", run + "      - name: Deploy\n"))
        other = ("      - name: Other\n        if: runner.os == 'Linux'\n        uses: actions/github-script@"
                 + "4" * 40 + "\n")
        self.red(PAGES_WF.replace("      - name: Deploy\n", other + "      - name: Deploy\n"))
        self.red(PAGES_WF.replace("  docs-deploy:\n    runs-on: [self-hosted, release, release-linux]\n",
                                  "  docs-deploy:\n    runs-on: [self-hosted, Linux]\n"))


class L14Extras(unittest.TestCase):
    def test_local_actions_in_fuzz_jobs(self):
        job = ("fuzz:\n  runs-on: [self-hosted, Linux]\n  steps:\n    - id: fuzz\n      run: exec bash ci/run_fuzz.sh\n"
               "    - uses: ./.github/actions/x\n")
        self.assertIn("L14", rules(wf(job)))
        reusable = "fuzzer:\n  uses: ./.github/workflows/x.yml\n"
        self.assertIn("L14", rules(wf(reusable)))
        # Outside fuzz jobs a local workflow is fine (ci.yml's package job).
        self.assertNotIn("L14", rules(wf("package:\n  uses: ./.github/workflows/release-build.yml\n")))


if __name__ == "__main__":
    unittest.main()
