"""Tests for ci/nightly_fuzz.py: the modes, the window and the date guard,
the per-target time and the wall-clock limits, the outcome, the corpus
recovery, and the property that matters most: no output of anything the
run starts, no exception text and no target name reaches the job log (the
real build steps run fake tools and fake fuzzers that print a secret to
both streams and try the runner's command files), a cancel stops it
cleanly, and a target never runs under its own name."""

import json
import os
import shutil
import signal
import subprocess
import sys
import tempfile
import textwrap
import time
import unittest
from datetime import date, datetime, timedelta, timezone
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import nightly_count as nc  # noqa: E402
import nightly_fuzz as nf  # noqa: E402
import nightly_window as nw  # noqa: E402

CI = Path(__file__).resolve().parents[1]
try:
    nw.zone()
    HAVE_ZONE = True
except Exception:
    HAVE_ZONE = False
NEEDS_ZONE = unittest.skipUnless(HAVE_ZONE, "no IANA time zone database here (zoneinfo cannot load Europe/Bucharest)")
POSIX = unittest.skipUnless(os.name == "posix", "fake tools are shell and Python scripts (POSIX only)")
LINUX = unittest.skipUnless(sys.platform.startswith("linux"), "reads /proc (Linux only)")

RUNS = [("p1", "fuzz_a"), ("p1", "fuzz_b"), ("p2", "fuzz_a")]
WINTER_START = datetime(2026, 1, 14, 23, 17, tzinfo=timezone.utc)      # 01:17 local
WINTER_NIGHT = date(2026, 1, 15)
RUNNER_FILES = ("GITHUB_OUTPUT", "GITHUB_ENV", "GITHUB_PATH", "GITHUB_STEP_SUMMARY", "GITHUB_STATE")


class Clock:
    """A clock that moves on by `step` each time it is read."""

    def __init__(self, start, step=timedelta(0)):
        self.t, self.step = start, step

    def __call__(self):
        t = self.t
        self.t += self.step
        return t


class Fixture(unittest.TestCase):
    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.tmp, True)
        self.cache = self.tmp / "cache"
        self.temp = self.tmp / "temp"
        self.cache.mkdir()
        self.temp.mkdir()
        self.lines = []
        self.built = []
        self.fuzzed = []
        self.limits = []
        self.statuses = {}

    def env(self, event="schedule", ref="refs/heads/main", **kw):
        e = {"GITHUB_EVENT_NAME": event, "GITHUB_REF": ref, "RUNNER_TEMP": str(self.temp),
             "BLFX_CI_CACHE": str(self.cache)}
        e.update(kw)
        return e

    def build(self, runs, btemp, logs, env, left=lambda: None):
        self.built.append(list(runs))
        self.build_left = left()
        return {p: btemp / p for p, _ in runs}

    def fuzz(self, binary, seconds, corpus, seeds, artifacts, log, env, limit=None, neutral_dir=None):
        self.fuzzed.append((binary.parent.parent.name, binary.name, seconds))
        self.limits.append(limit)
        status = self.statuses.get((binary.parent.parent.name, binary.name), 0)
        return {"class": nc.classify(status), "status": status, "seconds": seconds,
                **({"reason": "status"} if nc.classify(status) == "infrastructure" else {})}

    def go(self, env, now, runs=RUNS):
        return nf.nightly(env, self.lines.append, now, runs, self.build, self.fuzz)

    @property
    def root(self):
        return self.cache / nf.CACHE_DIR


class Modes(Fixture):
    def test_mode(self):
        self.assertEqual(nf.mode_of({"GITHUB_EVENT_NAME": "schedule", "GITHUB_REF": "refs/heads/main"}), "night")
        self.assertEqual(nf.mode_of({"GITHUB_EVENT_NAME": "workflow_dispatch", "GITHUB_REF": "refs/heads/main"}),
                         "night")
        self.assertEqual(nf.mode_of({"GITHUB_EVENT_NAME": "workflow_dispatch", "GITHUB_REF": "refs/heads/x"}),
                         "proof")

    def test_proof_ignores_the_window_and_the_guard(self):
        # A guard for today (2026-01-15 in UTC and in local time) and a time
        # outside the window (12:00 local): proof mode runs anyway, 60 s per
        # target, and leaves no guard and no proof directory.
        nw.write_guard(self.root, WINTER_NIGHT)
        before = sorted(p.name for p in (self.root / "guards").iterdir())
        f = self.go(self.env("workflow_dispatch", "refs/heads/proof"), Clock(datetime(2026, 1, 15, 10, 0,
                                                                                       tzinfo=timezone.utc)))
        self.assertEqual((f["mode"], f["state"], f["count"]), ("proof", "proof", 0))
        self.assertEqual([s for _, _, s in self.fuzzed], [nw.PROOF_S] * len(RUNS))
        self.assertEqual(sorted(p.name for p in (self.root / "guards").iterdir()), before)
        self.assertFalse((self.temp / nf.PROOF_DIR).exists())
        self.assertFalse((self.root / "corpus").exists())

    def test_proof_red(self):
        self.statuses[("p1", "fuzz_b")] = 77
        f = self.go(self.env("workflow_dispatch", "refs/heads/proof"), Clock(WINTER_START))
        self.assertEqual((f["state"], f["count"], f["infra"]), ("red", 1, False))

    def test_night_without_cache_is_infrastructure(self):
        env = self.env()
        del env["BLFX_CI_CACHE"]
        f = self.go(env, Clock(WINTER_START))
        self.assertEqual((f["state"], f["reason"], f["infra"]), ("infrastructure", "no-cache", True))
        self.assertEqual(self.built, [])


