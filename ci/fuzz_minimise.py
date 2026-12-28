#!/usr/bin/env python3
"""Minimise the nightly fuzz corpus once a week (stdlib only).

Scheduled for Wednesday, three times because GitHub starts scheduled runs
hours late, and once more on Friday, it goes ahead only when its real start is in [06:00, 21:30)
local (Europe/Bucharest), so that it ends before the nightly window. A start
outside it skips quietly while Friday's start can still make the week's
run, and is red (missed) from Friday on. A start after a week's run that
did not end clean is red too. A run guard keyed by the ISO week
(minimise-<ISO year>-W<week>, created exclusively when the run starts) keeps
it to one run a week; it never reads or writes the nightly date guard.

It builds as the nightly does (ci/nightly_fuzz.build, every output to
files), then merges each run's persistent corpus with libFuzzer's
-merge=1 into a fresh directory, with the nightly's flags and sanitizer
options, each target through the nightly's neutral process name.

libFuzzer's merge is crash resistant: an input that crashes, hangs or runs
out of memory is left out and the merge still exits 0. The merge control
file (-merge_control_file) records each input as STARTED <id> and, once
processed, FT <id>; an input STARTED and never FT is one the merge
process died on. Each one is a finding: the run is red with the total
count only, and that target's old corpus (which still holds the input)
is kept. Such inputs count when the merge exits 0 or with an error status
of its own (a positive status); a merge that was killed (a timeout, a
signal) left its last input STARTED too, and is an infrastructure failure.
A corpus holding only empty files has nothing to merge and is left alone.

Only a merge that exits 0, has no such input and leaves a non-empty
corpus replaces the old one: the old corpus is renamed aside, the new one
renamed into place, and only then is aside removed. A swap stopped half
way is finished by the next run that touches the corpus (nightly or
minimise; ci/nightly_fuzz.recover_corpus). On any other outcome the old
corpus stays and the fresh directory is removed. A run with no corpus
yet is left alone.

Time: every merge stops at JOB_BUDGET_S after the start (the job's own
timeout is 120 minutes); a merge not started for lack of time is an
infrastructure failure. A signal stops the run as in ci/nightly_fuzz.py.

What reaches the public log: the fixed lines of ci/nightly_fuzz.py and one
result line, `minimise: state=<state> reason=<reason> before=<files>
after=<files> count=<findings> total_s=<seconds>`, also written as the
step summary; the merge output stays in files on the runner. Exit 0 when
the run was done or skipped, 1 otherwise and for a missed
or unclean week.

Environment: RUNNER_TEMP, BLFX_CI_CACHE, GITHUB_STEP_SUMMARY (optional).
"""

from __future__ import annotations

import sys

try:
    import os
    import re
    import shutil
    import time
    from datetime import datetime, time as dtime, timedelta, timezone
    from pathlib import Path
    from typing import Callable, Dict, Mapping, Optional, Sequence, Tuple

    sys.path.insert(0, str(Path(__file__).resolve().parent))

    import nightly_count as nc  # noqa: E402
    import nightly_fuzz as nf  # noqa: E402
    import nightly_window as nw  # noqa: E402
except BaseException:           # never a traceback in the public log
    if __name__ == "__main__":
        print("nightly: internal error")
        sys.exit(1)
    raise

WINDOW_START = dtime(6, 0)
WINDOW_END = dtime(21, 30)          # exclusive
JOB_BUDGET_S = 105 * 60            # the job's timeout is 120 minutes

STATES = ("done", "skipped", "red", "infrastructure")
REASONS = ("none", "outside-window", "guard", "findings", *nc.REASONS[5:])
LINE_RE = re.compile(r"minimise: state=(" + "|".join(STATES) + r") reason=(" + "|".join(REASONS)
                     + r") before=(\d{1,9}) after=(\d{1,9}) count=(\d{1,6}) total_s=(\d{1,6})")
SUMMARY_TEMPLATE = ("### Weekly corpus minimisation\n\n| | |\n|---|---|\n| state | {state} |\n"
                    "| reason | {reason} |\n| corpus files before | {before} |\n"
                    "| corpus files after | {after} |\n| total count | {count} |\n| total time | {total_s} s |\n")


