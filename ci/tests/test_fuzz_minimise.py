"""Tests for ci/fuzz_minimise.py: the weekly window, the week guard (never
the nightly's date guard), the swap only after a clean merge, inputs the
merge died on counted as findings (with fake mergers and, where clang is
installed, real libFuzzer), the half-done swap finished safely, the time
limits, and the fixed result line."""

import os
import shutil
import signal
import subprocess
import sys
import tempfile
import textwrap
import time
import unittest
from datetime import datetime, timedelta, timezone
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import fuzz_minimise as fm  # noqa: E402
import nightly_fuzz as nf  # noqa: E402
import nightly_window as nw  # noqa: E402

CI = Path(__file__).resolve().parents[1]
try:
    nw.zone()
    HAVE_ZONE = True
except Exception:
    HAVE_ZONE = False
NEEDS_ZONE = unittest.skipUnless(HAVE_ZONE, "no IANA time zone database here (zoneinfo cannot load Europe/Bucharest)")
POSIX = unittest.skipUnless(os.name == "posix", "fake fuzzers are shell scripts (POSIX only)")
RUNNER_FILES = ("GITHUB_OUTPUT", "GITHUB_ENV", "GITHUB_PATH", "GITHUB_STEP_SUMMARY", "GITHUB_STATE")

# Wednesday 2026-01-14, 12:17 UTC = 14:17 EET.
START = datetime(2026, 1, 14, 12, 17, tzinfo=timezone.utc)
RUNS = [("p1", "fuzz_a"), ("p2", "fuzz_a")]


@NEEDS_ZONE
class Window(unittest.TestCase):
    def test_window(self):
        self.assertTrue(fm.in_window(START))
        self.assertTrue(fm.in_window(datetime(2026, 1, 14, 4, 0, tzinfo=timezone.utc)))         # 06:00 EET
        self.assertFalse(fm.in_window(datetime(2026, 1, 14, 3, 59, 59, tzinfo=timezone.utc)))
        self.assertTrue(fm.in_window(datetime(2026, 1, 14, 19, 29, 59, tzinfo=timezone.utc)))
        self.assertFalse(fm.in_window(datetime(2026, 1, 14, 19, 30, tzinfo=timezone.utc)))      # 21:30 EET
        self.assertFalse(fm.in_window(datetime(2026, 1, 14, 1, 0, tzinfo=timezone.utc)))        # 03:00 EET

    def test_the_latest_start_ends_before_the_nightly_window(self):
        last = datetime(2026, 1, 14, 19, 29, 59, tzinfo=timezone.utc) + timedelta(minutes=120)
        self.assertFalse(nw.in_window(last))
        self.assertEqual(nw.night_date(last), nw.night_date(START))

    def test_guard_name_is_the_iso_week(self):
        self.assertEqual(fm.guard_name(START), "minimise-2026-W03")
        # 2026 has an ISO week 53 (Thursday 2026-12-31), and 2027-01-01 is
        # still in it.
        self.assertEqual(fm.guard_name(datetime(2026, 12, 30, 12, 17, tzinfo=timezone.utc)), "minimise-2026-W53")
        self.assertEqual(fm.guard_name(datetime(2027, 1, 1, 12, 0, tzinfo=timezone.utc)), "minimise-2026-W53")
        self.assertNotEqual(fm.guard_name(START), nw.guard_name(nw.night_date(START)))


class Fixture(unittest.TestCase):
    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.tmp, True)
        self.cache = self.tmp / "cache"
        (self.tmp / "temp").mkdir()
        self.cache.mkdir()
        self.root = self.cache / nf.CACHE_DIR
        self.lines = []
        self.merged = []
        self.limits = []

    def env(self):
        return {"RUNNER_TEMP": str(self.tmp / "temp"), "BLFX_CI_CACHE": str(self.cache)}

    def build(self, runs, btemp, logs, env, left=lambda: None):
        return {p: btemp / p for p, _ in runs}

    def merge(self, binary, corpus, artifacts, log, env, limit=None, neutral_dir=None):
        self.merged.append(corpus)
        self.limits.append(limit)
        return {"class": "clean", "before": 3, "after": 2, "count": 0, "swapped": True}

    def go(self, now=START, build=None, merge=None):
        return fm.minimise(self.env(), self.lines.append, lambda: now, RUNS, build or self.build,
                           merge or self.merge)