@NEEDS_ZONE
class Night(Fixture):
    def test_a_missed_night_says_so_before_building(self):
        # 08:17 local and no run fuzzed this date: missed, not a quiet skip.
        f = self.go(self.env(), Clock(datetime(2026, 1, 15, 6, 17, tzinfo=timezone.utc)))
        self.assertEqual((f["state"], f["reason"], f["infra"]), ("skipped", "missed", False))
        self.assertEqual(self.built, [])
        self.assertFalse((self.root / "guards").exists())

    def test_counted_night(self):
        f = self.go(self.env(), Clock(WINTER_START, timedelta(seconds=10)))
        self.assertEqual((f["mode"], f["state"], f["count"], f["infra"]), ("night", "counted", 0, False))
        self.assertEqual([s for _, _, s in self.fuzzed], [nw.NOMINAL_S] * len(RUNS))
        self.assertTrue(nw.guard_exists(self.root, WINTER_NIGHT))
        res = json.loads((self.root / "results" / "2026-01-15.json").read_text(encoding="utf-8"))
        self.assertEqual([(r["preset"], r["target"], r["class"]) for r in res],
                         [(p, t, "clean") for p, t in RUNS])

    def test_second_run_of_the_date_skips_on_the_guard(self):
        # The winter 22:17 run, delayed to 01:05 local, runs; the 23:17 run
        # of the same date then skips on the guard.
        first = self.go(self.env(), Clock(datetime(2026, 1, 14, 23, 5, tzinfo=timezone.utc)))
        self.assertEqual(first["state"], "counted")
        self.built.clear()
        second = self.go(self.env(), Clock(WINTER_START))
        self.assertEqual((second["state"], second["reason"]), ("skipped", "guard"))
        self.assertEqual(self.built, [])

    def test_a_later_start_after_a_fuzzed_night_is_a_quiet_skip(self):
        self.assertEqual(self.go(self.env(), Clock(WINTER_START, timedelta(seconds=10)))["state"], "counted")
        self.built.clear()
        for hour in (3, 12, 21):        # 05:17, 14:17 and 23:17 local, the same date
            f = self.go(self.env(), Clock(datetime(2026, 1, 15, hour, 17, tzinfo=timezone.utc)))
            self.assertEqual((f["state"], f["reason"]), ("skipped", "guard"))
        # Past midnight it is the next night's turn.
        self.assertEqual(self.go(self.env(), Clock(datetime(2026, 1, 15, 22, 17, tzinfo=timezone.utc),
                                                   timedelta(seconds=10)))["state"], "counted")

    def test_guard_left_by_a_crashed_run_skips(self):
        def crash(*a, **k):
            raise RuntimeError("the runner went away")
        first = nf.nightly(self.env(), self.lines.append, Clock(WINTER_START), RUNS, self.build, crash)
        self.assertEqual((first["state"], first["reason"]), ("infrastructure", "internal"))
        self.assertTrue(nw.guard_exists(self.root, WINTER_NIGHT))
        second = self.go(self.env(), Clock(WINTER_START + timedelta(minutes=10)))
        self.assertEqual((second["state"], second["reason"]), ("skipped", "unclean"))

    def test_no_later_start_hides_a_night_with_a_finding(self):
        self.statuses[("p1", "fuzz_b")] = 77
        self.assertEqual(self.go(self.env(), Clock(WINTER_START, timedelta(seconds=10)))["state"], "red")
        self.built.clear()
        for later in (timedelta(hours=1), timedelta(hours=12)):
            f = self.go(self.env(), Clock(WINTER_START + later))
            self.assertEqual((f["state"], f["reason"]), ("skipped", "unclean"))
        self.assertEqual(self.built, [])

    def test_a_failed_build_leaves_no_guard(self):
        def broken(*a, **k):
            raise nf.Infra("build")
        f = nf.nightly(self.env(), self.lines.append, Clock(WINTER_START), RUNS, broken, self.fuzz)
        self.assertEqual((f["state"], f["reason"], f["infra"]), ("infrastructure", "build", True))
        self.assertFalse(nw.guard_exists(self.root, WINTER_NIGHT))
        self.assertEqual(self.fuzzed, [])

    def test_trimmed_night_does_not_count(self):
        # 04:10 local when the run starts: 50 min to 05:00, 40 after the
        # margin; the clock moves 7 min per reading, so after two targets
        # less than 5 min is left for the next one, which is not started.
        start = datetime(2026, 1, 15, 2, 10, tzinfo=timezone.utc)
        clock = Clock(start, timedelta(minutes=7))
        with mock.patch.object(nw, "in_window", return_value=True):
            f = self.go(self.env(), clock)
        self.assertEqual((f["state"], f["reason"]), ("not-counted", "trimmed"))
        self.assertTrue(0 < len(self.fuzzed) < len(RUNS))
        self.assertTrue(all(s >= nw.MINIMUM_S for _, _, s in self.fuzzed))

    def test_red_night(self):
        self.statuses[("p2", "fuzz_a")] = 79
        self.statuses[("p1", "fuzz_a")] = 71
        f = self.go(self.env(), Clock(WINTER_START))
        self.assertEqual((f["state"], f["reason"], f["count"]), ("red", "findings", 2))

    def test_findings_beside_an_infrastructure_failure_stay_red(self):
        self.statuses[("p1", "fuzz_a")] = 77
        self.statuses[("p1", "fuzz_b")] = 1
        f = self.go(self.env(), Clock(WINTER_START))
        self.assertEqual((f["state"], f["count"], f["infra"]), ("red", 1, True))

    def test_other_status_is_infrastructure_not_counted(self):
        self.statuses[("p1", "fuzz_a")] = 1
        f = self.go(self.env(), Clock(WINTER_START))
        self.assertEqual((f["state"], f["count"], f["infra"]), ("infrastructure", 0, True))