def in_window(now_utc: datetime, tz=None) -> bool:
    t = nw.local(now_utc, tz).time()
    return WINDOW_START <= t < WINDOW_END


def guard_name(now_utc: datetime, tz=None) -> str:
    year, week, _ = nw.local(now_utc, tz).date().isocalendar()
    return f"minimise-{year}-W{week:02d}"


def write_guard(root: Path, name: str) -> bool:
    p = root / "guards" / name
    p.parent.mkdir(parents=True, exist_ok=True)
    try:
        fd = os.open(p, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
    except FileExistsError:
        return False
    os.close(fd)
    return True


def count_files(d: Path) -> int:
    return sum(1 for p in d.iterdir() if p.is_file()) if d.is_dir() else 0


def has_input(d: Path) -> bool:
    """A non-empty file: libFuzzer's merge skips empty ones."""
    return d.is_dir() and any(p.is_file() and p.stat().st_size > 0 for p in d.iterdir())


def line(state: str, reason: str, before: int, after: int, count: int, total_s: int) -> str:
    text = (f"minimise: state={state} reason={reason} before={before} after={after} count={count} "
            f"total_s={total_s}")
    if not LINE_RE.fullmatch(text):
        raise ValueError("not a template line")
    return text


def crashed_inputs(control: Path) -> Optional[int]:
    """The number of inputs the merge process died on: STARTED and never
    FT in the merge control file. None when the file is missing or does
    not read as one."""
    try:
        lines = control.read_text(encoding="utf-8", errors="replace").splitlines()
    except OSError:
        return None
    started, done = set(), set()
    for ln in lines:
        parts = ln.split()
        if len(parts) >= 2 and parts[0] in ("STARTED", "FT") and parts[1].isdigit():
            (started if parts[0] == "STARTED" else done).add(int(parts[1]))
    if not started:
        return None
    return len(started - done)


def merge_one(binary: Path, corpus: Path, artifacts: Path, log: Path, env: Mapping[str, str],
              run: Callable = nf.run_logged, limit: Optional[float] = None,
              neutral_dir: Optional[Path] = None) -> Dict[str, object]:
    """Merge `corpus` into a fresh directory and swap it in on a clean merge."""
    nf.recover_corpus(corpus)
    before = count_files(corpus)
    if before == 0 or not has_input(corpus):
        return {"class": "clean", "before": before, "after": before, "count": 0, "swapped": False}
    if not binary.is_file():
        return {"class": "infrastructure", "reason": "binary", "before": before, "after": before, "count": 0,
                "swapped": False}
    fresh = corpus.with_name(corpus.name + nf.FRESH_SUFFIX)
    aside = corpus.with_name(corpus.name + nf.ASIDE_SUFFIX)
    control = log.with_name(log.name + ".control")
    fresh.mkdir(parents=True)
    artifacts.mkdir(parents=True, exist_ok=True)
    control.unlink(missing_ok=True)
    exe = nf.neutral_copy(binary, neutral_dir if neutral_dir is not None else log.parent / nf.NEUTRAL_DIR)
    flags = [f for f in nc.fuzzer_flags(0, str(artifacts) + os.sep) if not f.startswith("-max_total_time=")]
    try:
        status = run([str(exe), "-merge=1", f"-merge_control_file={control}", *flags, str(fresh), str(corpus)],
                     log, nc.fuzzer_env(nf.child_env(env, {"ASAN_SYMBOLIZER_PATH": nf.SYMBOLIZER})), nf.REPO,
                     timeout=limit)
    finally:
        exe.unlink(missing_ok=True)
    after = count_files(fresh)
    # A killed merge (None, or a negative status) stopped mid-input: its
    # control file is not read.
    crashed = crashed_inputs(control) if status is not None and status >= 0 else None
    if status != 0 or crashed is None or crashed > 0 or after == 0:
        shutil.rmtree(fresh, ignore_errors=True)
        keep = {"status": status, "before": before, "after": before, "swapped": False}
        if crashed:
            return {"class": "finding", "count": crashed, **keep}
        if nc.classify(status) == "finding":
            return {"class": "finding", "count": 1, **keep}
        reason = "killed" if status is None else "status"
        return {"class": "infrastructure", "reason": reason, "count": 0, **keep}
    corpus.rename(aside)
    fresh.rename(corpus)
    shutil.rmtree(aside, ignore_errors=True)
    return {"class": "clean", "status": 0, "before": before, "after": after, "count": 0, "swapped": True}


def minimise(env: Mapping[str, str], emit: Callable[[str], None], now: Callable[[], datetime],
             runs: Sequence[Tuple[str, str]], build_fn: Callable = nf.build,
             merge_fn: Callable = merge_one) -> Dict[str, object]:
    start = time.monotonic()
    before = after = count = 0

    def done(state: str, reason: str) -> Dict[str, object]:
        return {"state": state, "reason": reason, "before": before, "after": after, "count": count,
                "total_s": int(time.monotonic() - start)}

    try:
        temp, cache = env.get("RUNNER_TEMP", ""), env.get("BLFX_CI_CACHE", "")
        if not temp or not os.path.isabs(temp) or not cache or not os.path.isabs(cache):
            return done("infrastructure", "no-cache")
        root = Path(cache) / nf.CACHE_DIR
        started = now()
        emit("nightly: checking the window")
        name = guard_name(started)
        if (root / "guards" / name).exists():
            clean = (root / "guards" / (name + nw.CLEAN_SUFFIX)).exists()
            return done("skipped", "guard" if clean else "unclean")
        if not in_window(started):
            friday = nw.local(started).weekday() >= 4
            return done("skipped", "missed" if friday else "outside-window")
        end = started + timedelta(seconds=JOB_BUDGET_S)

        def left() -> float:
            return (end - now()).total_seconds()

        logs = root / "logs" / f"{name}-{started:%H%M%S}"
        logs.mkdir(parents=True, exist_ok=True)
        emit("nightly: building")
        try:
            dirs = build_fn(runs, Path(temp) / "b", logs, env, left=left)
        except nf.Infra as e:
            return done("infrastructure", e.reason)
        if not write_guard(root, name):
            return done("skipped", "guard")
        emit("nightly: minimising")
        infra: Optional[str] = None
        for preset, target in runs:
            res = merge_fn(dirs[preset] / "bin" / target, root / "corpus" / preset / target,
                           root / "crashes" / name / f"{preset}.{target}", logs / f"merge-{preset}.{target}.log", env,
                           limit=left(), neutral_dir=Path(temp) / nf.NEUTRAL_DIR)
            before += int(res.get("before", 0))
            after += int(res.get("after", 0))
            count += int(res.get("count", 0))
            if res.get("class") == "infrastructure" and infra is None:
                infra = str(res.get("reason", "status"))
        if count:
            return done("red", "findings")
        if infra is not None:
            return done("infrastructure", infra if infra in REASONS else "status")
        write_guard(root, name + nw.CLEAN_SUFFIX)
        return done("done", "none")
    except nf.Stopped:
        raise
    except BaseException:
        return done("infrastructure", "internal")


def main(env: Mapping[str, str] = os.environ, emit: Optional[Callable[[str], None]] = None,
         now: Callable[[], datetime] = lambda: datetime.now(timezone.utc),
         build_fn: Callable = nf.build, merge_fn: Callable = merge_one) -> int:
    emit = emit or nf.Emitter(extra=(LINE_RE,))
    nf.install_stop_handlers()
    try:
        try:
            runs = nf.read_targets()
        except (OSError, ValueError):
            runs = []
        if runs:
            f = minimise(env, emit, now, runs, build_fn, merge_fn)
        else:
            f = {"state": "infrastructure", "reason": "internal", "before": 0, "after": 0, "count": 0,
                 "total_s": 0}
    except nf.Stopped:
        emit(nf.STOPPED_LINE)
        return 1
    text = line(str(f["state"]), str(f["reason"]), int(f["before"]), int(f["after"]), int(f["count"]),
                int(f["total_s"]))
    path = env.get("GITHUB_STEP_SUMMARY", "")
    if path:
        try:
            with open(path, "a", encoding="utf-8") as out:
                out.write(SUMMARY_TEMPLATE.format(**f))
        except OSError:
            pass
    emit(text)
    emit("nightly: done")
    return 0 if f["state"] in ("done", "skipped") and f["reason"] not in ("missed", "unclean") else 1


if __name__ == "__main__":
    try:
        rc = main()
    except BaseException:       # never a traceback in the public log
        rc = 1
    sys.exit(rc)