@NEEDS_ZONE
class Minimise(Fixture):
    def test_done(self):
        f = self.go()
        self.assertEqual((f["state"], f["reason"], f["before"], f["after"], f["count"]), ("done", "none", 6, 4, 0))
        self.assertTrue((self.root / "guards" / "minimise-2026-W03").exists())
        self.assertTrue(all(lim is not None and 0 < lim <= fm.JOB_BUDGET_S for lim in self.limits))
        self.assertLess(fm.JOB_BUDGET_S, 120 * 60)

    def test_outside_window(self):
        f = self.go(datetime(2026, 1, 14, 1, 0, tzinfo=timezone.utc))
        self.assertEqual((f["state"], f["reason"]), ("skipped", "outside-window"))
        self.assertEqual(self.merged, [])

    def test_missed_only_once_the_friday_start_could_not_make_it(self):
        # Thursday 02:17 local: Friday's start is still to come. Saturday
        # 00:17 local: none is.
        for day, hour, want in ((15, 0, "outside-window"), (16, 22, "missed")):
            f = self.go(datetime(2026, 1, day, hour, 17, tzinfo=timezone.utc))
            self.assertEqual((f["state"], f["reason"]), ("skipped", want))
        self.assertEqual(self.go(datetime(2026, 1, 16, 4, 17, tzinfo=timezone.utc))["state"], "done")

    def test_no_later_start_hides_an_unclean_week(self):
        fm.write_guard(self.root, "minimise-2026-W03")
        f = self.go()
        self.assertEqual((f["state"], f["reason"]), ("skipped", "unclean"))
        self.assertEqual(self.merged, [])

    def test_main_is_red_for_a_missed_or_unclean_week(self):
        night = lambda: datetime(2026, 1, 16, 21, 0, tzinfo=timezone.utc)      # Friday 23:00 local
        env = {"RUNNER_TEMP": str(self.tmp / "t"), "BLFX_CI_CACHE": str(self.root.parent)}
        with mock.patch.object(nf, "install_stop_handlers"), mock.patch.object(nf, "read_targets", return_value=RUNS):
            lines = []
            self.assertEqual(fm.main(env, lines.append, night), 1)
            self.assertTrue(any("reason=missed" in x for x in lines), lines)
            fm.write_guard(self.root, "minimise-2026-W03")
            self.assertEqual(fm.main(env, lines.append, night), 1)
            self.assertTrue(any("reason=unclean" in x for x in lines), lines)
            fm.write_guard(self.root, "minimise-2026-W03" + nw.CLEAN_SUFFIX)
            self.assertEqual(fm.main(env, lines.append, night), 0)

    def test_a_late_start_after_the_weeks_run_is_a_quiet_skip(self):
        self.assertEqual(self.go()["state"], "done")
        f = self.go(datetime(2026, 1, 14, 21, 0, tzinfo=timezone.utc))      # 23:00 local
        self.assertEqual((f["state"], f["reason"]), ("skipped", "guard"))

    def test_once_a_week(self):
        self.assertEqual(self.go()["state"], "done")
        self.merged.clear()
        f = self.go(START + timedelta(hours=1, minutes=-30))
        self.assertEqual((f["state"], f["reason"]), ("skipped", "guard"))
        self.assertEqual(self.merged, [])

    def test_a_nightly_guard_does_not_stop_it(self):
        nw.write_guard(self.root, nw.night_date(START))
        self.assertEqual(self.go()["state"], "done")
        names = sorted(p.name for p in (self.root / "guards").iterdir())
        self.assertEqual(names, ["minimise-2026-W03", "minimise-2026-W03.clean",
                                 nw.guard_name(nw.night_date(START))])

    def test_never_reads_or_writes_the_nightly_guard(self):
        fail = mock.Mock(side_effect=AssertionError("the nightly guard was used"))
        with mock.patch.multiple(nw, guard_exists=fail, write_guard=fail, guard_path=fail, guard_name=fail):
            self.assertEqual(self.go()["state"], "done")
        self.assertEqual(sorted(p.name for p in (self.root / "guards").iterdir()),
                         ["minimise-2026-W03", "minimise-2026-W03.clean"])

    def test_findings_are_red_with_a_count(self):
        def died(binary, corpus, artifacts, log, env, **k):
            return {"class": "finding", "before": 3, "after": 3, "count": 2}
        f = self.go(merge=died)
        self.assertEqual((f["state"], f["reason"], f["count"]), ("red", "findings", 4))

    def test_findings_beside_an_infrastructure_failure_stay_red(self):
        results = iter([{"class": "infrastructure", "reason": "status", "before": 1, "after": 1, "count": 0},
                        {"class": "finding", "before": 1, "after": 1, "count": 1}])
        f = self.go(merge=lambda *a, **k: next(results))
        self.assertEqual((f["state"], f["count"]), ("red", 1))

    def test_infrastructure_states(self):
        def bad(*a, **k):
            return {"class": "infrastructure", "reason": "killed", "before": 3, "after": 3, "count": 0}
        f = self.go(merge=bad)
        self.assertEqual((f["state"], f["reason"]), ("infrastructure", "killed"))

        def broken(*a, **k):
            raise nf.Infra("build")
        self.setUp()
        f = self.go(build=broken)
        self.assertEqual((f["state"], f["reason"]), ("infrastructure", "build"))
        self.assertFalse((self.root / "guards").exists())


