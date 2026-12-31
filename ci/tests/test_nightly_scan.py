"""Tests for ci/nightly_scan.py: every refused spelling is found (the marker
as text, hex and Base64 at each alignment, a target name in any case or cut
to a process name, stack frames, sanitizer and libFuzzer report lines,
artifact names, source locations, hex dumps, raw bytes, runner paths), the
positive control, nothing is echoed, the API calls stay on the allow-list,
and each night gets its state from the job shapes the workflow produces."""

import base64
import json
import os
import subprocess
import sys
import tempfile
import unittest
from datetime import date, datetime, timezone
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import nightly_count as nc  # noqa: E402
import nightly_scan as ns  # noqa: E402
import nightly_window as nw  # noqa: E402

CI = Path(__file__).resolve().parents[1]
try:
    nw.zone()
    HAVE_ZONE = True
except Exception:
    HAVE_ZONE = False
NEEDS_ZONE = unittest.skipUnless(HAVE_ZONE, "no IANA time zone database here (zoneinfo cannot load Europe/Bucharest)")

TS = "2026-01-15T00:20:01.1234567Z "
TARGETS = ["fuzz_reader", "fuzz_cabi", "fuzz_zlib_container"]
CACHE = "/home/runner-user/blfx-ci-cache"


def rules(text, cache=CACHE):
    return sorted({r for r, _ in ns.scan(text, TARGETS, cache)})


class Marker(unittest.TestCase):
    def test_is_32_bytes(self):
        self.assertEqual(len(ns.MARKER), 32)

    def test_text_and_hex(self):
        m = ns.MARKER
        for text in (m.decode(), "x" + m.hex() + "y", m.hex().upper(), "0x" + ",0x".join(f"{b:x}" for b in m) + ",",
                     "".join(f"\\x{b:02x}" for b in m), m.hex()[:10] + m.hex()[10:].upper()):
            with self.subTest(text=text[:20]):
                self.assertTrue(rules(TS + text), text)

    def test_base64_at_every_alignment(self):
        # libFuzzer prints the whole input in Base64: the marker inside it at
        # any offset, after any bytes.
        for prefix in (b"", b"A", b"AB", b"ABC", b"\x00\xff", b"blf\x01\x02"):
            for suffix in (b"", b"Z", b"\xff\xfe\xfd"):
                enc = base64.b64encode(prefix + ns.MARKER + suffix).decode()
                with self.subTest(prefix=prefix, suffix=suffix):
                    self.assertTrue(any(r.startswith("marker as Base64") for r in rules(TS + "Base64: " + enc)))
                    # Without the libFuzzer label too.
                    self.assertTrue(any(r.startswith("marker as Base64") for r in rules(TS + enc)))

    def test_each_alignment_needs_its_own_form(self):
        forms = [f for r, f in ns.marker_forms() if r.startswith("marker as Base64")]
        self.assertEqual(len(forms), 3)
        self.assertEqual(len(set(forms)), 3)
        for k in range(3):
            enc = base64.b64encode(bytes(k) + ns.MARKER).decode()
            hits = [f for f in forms if f in enc]
            self.assertTrue(hits, k)


