#!/usr/bin/env python3
"""Prove that the differential test against the licensed library cannot be
configured in CI (stdlib only).

That test loads the licensed vendor library and is local only. blfx's
CMakeLists.txt refuses to configure it whenever CI or GITHUB_ACTIONS is set.
This script runs two configures of the given preset into fresh temporary
directories, both with CI=true in the environment:

- a control, with the arguments given and nothing else, which must
  succeed (so the second one cannot fail for an unrelated reason);
- the same with the test switched on, which must fail, and its output
  must hold the CI refusal's own wording.

No library path is ever passed: only the switch. The switch's name lives
here, never in a workflow file.

Usage: check_oracle_refused.py --preset <configure preset> [--control-arg=ARG]... [-- ARG...]
The arguments after `--` go to both configures (CI passes manifest mode and
the leg's vcpkg_installed there); --control-arg goes to the control only
(for showing the control can fail). Exit 0 when the control passes and
the switched-on configure is refused in CI, 1 otherwise, 2 on usage.
"""

from __future__ import annotations

import argparse
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path
from typing import Callable, Dict, List, Optional

REPO = Path(__file__).resolve().parents[1]
SWITCH = "-DBLFX_ORACLE_TESTS=ON"
REFUSAL = "BLFX_ORACLE_TESTS=ON is refused in CI"


def configure_cmd(preset: str, build: Path, args: List[str]) -> List[str]:
    return ["cmake", "--preset", preset, "-B", str(build), *args]


def ci_env(environ: Optional[Dict[str, str]] = None) -> Dict[str, str]:
    env = dict(os.environ if environ is None else environ)
    env["CI"] = "true"
    return env


def check(preset: str, common: List[str], control_extra: List[str],
          run: Callable[..., subprocess.CompletedProcess] = subprocess.run) -> List[str]:
    """Problems found (empty: the refusal holds)."""
    tmp = Path(tempfile.mkdtemp(prefix="blfx-oracle-refused-"))
    problems: List[str] = []
    try:
        env = ci_env()
        ctrl = run(configure_cmd(preset, tmp / "control", [*common, *control_extra]), cwd=REPO, env=env,
                   stdin=subprocess.DEVNULL, capture_output=True, text=True)
        print(f"control configure: exit {ctrl.returncode}")
        if ctrl.returncode != 0:
            problems.append(f"the control configure failed (exit {ctrl.returncode}); the refusal proves nothing")
            sys.stdout.write((ctrl.stdout or "")[-4000:] + (ctrl.stderr or "")[-4000:])
            return problems
        on = run(configure_cmd(preset, tmp / "on", [*common, SWITCH]), cwd=REPO, env=env,
                 stdin=subprocess.DEVNULL, capture_output=True, text=True)
        out = (on.stdout or "") + (on.stderr or "")
        print(f"configure with the differential test on: exit {on.returncode}")
        if on.returncode == 0:
            problems.append("the differential test configured in CI; it must be refused")
        elif REFUSAL not in out:
            problems.append("the configure failed, but not with the CI refusal")
            sys.stdout.write(out[-4000:])
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    return problems


def main(argv: Optional[List[str]] = None) -> int:
    args = sys.argv[1:] if argv is None else argv
    common: List[str] = []
    if "--" in args:
        i = args.index("--")
        args, common = args[:i], args[i + 1:]
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--preset", required=True)
    ap.add_argument("--control-arg", action="append", default=[])
    try:
        a = ap.parse_args(args)
    except SystemExit as e:
        return 2 if e.code else 0
    if any("BLFX_ORACLE" in x.upper() for x in [*common, *a.control_arg]):
        print("check_oracle_refused: the switch is added by this script only", file=sys.stderr)
        return 2
    problems = check(a.preset, common, a.control_arg)
    for p in problems:
        print(f"::error::check_oracle_refused: {p}")
    if not problems:
        print("check_oracle_refused: the differential test is refused in CI")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