class Line(unittest.TestCase):
    def test_template(self):
        self.assertEqual(fm.line("done", "none", 10, 4, 0, 60),
                         "minimise: state=done reason=none before=10 after=4 count=0 total_s=60")
        self.assertEqual(fm.line("red", "findings", 10, 10, 2, 60),
                         "minimise: state=red reason=findings before=10 after=10 count=2 total_s=60")
        for args in (("done", "fuzz_reader", 1, 1, 0, 1), ("ok", "none", 1, 1, 0, 1)):
            with self.subTest(args=args), self.assertRaises(ValueError):
                fm.line(*args)


class Control(unittest.TestCase):
    def test_inputs_started_and_never_processed(self):
        with tempfile.TemporaryDirectory() as d:
            p = Path(d) / "ctl"
            # The layout libFuzzer 18 writes (observed): counts, paths, then
            # STARTED/FT/COV records; input 3 crashed the merge process.
            p.write_text("4\n0\n/c/a\n/c/z\n/c/b\n/c/m\nSTARTED 0 4\nFT 0 24 32 80\nCOV 0 3 4 10\nSTARTED 1 4\n"
                         "FT 1\nCOV 1\nSTARTED 2 8\nFT 2\nCOV 2\nSTARTED 3 36\n")
            self.assertEqual(fm.crashed_inputs(p), 1)
            p.write_text("2\n0\n/c/a\n/c/b\nSTARTED 0 4\nFT 0 1\nSTARTED 1 4\nFT 1\n")
            self.assertEqual(fm.crashed_inputs(p), 0)
            p.write_text("garbage\n")
            self.assertIsNone(fm.crashed_inputs(p))
            self.assertIsNone(fm.crashed_inputs(Path(d) / "none"))


# --- the merge and swap, with fake fuzzers ------------------------------------