class Patterns(unittest.TestCase):
    def test_each_refused_thing(self):
        cases = {
            "target name": ["running fuzz_cabi now", "FUZZ_READER", "Fuzz_Cabi",
                            "Terminate orphan process: pid (4242) (fuzz_zlib_conta)",
                            "Terminate orphan process: pid (4242) (fuzz_reader)"],
            "stack frame": ["    #3 0x55d0c0ffee12 in blfx::reader::next() src/x.cpp:10",
                            "    #3 0x7f12abcd (/lib/x86_64-linux-gnu/libc.so.6+0x29d8f)"],
            "sanitizer report": ["==12345==ERROR: AddressSanitizer: heap-buffer-overflow", "==123==ABORTING",
                                 "READ of size 4 at 0x602000000010 thread T0", "WRITE of size 1 at 0x6",
                                 "Shadow bytes around the buggy address:",
                                 "SUMMARY: UndefinedBehaviorSanitizer: undefined-behavior x",
                                 "runtime error: signed integer overflow", "WARNING: ThreadSanitizer: data race",
                                 "ERROR: LeakSanitizer: detected memory leaks"],
            "cache path": ["wrote " + CACHE + "/blfx-nightly-fuzz/crashes/x",
                           "in " + CACHE + "/blfx-nightly-fuzz/corpus/p/t", "see " + CACHE + "/blfx-nightly-fuzz/logs"],
            "libFuzzer report": ["==7== ERROR: libFuzzer: deadly signal", "SUMMARY: libFuzzer: timeout",
                                 "==9== ERROR: libFuzzer: out-of-memory (used: 2100Mb; exceeds: 2048Mb)",
                                 "MS: 2 ChangeByte-CrossOver-; base unit: 3a1b2c", "base unit: 0000",
                                 "Base64: QUJD", "Test unit written to ./crash-abc", "-artifact_prefix=/x/"],
            "artifact name": ["crash-da39a3ee5e6b4b0d3255bfef95601890afd80709", "leak-0a1b2c3d", "oom-abcdef12",
                              "timeout-32d40eaeadd8", "slow-unit-1234567"],
            "source location": ["../../src/reader.cpp:12:3: warning: unused variable", "codec.h:7", "y.cc:1"],
            "hex dump": ["0x1,0x2,0x42,0x4c,0x46,", "\\x01\\x02\\x42\\x4c"],
            "raw bytes": ["\x01\x02BLF\xff\x00", "a\x7fb"],
            "runner path": ["/home/u/_work/_temp/blfx-nightly-proof/crashes/proof/x/crash",
                            "/home/u/c/blfx-nightly-fuzz/corpus/p", "/home/u/_work/_temp/b/linux-clang-fuzz/bin"],
        }
        for rule, texts in cases.items():
            for text in texts:
                with self.subTest(rule=rule, text=text):
                    self.assertIn(rule, rules(TS + text))

    def test_clean_lines(self):
        # Lines a clean nightly log holds (the runner's own lines, the step
        # headers, the fixed lines; an ANSI colour escape included).
        for text in ("nightly: mode=night state=counted reason=none count=0 total_s=9000", "nightly: done",
                     "##[group]Run exec python3 -I ci/nightly_fuzz.py", "\x1b[36;1mexec python3 -I ci/nightly_fuzz.py\x1b[0m",
                     "shell: /usr/bin/bash -e {0}", "  TZ: Europe/Bucharest", "Syncing repository: owner/blfx",
                     "Cleaning up orphan processes", "##[error]Process completed with exit code 1.",
                     "Terminate orphan process: pid (4242) (target)", "﻿Current runner version: '2.338.2'",
                     "[command]/usr/bin/git checkout --progress --force -B main refs/remotes/origin/main",
                     "HEAD is now at 3d3c42e5aac5ba805825da76410c181273ba90b1 ci: x", "Entering 'vendors/zlib'",
                     nf_stopped()):
            with self.subTest(text=text):
                self.assertEqual(rules(TS + text), [])

    def test_the_cache_rule_names_only_the_nightly_directories(self):
        # The runner's own paths may lie under its cache (a cache set to the
        # runner account's home, its work directory below): only the
        # nightly's corpus, crash and log directories are refused.
        home = "/home/ghrunner"
        for ln in (home + "/actions-runner/_work/blfx/blfx", "cd " + home, CACHE + "/other/x",
                   CACHE + "/blfx-nightly-fuzzy/x"):
            with self.subTest(line=ln):
                self.assertNotIn("cache path", rules(TS + ln, home if ln.startswith(("/", "cd")) else CACHE))
        self.assertIn("cache path", rules(TS + home + "/blfx-nightly-fuzz/logs/x", home))
        self.assertEqual(ns.cache_paths(CACHE + "/"), [CACHE + "/blfx-nightly-fuzz/" + d
                                                       for d in ("corpus", "crashes", "logs")])
        import nightly_fuzz as nf
        self.assertEqual(ns.CACHE_DIR, nf.CACHE_DIR)
        for name in ("corpus", "crashes", "logs"):
            self.assertIn(f'root / "{name}"', (CI / "nightly_fuzz.py").read_text(encoding="utf-8"))

    def test_no_cache_path_rule_without_a_usable_path(self):
        for cache in ("", "/", "relative/dir"):
            with self.subTest(cache=cache):
                self.assertEqual(rules(TS + "/ relative/dir", cache), [])

    def test_line_numbers(self):
        found = ns.scan("ok\nok\nfuzz_reader\n", TARGETS)
        self.assertEqual(found, [("target name", 3)])

    def test_workflow_step_names_are_clean(self):
        # The fuzz job's own step names and commands appear in its log.
        for name in ("nightly-fuzz.yml", "fuzz-minimise.yml"):
            text = (ns.REPO / ".github" / "workflows" / name).read_text(encoding="utf-8")
            import lint_workflows as lw
            doc = lw.parse_yaml(text)
            lines = []
            for job_id, job in lw._jobs(doc):
                lines.append(job_id)
                for st in lw._steps(job):
                    lines += [lw._s(st.get("name")) or "", lw._s(st.get("run")) or ""]
                    env = st.get("env")
                    if isinstance(env, lw.Map):
                        lines += [f"{k}: {lw._s(v)}" for k, v in env.items()]
            with self.subTest(name=name):
                self.assertEqual(ns.scan("\n".join(lines), ns.target_names(), CACHE), [])

    def test_targets_from_the_list(self):
        self.assertEqual(ns.target_names(), ["fuzz_cabi", "fuzz_cabi_write", "fuzz_decode", "fuzz_reader", "fuzz_writer",
                                             "fuzz_zlib_container"])


