"""Tests for ci/check_oracle_refused.py with the configures mocked: the
control must pass, the switched-on configure must fail with the CI refusal,
both run with CI=true; any other outcome fails the check. The real
configures run in the linux-gcc-debug build leg."""

import os
import subprocess
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import check_oracle_refused as cor  # noqa: E402

REFUSED = "CMake Error: blfx: BLFX_ORACLE_TESTS=ON is refused in CI (CI or GITHUB_ACTIONS is set): ..."


def fake(control_rc=0, on_rc=1, on_text=REFUSED):
    calls = []

    def run(cmd, cwd=None, env=None, stdin=None, capture_output=None, text=None):
        calls.append((cmd, env))
        if cor.SWITCH in cmd:
            return subprocess.CompletedProcess(cmd, on_rc, "", on_text)
        return subprocess.CompletedProcess(cmd, control_rc, "", "")
    return run, calls


class Check(unittest.TestCase):
    def test_refused_passes(self):
        run, calls = fake()
        self.assertEqual(cor.check("linux-gcc-debug", ["-DX=1"], [], run), [])
        self.assertEqual(len(calls), 2)
        (ctrl, env1), (on, env2) = calls
        self.assertEqual(ctrl[:3], ["cmake", "--preset", "linux-gcc-debug"])
        self.assertNotIn(cor.SWITCH, ctrl)
        self.assertEqual(on[-1], cor.SWITCH)
        self.assertIn("-DX=1", ctrl)
        self.assertIn("-DX=1", on)
        self.assertEqual(env1["CI"], "true")
        self.assertEqual(env2["CI"], "true")
        self.assertNotEqual(ctrl[ctrl.index("-B") + 1], on[on.index("-B") + 1])

    def test_configured_in_ci_fails(self):
        run, _ = fake(on_rc=0)
        self.assertEqual(len(cor.check("p", [], [], run)), 1)

    def test_other_failure_fails(self):
        run, _ = fake(on_text="CMake Error: Could not find ZLIB")
        self.assertIn("not with the CI refusal", cor.check("p", [], [], run)[0])

    def test_broken_control_fails(self):
        run, calls = fake(control_rc=1)
        self.assertIn("control configure failed", cor.check("p", [], [], run)[0])
        self.assertEqual(len(calls), 1)

    def test_control_arg_reaches_the_control_only(self):
        run, calls = fake()
        cor.check("p", [], ["-DCMAKE_CXX_COMPILER=/nonexistent/c++"], run)
        self.assertIn("-DCMAKE_CXX_COMPILER=/nonexistent/c++", calls[0][0])
        self.assertNotIn("-DCMAKE_CXX_COMPILER=/nonexistent/c++", calls[1][0])

    def test_env_keeps_the_rest(self):
        env = cor.ci_env({"PATH": "/bin", "CI": "false"})
        self.assertEqual(env, {"PATH": "/bin", "CI": "true"})

    def test_usage(self):
        self.assertEqual(cor.main([]), 2)
        self.assertEqual(cor.main(["--preset", "p", "--", "-DBLFX_ORACLE_TESTS=ON"]), 2)
        self.assertEqual(cor.main(["--preset", "p", "--control-arg", "-DBLFX_ORACLE_LIBRARY=x"]), 2)


if __name__ == "__main__":
    unittest.main()
