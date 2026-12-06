#!/usr/bin/env python3
"""Provision vcpkg for a CI job at the commit pinned in vcpkg.json (stdlib).

The pin is the manifest's `builtin-baseline` (40 lowercase hex): one commit
pins both the port registry and the vcpkg checkout. The checkout lives in the
runner user's cache, outside the job workspace (actions/checkout cleans the
workspace on every run):

    <cache root>/blfx-vcpkg/<first 12 hex of the pin>
    <cache root>/blfx-vcpkg-bin          (binary cache directory)

cache root = BLFX_CI_CACHE if set, else $XDG_CACHE_HOME or $HOME/.cache
on Linux and %LOCALAPPDATA% on Windows; unset, empty or relative is an error.
In a CI job (GITHUB_ACTIONS=true) BLFX_CI_CACHE is required: several runner
registrations run as one OS user, each with its own cache root set in its
.env, and the shared per-user default would let two of them use one vcpkg
checkout at once. The directory names also carry the repository's name,
because another repository's runners run as the same OS user; this script
never removes anything outside its own <cache root>/blfx-vcpkg/.

Every run re-checks a cached checkout: it is the top of its own git
checkout, HEAD equals the pin, no tracked file is modified, and the vcpkg
executable exists. A checkout failing any check is renamed aside and
provisioned again. Provisioning clones into a temporary directory beside
the target, checks out the pin, bootstraps, re-checks, and only then
renames it into place, so a half-built tree never sits at the target.
No two jobs use one checkout at the same time: each blfx runner
registration has its own cache root (BLFX_CI_CACHE) and runs one job at a
time, and the other repository's registrations under the same OS user use
their own directory names (FrameSift's fs-vcpkg). The rename collision
handling and the re-check stay as a guard should that ever change. Old pin
directories are not pruned.

Outputs (stdout, and $GITHUB_OUTPUT when set): root, toolchain,
binary_cache, provisioned (true/false), and binary_sources, the value for
VCPKG_BINARY_SOURCES: the binary cache read-write only for a push to main
(GITHUB_EVENT_NAME push, GITHUB_REF refs/heads/main), read-only for every
other run, so a pull request never writes packages a later main build
would reuse.

Usage: ensure_vcpkg.py --manifest vcpkg.json [--repo-url URL]
"""

from __future__ import annotations

import argparse
import errno
import json
import os
import re
import secrets
import shutil
import stat
import subprocess
import sys
import time
from datetime import datetime, timezone
from pathlib import Path
from typing import Callable, Dict, Optional

VCPKG_REPO_URL = "https://github.com/microsoft/vcpkg"
PIN_RE = re.compile(r"^[0-9a-f]{40}$")
BASE_NAME = "blfx-vcpkg"
BIN_NAME = "blfx-vcpkg-bin"
TMP_MAX_AGE_S = 24 * 3600
IS_WINDOWS = os.name == "nt"

# Test seams: before_rename(tmp, root) just before the final rename,
# on_recheck(root) on the one re-check after a rename collision. Production
# leaves them None.
HOOKS: Dict[str, Optional[Callable[..., None]]] = {"before_rename": None, "on_recheck": None}


class ProvisionError(Exception):
    pass


def log(msg: str) -> None:
    print(f"ensure_vcpkg: {msg}", flush=True)


def _git_env() -> Dict[str, str]:
    """Environment for git without repository overrides a caller (a git
    hook, for example) may have set."""
    env = dict(os.environ)
    for k in ("GIT_DIR", "GIT_WORK_TREE", "GIT_INDEX_FILE", "GIT_OBJECT_DIRECTORY",
              "GIT_ALTERNATE_OBJECT_DIRECTORIES", "GIT_COMMON_DIR", "GIT_PREFIX",
              "GIT_NAMESPACE"):
        env.pop(k, None)
    return env


def _git(args, cwd: Optional[Path] = None, check: bool = True) -> subprocess.CompletedProcess:
    p = subprocess.run(["git", *args], cwd=cwd, env=_git_env(), stdin=subprocess.DEVNULL,
                       capture_output=True, text=True)
    if check and p.returncode != 0:
        raise ProvisionError(f"git {' '.join(args)} failed ({p.returncode}): {p.stderr.strip()}")
    return p


def force_rmtree(path: Path) -> None:
    """Remove a tree, clearing the read-only bit git sets on pack and index
    files (a plain rmtree raises PermissionError on Windows)."""
    def _retry(func, p, _exc):
        try:
            os.chmod(p, stat.S_IWRITE | stat.S_IREAD)
        except OSError:
            pass
        func(p)

    if not os.path.lexists(path):
        return
    if sys.version_info >= (3, 12):
        shutil.rmtree(path, onexc=_retry)
    else:
        shutil.rmtree(path, onerror=_retry)