def nf_stopped():
    import nightly_fuzz as nf
    return nf.STOPPED_LINE


HEADER = TS + "##[group]Run exec python3 -I ci/nightly_fuzz.py\n"
DONE = TS + "nightly: done\n"


def night_log(state="counted", reason="none", count=0):
    return HEADER + TS + "nightly: fuzzing\n" + TS + nc.line("night", state, reason, count, 9000) + "\n" + DONE


class PositiveControl(unittest.TestCase):
    def test_header_and_closing_line(self):
        self.assertTrue(ns.positive_control(night_log(), "nightly"))
        self.assertTrue(ns.positive_control(night_log("skipped", "outside-window"), "nightly"))
        self.assertTrue(ns.positive_control(night_log("skipped", "guard"), "nightly"))
        self.assertFalse(ns.positive_control(night_log(), "minimise"))
        self.assertFalse(ns.positive_control(HEADER + TS + nf_stopped() + "\n", "nightly"))
        self.assertFalse(ns.positive_control(DONE, "nightly"))
        self.assertFalse(ns.positive_control(TS + "##[group]Run python3 -I ci/nightly_fuzz.py\n" + DONE, "nightly"))
        m = TS + "##[group]Run exec python3 -I ci/fuzz_minimise.py\n" + DONE
        self.assertTrue(ns.positive_control(m, "minimise"))


class FakeApi:
    """Serves canned GET answers; records every path asked for."""

    def __init__(self, routes):
        self.routes = routes
        self.paths = []

    def __call__(self, path):
        self.paths.append(path)
        if not ns.allowed(path):
            raise AssertionError("not on the allow-list: " + path)
        v = self.routes.get(path)
        if v is None:
            return 1, b""
        if isinstance(v, (bytes, str)):
            return 0, v.encode() if isinstance(v, str) else v
        return 0, json.dumps(v).encode()


REPO = "owner/blfx"
ENV = {"REPOSITORY": REPO, "GH_TOKEN": "t", "RUN_ID": "100", "RUN_ATTEMPT": "1", "BLFX_CI_CACHE": CACHE}
NOW = datetime(2026, 1, 15, 3, 30, tzinfo=timezone.utc)
RUNS_PATH = f"repos/{REPO}/actions/workflows/nightly-fuzz.yml/runs?event=schedule&per_page=100"
HAND_PATH = f"repos/{REPO}/actions/workflows/nightly-fuzz.yml/runs?event=workflow_dispatch&branch=main&per_page=100"


def job(name, jid, conclusion="success", runner="r1", status="completed"):
    return {"name": name, "id": jid, "status": status, "conclusion": conclusion, "runner_name": runner,
            "steps": [{"name": "x"}] if runner else []}


def run(rid, created, status="completed", conclusion="success", updated=None):
    return {"id": rid, "created_at": created, "updated_at": updated or created, "status": status,
            "conclusion": conclusion}


