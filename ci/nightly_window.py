#!/usr/bin/env python3
"""The nightly fuzz run's clock: window, deadline, date guard and per-target
time (stdlib only).

DEVDESK, the machine the runners live on, keeps Europe/Bucharest time, and
the nightly window is set in that local time: a run that
starts in [00:00, 03:00) local fuzzes, until 05:00 local at the latest.
The start is the job's own clock, not the cron time: GitHub starts
scheduled runs hours late (3 to 18 h over December 2026, when a one-hour
window with two crons aimed at it was missed every night). So the workflow
is scheduled every second hour of the day: whatever the delay, one start
falls in the window. The first one fuzzes; the date guard below stops the
rest (a delay that jumps by hours between two starts can still miss it).
Any other start skips quietly only when its local date was fuzzed clean;
it is red when the night was missed, or when the night's run found
something or did not finish (unclean), so no later start hides that. The zone is
computed here from UTC with the IANA rules (zoneinfo), never taken from the
host.

The deadline is 05:00 local on the night's date. On the last Sunday of
March 03:00 becomes 04:00 (the night is 3 h of real time), on the last
Sunday of October 04:00 becomes 03:00 again (5 h).

The date guard: a file named for the local date, created (exclusively)
when a run starts fuzzing; a later run on the same date sees it and skips,
including a run after one that crashed once the file existed (that night
does not count). A proof-mode run never reads or writes it.

Per-target time: before each target, min(nominal, (deadline - now - margin)
/ targets left), in whole seconds; a target that would get less than the
trimmed minimum is not started.
"""

from __future__ import annotations

import os
from datetime import date, datetime, time, timedelta, timezone, tzinfo
from pathlib import Path
from typing import Optional

ZONE = "Europe/Bucharest"
WINDOW_START = time(0, 0)
WINDOW_END = time(3, 0)          # exclusive
DEADLINE = time(5, 0)
NOMINAL_S = 15 * 60              # 11 runs a night
MARGIN_S = 10 * 60
MINIMUM_S = 5 * 60
PROOF_S = 60


def zone() -> tzinfo:
    from zoneinfo import ZoneInfo
    return ZoneInfo(ZONE)


def local(now_utc: datetime, tz: Optional[tzinfo] = None) -> datetime:
    if now_utc.tzinfo is None:
        raise ValueError("a naive time is not a UTC time")
    return now_utc.astimezone(tz or zone())


def in_window(now_utc: datetime, tz: Optional[tzinfo] = None) -> bool:
    t = local(now_utc, tz).time()
    return WINDOW_START <= t < WINDOW_END


def night_date(now_utc: datetime, tz: Optional[tzinfo] = None) -> date:
    return local(now_utc, tz).date()


def deadline(now_utc: datetime, tz: Optional[tzinfo] = None) -> datetime:
    """05:00 local on the local date of `now_utc`, as an aware UTC time."""
    tz = tz or zone()
    d = local(now_utc, tz).date()
    return datetime.combine(d, DEADLINE, tzinfo=tz).astimezone(timezone.utc)


def target_seconds(now_utc: datetime, end_utc: datetime, targets_left: int,
                   nominal: int = NOMINAL_S, margin: int = MARGIN_S,
                   minimum: int = MINIMUM_S) -> Optional[int]:
    """The time the next target gets, or None when it would get less than
    `minimum` (it is then not started and the night does not count)."""
    if targets_left < 1:
        raise ValueError("no target left")
    left = (end_utc - now_utc).total_seconds() - margin
    share = int(left // targets_left) if left > 0 else 0
    got = min(nominal, share)
    return got if got >= minimum else None


# --- the date guard (night mode only) --------------------------------------

def guard_name(d: date) -> str:
    return f"night-{d.isoformat()}"


def guard_path(root: Path, d: date) -> Path:
    return root / "guards" / guard_name(d)


CLEAN_SUFFIX = ".clean"      # beside a guard: that run ended clean


def clean_path(root: Path, d: date) -> Path:
    p = guard_path(root, d)
    return p.with_name(p.name + CLEAN_SUFFIX)


def guard_exists(root: Path, d: date) -> bool:
    return guard_path(root, d).exists()


def write_guard(root: Path, d: date) -> bool:
    """Create the guard exclusively: True when this run created it, False
    when it already existed (another run of the same night got there)."""
    p = guard_path(root, d)
    p.parent.mkdir(parents=True, exist_ok=True)
    try:
        fd = os.open(p, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
    except FileExistsError:
        return False
    os.close(fd)
    return True