@NEEDS_ZONE
class Limits(Fixture):
    """Every child's wall-clock limit ends by the run's end: 05:00 local in
    a night, and never later than JOB_BUDGET_S after the start."""

    def test_end(self):
        late = datetime(2026, 1, 14, 23, 59, tzinfo=timezone.utc)          # 01:59 local
        self.assertEqual(nf.end_of(late, False), datetime(2026, 1, 15, 3, 0, tzinfo=timezone.utc))  # 05:00 local
        early = datetime(2026, 1, 14, 23, 0, 30, tzinfo=timezone.utc)      # 01:00:30 local
        self.assertEqual(nf.end_of(early, False), early + timedelta(seconds=nf.JOB_BUDGET_S))
        self.assertLess(nf.JOB_BUDGET_S, 240 * 60)
        self.assertEqual(nf.end_of(late, True), late + timedelta(seconds=nf.JOB_BUDGET_S))

    def test_a_late_start_never_runs_past_the_deadline(self):
        # Started at 01:59 local, each reading of the clock 1 min later: the
        # build and every target are limited to the time left to 05:00, and
        # the last target keeps at least the margin after its budget.
        clock = Clock(datetime(2026, 1, 14, 23, 59, tzinfo=timezone.utc), timedelta(minutes=1))
        f = self.go(self.env(), clock)
        self.assertEqual(f["state"], "counted")
        deadline = datetime(2026, 1, 15, 3, 0, tzinfo=timezone.utc)
        self.assertLessEqual(self.build_left, (deadline - datetime(2026, 1, 14, 23, 59, tzinfo=timezone.utc)).total_seconds())
        for (_, _, seconds), limit in zip(self.fuzzed, self.limits):
            self.assertIsNotNone(limit)
            self.assertGreaterEqual(limit, seconds + nw.MARGIN_S - 5 * 60)
        self.assertLess(self.limits[-1], 3 * 3600)

    def test_the_grace_is_bounded(self):
        self.assertLessEqual(nf.GRACE_S, nf.MAX_GRACE_S)
        self.assertEqual(nf.MAX_GRACE_S, 15 * 60)
        # 05:00 plus the grace is still before 05:30, the hour builds stop.
        self.assertLess(nf.GRACE_S, 30 * 60)

    def test_children_never_get_debuginfod_or_the_command_files(self):
        env = nf.child_env({"PATH": "/bin", "DEBUGINFOD_URLS": "https://x", **{k: "/f" for k in RUNNER_FILES}})
        self.assertEqual(env, {"PATH": "/bin"})

    def test_fuzz_one_cuts_the_grace_at_the_limit(self):
        got = []

        def run(cmd, log, env, cwd, timeout=None):
            got.append(timeout)
            return 0
        b = self.tmp / "b" / "bin"
        b.mkdir(parents=True)
        (b / "fuzz_x").write_bytes(b"x")
        seeds = self.tmp / "seeds"
        seeds.mkdir()
        for limit in (None, 100):
            nf.fuzz_one(b / "fuzz_x", 60, self.tmp / "corpus", seeds, self.tmp / "art", self.tmp / "l.log", {},
                        run=run, limit=limit, neutral_dir=self.tmp / "t")
        self.assertEqual(got, [60 + nf.GRACE_S, 100])

    def test_build_commands_take_the_time_left(self):
        got = []

        def run(cmd, log, env, cwd, timeout=None):
            got.append(timeout)
            if "ensure_vcpkg.py" in cmd[2]:
                Path(env["GITHUB_OUTPUT"]).write_text("root=/r\ntoolchain=/t\nbinary_sources=x\n")
            return 0
        logs = self.tmp / "logs"
        logs.mkdir()
        nf.build([("p", "fuzz_x")], self.tmp / "b", logs, {}, run=run, left=lambda: 42.0)
        self.assertEqual(got, [42.0] * 4)

    def test_no_time_left_starts_nothing(self):
        log = self.tmp / "l.log"
        self.assertIsNone(nf.run_logged([sys.executable, "-c", "pass"], log, dict(os.environ), self.tmp, 0))
        self.assertIn("not started", log.read_text(encoding="utf-8"))