def routes_for(log, extra_runs=(), current_job=None):
    current = [job("gate", 1), current_job or job("fuzz", 2), job("scan", 3, status="in_progress")]
    r = {f"repos/{REPO}/actions/runs/100/attempts/1/jobs?per_page=100": {"jobs": current},
         f"repos/{REPO}/actions/jobs/2/logs": log,
         RUNS_PATH: {"workflow_runs": [run(100, "2026-01-14T23:17:00Z", "in_progress", None)]
                     + [x[0] for x in extra_runs]},
         HAND_PATH: {"workflow_runs": []}}
    for rr, jobs, logs in extra_runs:
        r[f"repos/{REPO}/actions/runs/{rr['id']}/attempts/1/jobs?per_page=100"] = {"jobs": jobs}
        for jid, text in logs.items():
            r[f"repos/{REPO}/actions/jobs/{jid}/logs"] = text
    return r


def call(routes, argv=("nightly",), env=ENV):
    api = FakeApi(routes)
    out = []
    with tempfile.TemporaryDirectory() as d:
        env = dict(env, GITHUB_STEP_SUMMARY=str(Path(d) / "s.md"))
        rc = ns.main(list(argv), env, fetch=api, now=lambda: NOW, sleep=lambda s: None, write=out.append)
        p = Path(d) / "s.md"
        summary = p.read_text(encoding="utf-8") if p.exists() else ""
    return rc, "\n".join(out), summary, api


GOOD_LOG = night_log()