# A fake libFuzzer -merge=1: <flags> <new dir> <old dir>. It writes the
# control file as libFuzzer does: every input STARTED; one named k* is
# kept (FT, copied), x* is dropped (FT), c* is one the merge process died
# on (STARTED only). It prints a secret, tries the runner's command files
# and exits with @RC@.
FAKE = textwrap.dedent('''\
    #!/bin/sh
    for a in "$@"; do
      case "$a" in -merge_control_file=*) ctl=${a#-merge_control_file=};; esac
      last2=$last1; last1=$a
    done
    echo "SECRET-MERGE-OUT $0"; echo "SECRET-MERGE-ERR" >&2
    for k in GITHUB_OUTPUT GITHUB_ENV GITHUB_PATH GITHUB_STEP_SUMMARY GITHUB_STATE; do
      eval f=\\${$k:-}; [ -n "$f" ] && echo "leak=SECRET-CMDFILE" >> "$f"
    done
    [ -n "$ctl" ] && [ -z "$NO_CONTROL" ] && : > "$ctl"
    if [ -n "$FAKE_SLEEP" ]; then
      sleep 300 & kid=$!
      echo "$$ $kid" > "$FAKE_PIDS/pid.$$"
      wait
    fi
    i=0
    for f in "$last1"/*; do
      [ -e "$f" ] || continue
      [ -n "$ctl" ] && [ -z "$NO_CONTROL" ] && echo "STARTED $i 1" >> "$ctl"
      case "$(basename "$f")" in
        k*) cp "$f" "$last2/"; [ -n "$ctl" ] && [ -z "$NO_CONTROL" ] && echo "FT $i 1 2" >> "$ctl";;
        c*) ;;
        *) [ -n "$ctl" ] && [ -z "$NO_CONTROL" ] && echo "FT $i" >> "$ctl";;
      esac
      i=$((i+1))
    done
    exit @RC@
''')