class StopHandler(unittest.TestCase):
    @unittest.skipUnless(hasattr(signal, "SIGHUP"), "POSIX signals")
    def test_one_stop_then_the_signals_are_ignored(self):
        # A second signal during the cleanup must not interrupt it.
        sigs = (signal.SIGTERM, signal.SIGINT, signal.SIGHUP)
        saved = {s: signal.getsignal(s) for s in sigs}
        try:
            nf.install_stop_handlers()
            for s in sigs:
                self.assertIs(signal.getsignal(s), nf._on_signal)
            with self.assertRaises(nf.Stopped):
                nf._on_signal(signal.SIGINT, None)
            for s in sigs:
                with self.subTest(signal=s):
                    self.assertEqual(signal.getsignal(s), signal.SIG_IGN)
        finally:
            for s, h in saved.items():
                signal.signal(s, h)


class Corpus(unittest.TestCase):
    """A corpus swap stopped half way is finished the safe way."""

    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.tmp, True)
        self.corpus = self.tmp / "fuzz_x"
        self.aside = self.tmp / ("fuzz_x" + nf.ASIDE_SUFFIX)
        self.fresh = self.tmp / ("fuzz_x" + nf.FRESH_SUFFIX)

    def fill(self, d, *names):
        d.mkdir(parents=True, exist_ok=True)
        for n in names:
            (d / n).write_text(n)

    def test_stopped_between_the_renames_restores_the_old_corpus(self):
        self.fill(self.aside, "old1", "old2")
        self.fill(self.fresh, "new1")
        nf.recover_corpus(self.corpus)
        self.assertEqual(sorted(p.name for p in self.corpus.iterdir()), ["old1", "old2"])
        self.assertFalse(self.aside.exists())
        self.assertFalse(self.fresh.exists())

    def test_stopped_after_the_swap_drops_aside(self):
        self.fill(self.corpus, "new1")
        self.fill(self.aside, "old1")
        nf.recover_corpus(self.corpus)
        self.assertEqual([p.name for p in self.corpus.iterdir()], ["new1"])
        self.assertFalse(self.aside.exists())

    def test_an_empty_corpus_beside_aside_takes_it_back(self):
        self.corpus.mkdir()
        self.fill(self.aside, "old1")
        nf.recover_corpus(self.corpus)
        self.assertEqual([p.name for p in self.corpus.iterdir()], ["old1"])

    def test_nothing_to_do(self):
        self.fill(self.corpus, "a")
        nf.recover_corpus(self.corpus)
        self.assertEqual([p.name for p in self.corpus.iterdir()], ["a"])
        nf.recover_corpus(self.tmp / "none")
        self.assertFalse((self.tmp / "none").exists())

    def test_fuzz_one_recovers_before_it_runs(self):
        self.fill(self.aside, "old1")
        b = self.tmp / "b"
        b.mkdir()
        (b / "fuzz_x").write_bytes(b"x")
        seeds = self.tmp / "seeds"
        seeds.mkdir()
        nf.fuzz_one(b / "fuzz_x", 60, self.corpus, seeds, self.tmp / "art", self.tmp / "l.log", {},
                    run=lambda *a, **k: 0, neutral_dir=self.tmp / "t")
        self.assertEqual([p.name for p in self.corpus.iterdir()], ["old1"])


