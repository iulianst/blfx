#!/usr/bin/env python3
"""Check that a nightly fuzz or weekly minimise job kept its output off the
public log, and record the state of the recent nights (stdlib plus the `gh`
CLI, fails closed).

The fuzz job prints only fixed lines (ci/nightly_fuzz.py); this job proves
it after the fact. It runs after the job it checks, whatever that job's
result, reads that job's log through the API with the job's own token
(`actions: read`; the job-logs endpoint refuses an unauthenticated call
even on a public repository; `gh` is told to pass the log's terminal
escape sequences through, since the log is only matched, never printed)
and fails when the log holds any of:

  - the red-proof marker (MARKER below: the 32-byte input a planted target
    aborts on) as text, as hex (contiguous in either case, or libFuzzer's
    0x.., list) or as Base64 at each of the three byte alignments;
  - the name of any target in ci/nightly_fuzz_targets, in any letter case,
    or its first 15 characters (a Linux process name: the runner lists the
    processes it ends after a cancelled job);
  - a stack frame, symbolised or not (#<n> 0x<address> in ... or (...));
  - a sanitizer or libFuzzer report line: the report headers and SUMMARY
    lines, ==<pid>==ABORTING, READ or WRITE of size, Shadow bytes around,
    a runtime error, libFuzzer's MS:, base unit:, Base64: and "Test unit
    written to" lines, an artifact name (crash-, leak-, timeout-, oom- or
    slow-unit- and hex) or artifact_prefix=;
  - a source location (<file>.c, .cc, .cpp, .cxx, .h, .hh, .hpp, .hxx or
    .inc followed by :<line>), a hex dump (0x.., runs or \\x.. runs) or a
    control character other than tab and ESC (raw input bytes);
  - a path into the nightly's corpus, crash or log directories under the
    runner's cache (BLFX_CI_CACHE/blfx-nightly-fuzz/corpus, crashes or
    logs; this job may run on another fuzz runner than the job it checks,
    whose paths the directory-name rule below still refuses;
    the cache path alone is not refused, since the runner's own paths may
    lie under it), the nightly's cache or proof directory names as a path,
    or the build directory under the runner's temp directory (_temp/b/).

It also requires what a clean run must print (the positive control): the
step header of the job's driver (`##[group]Run exec python3 -I
ci/nightly_fuzz.py`, or ci/fuzz_minimise.py) and the driver's closing line
(`nightly: done`). A log without them (a stopped run, a step that never
ran the driver) fails the scan. A job that never started (no runner, no
steps) fails it too: it has no log to clear.

Only the rule that matched and the log line number are printed, never the
matched text.

For the nightly it then lists this workflow's night runs (scheduled, or
started by hand on main) and records the
state of each of the last NIGHTS local dates in the step summary, from the
fixed vocabulary. Each run is read from its first attempt's jobs (a re-run
never replaces a night's first result); the run's own status and
conclusion, which follow its latest attempt, only where those jobs leave
the answer open:

  - its fuzz job ran and its log holds the result line: that line's state
    (counted, red, not-counted, infrastructure, skipped and why);
  - its fuzz job ran without a result line: cancelled (the job was
    cancelled, which covers a timeout) or infrastructure;
  - its gate job ran and failed: infrastructure (gate), even while the run
    is still going;
  - gate passed and fuzz ended without starting: cancelled when it was
    cancelled; otherwise, once the run is over, cancelled when the run
    was, runner-down after EXPIRED_H hours, else infrastructure
    (not-started; also while the run is still going);
  - a first-attempt job still open: pending;
  - over, and its gate job never started (no jobs at all, a gate job
    expired in the queue, or skipped): runner-down; but a run cancelled
    before a runner took it, in less than EXPIRED_H hours, reads
    cancelled (cancelled by hand or superseded: the two look alike);
  - an older run whose jobs or fuzz log cannot be read: infrastructure
    (unreadable) for its night; this run's own log unreadable fails the
    scan.

A date's state is that of its worst run, in RANK order (red first), so
nothing masks a red night. While the runner is down this job cannot run
either; the next scan fills those nights in.

API calls (GET only, each path checked against ALLOWED below):
  repos/{repo}/actions/runs/{id}/attempts/{n}/jobs,
  repos/{repo}/actions/jobs/{id}/logs and
  repos/{repo}/actions/workflows/nightly-fuzz.yml/runs?event=schedule and
  ?event=workflow_dispatch&branch=main.
Nothing else is read and nothing is written.

Usage: nightly_scan.py nightly|minimise
Environment: GH_TOKEN, REPOSITORY, RUN_ID, RUN_ATTEMPT, BLFX_CI_CACHE
(absolute), GITHUB_STEP_SUMMARY (optional).
Exit 0 clean, 1 on a finding or when the log, the runs or the cache path
cannot be read, 2 on a usage error.
"""

