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
    def test_summer(self):
        self.assertTrue(nw.in_window(utc(2026, 7, 14, 22, 17)))      # 01:17 EEST
        self.assertFalse(nw.in_window(utc(2026, 7, 14, 23, 17)))     # 02:17 EEST

    def test_winter(self):
        self.assertFalse(nw.in_window(utc(2026, 1, 14, 22, 17)))     # 00:17 EET
        self.assertTrue(nw.in_window(utc(2026, 1, 14, 23, 17)))      # 01:17 EET

    def test_edges(self):
        self.assertTrue(nw.in_window(utc(2026, 1, 14, 23, 0)))       # 01:00 local
        self.assertFalse(nw.in_window(utc(2026, 1, 14, 22, 59, 59)))
        self.assertFalse(nw.in_window(utc(2026, 1, 15, 0, 0)))       # 02:00 local
        self.assertTrue(nw.in_window(utc(2026, 1, 14, 23, 59, 59)))

    def test_delayed_winter_run_inside_the_window_runs(self):
        # The 22:17 UTC run started late, at 01:05 local: it runs (the guard
        # then stops the 23:17 run of the same date; see test_nightly_fuzz).
        start = utc(2026, 1, 14, 23, 5)
        self.assertTrue(nw.in_window(start))
        self.assertEqual(nw.night_date(start), nw.night_date(utc(2026, 1, 14, 23, 17)))

    def test_start_delayed_past_two_skips(self):
        self.assertFalse(nw.in_window(utc(2026, 7, 14, 23, 1)))      # 02:01 EEST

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
        # Sunday 2026-03-29: 03:00 EET becomes 04:00 EEST. 22:17 UTC on the
        # 28th is 00:17 local (skips), 23:17 UTC is 01:17 EET (runs); the
        # deadline is 05:00 EEST = 02:00 UTC; the night is 3 h of real time.
        self.assertFalse(nw.in_window(utc(2026, 3, 28, 22, 17)))
        start = utc(2026, 3, 28, 23, 17)
        self.assertTrue(nw.in_window(start))
        self.assertEqual(nw.night_date(start), date(2026, 3, 29))
        end = nw.deadline(start)
        self.assertEqual(end, utc(2026, 3, 29, 2, 0))
        self.assertEqual(end - utc(2026, 3, 28, 23, 0), timedelta(hours=3))

    def test_october_transition_night(self):
        # Sunday 2026-10-25: 04:00 EEST becomes 03:00 EET. 22:17 UTC on the
        # 24th is 01:17 EEST (runs), 23:17 UTC is 02:17 EEST (skips); the
        # deadline is 05:00 EET = 03:00 UTC; the night is 5 h of real time.
        start = utc(2026, 10, 24, 22, 17)
        self.assertTrue(nw.in_window(start))
        self.assertFalse(nw.in_window(utc(2026, 10, 24, 23, 17)))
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