class Neutral(unittest.TestCase):
    def test_link_or_copy_under_the_neutral_name(self):
        with tempfile.TemporaryDirectory() as d:
            src = Path(d) / "fuzz_reader"
            src.write_bytes(b"binary")
            dest = nf.neutral_copy(src, Path(d) / "t")
            self.assertEqual(dest.name, nf.NEUTRAL_NAME)
            self.assertEqual(dest.read_bytes(), b"binary")
            self.assertEqual(nf.neutral_copy(src, Path(d) / "t"), dest)       # replaces a leftover

    def test_fuzz_one_runs_the_neutral_name_and_removes_it(self):
        with tempfile.TemporaryDirectory() as d:
            d = Path(d)
            (d / "bin").mkdir()
            (d / "bin" / "fuzz_reader").write_bytes(b"x")
            (d / "seeds").mkdir()
            got = []
            nf.fuzz_one(d / "bin" / "fuzz_reader", 60, d / "c", d / "seeds", d / "a", d / "l.log", {},
                        run=lambda cmd, *a, **k: got.append(cmd) or 0, neutral_dir=d / "t")
            self.assertEqual(Path(got[0][0]), d / "t" / nf.NEUTRAL_NAME)
            self.assertNotIn("fuzz_reader", " ".join(got[0][:1]))
            self.assertFalse((d / "t" / nf.NEUTRAL_NAME).exists())


class Emitter(unittest.TestCase):
    def test_only_template_lines_pass(self):
        out = []
        e = nf.Emitter(out.append)
        e("nightly: building")
        e(nc.line("night", "counted", "none", 0, 5))
        e(nf.STOPPED_LINE)
        e("fuzz_reader crashed: Base64: QUJD")
        e("nightly: mode=night state=counted reason=none count=0 total_s=5 extra")
        self.assertEqual(out, ["nightly: building", "nightly: mode=night state=counted reason=none count=0 total_s=5",
                               nf.STOPPED_LINE,
                               "nightly: (a line outside the template was withheld)",
                               "nightly: (a line outside the template was withheld)"])


class Targets(unittest.TestCase):
    def test_file(self):
        runs = nf.read_targets()
        self.assertEqual(len(runs), 11)

    def test_malformed(self):
        with tempfile.TemporaryDirectory() as d:
            p = Path(d) / "t"
            for text in ("", "# only a comment\n", "a b c\n", "p t\np t\n"):
                p.write_text(text, encoding="utf-8")
                with self.subTest(text=text), self.assertRaises(ValueError):
                    nf.read_targets(p)
            p.write_bytes(b"p t\r\nq u\r\n")
            self.assertEqual(nf.read_targets(p), [("p", "t"), ("q", "u")])


# --- the job log: a real subprocess, the real build() on fake tools ---------

FAKE_TOOL = textwrap.dedent('''\
    import os, sys
    print("SECRET-TOOL-OUT " + " ".join(sys.argv))
    print("SECRET-TOOL-ERR fuzz_reader", file=sys.stderr)
    for k in {files!r}:
        if k in os.environ and k != "GITHUB_OUTPUT":
            open(os.environ[k], "a").write("leak=SECRET-CMDFILE\\n")
    if sys.argv[1:2] == ["--manifest"]:
        with open(os.environ["GITHUB_OUTPUT"], "a") as f:
            f.write("root=/vcpkg\\ntoolchain=/vcpkg/t.cmake\\nbinary_sources=clear\\n")
''').format(files=RUNNER_FILES)

# A fake cmake: configure makes the build directory; a build writes one fake
# fuzzer per target (a shell script) and its seeds. FAKE_CODES (json,
# "<preset> <target>": status), FAKE_MISSING (a target left unbuilt) and
# FAKE_PIDS (a directory where each fuzzer records its process name, and
# with FAKE_SLEEP its pid and its sleeper's pid before it sleeps) shape them.
FAKE_CMAKE = textwrap.dedent('''\
    import json, os, sys
    from pathlib import Path
    print("SECRET-CMAKE-OUT " + " ".join(sys.argv))
    print("SECRET-CMAKE-ERR", file=sys.stderr)
    for k in {files!r}:
        if k in os.environ:
            open(os.environ[k], "a").write("leak=SECRET-CMDFILE\\n")
    a = sys.argv[1:]
    if a[0] == "--preset":
        Path(a[a.index("-B") + 1]).mkdir(parents=True, exist_ok=True)
        sys.exit(0)
    b = Path(a[1])
    preset = b.name
    codes = json.loads(os.environ.get("FAKE_CODES", "{{}}"))
    for target in a[a.index("--target") + 1:]:
        if target == "blfx_fuzz_corpus" or target == os.environ.get("FAKE_MISSING"):
            continue
        (b / "bin").mkdir(parents=True, exist_ok=True)
        seeds = b / "tests" / "fuzz" / "corpus" / "generated" / target
        seeds.mkdir(parents=True, exist_ok=True)
        (seeds / "seed").write_text("s")
        rc = codes.get(preset + " " + target, 0)
        exe = b / "bin" / target
        exe.write_text(
            "#!/bin/sh\\n"
            'for a in "$@"; do case "$a" in -artifact_prefix=*) p=${{a#-artifact_prefix=}};; esac; done\\n'
            'echo "Base64: SECRET-INPUT $0"\\n'
            'echo "==1==ERROR: AddressSanitizer SECRET-STACK #0 0x1234 in f" >&2\\n'
            'for k in GITHUB_OUTPUT GITHUB_ENV GITHUB_PATH GITHUB_STEP_SUMMARY GITHUB_STATE; do\\n'
            '  eval f=\\\\${{$k:-}}; [ -n "$f" ] && echo "leak=SECRET-CMDFILE" >> "$f"; done\\n'
            'if [ -n "$FAKE_PIDS" ]; then\\n'
            '  cat /proc/$$/comm > "$FAKE_PIDS/comm.$$"\\n'
            '  if [ -n "$FAKE_SLEEP" ]; then sleep 120 & echo "$$ $!" > "$FAKE_PIDS/pid.$$"; wait; fi\\n'
            'fi\\n'
            f'[ {{rc}} -ne 0 ] && echo SECRET-CRASH > "${{{{p}}}}crash-1"\\n'
            f'exit {{rc}}\\n', encoding="utf-8")
        exe.chmod(0o755)
''').format(files=RUNNER_FILES)

