#!/usr/bin/env python3
"""What a nightly fuzz run counts, and the only text it shows (stdlib only).

Each target's exit status decides, with every flag that sets one passed
explicitly (no default assumed):

    0    clean: the target ran its time
    77   crash: -error_exitcode=77 covers what libFuzzer itself reports
         (a deadly signal, an abort, a leak); ASAN_OPTIONS and
         UBSAN_OPTIONS set exitcode=77 for a sanitizer's own report, which
         would otherwise end the process with the sanitizer's default 1
    79   a hang (-timeout with -timeout_exitcode=79); libFuzzer 18 also
         ends a single allocation above its malloc limit with this status
    71   out of memory: -rss_limit_mb=2048; libFuzzer has no flag for this
         status and uses its fixed 71

These were observed with the pinned clang's libFuzzer on planted targets
(an abort, a heap overflow, a UBSan report, a segfault, a leak, a hang, an
RSS limit, an oversized malloc); a live planted run on the nightly runner
confirms them. Any other status (the build failed, a binary is missing,
the disk is full, the run was killed) is an infrastructure failure: it is
reported as such and never counted. The count is the number of targets
that ended with a finding status, not the number of crash files on the
runner, so a file left by an earlier night never turns a later one red.

The public job log and step summary carry only the fixed template below:
the mode, the night state and its reason, the total count and the total
time. Per-target statuses and times stay in a file on the runner.

Usage (the workflow's report steps, after the fuzz step):
    nightly_count.py report   (env STATE, REASON, COUNT, TOTAL_S, MODE)
        writes the summary; exit 1 when the count is above 0 or the night was missed,
        unclean or trimmed
    nightly_count.py infra    (env FUZZ_OUTCOME, INFRA)
        exit 1 when the fuzz step failed or reported an infrastructure
        failure
"""

from __future__ import annotations

import os
import re
import sys
from typing import Dict, Iterable, List, Mapping, Optional

ERROR_EXITCODE = 77
TIMEOUT_EXITCODE = 79
OOM_EXITCODE = 71             # libFuzzer's fixed out-of-memory status
TIMEOUT_S = 25                # one input running longer is a hang
RSS_LIMIT_MB = 2048

FINDINGS: Dict[int, str] = {ERROR_EXITCODE: "crash", TIMEOUT_EXITCODE: "hang", OOM_EXITCODE: "oom"}

SANITIZER_ENV = {
    "ASAN_OPTIONS": f"exitcode={ERROR_EXITCODE}",
    "UBSAN_OPTIONS": f"exitcode={ERROR_EXITCODE}:print_stacktrace=1:halt_on_error=1",
}


def classify(status: Optional[int]) -> str:
    """clean, finding or infrastructure for one target's exit status (None:
    the target could not be started or was killed)."""
    if status == 0:
        return "clean"
    if status in FINDINGS:
        return "finding"
    return "infrastructure"


def fuzzer_flags(seconds: int, artifact_prefix: str) -> List[str]:
    return [f"-max_total_time={seconds}", f"-error_exitcode={ERROR_EXITCODE}",
            f"-timeout={TIMEOUT_S}", f"-timeout_exitcode={TIMEOUT_EXITCODE}",
            f"-rss_limit_mb={RSS_LIMIT_MB}", f"-artifact_prefix={artifact_prefix}"]


def fuzzer_env(base: Mapping[str, str]) -> Dict[str, str]:
    env = dict(base)
    env.update(SANITIZER_ENV)
    return env


# --- the night's outcome ----------------------------------------------------

MODES = ("night", "proof")
STATES = ("counted", "skipped", "not-counted", "red", "infrastructure", "proof")
REASONS = ("none", "outside-window", "guard", "trimmed", "findings", "no-cache", "tools", "vcpkg",
           "configure", "build", "binary", "status", "killed", "internal", "missed", "unclean")