@POSIX
class Merge(unittest.TestCase):
    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.tmp, True)
        self.corpus = self.tmp / "corpus" / "p" / "fuzz_a"
        self.corpus.mkdir(parents=True)
        for name in ("k1", "k2", "x1", "x2"):
            (self.corpus / name).write_text(name)

    def fake(self, rc, keep=True):
        exe = self.tmp / "bin" / "fuzz_a"
        exe.parent.mkdir(exist_ok=True)
        exe.write_text(FAKE.replace("@RC@", str(rc)) if keep else "#!/bin/sh\nexit 0\n", encoding="utf-8")
        exe.chmod(0o755)
        return exe

    def merge(self, exe, env=None, limit=None):
        return fm.merge_one(exe, self.corpus, self.tmp / "crashes", self.tmp / "logs" / "m.log",
                            env or dict(os.environ), limit=limit, neutral_dir=self.tmp / "t")

    def names(self, d=None):
        return sorted(p.name for p in (d or self.corpus).iterdir())

    def test_clean_merge_swaps(self):
        r = self.merge(self.fake(0))
        self.assertEqual((r["class"], r["before"], r["after"], r["count"], r["swapped"]), ("clean", 4, 2, 0, True))
        self.assertEqual(self.names(), ["k1", "k2"])
        self.assertEqual(self.names(self.corpus.parent), ["fuzz_a"])
        log = (self.tmp / "logs" / "m.log").read_text()
        self.assertIn("SECRET-MERGE-OUT", log)
        self.assertIn("SECRET-MERGE-ERR", log)
        self.assertIn("-merge=1", log)
        self.assertIn("-merge_control_file=", log)
        # The merge ran under the neutral name, which is gone afterwards.
        self.assertIn("/t/" + nf.NEUTRAL_NAME, log)
        self.assertFalse((self.tmp / "t" / nf.NEUTRAL_NAME).exists())

    def test_inputs_the_merge_died_on_are_findings_and_keep_the_corpus(self):
        (self.corpus / "c1").write_text("crasher")
        (self.corpus / "c2").write_text("hang")
        r = self.merge(self.fake(0))
        self.assertEqual((r["class"], r["count"], r["swapped"]), ("finding", 2, False))
        self.assertEqual(self.names(), ["c1", "c2", "k1", "k2", "x1", "x2"])
        self.assertEqual(self.names(self.corpus.parent), ["fuzz_a"])

    def test_no_control_file_is_infrastructure(self):
        env = dict(os.environ, NO_CONTROL="1")
        r = self.merge(self.fake(0), env)
        self.assertEqual((r["class"], r["swapped"]), ("infrastructure", False))
        self.assertEqual(self.names(), ["k1", "k2", "x1", "x2"])

    def test_failure_keeps_the_old_corpus(self):
        for rc in (1, 77):
            with self.subTest(rc=rc):
                r = self.merge(self.fake(rc))
                self.assertFalse(r["swapped"])
                self.assertEqual(self.names(), ["k1", "k2", "x1", "x2"])
                self.assertEqual(self.names(self.corpus.parent), ["fuzz_a"])
        self.assertEqual(self.merge(self.fake(1))["class"], "infrastructure")
        self.assertEqual(self.merge(self.fake(77))["class"], "finding")

    def test_empty_result_never_replaces_a_corpus(self):
        r = self.merge(self.fake(0, keep=False))
        self.assertFalse(r["swapped"])
        self.assertEqual(self.names(), ["k1", "k2", "x1", "x2"])
        # A merge that read every input to the end (a complete control file)
        # and kept none: never swapped in, and an infrastructure failure.
        exe = self.tmp / "bin" / "fuzz_a"
        exe.write_text(textwrap.dedent('''\
            #!/bin/sh
            for a in "$@"; do
              case "$a" in -merge_control_file=*) ctl=${a#-merge_control_file=};; esac
            done
            printf 'STARTED 0 1\\nFT 0 1 2\\n' > "$ctl"
            exit 0
        '''), encoding="utf-8")
        r = self.merge(exe)
        self.assertEqual((r["class"], r["swapped"]), ("infrastructure", False))
        self.assertEqual(self.names(), ["k1", "k2", "x1", "x2"])

    def test_inputs_a_failed_merge_died_on_are_findings(self):
        # The merge exits with its own error status after dying on inputs
        # (STARTED, never FT): each is a finding; the old corpus stays.
        (self.corpus / "c1").write_text("c")
        (self.corpus / "c2").write_text("c")
        r = self.merge(self.fake(1))
        self.assertEqual((r["class"], r["count"], r["swapped"]), ("finding", 2, False))
        self.assertEqual(self.names(), ["c1", "c2", "k1", "k2", "x1", "x2"])
        # Every input processed, error status: infrastructure as before.
        for c in ("c1", "c2"):
            (self.corpus / c).unlink()
        self.assertEqual(self.merge(self.fake(1))["class"], "infrastructure")

    def test_a_killed_merge_is_never_a_finding(self):
        # A timeout or a signal stops the merge mid-input: its control file
        # shows that input STARTED without FT, which is no finding.
        (self.corpus / "c1").write_text("c")
        for status in (None, -9, -15):
            with self.subTest(status=status):
                def run(cmd, log, env, cwd, timeout=None, status=status):
                    ctl = next(a for a in cmd if a.startswith("-merge_control_file="))
                    Path(ctl.split("=", 1)[1]).parent.mkdir(parents=True, exist_ok=True)
                    Path(ctl.split("=", 1)[1]).write_text("STARTED 0 1\n", encoding="utf-8")
                    return status
                r = fm.merge_one(self.fake(0), self.corpus, self.tmp / "crashes", self.tmp / "logs" / "m.log",
                                 dict(os.environ), run=run, neutral_dir=self.tmp / "t")
                self.assertEqual((r["class"], r["count"], r["swapped"]), ("infrastructure", 0, False))

    def test_a_corpus_of_empty_files_is_left_alone(self):
        for p in self.corpus.iterdir():
            p.write_bytes(b"")
        calls = []
        r = fm.merge_one(self.fake(0), self.corpus, self.tmp / "crashes", self.tmp / "logs" / "m.log",
                         dict(os.environ), run=lambda *a, **k: calls.append(a) or 0, neutral_dir=self.tmp / "t")
        self.assertEqual((r["class"], r["before"], r["after"], r["swapped"]), ("clean", 4, 4, False))
        self.assertEqual(calls, [])
        self.assertEqual(self.names(), ["k1", "k2", "x1", "x2"])

    def test_missing_binary_and_empty_corpus(self):
        self.assertEqual(self.merge(self.tmp / "nope")["class"], "infrastructure")
        shutil.rmtree(self.corpus)
        self.assertEqual(self.merge(self.fake(0))["class"], "clean")
        self.assertFalse(self.corpus.exists())

    def test_a_swap_stopped_between_the_renames_is_undone_first(self):
        aside = self.corpus.with_name("fuzz_a" + nf.ASIDE_SUFFIX)
        self.corpus.rename(aside)
        fresh = self.corpus.with_name("fuzz_a" + nf.FRESH_SUFFIX)
        fresh.mkdir()
        (fresh / "k1").write_text("half")
        r = self.merge(self.fake(0))
        self.assertEqual((r["class"], r["before"], r["after"]), ("clean", 4, 2))
        self.assertEqual(self.names(), ["k1", "k2"])
        self.assertEqual(self.names(self.corpus.parent), ["fuzz_a"])

    def test_no_time_left_is_infrastructure(self):
        r = self.merge(self.fake(0), limit=0)
        self.assertEqual((r["class"], r["reason"], r["swapped"]), ("infrastructure", "killed", False))
        self.assertEqual(self.names(), ["k1", "k2", "x1", "x2"])