def read_pin(manifest: Path) -> str:
    try:
        data = json.loads(manifest.read_text(encoding="utf-8"))
    except (OSError, ValueError) as e:
        raise ProvisionError(f"cannot read {manifest}: {e}")
    pin = data.get("builtin-baseline") if isinstance(data, dict) else None
    if not isinstance(pin, str) or not PIN_RE.match(pin):
        raise ProvisionError(f"{manifest}: builtin-baseline must be 40 lowercase hex digits, got {pin!r}")
    return pin


def cache_root() -> Path:
    if os.environ.get("GITHUB_ACTIONS") == "true" and not os.environ.get("BLFX_CI_CACHE"):
        raise ProvisionError("BLFX_CI_CACHE is unset or empty in a CI job: each runner registration "
                             "must set its own cache root in its .env")
    if "BLFX_CI_CACHE" in os.environ:
        name, value = "BLFX_CI_CACHE", os.environ["BLFX_CI_CACHE"]
    elif IS_WINDOWS:
        name, value = "LOCALAPPDATA", os.environ.get("LOCALAPPDATA", "")
    elif os.environ.get("XDG_CACHE_HOME"):
        name, value = "XDG_CACHE_HOME", os.environ["XDG_CACHE_HOME"]
    else:
        home = os.environ.get("HOME", "")
        name, value = "HOME", (home + "/.cache") if home else ""
    if not value:
        raise ProvisionError(f"no cache root: {name} is unset or empty")
    p = Path(value)
    if not p.is_absolute():
        raise ProvisionError(f"cache root from {name} is not absolute: {value!r}")
    return p


def binary_sources(bin_cache: Path, environ=None) -> str:
    """VCPKG_BINARY_SOURCES for this run: readwrite only for a push to main."""
    env = os.environ if environ is None else environ
    path = bin_cache.as_posix()
    # vcpkg splits the value at `;` and `,` and escapes with a backtick.
    if any(c in path for c in ",;`"):
        raise ProvisionError(f"binary cache path {path!r} holds a character vcpkg's syntax reserves")
    main_push = env.get("GITHUB_EVENT_NAME") == "push" and env.get("GITHUB_REF") == "refs/heads/main"
    return f"clear;files,{path},{'readwrite' if main_push else 'read'}"


def vcpkg_exe(root: Path) -> Path:
    return root / ("vcpkg.exe" if IS_WINDOWS else "vcpkg")


def reuse_ok(root: Path, pin: str) -> Optional[str]:
    """None when the checkout at root is usable, else why not."""
    if not root.is_dir():
        return "missing"
    # The checks below must answer for a checkout at root itself: inside
    # another git work tree (a cache root under a repository) a plain
    # directory would borrow that tree's HEAD and status.
    top = _git(["-C", str(root), "rev-parse", "--show-toplevel"], check=False)
    try:
        own = top.returncode == 0 and os.path.samefile(top.stdout.strip(), root)
    except OSError:
        own = False
    if not own:
        return "not the top of its own git checkout"
    head = _git(["-C", str(root), "rev-parse", "HEAD"], check=False)
    if head.returncode != 0:
        return "not a git checkout"
    if head.stdout.strip() != pin:
        return f"HEAD {head.stdout.strip()} is not the pin"
    st = _git(["-C", str(root), "status", "--porcelain", "--untracked-files=no"], check=False)
    if st.returncode != 0 or st.stdout.strip():
        return "tracked files modified"
    if not vcpkg_exe(root).is_file():
        return f"{vcpkg_exe(root).name} missing"
    return None


def _is_empty_dir(p: Path) -> bool:
    try:
        return p.is_dir() and not p.is_symlink() and not any(p.iterdir())
    except OSError:
        return False


def _stamp() -> str:
    return datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%S%fZ")


def cleanup_leftovers(base: Path) -> None:
    """Remove .stale-* trees and .tmp-* trees older than 24 h (a cancelled
    run); best effort."""
    now = time.time()
    for p in base.iterdir():
        try:
            if ".stale-" in p.name:
                force_rmtree(p)
            elif p.name.startswith(".tmp-") and now - p.stat().st_mtime > TMP_MAX_AGE_S:
                log(f"removing old temporary {p}")
                force_rmtree(p)
        except OSError as e:
            log(f"could not remove {p}: {e}")


def _is_collision(e: OSError) -> bool:
    if IS_WINDOWS:
        return isinstance(e, FileExistsError)
    return e.errno in (errno.ENOTEMPTY, errno.EEXIST)