WRAPPER = textwrap.dedent('''\
    import functools, os, sys
    from datetime import datetime, timezone
    from pathlib import Path
    sys.path.insert(0, sys.argv[1])
    import nightly_fuzz as nf
    mode, repo = sys.argv[2], Path(sys.argv[3])
    real = functools.partial(nf.build, repo=repo)

    def build(*a, **k):
        dirs = real(*a, **k)
        if mode == 'raise':
            raise RuntimeError('SECRET-EXCEPTION /cache/path fuzz_reader')
        return dirs

    if mode == 'night':
        now = lambda: datetime(2026, 1, 14, 23, 17, tzinfo=timezone.utc)
    else:
        now = lambda: datetime.now(timezone.utc)
    sys.exit(nf.main(os.environ, now=now, build_fn=build))
''')


@POSIX
class JobLog(unittest.TestCase):
    """Run the script as the job does (the real build(), on fake tools) and
    read what it printed."""

    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.tmp, True)
        for d in ("cache", "temp", "bin", "repo/ci", "pids"):
            (self.tmp / d).mkdir(parents=True)
        for name in ("check_tools.py", "ensure_vcpkg.py"):
            (self.tmp / "repo" / "ci" / name).write_text(FAKE_TOOL, encoding="utf-8")
        cmake = self.tmp / "bin" / "cmake"
        cmake.write_text(f"#!{sys.executable}\n" + FAKE_CMAKE, encoding="utf-8")
        cmake.chmod(0o755)
        (self.tmp / "wrapper.py").write_text(WRAPPER, encoding="utf-8")
        self.files = {k: self.tmp / k.lower() for k in RUNNER_FILES}

    def env(self, event, ref, **extra):
        env = dict(os.environ, GITHUB_EVENT_NAME=event, GITHUB_REF=ref, RUNNER_TEMP=str(self.tmp / "temp"),
                   BLFX_CI_CACHE=str(self.tmp / "cache"),
                   PATH=str(self.tmp / "bin") + os.pathsep + os.environ.get("PATH", ""))
        env.update({k: str(p) for k, p in self.files.items()})
        env.update(extra)
        return env

    def cmd(self, mode):
        return [sys.executable, "-I", str(self.tmp / "wrapper.py"), str(CI), mode, str(self.tmp / "repo")]

    def run_driver(self, mode, codes=None, event="workflow_dispatch", ref="refs/heads/proof", **extra):
        env = self.env(event, ref, FAKE_CODES=json.dumps(codes or {}), **extra)
        p = subprocess.run(self.cmd(mode), env=env, capture_output=True, text=True, stdin=subprocess.DEVNULL,
                           timeout=300)
        return p, self.read(self.files["GITHUB_OUTPUT"])

    @staticmethod
    def read(path):
        return path.read_text(encoding="utf-8") if path.exists() else ""

    def assert_template_only(self, text):
        allowed = set(nf.PROGRESS) | {"nightly: (a line outside the template was withheld)", nf.STOPPED_LINE}
        for ln in text.splitlines():
            with self.subTest(line=ln):
                self.assertTrue(ln in allowed or nc.LINE_RE.fullmatch(ln), ln)
        self.assertNotIn("SECRET", text)
        for word in ("Base64", "AddressSanitizer", "fuzz_", "cache", "Traceback"):
            self.assertNotIn(word, text)

    def assert_outputs_clean(self, outputs):
        keys = [ln.split("=", 1)[0] for ln in outputs.splitlines()]
        self.assertEqual(keys, ["mode", "state", "reason", "count", "total_s", "infra"])
        self.assertNotIn("SECRET", outputs)
        for k in RUNNER_FILES:
            if k != "GITHUB_OUTPUT":
                self.assertEqual(self.read(self.files[k]), "", k)

    def logs(self, root):
        return "\n".join(f.read_text(encoding="utf-8", errors="replace") for f in root.rglob("*.log"))

    def test_proof_red_run_keeps_everything_on_the_runner(self):
        p, outputs = self.run_driver("proof", {"linux-clang-fuzz fuzz_decode": 77,
                                               "linux-clang-fuzz-zlib-ng-vendored fuzz_cabi": 79})
        self.assertEqual(p.returncode, 0, p.stdout + p.stderr)
        self.assert_template_only(p.stdout + p.stderr)
        self.assertIn("nightly: mode=proof state=red reason=findings count=2 ", p.stdout)
        self.assert_outputs_clean(outputs)
        self.assertIn("count=2", outputs)
        # Proof mode removes its corpus, crash and log directory at the end.
        self.assertFalse((self.tmp / "temp" / nf.PROOF_DIR).exists())

    @NEEDS_ZONE
    def test_night_red_run_keeps_its_files(self):
        p, outputs = self.run_driver("night", {"linux-clang-fuzz fuzz_decode": 77},
                                     event="schedule", ref="refs/heads/main")
        self.assertEqual(p.returncode, 0, p.stdout + p.stderr)
        self.assert_template_only(p.stdout + p.stderr)
        self.assertIn("nightly: mode=night state=red reason=findings count=1 ", p.stdout)
        self.assert_outputs_clean(outputs)
        root = self.tmp / "cache" / nf.CACHE_DIR
        logs = self.logs(root)
        for secret in ("SECRET-TOOL-OUT", "SECRET-TOOL-ERR", "SECRET-CMAKE-OUT", "SECRET-CMAKE-ERR",
                       "SECRET-INPUT", "SECRET-STACK"):
            self.assertIn(secret, logs)
        crashes = list((root / "crashes").rglob("*crash-1"))
        self.assertEqual(len(crashes), 1)
        self.assertTrue(nw.guard_exists(root, WINTER_NIGHT))

    def test_exception_text_never_reaches_the_log(self):
        p, outputs = self.run_driver("raise")
        self.assertEqual(p.returncode, 0, p.stdout + p.stderr)
        self.assert_template_only(p.stdout + p.stderr)
        self.assertIn("state=infrastructure reason=internal", p.stdout)
        self.assertIn("infra=true", outputs)

    def test_missing_binary_is_infrastructure(self):
        p, outputs = self.run_driver("proof", FAKE_MISSING="fuzz_decode")
        self.assertEqual(p.returncode, 0, p.stdout + p.stderr)
        self.assert_template_only(p.stdout + p.stderr)
        self.assertIn("state=infrastructure reason=binary", p.stdout)
        self.assertIn("infra=true", outputs)

    def test_failed_tool_check_is_infrastructure(self):
        (self.tmp / "repo" / "ci" / "check_tools.py").write_text(
            FAKE_TOOL + "\nsys.exit(3)\n", encoding="utf-8")
        p, outputs = self.run_driver("proof")
        self.assertEqual(p.returncode, 0, p.stdout + p.stderr)
        self.assert_template_only(p.stdout + p.stderr)
        self.assertIn("state=infrastructure reason=tools", p.stdout)
        self.assert_outputs_clean(outputs)

    def test_green_proof(self):
        p, outputs = self.run_driver("proof")
        self.assertEqual(p.returncode, 0, p.stdout + p.stderr)
        self.assert_template_only(p.stdout + p.stderr)
        self.assertIn("nightly: mode=proof state=proof reason=none count=0 ", p.stdout)
        self.assertIn("infra=false", outputs)
        self.assert_outputs_clean(outputs)

    @LINUX
    def test_targets_run_under_the_neutral_name(self):
        p, _ = self.run_driver("proof", FAKE_PIDS=str(self.tmp / "pids"))
        names = [f.read_text(encoding="utf-8").strip() for f in (self.tmp / "pids").glob("comm.*")]
        self.assertEqual(len(names), 11, p.stdout + p.stderr)
        self.assertEqual(set(names), {nf.NEUTRAL_NAME})

    @LINUX
    def test_sigint_stops_the_run_and_its_children(self):
        # The runner sends SIGINT first on a cancel, then SIGTERM.
        self.stop_with(signal.SIGINT)

    def test_sigterm_stops_the_run_and_its_children(self):
        self.stop_with(signal.SIGTERM)

    def test_sighup_stops_the_run_and_its_children(self):
        self.stop_with(signal.SIGHUP)

    def stop_with(self, sig):
        # A signal while the first target runs (as a cancel or the job's
        # timeout sends): its process group is killed, no other target
        # starts, and one fixed line is printed.
        env = self.env("workflow_dispatch", "refs/heads/proof", FAKE_PIDS=str(self.tmp / "pids"), FAKE_SLEEP="1")
        p = subprocess.Popen(self.cmd("proof"), env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                             stdin=subprocess.DEVNULL, text=True)
        try:
            deadline = time.monotonic() + 120
            while not list((self.tmp / "pids").glob("pid.*")) and time.monotonic() < deadline:
                time.sleep(0.1)
            pids = list((self.tmp / "pids").glob("pid.*"))
            self.assertEqual(len(pids), 1)
            time.sleep(0.3)
            p.send_signal(sig)
            out, err = p.communicate(timeout=60)
        finally:
            if p.poll() is None:
                p.kill()
        self.assertEqual(p.returncode, 1, out + err)
        self.assertEqual(out.splitlines()[-1], nf.STOPPED_LINE)
        self.assert_template_only(out + err)
        children = [int(x) for x in pids[0].read_text(encoding="utf-8").split()]
        time.sleep(0.5)
        for pid in children:
            with self.subTest(pid=pid):
                self.assertFalse(self.alive(pid), f"a child survived the stop ({pid})")
        self.assertEqual(len(list((self.tmp / "pids").glob("pid.*"))), 1)
        self.assertEqual(self.read(self.files["GITHUB_OUTPUT"]), "")

    def test_a_child_dies_with_a_killed_driver(self):
        # SIGKILL cannot be caught: the target, started in its own session,
        # still dies with the driver (PR_SET_PDEATHSIG), so the runner never
        # finds it to end under its name.
        env = self.env("workflow_dispatch", "refs/heads/proof", FAKE_PIDS=str(self.tmp / "pids"), FAKE_SLEEP="1")
        p = subprocess.Popen(self.cmd("proof"), env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                             stdin=subprocess.DEVNULL, text=True)
        try:
            deadline = time.monotonic() + 120
            while not list((self.tmp / "pids").glob("pid.*")) and time.monotonic() < deadline:
                time.sleep(0.1)
            pids = list((self.tmp / "pids").glob("pid.*"))
            self.assertEqual(len(pids), 1)
            target, sleeper = [int(x) for x in pids[0].read_text(encoding="utf-8").split()]
            self.addCleanup(self.kill_quietly, sleeper)
            self.addCleanup(self.kill_quietly, target)
            p.kill()
            p.communicate(timeout=60)
        finally:
            if p.poll() is None:
                p.kill()
        deadline = time.monotonic() + 5
        while self.alive(target) and time.monotonic() < deadline:
            time.sleep(0.1)
        self.assertFalse(self.alive(target), "the target outlived the killed driver")

    def test_a_process_reaped_during_the_look_is_dead(self):
        # Its directory still there at one look and gone at the next.
        for state, alive in (("gone", False), ("Z", False), ("S", True)):
            with self.subTest(state=state), mock.patch.object(type(self), "state", staticmethod(lambda _, s=state: s)):
                self.assertEqual(self.alive(os.getpid()), alive)

    @staticmethod
    def kill_quietly(pid):
        try:
            os.kill(pid, signal.SIGKILL)
        except OSError:
            pass

    def alive(self, pid):
        # One read decides: between two, a dead process can be reaped.
        return self.state(pid) not in ("gone", "Z")

    @staticmethod
    def state(pid):
        try:
            return Path(f"/proc/{pid}/stat").read_text().rsplit(")", 1)[1].split()[0]
        except OSError:
            return "gone"