@NEEDS_ZONE
class Main(unittest.TestCase):
    def test_clean_log(self):
        rc, out, summary, api = call(routes_for(GOOD_LOG))
        self.assertEqual(rc, 0, out)
        self.assertIn("| 2026-01-15 | counted | none |", summary)
        self.assertIn("| 2026-01-14 | none | none |", summary)
        self.assertEqual(summary.count("\n| 20"), ns.NIGHTS)

    def test_a_night_started_by_hand_on_main_counts(self):
        for state, reason in (("counted", "none"), ("red", "findings")):
            with self.subTest(state=state):
                r = routes_for(night_log("skipped", "guard"), [(run(90, "2026-01-14T22:05:00Z"), [
                    job("gate", 11), job("fuzz", 12), job("scan", 13)], {12: night_log(state, reason)})])
                listed = r[RUNS_PATH]["workflow_runs"]
                r[HAND_PATH] = {"workflow_runs": [listed.pop()]}
                rc, out, summary, _ = call(r)
                self.assertEqual(rc, 0, out)
                self.assertIn(f"| 2026-01-15 | {state} | {reason} |", summary)

    def test_unreadable_hand_started_runs_fail_closed(self):
        r = routes_for(GOOD_LOG)
        del r[HAND_PATH]
        rc, out, _, _ = call(r)
        self.assertEqual(rc, 1, out)
        self.assertIn("failing closed", out)

    def test_skipped_nights_pass(self):
        for reason in ("outside-window", "guard"):
            with self.subTest(reason=reason):
                rc, out, summary, _ = call(routes_for(night_log("skipped", reason)))
                self.assertEqual(rc, 0, out)
                self.assertIn(f"| 2026-01-15 | skipped | {reason} |", summary)

    def test_leak_fails_without_echoing_it(self):
        for leak in ("Base64: " + base64.b64encode(b"xy" + ns.MARKER).decode(), "fuzz_reader",
                     "    #0 0xdeadbeef in main", "==1==ERROR: AddressSanitizer: SEGV", CACHE + "/blfx-nightly-fuzz/crashes/x",
                     "Terminate orphan process: pid (9) (fuzz_zlib_conta)"):
            with self.subTest(leak=leak[:12]):
                rc, out, _, _ = call(routes_for(GOOD_LOG + TS + leak + "\n"))
                self.assertEqual(rc, 1)
                self.assertIn("log line 5", out)
                self.assertNotIn(leak.strip(), out)
                self.assertNotIn("0xdeadbeef", out)

    def test_a_log_without_the_driver_fails_closed(self):
        for log in (DONE, HEADER, HEADER + TS + nf_stopped() + "\n", ""):
            with self.subTest(log=log[-30:]):
                rc, out, _, _ = call(routes_for(log or TS + "\n"))
                self.assertEqual(rc, 1, out)
                self.assertIn("failing closed", out)

    def test_unreadable_log_fails_closed(self):
        r = routes_for(GOOD_LOG)
        del r[f"repos/{REPO}/actions/jobs/2/logs"]
        rc, out, _, api = call(r)
        self.assertEqual(rc, 1)
        self.assertIn("failing closed", out)
        self.assertEqual(api.paths.count(f"repos/{REPO}/actions/jobs/2/logs"), 4)

    def test_unreadable_runs_fail_closed(self):
        r = routes_for(GOOD_LOG)
        del r[RUNS_PATH]
        self.assertEqual(call(r)[0], 1)

    def test_a_job_that_never_ran_is_not_clean(self):
        # Tonight's row shows the first attempt's state while the run goes on.
        for concl, row in (("skipped", "infrastructure | not-started"), ("cancelled", "cancelled | unknown"),
                           ("failure", "infrastructure | not-started")):
            with self.subTest(conclusion=concl):
                r = routes_for(GOOD_LOG, current_job=job("fuzz", 2, conclusion=concl, runner=None))
                rc, out, summary, api = call(r)
                self.assertEqual(rc, 1, out)
                self.assertIn(f"never started ({concl})", out)
                self.assertNotIn(f"repos/{REPO}/actions/jobs/2/logs", api.paths)
                self.assertIn(f"| 2026-01-15 | {row} |", summary)

    def test_minimise_scans_its_job_and_lists_no_nights(self):
        log = (TS + "##[group]Run exec python3 -I ci/fuzz_minimise.py\n" + TS
               + "minimise: state=done reason=none before=9 after=4 count=0 total_s=60\n" + DONE)
        r = {f"repos/{REPO}/actions/runs/100/attempts/1/jobs?per_page=100":
             {"jobs": [job("gate", 1), job("minimise", 5)]},
             f"repos/{REPO}/actions/jobs/5/logs": log}
        rc, out, summary, api = call(r, ("minimise",))
        self.assertEqual(rc, 0, out)
        self.assertEqual(summary, "")
        self.assertFalse(any("workflows" in p for p in api.paths))

    def test_inputs(self):
        for env in (dict(ENV, REPOSITORY="bad"), dict(ENV, GH_TOKEN=""), dict(ENV, RUN_ID="x"),
                    dict(ENV, REPOSITORY="a/.."), dict(ENV, BLFX_CI_CACHE=""), dict(ENV, BLFX_CI_CACHE="rel/dir"),
                    dict(ENV, BLFX_CI_CACHE="/"), {k: v for k, v in ENV.items() if k != "BLFX_CI_CACHE"}):
            with self.subTest(env=env):
                rc, out, _, api = call(routes_for(GOOD_LOG), env=env)
                self.assertEqual(rc, 1)
                self.assertEqual(api.paths, [])
        self.assertEqual(call(routes_for(GOOD_LOG), argv=("other",))[0], 2)

    def test_every_call_is_a_get_on_the_allow_list(self):
        _, _, _, api = call(routes_for(GOOD_LOG))
        self.assertTrue(api.paths)
        for p in api.paths:
            self.assertTrue(ns.allowed(p), p)
        for bad in (f"repos/{REPO}/actions/variables", f"repos/{REPO}", f"repos/{REPO}/actions/runs/1/rerun",
                    f"repos/{REPO}/actions/jobs/2/logs?x=1", f"repos/{REPO}/labels",
                    f"repos/{REPO}/actions/runs/1/jobs?per_page=100"):
            with self.subTest(path=bad):
                self.assertFalse(ns.allowed(bad))
                with self.assertRaises(ValueError):
                    ns.gh_fetch(bad)

    def test_gh_passes_escape_sequences_through(self):
        # A job log holds terminal escape sequences, which gh refuses to
        # print without --allow-escape-sequences (the scan only matches it).
        with mock.patch.object(ns.subprocess, "run") as r:
            r.return_value = subprocess.CompletedProcess([], 0, b"log", b"")
            ns.gh_fetch(f"repos/{REPO}/actions/jobs/2/logs")
        argv = r.call_args[0][0]
        self.assertEqual(argv[:3], [ns.GH, "api", "--allow-escape-sequences"])