def _rename_into_place(tmp: Path, root: Path) -> bool:
    """True when tmp became root; False on a collision with an existing,
    non-empty root. Other errors raise."""
    delays = [1, 2, 4, 8]
    while True:
        if _is_empty_dir(root):
            root.rmdir()   # Linux would silently replace it; Windows would collide
        try:
            os.rename(tmp, root)
            return True
        except OSError as e:
            if _is_collision(e):
                return False
            if IS_WINDOWS and isinstance(e, PermissionError) and delays:
                time.sleep(delays.pop(0))
                continue
            raise


def _bootstrap(tmp: Path) -> None:
    if IS_WINDOWS:
        cmd = ["cmd.exe", "/d", "/c", str(tmp / "bootstrap-vcpkg.bat"), "-disableMetrics"]
    else:
        cmd = ["sh", str(tmp / "bootstrap-vcpkg.sh"), "-disableMetrics"]
    p = subprocess.run(cmd, cwd=tmp, stdin=subprocess.DEVNULL)
    if p.returncode != 0:
        raise ProvisionError(f"vcpkg bootstrap failed ({p.returncode})")


def provision(base: Path, root: Path, pin: str, url: str) -> bool:
    """Clone, check out, bootstrap and rename into place. True when this run
    provisioned root; False when another job's tree won the rename and
    passed the re-check."""
    tmp = base / f".tmp-{os.getpid()}-{secrets.token_hex(4)}"
    try:
        log(f"provisioning vcpkg {pin} into {root}")
        _git(["clone", "--no-checkout", url, str(tmp)])
        _git(["-C", str(tmp), "checkout", "--detach", pin])
        _bootstrap(tmp)
        why = reuse_ok(tmp, pin)
        if why is not None:
            raise ProvisionError(f"fresh checkout failed its check: {why}")
        if HOOKS["before_rename"]:
            HOOKS["before_rename"](tmp, root)
        if _rename_into_place(tmp, root):
            return True
        log(f"{root} appeared while provisioning; re-checking it once")
        force_rmtree(tmp)
        if HOOKS["on_recheck"]:
            HOOKS["on_recheck"](root)
        why = reuse_ok(root, pin)
        if why is not None:
            raise ProvisionError(f"{root} exists but is not usable ({why})")
        return False
    except BaseException:
        try:
            force_rmtree(tmp)
        except OSError as e:
            log(f"could not remove {tmp}: {e}")
        raise


def ensure(manifest: Path, url: str) -> Dict[str, str]:
    pin = read_pin(manifest)
    croot = cache_root()
    base = croot / BASE_NAME
    bin_cache = croot / BIN_NAME
    sources = binary_sources(bin_cache)
    base.mkdir(parents=True, exist_ok=True)
    bin_cache.mkdir(parents=True, exist_ok=True)
    cleanup_leftovers(base)
    root = base / pin[:12]
    provisioned = False

    if _is_empty_dir(root):
        root.rmdir()
    if os.path.lexists(root):
        why = reuse_ok(root, pin)
        if why is None:
            log(f"reusing {root} at {pin}")
        else:
            aside = base / f"{root.name}.stale-{_stamp()}"
            log(f"{root} failed its check ({why}); moving it aside")
            try:
                os.rename(root, aside)
            except OSError as e:
                raise ProvisionError(f"cannot move {root} aside ({e}); not provisioning beside it")
            try:
                force_rmtree(aside)
            except OSError as e:
                log(f"could not remove {aside}: {e}")
    if not os.path.lexists(root):
        provisioned = provision(base, root, pin, url)

    return {
        "root": root.as_posix(),
        "toolchain": (root / "scripts" / "buildsystems" / "vcpkg.cmake").as_posix(),
        "binary_cache": bin_cache.as_posix(),
        "provisioned": "true" if provisioned else "false",
        "binary_sources": sources,
    }


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--manifest", required=True, type=Path)
    ap.add_argument("--repo-url", default=VCPKG_REPO_URL)
    args = ap.parse_args(argv)
    try:
        out = ensure(args.manifest, args.repo_url)
    except (ProvisionError, OSError) as e:
        # OSError: a cache directory that cannot be created, a rename that
        # still fails after its retries; reported like any other refusal,
        # on one line.
        print(f"ensure_vcpkg: error: {' '.join(str(e).split())}", file=sys.stderr)
        return 1
    lines = "".join(f"{k}={v}\n" for k, v in out.items())
    sys.stdout.write(lines)
    gh_out = os.environ.get("GITHUB_OUTPUT")
    if gh_out:
        with open(gh_out, "a", encoding="utf-8") as f:
            f.write(lines)
    return 0


if __name__ == "__main__":
    sys.exit(main())
