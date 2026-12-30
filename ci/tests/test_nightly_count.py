"""Tests for ci/nightly_count.py: the exit-status map, the explicit flags,
the night's outcome and the fixed template of the report steps."""

import contextlib
import io
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import nightly_count as nc  # noqa: E402

SCRIPT = Path(__file__).resolve().parents[1] / "nightly_count.py"


class Classify(unittest.TestCase):
    def test_map(self):
        self.assertEqual(nc.classify(0), "clean")
        for status in (77, 79, 71):
            with self.subTest(status=status):
                self.assertEqual(nc.classify(status), "finding")
        # Anything else is infrastructure, never a finding: the sanitizers'
        # default 1, a shell's 127/126, a signal, a kill (None).
        for status in (1, 2, 70, 76, 78, 126, 127, 134, 137, -9, None):
            with self.subTest(status=status):
                self.assertEqual(nc.classify(status), "infrastructure")

    def test_flags_are_explicit(self):
        flags = nc.fuzzer_flags(1200, "/x/")
        self.assertEqual(flags, ["-max_total_time=1200", "-error_exitcode=77", "-timeout=25",
                                 "-timeout_exitcode=79", "-rss_limit_mb=2048", "-artifact_prefix=/x/"])
        self.assertEqual(nc.FINDINGS, {77: "crash", 79: "hang", 71: "oom"})

    def test_sanitizer_reports_end_with_the_crash_status(self):
        # Without exitcode= a sanitizer report ends the fuzzer with 1, which
        # would read as infrastructure.
        env = nc.fuzzer_env({"PATH": "/bin", "ASAN_OPTIONS": "exitcode=1"})
        self.assertEqual(env["ASAN_OPTIONS"], "exitcode=77")
        self.assertIn("exitcode=77", env["UBSAN_OPTIONS"].split(":"))
        self.assertEqual(env["PATH"], "/bin")


class Outcome(unittest.TestCase):
    def res(self, *classes):
        return [{"class": c, "reason": "status"} if c == "infrastructure" else {"class": c} for c in classes]

    def test_counted(self):
        self.assertEqual(nc.outcome(self.res("clean", "clean"), False, False),
                         {"state": "counted", "reason": "none", "count": 0, "infra": False})

    def test_red_with_the_total_count(self):
        o = nc.outcome(self.res("finding", "clean", "finding"), False, False)
        self.assertEqual((o["state"], o["count"], o["infra"]), ("red", 2, False))

    def test_findings_beside_infrastructure_stay_red(self):
        # A finding is never hidden behind an infrastructure failure: the
        # night is red with its count, the failure noted alongside.
        o = nc.outcome(self.res("finding", "infrastructure"), False, False)
        self.assertEqual((o["state"], o["reason"], o["count"], o["infra"]), ("red", "findings", 1, True))
        o = nc.outcome(self.res("finding", "infrastructure"), True, True)
        self.assertEqual((o["state"], o["count"], o["infra"]), ("red", 1, True))

    def test_infrastructure_alone(self):
        o = nc.outcome(self.res("clean", "infrastructure"), True, False)
        self.assertEqual((o["state"], o["reason"], o["count"], o["infra"]), ("infrastructure", "status", 0, True))

    def test_trimmed_night_does_not_count(self):
        self.assertEqual(nc.outcome(self.res("clean"), True, False)["state"], "not-counted")

    def test_proof(self):
        self.assertEqual(nc.outcome(self.res("clean"), False, True)["state"], "proof")
        self.assertEqual(nc.outcome(self.res("finding"), False, True)["state"], "red")


class Template(unittest.TestCase):
    def test_line_round_trip(self):
        text = nc.line("night", "counted", "none", 0, 9000)
        self.assertEqual(text, "nightly: mode=night state=counted reason=none count=0 total_s=9000")
        self.assertEqual(nc.parse_line("2026-01-15T03:00:00Z " + text),
                         {"mode": "night", "state": "counted", "reason": "none", "count": 0, "total_s": 9000})

    def test_only_the_vocabulary(self):
        for args in (("night", "counted", "fuzz_reader", 0, 1), ("night", "x", "none", 0, 1),
                     ("other", "counted", "none", 0, 1)):
            with self.subTest(args=args), self.assertRaises(ValueError):
                nc.line(*args)
        self.assertIsNone(nc.parse_line("nightly: mode=night state=counted reason=none count=x total_s=1"))

    def test_summary_holds_only_the_fields(self):
        text = nc.summary("night", "red", "findings", 2, 7000)
        self.assertEqual(text, nc.SUMMARY_TEMPLATE.format(mode="night", state="red", reason="findings",
                                                          count=2, total_s=7000))