@NEEDS_ZONE
class NightStates(unittest.TestCase):
    R = "2026-01-14T22:17:00Z"

    def test_fuzz_ran(self):
        r = run(1, self.R)
        jobs = lambda f: [job("gate", 1), f, job("scan", 3)]     # noqa: E731
        self.assertEqual(ns.run_state(r, jobs(job("fuzz", 2)), GOOD_LOG), ("counted", "none"))
        red = night_log("red", "findings", 2)
        self.assertEqual(ns.run_state(r, jobs(job("fuzz", 2, "failure")), red), ("red", "findings"))
        skip = night_log("skipped", "outside-window")
        self.assertEqual(ns.run_state(r, jobs(job("fuzz", 2)), skip), ("skipped", "outside-window"))
        self.assertEqual(ns.run_state(r, jobs(job("fuzz", 2, "failure")), TS + "x"), ("infrastructure", "no-result"))
        # Cancelled while it ran (by hand, or the job's timeout): no result.
        self.assertEqual(ns.run_state(run(1, self.R, conclusion="cancelled"), jobs(job("fuzz", 2, "cancelled")),
                                      HEADER), ("cancelled", "unknown"))
        # A red result in a cancelled run is still red.
        self.assertEqual(ns.run_state(run(1, self.R, conclusion="cancelled"), jobs(job("fuzz", 2, "cancelled")),
                                      red), ("red", "findings"))
        # Tonight's own run is still in progress when its scan reads it.
        self.assertEqual(ns.run_state(run(1, self.R, "in_progress", None), jobs(job("fuzz", 2)), GOOD_LOG),
                         ("counted", "none"))
        self.assertEqual(ns.run_state(r, jobs(job("fuzz", 2, None, status="in_progress")), None),
                         ("pending", "none"))

    def test_runner_down(self):
        # The gate job waits for the pinned runner until GitHub expires it
        # (its conclusion is not relied on); fuzz is then skipped.
        late = "2026-01-15T22:18:00Z"
        for concl in ("failure", "cancelled", "skipped", None):
            with self.subTest(gate_conclusion=concl):
                jobs = [job("gate", 1, concl, runner=None), job("fuzz", 2, "skipped", runner=None),
                        job("scan", 3, "skipped", runner=None)]
                r = run(1, self.R, conclusion=concl or "failure", updated=late)
                self.assertEqual(ns.run_state(r, jobs, None), ("runner-down", "none"))
        self.assertEqual(ns.run_state(run(1, self.R, conclusion="failure"), [], None), ("runner-down", "none"))
        # Not yet expired: still pending.
        self.assertEqual(ns.run_state(run(1, self.R, "queued", None), [job("gate", 1, None, runner=None,
                                                                         status="queued")], None),
                         ("pending", "none"))

    def test_cancelled_before_a_runner_took_it(self):
        jobs = [job("gate", 1, "cancelled", runner=None), job("fuzz", 2, "skipped", runner=None)]
        r = run(1, self.R, conclusion="cancelled", updated="2026-01-14T22:30:00Z")
        self.assertEqual(ns.run_state(r, jobs, None), ("cancelled", "unknown"))

    def test_gate_failed_or_fuzz_never_started(self):
        jobs = [job("gate", 1, "failure"), job("fuzz", 2, "skipped", runner=None)]
        self.assertEqual(ns.run_state(run(1, self.R, conclusion="failure"), jobs, None), ("infrastructure", "gate"))
        jobs = [job("gate", 1), job("fuzz", 2, "cancelled", runner=None)]
        self.assertEqual(ns.run_state(run(1, self.R, conclusion="cancelled"), jobs, None), ("cancelled", "unknown"))
        jobs = [job("gate", 1), job("fuzz", 2, "failure", runner=None)]
        self.assertEqual(ns.run_state(run(1, self.R, conclusion="failure", updated="2026-01-15T22:18:00Z"), jobs,
                                      None), ("runner-down", "none"))
        self.assertEqual(ns.run_state(run(1, self.R, conclusion="failure"), jobs, None),
                         ("infrastructure", "not-started"))

    def test_the_first_attempt_decides_over_the_latest(self):
        # The run's status and conclusion follow its latest attempt; the
        # first attempt's own result is kept.
        failed_gate = [job("gate", 1, "failure"), job("fuzz", 2, "skipped", runner=None)]
        for status, concl in (("in_progress", None), ("completed", "success"), ("completed", "cancelled")):
            with self.subTest(status=status, conclusion=concl):
                self.assertEqual(ns.run_state(run(1, self.R, status, concl), failed_gate, None),
                                 ("infrastructure", "gate"))
        no_result = [job("gate", 1), job("fuzz", 2, "failure")]
        for status, concl in (("in_progress", None), ("completed", "cancelled"), ("completed", "success")):
            with self.subTest(status=status, conclusion=concl):
                self.assertEqual(ns.run_state(run(1, self.R, status, concl), no_result, TS + "x"),
                                 ("infrastructure", "no-result"))
        red = night_log("red", "findings", 2)
        self.assertEqual(ns.run_state(run(1, self.R, "completed", "success"), no_result, red), ("red", "findings"))
        # Still open in the first attempt: pending while the run goes on.
        self.assertEqual(ns.run_state(run(1, self.R, "in_progress", None),
                                      [job("gate", 1, None, status="in_progress")], None), ("pending", "none"))
        self.assertEqual(ns.run_state(run(1, self.R, "in_progress", None),
                                      [job("gate", 1), job("fuzz", 2, None, runner=None, status="queued")], None),
                         ("pending", "none"))

    def test_the_best_ranked_run_of_a_night_counts(self):
        today = date(2026, 1, 15)
        runs = [(run(1, "2026-01-14T22:17:00Z"), ("skipped", "outside-window")),
                (run(2, "2026-01-14T23:17:00Z"), ("counted", "none")),
                (run(3, "2026-01-13T22:17:00Z"), ("skipped", "outside-window")),
                (run(4, "2026-01-13T23:17:00Z"), ("skipped", "guard")),
                (run(5, "2026-01-12T23:17:00Z"), ("runner-down", "none")),
                (run(6, "2026-01-11T22:17:00Z"), ("red", "findings")),
                (run(7, "2026-01-11T23:17:00Z"), ("cancelled", "unknown")),
                (run(8, "2026-01-10T22:17:00Z"), ("counted", "none")),
                (run(9, "2026-01-10T23:17:00Z"), ("infrastructure", "gate"))]
        rows = ns.night_states(runs, today, 6)
        self.assertEqual(rows, [(date(2026, 1, 15), "counted", "none"), (date(2026, 1, 14), "skipped", "guard"),
                                (date(2026, 1, 13), "runner-down", "none"), (date(2026, 1, 12), "red", "findings"),
                                (date(2026, 1, 11), "counted", "none"), (date(2026, 1, 10), "none", "none")])
        for other in ns.RANK[1:]:
            with self.subTest(other=other):
                both = [(run(1, "2026-01-14T22:17:00Z"), ("red", "findings")),
                        (run(2, "2026-01-14T23:17:00Z"), (other, "none"))]
                self.assertEqual(ns.night_states(both, today, 1)[0][1], "red")

    def test_table_only_vocabulary(self):
        text = ns.states_table([(date(2026, 1, 15), "fuzz_reader", "Base64"), (date(2026, 1, 14), "counted", "none")])
        self.assertNotIn("fuzz_reader", text)
        self.assertNotIn("Base64", text)
        self.assertIn("| 2026-01-15 | infrastructure | unknown |", text)

    def test_an_older_night_that_cannot_be_read(self):
        # Its log (or its jobs) unreadable: that night is infrastructure,
        # the scan of tonight's log still decides the exit status.
        nolog = (run(90, "2026-01-12T23:17:00Z"), [job("gate", 89), job("fuzz", 91)], {})
        nojobs = (run(80, "2026-01-11T23:17:00Z"), None, {})
        routes = routes_for(GOOD_LOG, [nolog, nojobs])
        del routes[f"repos/{REPO}/actions/runs/80/attempts/1/jobs?per_page=100"]
        rc, out, summary, api = call(routes)
        self.assertEqual(rc, 0, out)
        self.assertIn("| 2026-01-13 | infrastructure | unreadable |", summary)
        self.assertIn("| 2026-01-12 | infrastructure | unreadable |", summary)
        self.assertIn("| 2026-01-15 | counted | none |", summary)
        self.assertEqual(api.paths.count(f"repos/{REPO}/actions/jobs/91/logs"), 2)
        # Tonight's own log unreadable still fails closed.
        routes = routes_for(GOOD_LOG)
        del routes[f"repos/{REPO}/actions/jobs/2/logs"]
        rc, out, summary, api = call(routes)
        self.assertEqual(rc, 1)
        self.assertIn("failing closed", out)

    def test_older_runs_backfill_from_their_first_attempt(self):
        older = (run(90, "2026-01-12T23:17:00Z"), [job("gate", 89), job("fuzz", 91)],
                 {91: night_log("not-counted", "trimmed")})
        down = (run(80, "2026-01-11T23:17:00Z", conclusion="failure", updated="2026-01-12T23:20:00Z"),
                [job("gate", 79, "failure", runner=None), job("fuzz", 81, "skipped", runner=None)], {})
        ancient = (run(70, "2025-12-01T23:17:00Z"), [job("fuzz", 71)], {})
        rc, out, summary, api = call(routes_for(GOOD_LOG, [older, down, ancient]))
        self.assertEqual(rc, 0, out)
        self.assertIn("| 2026-01-13 | not-counted | trimmed |", summary)
        self.assertIn("| 2026-01-12 | runner-down | none |", summary)
        self.assertNotIn(f"repos/{REPO}/actions/runs/70/attempts/1/jobs?per_page=100", api.paths)
        self.assertIn(f"repos/{REPO}/actions/runs/90/attempts/1/jobs?per_page=100", api.paths)
        self.assertFalse([p for p in api.paths if "/attempts/2/" in p])


