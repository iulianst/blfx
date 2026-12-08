#!/usr/bin/env python3
"""Hold release pull requests while the repository has a release-hold label
(stdlib plus the `gh` CLI, fails closed).

ci-ok runs this as its last step. On a run whose head branch, or whose ref
name, is release-please's, the step fails while a label named
`release-hold` (any letter case: GitHub label names are unique case-folded)
exists on the repository. Deleting the label and re-running CI lets the
release pull request pass. Every other run passes without calling the API.

release-please's branch: release.yml runs release-please-action on main
with release-please-config.json, whose one package (".") is named blfx, so
its pull requests come from `release-please--branches--main--components--blfx`.
Every branch release-please creates starts with `release-please--`, and the
hold matches that prefix (as pr-title.yml's bot rule does), so a change of
target branch or component still holds. A workflow_dispatch run of CI on
that branch has no head ref but carries the branch as its ref name; both
are checked. A merge_group run carries neither (its ref is
gh-readonly-queue/...) and passes: no merge queue is configured, and a
release pull request's own runs are held before it could be queued.

The labels are read with one `gh api --paginate --slurp` call on
`GET /repos/{repo}/labels` (every page, as a JSON list of pages) with the
job's token (`issues: read`), under one deadline of TIMEOUT_S seconds for
the whole call. The list endpoint is used, not `GET .../labels/{name}`:
that one answers 404 both for a missing label and for a missing or
unreadable repository, so its 404 cannot safely mean "not held". The hold
passes only when gh exits 0 and its output is a non-empty list of pages,
each a list of labels with a string name, none of them the label. Anything
else on a release run (no token, a bad repository name, a failed or
timed-out call, any other output) fails the step.

Environment: HEAD_REF (github.head_ref), REF_NAME (github.ref_name),
REPOSITORY (github.repository), GH_TOKEN (the job's token, read by gh).
HEAD_REF and REF_NAME must both be present, even empty: a missing one
(a renamed env key) fails the step whatever the branch.
Exit 0 pass, 1 held or not checkable.
"""

from __future__ import annotations

import json
import os
import re
import subprocess
import sys
from typing import Callable, List, Mapping, Optional, Tuple

LABEL = "release-hold"
RELEASE_PREFIX = "release-please--"
# gh by absolute path (the CI runners have it there): PATH plays no part.
GH = "/usr/bin/gh"
# One deadline for all API work, well below ci-ok's 10-minute job timeout.
TIMEOUT_S = 300
REPO_RE = re.compile(r"[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+")

# (exit code, stdout bytes) of one `gh api --paginate --slurp <path>` call.
Fetch = Callable[[str], Tuple[int, bytes]]


def is_release_branch(name: str) -> bool:
    return name.startswith(RELEASE_PREFIX)


def gh_fetch(path: str) -> Tuple[int, bytes]:
    try:
        p = subprocess.run([GH, "api", "--paginate", "--slurp", "-H", "Accept: application/vnd.github+json",
                            path],
                           capture_output=True, stdin=subprocess.DEVNULL, timeout=TIMEOUT_S)
    except (OSError, subprocess.TimeoutExpired) as e:
        print(f"gh api {path}: {type(e).__name__}")
        return 1, b""
    if p.returncode != 0:
        # gh prints the HTTP status on stderr; it never holds the token.
        sys.stdout.write(p.stderr.decode("utf-8", "replace")[-2000:])
    return p.returncode, p.stdout


def label_present(repo: str, fetch: Fetch) -> Tuple[Optional[bool], str]:
    """(True, '') when the label exists, (False, '') when every page was read
    without it, (None, why) when the labels could not be read."""
    path = f"repos/{repo}/labels?per_page=100"
    rc, out = fetch(path)
    if rc != 0:
        return None, f"gh api {path} failed (exit {rc})"
    try:
        pages = json.loads(out.decode("utf-8"))
    except (UnicodeDecodeError, ValueError):
        return None, f"gh api {path} did not return JSON"
    if not isinstance(pages, list) or not pages or not all(
            isinstance(page, list) and all(isinstance(x, dict) and isinstance(x.get("name"), str) for x in page)
            for page in pages):
        return None, f"gh api {path} did not return a list of label pages"
    if any(x["name"].casefold() == LABEL.casefold() for page in pages for x in page):
        return True, ""
    return False, ""


def main(env: Mapping[str, str], fetch: Fetch = gh_fetch) -> int:
    # The workflow always sets both (empty when the event has none): a
    # missing one means the step's env was renamed, and the branch is unknown.
    if "HEAD_REF" not in env or "REF_NAME" not in env:
        print("::error::release hold: HEAD_REF and REF_NAME must both be set (empty is allowed)")
        return 1
    names: List[str] = [env["HEAD_REF"], env["REF_NAME"]]
    hits = [n for n in names if is_release_branch(n)]
    if not hits:
        print("not a release-please branch: no release hold applies")
        return 0
    print(f"release-please branch {hits[0]}: checking the repository for a '{LABEL}' label")
    repo = env.get("REPOSITORY", "")
    if not REPO_RE.fullmatch(repo) or any(part in (".", "..") for part in repo.split("/")):
        print("::error::release hold: the repository name is missing or malformed")
        return 1
    if not env.get("GH_TOKEN", ""):
        print("::error::release hold: no token to read the repository's labels")
        return 1
    present, why = label_present(repo, fetch)
    if present is None:
        print(f"::error::release hold: the labels could not be read ({why}); failing closed")
        return 1
    if present:
        print(f"::error::release hold: the repository has a '{LABEL}' label; this release pull request "
              "waits until it is deleted (then re-run CI)")
        return 1
    print(f"no '{LABEL}' label: the release pull request may merge")
    return 0


if __name__ == "__main__":
    sys.exit(main(os.environ))