class ReportSteps(unittest.TestCase):
    def env(self, **kw):
        base = {"MODE": "night", "STATE": "counted", "REASON": "none", "COUNT": "0", "TOTAL_S": "9000"}
        base.update(kw)
        return base

    def run_report(self, env):
        out = []
        with tempfile.TemporaryDirectory() as d:
            env = dict(env, GITHUB_STEP_SUMMARY=str(Path(d) / "summary.md"))
            buf = io.StringIO()
            with contextlib.redirect_stdout(buf):
                rc = nc.report(env)
            out = buf.getvalue()
            p = Path(d) / "summary.md"
            summary = p.read_text(encoding="utf-8") if p.exists() else ""
        return rc, out, summary

    def test_green(self):
        rc, out, summary = self.run_report(self.env())
        self.assertEqual(rc, 0)
        self.assertIn("state=counted", out)
        self.assertIn("| total count | 0 |", summary)

    def test_red_on_a_count(self):
        rc, out, summary = self.run_report(self.env(STATE="red", REASON="findings", COUNT="3"))
        self.assertEqual(rc, 1)
        self.assertIn("3 target(s)", out)
        self.assertIn("| total count | 3 |", summary)

    def test_red_when_the_night_was_not_fuzzed(self):
        for state, reason, text in (("skipped", "missed", "was not fuzzed"),
                                    ("skipped", "unclean", "did not end clean"),
                                    ("not-counted", "trimmed", "ran out of time")):
            with self.subTest(reason=reason):
                rc, out, summary = self.run_report(self.env(STATE=state, REASON=reason, TOTAL_S="0"))
                self.assertEqual(rc, 1)
                self.assertIn("::error::nightly fuzz: ", out)
                self.assertIn(text, out)
                self.assertIn(f"| reason | {reason} |", summary)

    def test_a_skip_for_the_guard_is_green(self):
        rc, out, _ = self.run_report(self.env(STATE="skipped", REASON="guard", TOTAL_S="0"))
        self.assertEqual(rc, 0)
        self.assertNotIn("::error::", out)

    def test_no_result_echoes_nothing(self):
        # A fuzz step that left a value outside the vocabulary: the report
        # prints a fixed line only, never the value (the infra step is red).
        rc, out, summary = self.run_report(self.env(STATE="fuzz_reader crashed", COUNT=""))
        self.assertEqual(rc, 0)
        self.assertEqual(out.strip(), "nightly: no result from the fuzz step")
        self.assertEqual(summary, "")

    def test_infra(self):
        # Its output captured: an ::error:: line printed here would become an
        # annotation on the CI job that runs these tests.
        with contextlib.redirect_stdout(io.StringIO()) as buf:
            self.assertEqual(nc.infra({"FUZZ_OUTCOME": "success", "INFRA": "false"}), 0)
            for env in ({"FUZZ_OUTCOME": "success", "INFRA": "true"}, {"FUZZ_OUTCOME": "failure", "INFRA": "false"},
                        {"FUZZ_OUTCOME": "skipped", "INFRA": ""}, {}):
                with self.subTest(env=env):
                    self.assertEqual(nc.infra(env), 1)
        self.assertIn("::error::nightly fuzz: infrastructure failure", buf.getvalue())

    def test_cli(self):
        env = dict(clean_env(), FUZZ_OUTCOME="success", INFRA="false")
        p = subprocess.run([sys.executable, "-I", str(SCRIPT), "infra"], env=env, capture_output=True, text=True,
                           stdin=subprocess.DEVNULL)
        self.assertEqual(p.returncode, 0, p.stdout + p.stderr)
        p = subprocess.run([sys.executable, "-I", str(SCRIPT), "nope"], capture_output=True, text=True,
                           stdin=subprocess.DEVNULL)
        self.assertEqual(p.returncode, 2)

    def test_cli_error_prints_one_fixed_line(self):
        # The summary path is a directory: the write fails inside the script,
        # which prints one fixed line, never a traceback with the path.
        with tempfile.TemporaryDirectory() as d:
            env = dict(clean_env(), MODE="night", STATE="red", REASON="findings", COUNT="2", TOTAL_S="9",
                       GITHUB_STEP_SUMMARY=d)
            p = subprocess.run([sys.executable, "-I", str(SCRIPT), "report"], env=env, capture_output=True,
                               text=True, stdin=subprocess.DEVNULL)
        self.assertEqual(p.returncode, 1)
        self.assertEqual(p.stdout.strip(), "nightly: internal error in the report step")
        self.assertEqual(p.stderr, "")


def clean_env():
    """The environment without the runner's command files: a script under
    test must never write to the CI job that runs these tests."""
    files = ("GITHUB_OUTPUT", "GITHUB_ENV", "GITHUB_PATH", "GITHUB_STEP_SUMMARY", "GITHUB_STATE")
    return {k: v for k, v in os.environ.items() if k not in files}


if __name__ == "__main__":
    unittest.main()