@POSIX
class Script(unittest.TestCase):
    """The script itself, as the workflow starts it (__main__)."""

    def test_without_runner_temp_it_reports_infrastructure(self):
        with tempfile.TemporaryDirectory() as d:
            out = Path(d) / "out"
            env = {k: v for k, v in os.environ.items() if k not in ("RUNNER_TEMP", "BLFX_CI_CACHE", *RUNNER_FILES)}
            env.update(GITHUB_EVENT_NAME="schedule", GITHUB_REF="refs/heads/main", GITHUB_OUTPUT=str(out))
            p = subprocess.run([sys.executable, "-I", str(CI / "nightly_fuzz.py")], env=env, capture_output=True,
                               text=True, stdin=subprocess.DEVNULL, timeout=60)
            outputs = out.read_text(encoding="utf-8")
        self.assertEqual(p.returncode, 0, p.stdout + p.stderr)
        self.assertEqual(p.stderr, "")
        self.assertEqual(p.stdout.splitlines(), [
            "nightly: mode=night state=infrastructure reason=no-cache count=0 total_s=0", "nightly: done"])
        self.assertIn("infra=true", outputs)

    def test_a_broken_import_prints_one_fixed_line(self):
        with tempfile.TemporaryDirectory() as d:
            for name in ("nightly_fuzz.py", "nightly_window.py"):
                shutil.copy2(CI / name, Path(d) / name)
            (Path(d) / "nightly_count.py").write_text("raise RuntimeError('SECRET fuzz_reader')\n")
            env = {k: v for k, v in os.environ.items() if k not in RUNNER_FILES}
            p = subprocess.run([sys.executable, "-I", str(Path(d) / "nightly_fuzz.py")], env=env, capture_output=True,
                               text=True, stdin=subprocess.DEVNULL, timeout=60)
        self.assertEqual(p.returncode, 1)
        self.assertEqual((p.stdout, p.stderr), ("nightly: internal error\n", ""))


if __name__ == "__main__":
    unittest.main()
