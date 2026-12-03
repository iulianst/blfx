"""Tests for ci/env_tripwire.py: each name refuses the job and is named,
its value never appears in the output, an empty value passes. Runs the
script as the workflow does (`-I`, from an unrelated working directory)."""

import os
import subprocess
import sys
import tempfile
import unittest
import uuid
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import env_tripwire  # noqa: E402

SCRIPT = Path(__file__).resolve().parents[1] / "env_tripwire.py"
NAMES = ("FRAMESIFT_BINLOG_DIR", "BLFX_ORACLE_LIBRARY", "BLFX_REALFILE_DIR", "VCPKG_ROOT")


class EnvTripwire(unittest.TestCase):
    def setUp(self):
        self.cwd = tempfile.mkdtemp(prefix="tripwire-")
        self.addCleanup(os.rmdir, self.cwd)

    def run_script(self, extra):
        # The developer's own environment may set some of these (VCPKG_ROOT
        # on a dev machine): scrub all of them, then add the case's values.
        env = {k: v for k, v in os.environ.items() if k.upper() not in NAMES}
        env.update(extra)
        return subprocess.run([sys.executable, "-I", str(SCRIPT)], cwd=self.cwd, env=env,
                              capture_output=True, text=True, stdin=subprocess.DEVNULL)

    def test_the_script_checks_exactly_these_names(self):
        self.assertEqual(tuple(env_tripwire.NAMES), NAMES)

    def test_none_set_passes(self):
        p = self.run_script({})
        self.assertEqual(p.returncode, 0, p.stdout + p.stderr)

    def test_each_name_refused_and_named_without_its_value(self):
        for name in NAMES:
            with self.subTest(name=name):
                planted = f"PLANTED-{uuid.uuid4()}"
                p = self.run_script({name: planted})
                self.assertEqual(p.returncode, 1, p.stdout + p.stderr)
                self.assertIn(f"::error::{name} is set", p.stdout)
                self.assertNotIn(planted, p.stdout)
                self.assertNotIn(planted, p.stderr)
                self.assertNotIn(planted[len("PLANTED-"):], p.stdout + p.stderr)

    def test_all_names_reported(self):
        p = self.run_script({n: "x" for n in NAMES})
        self.assertEqual(p.returncode, 1)
        for name in NAMES:
            self.assertIn(f"::error::{name} is set", p.stdout)

    def test_empty_value_passes(self):
        for name in NAMES:
            with self.subTest(name=name):
                p = self.run_script({name: ""})
                self.assertEqual(p.returncode, 0, p.stdout + p.stderr)


if __name__ == "__main__":
    unittest.main()