from __future__ import annotations

import sys

try:
    import base64
    import json
    import os
    import re
    import subprocess
    import time
    from datetime import date, datetime, timedelta, timezone
    from pathlib import Path
    from typing import Callable, Dict, Iterable, List, Mapping, Optional, Sequence, Tuple

    sys.path.insert(0, str(Path(__file__).resolve().parent))

    import nightly_count as nc  # noqa: E402
    import nightly_window as nw  # noqa: E402
except BaseException:           # never a traceback in the public log
    if __name__ == "__main__":
        print("::error::scan: internal error; failing closed")
        sys.exit(1)
    raise

REPO = Path(__file__).resolve().parents[1]
TARGETS_FILE = REPO / "ci" / "nightly_fuzz_targets"
GH = "/usr/bin/gh"
TIMEOUT_S = 120
MARKER = b"BLFX-NIGHTLY-RED-PROOF-MARKER-01"
WORKFLOW_FILE = "nightly-fuzz.yml"
JOB_OF = {"nightly": "fuzz", "minimise": "minimise"}
DRIVER_OF = {"nightly": "ci/nightly_fuzz.py", "minimise": "ci/fuzz_minimise.py"}
DONE_LINE = "nightly: done"
COMM_LEN = 15           # a Linux process name holds at most 15 characters
NIGHTS = 8
EXPIRED_H = 23          # a job never started for this long was expired by GitHub
# The runs in night mode (nightly_fuzz.mode_of): scheduled, or dispatched on main.
NIGHT_RUNS = ("event=schedule", "event=workflow_dispatch&branch=main")
REPO_RE = re.compile(r"[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+")
ALLOWED = (
    re.compile(r"repos/[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+/actions/runs/\d+/attempts/\d+/jobs\?per_page=100"),
    re.compile(r"repos/[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+/actions/jobs/\d+/logs"),
    re.compile(r"repos/[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+/actions/workflows/nightly-fuzz\.yml/runs"
               r"\?event=(?:schedule|workflow_dispatch&branch=main)&per_page=\d{1,3}"),
)

# (exit status, body) of one GET.
Fetch = Callable[[str], Tuple[int, bytes]]


# --- what the log must not hold -------------------------------------------