PLANTED = r'''
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* d, std::size_t n) {
  if (n >= 5 && std::memcmp(d, "CRASH", 5) == 0) std::abort();
  return 0;
}
'''


@POSIX
@unittest.skipUnless(shutil.which("clang++"), "clang++ is not installed")
class RealMerge(unittest.TestCase):
    """libFuzzer's own -merge=1 on an input that aborts: the merge exits 0
    and leaves the input out; the control file shows it, and the old corpus
    stays."""

    @classmethod
    def setUpClass(cls):
        cls.dir = Path(tempfile.mkdtemp())
        src = cls.dir / "p.cpp"
        src.write_text(PLANTED, encoding="utf-8")
        cls.exe = cls.dir / "fuzz_planted"
        p = subprocess.run(["clang++", "-O1", "-fsanitize=fuzzer", str(src), "-o", str(cls.exe)],
                           capture_output=True, stdin=subprocess.DEVNULL, timeout=300)
        if p.returncode != 0:
            shutil.rmtree(cls.dir, True)
            raise unittest.SkipTest("clang++ cannot build a libFuzzer target here")

    @classmethod
    def tearDownClass(cls):
        shutil.rmtree(cls.dir, True)

    def test_a_crashing_input_is_counted(self):
        tmp = Path(tempfile.mkdtemp(dir=self.dir))
        corpus = tmp / "corpus"
        corpus.mkdir()
        for name, data in (("a", b"aaaa"), ("b", b"bbbbbbbb"), ("m", b"xxCRASHyy"[2:]), ("z", b"zz")):
            (corpus / name).write_bytes(data)
        r = fm.merge_one(self.exe, corpus, tmp / "crashes", tmp / "logs" / "m.log", dict(os.environ),
                         limit=240, neutral_dir=tmp / "t")
        self.assertEqual((r["class"], r["count"], r["status"], r["swapped"]), ("finding", 1, 0, False),
                         (tmp / "logs" / "m.log").read_text(errors="replace")[-2000:])
        self.assertEqual(sorted(p.name for p in corpus.iterdir()), ["a", "b", "m", "z"])
        self.assertTrue(list((tmp / "crashes").glob("crash-*")))

    def test_the_only_input_crashes(self):
        tmp = Path(tempfile.mkdtemp(dir=self.dir))
        corpus = tmp / "corpus"
        corpus.mkdir()
        (corpus / "m").write_bytes(b"CRASHyy")
        r = fm.merge_one(self.exe, corpus, tmp / "crashes", tmp / "logs" / "m.log", dict(os.environ),
                         limit=240, neutral_dir=tmp / "t")
        self.assertEqual((r["class"], r["count"], r["swapped"]), ("finding", 1, False))
        self.assertEqual(sorted(p.name for p in corpus.iterdir()), ["m"])

    def test_empty_files_only(self):
        tmp = Path(tempfile.mkdtemp(dir=self.dir))
        corpus = tmp / "corpus"
        corpus.mkdir()
        for name in ("e1", "e2"):
            (corpus / name).write_bytes(b"")
        r = fm.merge_one(self.exe, corpus, tmp / "crashes", tmp / "logs" / "m.log", dict(os.environ),
                         limit=240, neutral_dir=tmp / "t")
        self.assertEqual((r["class"], r["swapped"]), ("clean", False))

    def test_a_clean_corpus_swaps(self):
        tmp = Path(tempfile.mkdtemp(dir=self.dir))
        corpus = tmp / "corpus"
        corpus.mkdir()
        for name, data in (("a", b"aaaa"), ("b", b"bbbbbbbb")):
            (corpus / name).write_bytes(data)
        r = fm.merge_one(self.exe, corpus, tmp / "crashes", tmp / "logs" / "m.log", dict(os.environ),
                         limit=240, neutral_dir=tmp / "t")
        self.assertEqual((r["class"], r["count"], r["swapped"]), ("clean", 0, True))


