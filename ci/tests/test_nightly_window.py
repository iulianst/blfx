"""Tests for ci/nightly_window.py: the window in local time across summer,
winter and both transition nights, the 05:00 deadline, the per-target time
and the date guard."""

import sys
import tempfile
import unittest
from datetime import date, datetime, timedelta, timezone
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import nightly_window as nw  # noqa: E402

try:
    nw.zone()
    HAVE_ZONE = True
except Exception:  # no IANA database here (Windows without tzdata)
    HAVE_ZONE = False


def utc(*a):
    return datetime(*a, tzinfo=timezone.utc)


@unittest.skipUnless(HAVE_ZONE, "no IANA time zone database here (zoneinfo cannot load Europe/Bucharest)")
class Window(unittest.TestCase):
    def test_edges(self):
        self.assertTrue(nw.in_window(utc(2026, 1, 14, 22, 0)))       # 00:00 EET
        self.assertFalse(nw.in_window(utc(2026, 1, 14, 21, 59, 59)))
        self.assertTrue(nw.in_window(utc(2026, 1, 15, 0, 59, 59)))
        self.assertFalse(nw.in_window(utc(2026, 1, 15, 1, 0)))       # 03:00 EET
        self.assertTrue(nw.in_window(utc(2026, 7, 14, 21, 0)))       # 00:00 EEST
        self.assertFalse(nw.in_window(utc(2026, 7, 15, 0, 0)))       # 03:00 EEST

    def test_any_steady_delay_puts_a_start_in_the_window(self):
        # GitHub starts scheduled runs hours late. The workflow's cron fires
        # at minute 17 of every second UTC hour: whatever the delay, one of
        # a day's runs starts in the window, and every night has one.
        for first in (utc(2026, 1, 14), utc(2026, 7, 14), utc(2026, 3, 28), utc(2026, 10, 24)):
            for delay in range(0, 24 * 60, 7):
                starts = [first + timedelta(hours=h, minutes=17 + delay) for h in range(-24, 48, 2)]
                night = nw.night_date(first + timedelta(days=1, minutes=1))
                inside = [s for s in starts if nw.in_window(s) and nw.night_date(s) == night]
                self.assertTrue(inside, (first, delay))

    def test_the_latest_start_leaves_every_target_its_minimum(self):
        # 11 targets, 20 min of building after a start at 02:59 local.
        start = utc(2026, 1, 15, 0, 59)
        got = nw.target_seconds(start + timedelta(minutes=20), nw.deadline(start), 11)
        self.assertIsNotNone(got)
        self.assertGreaterEqual(got, nw.MINIMUM_S)

    def test_both_runs_of_a_night_share_its_date(self):
        for a, b in ((utc(2026, 7, 14, 22, 17), utc(2026, 7, 14, 23, 17)),
                     (utc(2026, 1, 14, 22, 17), utc(2026, 1, 14, 23, 17))):
            self.assertEqual(nw.night_date(a), nw.night_date(b))
        self.assertEqual(nw.night_date(utc(2026, 7, 14, 22, 17)), date(2026, 7, 15))

    def test_naive_time_refused(self):
        with self.assertRaises(ValueError):
            nw.in_window(datetime(2026, 1, 1, 23, 17))


@unittest.skipUnless(HAVE_ZONE, "no IANA time zone database here (zoneinfo cannot load Europe/Bucharest)")
class Deadline(unittest.TestCase):
    def test_ordinary_nights(self):
        self.assertEqual(nw.deadline(utc(2026, 7, 14, 22, 17)), utc(2026, 7, 15, 2, 0))   # 05:00 EEST
        self.assertEqual(nw.deadline(utc(2026, 1, 14, 23, 17)), utc(2026, 1, 15, 3, 0))   # 05:00 EET

    def test_march_transition_night(self):
        # Sunday 2026-03-29: 03:00 EET becomes 04:00 EEST; the deadline is
        # 05:00 EEST = 02:00 UTC, 3 h of real time after 01:00 EET.
        start = utc(2026, 3, 28, 23, 17)
        self.assertTrue(nw.in_window(start))
        self.assertEqual(nw.night_date(start), date(2026, 3, 29))
        end = nw.deadline(start)
        self.assertEqual(end, utc(2026, 3, 29, 2, 0))
        self.assertEqual(end - utc(2026, 3, 28, 23, 0), timedelta(hours=3))

    def test_october_transition_night(self):
        # Sunday 2026-10-25: 04:00 EEST becomes 03:00 EET; the deadline is
        # 05:00 EET = 03:00 UTC, 5 h of real time after 01:00 EEST.
        start = utc(2026, 10, 24, 22, 17)
        self.assertTrue(nw.in_window(start))
        self.assertFalse(nw.in_window(utc(2026, 10, 25, 1, 17)))      # 03:17 EET
        end = nw.deadline(start)
        self.assertEqual(end, utc(2026, 10, 25, 3, 0))
        self.assertEqual(end - utc(2026, 10, 24, 22, 0), timedelta(hours=5))


class TargetSeconds(unittest.TestCase):
    END = utc(2026, 1, 15, 3, 0)

    def test_nominal_when_the_night_is_long(self):
        self.assertEqual(nw.target_seconds(utc(2026, 1, 14, 23, 40), self.END, 11), 15 * 60)

    def test_share_of_what_is_left(self):
        # 70 min left, 10 min margin: 60 min over 4 targets = 15 min each.
        self.assertEqual(nw.target_seconds(self.END - timedelta(minutes=70), self.END, 4), 15 * 60)

    def test_trimmed_minimum(self):
        # 35 min left: 25 over 5 targets is exactly the 5-minute minimum.
        self.assertEqual(nw.target_seconds(self.END - timedelta(minutes=35), self.END, 5), 5 * 60)
        self.assertIsNone(nw.target_seconds(self.END - timedelta(minutes=35), self.END, 6))
        self.assertIsNone(nw.target_seconds(self.END - timedelta(minutes=5), self.END, 1))
        self.assertIsNone(nw.target_seconds(self.END + timedelta(minutes=5), self.END, 1))

    def test_no_target_left(self):
        with self.assertRaises(ValueError):
            nw.target_seconds(self.END, self.END, 0)


class Guard(unittest.TestCase):
    def test_exclusive(self):
        with tempfile.TemporaryDirectory() as d:
            root, day = Path(d), date(2026, 1, 15)
            self.assertFalse(nw.guard_exists(root, day))
            self.assertTrue(nw.write_guard(root, day))
            self.assertTrue(nw.guard_exists(root, day))
            self.assertFalse(nw.write_guard(root, day))
            self.assertFalse(nw.guard_exists(root, date(2026, 1, 16)))
            self.assertEqual(nw.guard_path(root, day).name, "night-2026-01-15")


if __name__ == "__main__":
    unittest.main()