def outcome(results: Iterable[Mapping[str, object]], trimmed: bool, proof: bool) -> Dict[str, object]:
    """State, reason and count from per-target results (each with a
    `class` of clean, finding or infrastructure, and `reason` when
    infrastructure)."""
    results = list(results)
    count = sum(1 for r in results if r.get("class") == "finding")
    infra = [r for r in results if r.get("class") == "infrastructure"]
    if count:
        # Findings decide the night's state even beside an infrastructure
        # failure, which is still reported (infra, its own red step).
        return {"state": "red", "reason": "findings", "count": count, "infra": bool(infra)}
    if infra:
        reason = str(infra[0].get("reason", "status"))
        return {"state": "infrastructure", "reason": reason if reason in REASONS else "status",
                "count": 0, "infra": True}
    if proof:
        return {"state": "proof", "reason": "none", "count": 0, "infra": False}
    if trimmed:
        return {"state": "not-counted", "reason": "trimmed", "count": 0, "infra": False}
    return {"state": "counted", "reason": "none", "count": 0, "infra": False}


# --- the fixed template -------------------------------------------------------

LINE_RE = re.compile(r"nightly: mode=(night|proof) state=(" + "|".join(STATES) + r") reason=("
                     + "|".join(REASONS) + r") count=(\d{1,4}) total_s=(\d{1,6})")
SUMMARY_TEMPLATE = ("### Nightly fuzz\n\n| | |\n|---|---|\n| mode | {mode} |\n| state | {state} |\n"
                    "| reason | {reason} |\n| total count | {count} |\n| total time | {total_s} s |\n")


def line(mode: str, state: str, reason: str, count: int, total_s: int) -> str:
    text = f"nightly: mode={mode} state={state} reason={reason} count={count} total_s={total_s}"
    if not LINE_RE.fullmatch(text):
        raise ValueError("not a template line")
    return text


def parse_line(text: str) -> Optional[Dict[str, object]]:
    m = LINE_RE.search(text)
    if not m:
        return None
    return {"mode": m.group(1), "state": m.group(2), "reason": m.group(3), "count": int(m.group(4)),
            "total_s": int(m.group(5))}


def summary(mode: str, state: str, reason: str, count: int, total_s: int) -> str:
    line(mode, state, reason, count, total_s)        # validates every field
    return SUMMARY_TEMPLATE.format(mode=mode, state=state, reason=reason, count=count, total_s=total_s)


# --- the report steps -------------------------------------------------------

def _int(text: str) -> Optional[int]:
    return int(text) if re.fullmatch(r"\d{1,6}", text or "") else None


def report(env: Mapping[str, str]) -> int:
    mode, state, reason = env.get("MODE", ""), env.get("STATE", ""), env.get("REASON", "")
    count, total = _int(env.get("COUNT", "")), _int(env.get("TOTAL_S", ""))
    try:
        if count is None or total is None:
            raise ValueError
        text = summary(mode, state, reason, count, total)
    except ValueError:
        # The fuzz step left no complete result: the infrastructure step
        # reports that; nothing here may echo what it did leave.
        print("nightly: no result from the fuzz step")
        return 0
    path = env.get("GITHUB_STEP_SUMMARY", "")
    if path:
        with open(path, "a", encoding="utf-8") as f:
            f.write(text)
    print(line(mode, state, reason, count, total))
    if count > 0:
        print(f"::error::nightly fuzz: {count} target(s) ended with a finding (details stay on the runner)")
        return 1
    if reason == "missed":
        print("::error::nightly fuzz: this night was not fuzzed (no run got to fuzz in its window)")
        return 1
    if reason == "unclean":
        print("::error::nightly fuzz: this night's run did not end clean (see that run)")
        return 1
    if state == "not-counted":
        print("::error::nightly fuzz: the night ran out of time before every target was fuzzed")
        return 1
    return 0


def infra(env: Mapping[str, str]) -> int:
    if env.get("FUZZ_OUTCOME", "") != "success" or env.get("INFRA", "") != "false":
        print("::error::nightly fuzz: infrastructure failure (details stay on the runner)")
        return 1
    print("nightly: no infrastructure failure")
    return 0


def main(argv: List[str], env: Mapping[str, str]) -> int:
    if argv == ["report"]:
        return report(env)
    if argv == ["infra"]:
        return infra(env)
    print("usage: nightly_count.py report|infra", file=sys.stderr)
    return 2


if __name__ == "__main__":
    try:
        rc = main(sys.argv[1:], os.environ)
    except BaseException:       # never a traceback in the public log
        print("nightly: internal error in the report step")
        rc = 1
    sys.exit(rc)