WRAPPER = textwrap.dedent('''\
    import os, sys
    from datetime import datetime, timezone
    sys.path.insert(0, sys.argv[1])
    import fuzz_minimise as fm
    import nightly_fuzz as nf

    def build(runs, btemp, logs, env, run=nf.run_logged, left=None):
        child = ("import os, sys; print('SECRET-BUILD-OUT'); print('SECRET-BUILD-ERR', file=sys.stderr); "
                 "[open(os.environ[k], 'a').write('leak=SECRET-CMDFILE') for k in "
                 + repr(nf.RUNNER_FILES) + " if k in os.environ]")
        run([sys.executable, '-c', child], logs / 'build.log', nf.child_env(env), nf.REPO)
        if sys.argv[2] == 'raise':
            raise RuntimeError('SECRET-EXCEPTION fuzz_reader')
        return {p: btemp / p for p, _ in runs}

    sys.exit(fm.main(os.environ, now=lambda: datetime(2026, 1, 14, 12, 17, tzinfo=timezone.utc),
                     build_fn=build))
''')


@POSIX
@NEEDS_ZONE
class JobLog(unittest.TestCase):
    def run_driver(self, mode, crasher=False, stop=None):
        tmp = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, tmp, True)
        (tmp / "cache").mkdir()
        (tmp / "temp").mkdir()
        # A corpus for one run, and a fake fuzzer that merges it.
        corpus = tmp / "cache" / nf.CACHE_DIR / "corpus" / "linux-clang-fuzz" / "fuzz_reader"
        corpus.mkdir(parents=True)
        (corpus / "k1").write_text("k")
        if crasher:
            (corpus / "c1").write_text("c")
        exe = tmp / "temp" / "b" / "linux-clang-fuzz" / "bin" / "fuzz_reader"
        exe.parent.mkdir(parents=True)
        exe.write_text(FAKE.replace("@RC@", "0"), encoding="utf-8")
        exe.chmod(0o755)
        (tmp / "w.py").write_text(WRAPPER, encoding="utf-8")
        files = {k: tmp / k.lower() for k in RUNNER_FILES}
        env = dict(os.environ, RUNNER_TEMP=str(tmp / "temp"), BLFX_CI_CACHE=str(tmp / "cache"),
                   **{k: str(v) for k, v in files.items()})
        cmd = [sys.executable, "-I", str(tmp / "w.py"), str(CI), mode]
        if stop is not None:
            return self.stop_driver(cmd, dict(env, FAKE_SLEEP="1", FAKE_PIDS=str(tmp)), tmp, corpus, files, stop)
        p = subprocess.run(cmd, env=env, capture_output=True, text=True, stdin=subprocess.DEVNULL, timeout=120)
        read = {k: v.read_text(encoding="utf-8") if v.exists() else "" for k, v in files.items()}
        return p, read

    def stop_driver(self, cmd, env, tmp, corpus, files, sig):
        p = subprocess.Popen(cmd, env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                             stdin=subprocess.DEVNULL, text=True)
        try:
            deadline = time.monotonic() + 120
            while not list(tmp.glob("pid.*")) and time.monotonic() < deadline:
                time.sleep(0.1)
            pids = list(tmp.glob("pid.*"))
            self.assertEqual(len(pids), 1)
            time.sleep(0.3)
            p.send_signal(sig)
            out, err = p.communicate(timeout=60)
        finally:
            if p.poll() is None:
                p.kill()
        time.sleep(0.5)
        children = [int(x) for x in pids[0].read_text(encoding="utf-8").split()]
        read = {k: v.read_text(encoding="utf-8") if v.exists() else "" for k, v in files.items()}
        return p, out, err, children, read

    def test_sigint_stops_the_merge_and_its_children(self):
        # The runner sends SIGINT first on a cancel, then SIGTERM.
        self.stop_with(signal.SIGINT)

    def test_sigterm_stops_the_merge_and_its_children(self):
        self.stop_with(signal.SIGTERM)

    def test_sighup_stops_the_merge_and_its_children(self):
        self.stop_with(signal.SIGHUP)

    def stop_with(self, sig):
        # A signal while a merge runs (a cancel, or the job's timeout): the
        # merge's process group is killed, the corpus is left as it was, and
        # one fixed line is printed.
        p, out, err, children, files = self.run_driver("ok", stop=sig)
        self.assertEqual(p.returncode, 1, out + err)
        self.assertEqual(out.splitlines()[-1], nf.STOPPED_LINE)
        self.assertNotIn("minimise: state=", out)
        for ln in (out + err).splitlines():
            with self.subTest(line=ln):
                self.assertIn(ln, set(nf.PROGRESS) | {nf.STOPPED_LINE})
        for pid in children:
            with self.subTest(pid=pid):
                alive = Path(f"/proc/{pid}").exists() and "Z" not in proc_state(pid)
                self.assertFalse(alive, f"a child survived the stop ({pid})")
        for k, v in files.items():
            self.assertEqual(v, "", k)

    def assert_clean(self, text, files):
        allowed = set(nf.PROGRESS)
        for ln in text.splitlines():
            with self.subTest(line=ln):
                self.assertTrue(ln in allowed or fm.LINE_RE.fullmatch(ln), ln)
        self.assertNotIn("SECRET", text)
        self.assertNotIn("fuzz_", text)
        for k, v in files.items():
            if k != "GITHUB_STEP_SUMMARY":
                self.assertEqual(v, "", k)

    def test_merge_output_stays_on_the_runner(self):
        p, files = self.run_driver("ok")
        # The other six runs have no corpus yet and no binary: left alone.
        self.assertEqual(p.returncode, 0, p.stdout + p.stderr)
        self.assert_clean(p.stdout + p.stderr, files)
        self.assertIn("minimise: state=done reason=none before=1 after=1 count=0 ", p.stdout)
        total = fm.LINE_RE.search(p.stdout).group(6)
        self.assertEqual(files["GITHUB_STEP_SUMMARY"], fm.SUMMARY_TEMPLATE.format(
            state="done", reason="none", before=1, after=1, count=0, total_s=total))

    def test_an_input_the_merge_died_on_is_red_with_a_count_only(self):
        p, files = self.run_driver("ok", crasher=True)
        self.assertEqual(p.returncode, 1, p.stdout + p.stderr)
        self.assert_clean(p.stdout + p.stderr, files)
        self.assertIn("minimise: state=red reason=findings before=2 after=2 count=1 ", p.stdout)

    def test_exception_text_never_reaches_the_log(self):
        p, files = self.run_driver("raise")
        self.assertEqual(p.returncode, 1, p.stdout + p.stderr)
        self.assert_clean(p.stdout + p.stderr, files)
        self.assertIn("minimise: state=infrastructure reason=internal", p.stdout)


def proc_state(pid):
    try:
        return Path(f"/proc/{pid}/stat").read_text().rsplit(")", 1)[1].split()[0]
    except OSError:
        return "gone"


@POSIX
class Script(unittest.TestCase):
    def test_without_a_cache_it_reports_infrastructure(self):
        env = {k: v for k, v in os.environ.items() if k not in ("RUNNER_TEMP", "BLFX_CI_CACHE", *RUNNER_FILES)}
        p = subprocess.run([sys.executable, "-I", str(CI / "fuzz_minimise.py")], env=env, capture_output=True,
                           text=True, stdin=subprocess.DEVNULL, timeout=60)
        self.assertEqual(p.returncode, 1)
        self.assertEqual(p.stderr, "")
        self.assertEqual(p.stdout.splitlines(), [
            "minimise: state=infrastructure reason=no-cache before=0 after=0 count=0 total_s=0", "nightly: done"])


if __name__ == "__main__":
    unittest.main()
