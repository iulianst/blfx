#!/usr/bin/env python3
"""Run the real `pr-body` step of .github/workflows/pr-title.yml on a PR body
written to a file, the way the runner runs it, so a PR body is checked
before the PR is opened. Not a test module.

Usage: run_pr_body.py --head-ref <branch> [--labels JSON] <body file>
--labels is the PR's label names as a JSON array, as the workflow passes
them (default: no label).
Exit: the step's exit code (0 = well-formed), or 2 when the step cannot be
run here (no bash with a usable python3, unreadable file).
"""

import argparse
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import test_inline_steps as steps  # noqa: E402


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--head-ref", required=True)
    ap.add_argument("--labels", default="[]")
    ap.add_argument("body", type=Path)
    a = ap.parse_args(argv)
    if not steps.BASH_PY:
        print("run_pr_body: no bash with a usable python3 here; run it on Linux", file=sys.stderr)
        return 2
    try:
        text = a.body.read_bytes().decode("utf-8")
    except (OSError, UnicodeDecodeError) as e:
        print(f"run_pr_body: cannot read {a.body}: {e}", file=sys.stderr)
        return 2
    r = steps.run_step(steps.step("pr-title.yml", "pr-title", "pr-body"),
                       {"PR_BODY": text, "HEAD_REF": a.head_ref, "PR_LABELS": a.labels})
    sys.stdout.write(r.stdout)
    sys.stderr.write(r.stderr)
    return r.rc


if __name__ == "__main__":
    sys.exit(main())