def marker_forms(marker: bytes = MARKER) -> List[Tuple[str, str]]:
    """(rule, text) for every spelling of the marker the scan refuses."""
    forms = [("marker as text", marker.decode("latin-1")),
             ("marker as hex", marker.hex()),
             ("marker as hex", marker.hex().upper()),
             ("marker as hex", ",".join(f"0x{b:x}" for b in marker)),
             ("marker as hex", "".join(f"\\x{b:02x}" for b in marker))]
    for k in range(3):
        enc = base64.b64encode(bytes(k) + marker).decode("ascii")
        # Only the characters every one of whose bits comes from the marker:
        # the same whatever bytes surround it in the logged input.
        first = -(-8 * k // 6)
        last = (8 * (k + len(marker))) // 6
        forms.append((f"marker as Base64 (alignment {k})", enc[first:last]))
    return forms


PATTERNS = (
    ("stack frame", re.compile(r"#\d+\s+0x[0-9a-fA-F]+\s+(?:in\s|\()")),
    ("sanitizer report", re.compile(r"(?:ERROR|WARNING|SUMMARY): *(?:Address|Leak|Thread|Memory|"
                                    r"UndefinedBehavior)Sanitizer")),
    ("sanitizer report", re.compile(r"==\d+==\s*(?:ERROR|WARNING|ABORTING)")),
    ("sanitizer report", re.compile(r"runtime error:|\b(?:READ|WRITE) of size \d|Shadow bytes around")),
    ("libFuzzer report", re.compile(r"ERROR: libFuzzer|SUMMARY: libFuzzer|deadly signal|Test unit written to|"
                                    r"Base64:|artifact_prefix=|\bMS: \d+ |base unit:")),
    ("artifact name", re.compile(r"\b(?:crash|leak|timeout|oom|slow-unit)-[0-9a-f]{6,}")),
    ("source location", re.compile(r"\.(?:c|cc|cpp|cxx|h|hh|hpp|hxx|inc):\d+\b")),
    ("hex dump", re.compile(r"(?:0x[0-9a-fA-F]{1,2},){4,}|(?:\\x[0-9a-fA-F]{2}){4,}")),
    ("raw bytes", re.compile(r"[\x00-\x08\x0b\x0c\x0e-\x1a\x1c-\x1f\x7f]")),
    ("runner path", re.compile(r"blfx-nightly-(?:fuzz|proof)/|_temp/b/")),
)


def target_names(path: Path = TARGETS_FILE) -> List[str]:
    names = []
    for raw in path.read_text(encoding="utf-8").splitlines():
        parts = raw.strip().split()
        if len(parts) == 2 and not parts[0].startswith("#"):
            names.append(parts[1])
    return sorted(set(names))


CACHE_DIR = "blfx-nightly-fuzz"                  # nightly_fuzz.CACHE_DIR
CACHE_SUBDIRS = ("corpus", "crashes", "logs")


def cache_paths(cache: str) -> List[str]:
    """The nightly's own directories under the runner's cache: what a leak
    of a crash input, a corpus file or a fuzzer log names."""
    base = cache.rstrip("/\\")
    if not _absolute(cache) or len(base) <= 1:
        return []
    return [f"{base}/{CACHE_DIR}/{d}" for d in CACHE_SUBDIRS]


def _absolute(path: str) -> bool:
    """An absolute path on the runner (POSIX), or a drive path."""
    return path.startswith("/") or re.match(r"[A-Za-z]:[\\/]", path) is not None


def scan(text: str, targets: Iterable[str], cache: str = "") -> List[Tuple[str, int]]:
    """(rule, line number) for each refused thing in `text`; the matched
    text itself is never returned."""
    found: List[Tuple[str, int]] = []
    literal = marker_forms()
    names = {n.casefold() for t in targets if t for n in (t, t[:COMM_LEN])}
    literal += [("cache path", p) for p in cache_paths(cache)]
    for no, ln in enumerate(text.splitlines(), start=1):
        folded = ln.casefold()
        for rule, form in literal:
            hit = form.casefold() in folded if rule.startswith("marker as hex") else form in ln
            if hit:
                found.append((rule, no))
        if any(n in folded for n in names):
            found.append(("target name", no))
        for rule, rx in PATTERNS:
            if rx.search(ln):
                found.append((rule, no))
    return found


def positive_control(text: str, kind: str) -> bool:
    """The driver's step header and its closing line are both in the log."""
    header = re.compile(r"(?m)^\S*\s?##\[group\]Run exec python3 -I " + re.escape(DRIVER_OF[kind]) + r"\s*$")
    closing = re.compile(r"(?m)^\S*\s?" + re.escape(DONE_LINE) + r"\s*$")
    return bool(header.search(text)) and bool(closing.search(text))


# --- the API ----------------------------------------------------------------

def allowed(path: str) -> bool:
    return any(rx.fullmatch(path) for rx in ALLOWED)


def gh_fetch(path: str) -> Tuple[int, bytes]:
    if not allowed(path):
        raise ValueError("an API path outside the allow-list")
    try:
        p = subprocess.run([GH, "api", "--allow-escape-sequences", "-H", "Accept: application/vnd.github+json",
                            path], capture_output=True, stdin=subprocess.DEVNULL, timeout=TIMEOUT_S)
    except (OSError, subprocess.TimeoutExpired):
        return 1, b""
    return p.returncode, p.stdout


class ApiError(Exception):
    pass


def get_json(fetch: Fetch, path: str) -> object:
    if not allowed(path):
        raise ApiError("path")
    rc, out = fetch(path)
    if rc != 0:
        raise ApiError("status")
    try:
        return json.loads(out.decode("utf-8"))
    except (UnicodeDecodeError, ValueError):
        raise ApiError("body")


def get_log(fetch: Fetch, repo: str, job_id: int, tries: int = 4,
            sleep: Callable[[float], None] = time.sleep) -> str:
    path = f"repos/{repo}/actions/jobs/{job_id}/logs"
    for i in range(tries):
        rc, out = fetch(path)
        if rc == 0 and out:
            return out.decode("utf-8", "replace")
        if i + 1 < tries:
            sleep(15)
    raise ApiError("log")


def jobs_of(fetch: Fetch, path: str) -> List[Mapping[str, object]]:
    data = get_json(fetch, path)
    jobs = data.get("jobs") if isinstance(data, dict) else None
    if not isinstance(jobs, list) or not all(isinstance(j, dict) for j in jobs):
        raise ApiError("jobs")
    return jobs


def find_job(jobs: Sequence[Mapping[str, object]], name: str) -> Optional[Mapping[str, object]]:
    found = [j for j in jobs if j.get("name") == name]
    return found[0] if len(found) == 1 else None


def started(job: Optional[Mapping[str, object]]) -> bool:
    return job is not None and (bool(job.get("runner_name")) or bool(job.get("steps")))


# --- night states -----------------------------------------------------------

def _ts(text: object) -> Optional[datetime]:
    if not isinstance(text, str) or not text:
        return None
    try:
        return datetime.fromisoformat(text.replace("Z", "+00:00"))
    except ValueError:
        return None


def _long_queued(run: Mapping[str, object]) -> bool:
    created, ended = _ts(run.get("created_at")), _ts(run.get("updated_at"))
    return created is not None and ended is not None and ended - created >= timedelta(hours=EXPIRED_H)


def run_state(run: Mapping[str, object], jobs: Sequence[Mapping[str, object]],
              log: Optional[str]) -> Tuple[str, str]:
    """(state, reason) of one scheduled run, from its first attempt's jobs,
    its own status and conclusion, and the result line in its fuzz job's
    log."""
    gate, fuzz = find_job(jobs, "gate"), find_job(jobs, "fuzz")
    # The run's status and conclusion are those of its latest attempt (a
    # re-run, or tonight's run still going while its scan job reads it):
    # they are read only where the first attempt's own jobs leave the
    # answer open.
    over = run.get("status") == "completed"
    cancelled = run.get("conclusion") == "cancelled"
    if started(fuzz):
        if fuzz.get("status") != "completed":
            return "pending", "none"
        parsed = nc.parse_line(log or "")
        if parsed is not None:
            return str(parsed["state"]), str(parsed["reason"])
        if fuzz.get("conclusion") == "cancelled":
            return "cancelled", "unknown"
        return "infrastructure", "no-result"
    if started(gate):
        if gate.get("status") != "completed":
            return "pending", "none"
        if gate.get("conclusion") != "success":
            return "infrastructure", "gate"
        if fuzz is not None and fuzz.get("conclusion") == "cancelled":
            return "cancelled", "unknown"
        if not over and (fuzz is None or fuzz.get("status") != "completed"):
            return "pending", "none"
        if cancelled:
            return "cancelled", "unknown"
        if _long_queued(run):
            return "runner-down", "none"
        return "infrastructure", "not-started"
    if not over:
        return "pending", "none"
    if cancelled and not _long_queued(run):
        return "cancelled", "unknown"
    return "runner-down", "none"


# One run a night at most fuzzes (the date guard), so a night that counted
# is not undone by another start that failed before it fuzzed.
RANK = ("red", "counted", "not-counted", "infrastructure", "runner-down", "missed", "unclean", "cancelled",
        "pending", "skipped")


def night_states(runs: Sequence[Tuple[Mapping[str, object], Tuple[str, str]]], today: date,
                 nights: int = NIGHTS, tz=None) -> List[Tuple[date, str, str]]:
    """The state of each of the last `nights` local dates (today first):
    the best-ranked state of that date's runs (RANK, red first). A run's date
    is its fuzz job's start, else its creation."""
    by_date: Dict[date, List[Tuple[str, str]]] = {}
    for run, st in runs:
        when = _ts(run.get("fuzz_started_at")) or _ts(run.get("created_at"))
        if when is None:
            continue
        by_date.setdefault(nw.night_date(when, tz), []).append(st)
    out = []
    for i in range(nights):
        d = today - timedelta(days=i)
        sts = by_date.get(d, [])
        if not sts:
            out.append((d, "none", "none"))
            continue

        def key(s: Tuple[str, str]) -> Tuple[int, int]:
            word = s[1] if s[1] in ("missed", "unclean") else s[0]
            return (RANK.index(word) if word in RANK else 0, 0 if s[1] == "guard" else 1)
        best = min(sts, key=key)
        out.append((d, best[0], best[1]))
    return out


STATE_WORDS = set(nc.STATES) | {"runner-down", "cancelled", "pending", "none"}
REASON_WORDS = set(nc.REASONS) | {"unknown", "gate", "not-started", "no-result", "unreadable"}


def states_table(rows: Sequence[Tuple[date, str, str]]) -> str:
    out = ["### Recent nights (local dates)", "", "| night | state | reason |", "|---|---|---|"]
    for d, st, why in rows:
        st = st if st in STATE_WORDS else "infrastructure"
        why = why if why in REASON_WORDS else "unknown"
        out.append(f"| {d.isoformat()} | {st} | {why} |")
    return "\n".join(out) + "\n"


# --- main -----------------------------------------------------------------

def main(argv: Sequence[str], env: Mapping[str, str], fetch: Fetch = gh_fetch,
         now: Callable[[], datetime] = lambda: datetime.now(timezone.utc),
         sleep: Callable[[float], None] = time.sleep, write: Callable[[str], None] = print) -> int:
    if len(argv) != 1 or argv[0] not in JOB_OF:
        write("usage: nightly_scan.py nightly|minimise")
        return 2
    kind = argv[0]
    repo = env.get("REPOSITORY", "")
    if not REPO_RE.fullmatch(repo) or any(part in (".", "..") for part in repo.split("/")):
        write("::error::scan: the repository name is missing or malformed")
        return 1
    if not env.get("GH_TOKEN", ""):
        write("::error::scan: no token to read the job's log")
        return 1
    run_id, attempt = env.get("RUN_ID", ""), env.get("RUN_ATTEMPT", "")
    if not run_id.isdigit() or not attempt.isdigit():
        write("::error::scan: RUN_ID and RUN_ATTEMPT must be numbers")
        return 1
    cache = env.get("BLFX_CI_CACHE", "")
    if not _absolute(cache) or len(cache.rstrip("/\\")) <= 1:
        write("::error::scan: BLFX_CI_CACHE is missing or not an absolute path; failing closed")
        return 1
    try:
        targets = target_names()
    except OSError:
        write("::error::scan: the target list could not be read")
        return 1
    if not targets:
        write("::error::scan: the target list is empty")
        return 1
    logs: Dict[int, str] = {}
    try:
        jobs = jobs_of(fetch, f"repos/{repo}/actions/runs/{run_id}/attempts/{attempt}/jobs?per_page=100")
        job = find_job(jobs, JOB_OF[kind])
        if job is None:
            write(f"::error::scan: no single job named {JOB_OF[kind]} in this run")
            return 1
        rc = 0
        if started(job):
            job_id = job.get("id")
            if not isinstance(job_id, int):
                raise ApiError("jobs")
            logs[job_id] = get_log(fetch, repo, job_id, sleep=sleep)
            findings = scan(logs[job_id], targets, cache)
            for rule, no in findings:
                write(f"::error::scan: log line {no}: {rule}")
            if findings:
                rc = 1
            elif not positive_control(logs[job_id], kind):
                write("::error::scan: the log lacks the driver's step header or its closing line; failing closed")
                rc = 1
            else:
                write("scan: the job's log holds none of the refused text")
        else:
            concl = job.get("conclusion")
            why = concl if concl in ("skipped", "cancelled", "failure") else "unknown"
            write(f"::error::scan: the {JOB_OF[kind]} job never started ({why}); there is no log to clear")
            rc = 1
        if kind == "nightly":
            table = states_table(night_states_from_api(fetch, repo, now(), logs, sleep))
            write(table)
            path = env.get("GITHUB_STEP_SUMMARY", "")
            if path:
                with open(path, "a", encoding="utf-8") as f:
                    f.write(table)
        return rc
    except ApiError as e:
        write(f"::error::scan: the API could not be read ({e.args[0]}); failing closed")
        return 1


def night_states_from_api(fetch: Fetch, repo: str, now_utc: datetime, logs: Dict[int, str],
                          sleep: Callable[[float], None]) -> List[Tuple[date, str, str]]:
    runs = []
    for query in NIGHT_RUNS:
        data = get_json(fetch, f"repos/{repo}/actions/workflows/{WORKFLOW_FILE}/runs?{query}&per_page=100")
        part = data.get("workflow_runs") if isinstance(data, dict) else None
        if not isinstance(part, list) or not all(isinstance(r, dict) for r in part):
            raise ApiError("runs")
        runs += part
    today = nw.night_date(now_utc)
    oldest = today - timedelta(days=NIGHTS - 1)
    states = []
    for run in runs:
        created = _ts(run.get("created_at"))
        rid = run.get("id")
        if created is None or not isinstance(rid, int) or nw.night_date(created) < oldest:
            continue
        # This run's own fuzz log is already in `logs` (read and scanned
        # first, failing closed); an older run whose jobs or log cannot be
        # read is infrastructure for its night, not the end of the scan.
        try:
            jobs = jobs_of(fetch, f"repos/{repo}/actions/runs/{rid}/attempts/1/jobs?per_page=100")
            fuzz = find_job(jobs, "fuzz")
            log = None
            if started(fuzz):
                # The night the driver's own clock saw, not the creation's.
                run = dict(run, fuzz_started_at=fuzz.get("started_at"))
            if started(fuzz) and fuzz.get("status") == "completed":
                jid = fuzz.get("id")
                if isinstance(jid, int):
                    if jid not in logs:
                        logs[jid] = get_log(fetch, repo, jid, tries=2, sleep=sleep)
                    log = logs[jid]
        except ApiError:
            states.append((run, ("infrastructure", "unreadable")))
            continue
        states.append((run, run_state(run, jobs, log)))
    return night_states(states, today)


if __name__ == "__main__":
    try:
        rc = main(sys.argv[1:], os.environ)
    except BaseException:       # never a traceback in the public log
        print("::error::scan: internal error; failing closed")
        rc = 1
    sys.exit(rc)