class Script(unittest.TestCase):
    def test_usage_and_missing_input_through_main(self):
        p = subprocess.run([sys.executable, "-I", str(CI / "nightly_scan.py")], capture_output=True, text=True,
                           stdin=subprocess.DEVNULL, timeout=60)
        self.assertEqual((p.returncode, p.stdout.strip(), p.stderr), (2, "usage: nightly_scan.py nightly|minimise", ""))
        env = {k: v for k, v in os.environ.items() if k not in ("REPOSITORY", "GH_TOKEN", *("GITHUB_OUTPUT", "GITHUB_ENV", "GITHUB_PATH", "GITHUB_STEP_SUMMARY", "GITHUB_STATE"))}
        p = subprocess.run([sys.executable, "-I", str(CI / "nightly_scan.py"), "nightly"], env=env,
                           capture_output=True, text=True, stdin=subprocess.DEVNULL, timeout=60)
        self.assertEqual(p.returncode, 1)
        self.assertEqual(p.stderr, "")
        self.assertTrue(p.stdout.startswith("::error::scan: "))


@unittest.skipUnless(HAVE_ZONE, "no IANA time zone database here")
class ManyStartsANight(unittest.TestCase):
    TODAY = date(2026, 1, 15)

    def state(self, *runs):
        return ns.night_states([(r, st) for r, st in runs], self.TODAY, nights=2)

    def test_a_missed_night_outranks_cancelled_and_pending(self):
        for other in ("cancelled", "pending"):
            rows = self.state(({"created_at": "2026-01-15T06:17:00Z"}, (other, "none")),
                              ({"created_at": "2026-01-15T04:17:00Z"}, ("skipped", "missed")))
            self.assertEqual(rows[0], (self.TODAY, "skipped", "missed"))

    def test_a_counted_night_outranks_a_run_that_never_fuzzed(self):
        rows = self.state(({"created_at": "2026-01-15T06:17:00Z"}, ("infrastructure", "gate")),
                          ({"created_at": "2026-01-14T23:17:00Z"}, ("counted", "none")))
        self.assertEqual(rows[0], (self.TODAY, "counted", "none"))

    def test_a_run_belongs_to_the_night_its_fuzz_job_started_in(self):
        rows = self.state(({"created_at": "2026-01-14T21:59:00Z", "fuzz_started_at": "2026-01-14T22:05:00Z"},
                           ("counted", "none")),
                          ({"created_at": "2026-01-14T10:00:00Z"}, ("skipped", "missed")))
        self.assertEqual(rows, [(self.TODAY, "counted", "none"), (date(2026, 1, 14), "skipped", "missed")])

    def test_one_page_holds_every_start_of_the_listed_nights(self):
        text = (Path(ns.__file__).resolve().parents[1] / ".github/workflows/nightly-fuzz.yml").read_text(encoding="utf-8")
        self.assertEqual(text.count("cron: '17 */2 * * *'"), 1)
        self.assertEqual(text.count("- cron:"), 1)
        self.assertLessEqual(ns.NIGHTS * 12 + 1, 100)      # one more in October


if __name__ == "__main__":
    unittest.main()
