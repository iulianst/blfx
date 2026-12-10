#!/usr/bin/env python3
"""The filesystem sandbox the documentation tools run in (stdlib only).

doxygen reads any absolute path a comment names (@include, @verbinclude,
@snippet, ...), whatever its configuration says, and publishes what it
reads. So the boundary is what the process can see, not what the inputs
say. Each tool runs in new user, mount, network and pid namespaces, made by
util-linux `unshare` as an unprivileged user (no root, no setuid helper),
with a root that holds only:

  /usr            the host's, read-only (bin, lib, lib64, sbin are the
                  usr-merged symlinks into it)
  /opt/blfx-docs  the pinned tools, read-only
  ro=<path>       each input (the staged tree, the scripts), read-only
  rw=<path>       the one output directory, writable
  tmp=<path>      a private tmpfs at that path (a tool's own cache)
  /tmp            a private tmpfs
  /dev            null, zero and urandom only

Every mount below a bound path on the host (WSL puts a 9p mount of the
Windows driver store under /usr) is covered by an empty read-only tmpfs,
and before the tool starts mountinfo is read again: a mount at or below the
sandbox root that the script did not make itself fails the run. Bound paths
and the root hold no space, tab, newline or backslash. Every writable mount
is noexec, nosuid and nodev; the sandbox's user
namespace allows no nested one; the tool runs as a child of the PID 1 shell,
so a signal that ends it is a failure.

No /etc, /home, /root or /proc (a fresh proc is mounted only to unmount the
old root, then unmounted), no network. The old root is detached with
pivot_root, and the tool runs with no capabilities and no_new_privs, so it
cannot undo any of this. Paths inside keep their host names.

Usage from Python: subprocess.run(command(...)). As a probe:
  docs_sandbox.py probe   (exit 0 when a sandboxed /usr/bin/true runs)
"""

from __future__ import annotations

import os
import shutil
import subprocess
import sys
import tempfile
from typing import Dict, List, Sequence

UNSHARE = "/usr/bin/unshare"
TOOLS = "/opt/blfx-docs"

# Run by /bin/sh inside the new namespaces, as root of the user namespace.
# Arguments: <empty root dir> <cwd> <spec>... -- <NAME=value>... <argv>...
SCRIPT = r'''set -eu
PATH=/usr/sbin:/usr/bin; export PATH
root=$1; cwd=$2; shift 2
# Bookkeeping for the mount check below, in files under $st: no pipelines,
# every step's status is checked (dash has no pipefail).
# note <point>: the ID of the mount now on top at <point> (one the script
# just made) goes to $st/made.
note() {
  awk -v p="$1" '$5 == p { n++; id[n] = $1; par[n] = $2 }
    END { for (i = 1; i <= n; i++) hid[par[i]] = 1
          for (i = 1; i <= n; i++) if (!(id[i] in hid)) { k++; t = id[i] }
          if (k != 1) exit 1; print t }' /proc/self/mountinfo >> "$st/made" || exit 68
}
# foreign <dir>: the IDs of the host's mounts an --rbind brought in below
# <dir> go to $st/foreign; none of them may stay visible.
foreign() {
  awk -v p="$1/" 'index($5, p) == 1 { print $1 }' /proc/self/mountinfo >> "$st/foreign" || exit 69
}
# cover <dir>: an --rbind brings the source's submounts along (a plain bind
# is refused in a user namespace when submounts exist); hide each one under
# an empty read-only tmpfs, deepest first. A mount point mountinfo escapes
# (a space, a backslash) fails the run.
cover() {
  foreign "$1"
  awk -v p="$1/" 'index($5, p) == 1 { print length($5), $5 }' /proc/self/mountinfo > "$st/below" || exit 66
  sort -rn "$st/below" > "$st/sorted" || exit 67
  while read -r _ point; do
    case $point in *\\*) exit 65 ;; esac
    if [ -d "$point" ]; then
      mount -t tmpfs -o ro,mode=0555,nosuid,nodev,noexec tmpfs "$point"
    else
      mount --bind /dev/null "$point"
    fi
    note "$point"
  done < "$st/sorted"
}
mount -t tmpfs -o mode=0755,nosuid,nodev,noexec tmpfs "$root"
st=$root/.state
mkdir "$st"
: > "$st/foreign"
note "$root"
mkdir -p "$root/usr" "$root/opt/blfx-docs" "$root/tmp" "$root/dev" "$root/proc" "$root/.old"
mount --rbind -o ro=recursive /usr "$root/usr"
note "$root/usr"
cover "$root/usr"
mount --rbind -o ro=recursive /opt/blfx-docs "$root/opt/blfx-docs"
note "$root/opt/blfx-docs"
cover "$root/opt/blfx-docs"
ln -s usr/bin "$root/bin"; ln -s usr/lib "$root/lib"; ln -s usr/lib64 "$root/lib64"; ln -s usr/sbin "$root/sbin"
mount -t tmpfs -o mode=1777,nosuid,nodev,noexec tmpfs "$root/tmp"
note "$root/tmp"
for d in null zero urandom; do : > "$root/dev/$d"; mount --bind "/dev/$d" "$root/dev/$d"; note "$root/dev/$d"; done
while [ "$1" != "--" ]; do
  mode=${1%%=*}; path=${1#*=}; shift
  mkdir -p "$root$path"
  case $mode in
    ro) mount --rbind -o ro=recursive "$path" "$root$path"; note "$root$path"; cover "$root$path" ;;
    rw) mount --rbind -o noexec=recursive,nosuid=recursive,nodev=recursive "$path" "$root$path"
        note "$root$path"; cover "$root$path" ;;
    tmp) mount -t tmpfs -o mode=0700,nosuid,nodev,noexec tmpfs "$root$path"; note "$root$path" ;;
    *) exit 64 ;;
  esac
done
shift
# The check, independent of cover: mountinfo read again, mount points
# decoded (\040 \011 \012 \134). A line that does not parse fails the run,
# and so does any mount at or below the root that is visible (no mount on
# top of it at the same point) unless the script made it and it is not one
# the binds brought in from the host.
awk -v r="$root" -v made="$st/made" -v foreign="$st/foreign" '
  function load(f, a,   s, l) { while ((s = (getline l < f)) > 0) a[l] = 1; close(f); return s }
  BEGIN { if (load(made, ok) < 0 || load(foreign, out) < 0) { bad = 1; exit } }
  NF < 10 || $1 !~ /^[0-9]+$/ || $2 !~ /^[0-9]+$/ || $5 !~ /^\// { bad = 1; exit }
  { pt = $5; rest = pt; gsub(/\\(040|011|012|134)/, "", rest); if (rest ~ /\\/) { bad = 1; exit }
    gsub(/\\040/, " ", pt); gsub(/\\011/, "\t", pt); gsub(/\\012/, "\n", pt); gsub(/\\134/, "\\", pt)
    if (pt == r || index(pt, r "/") == 1) { n++; id[n] = $1; par[n] = $2; at[n] = pt } }
  END { if (bad) exit 70
        for (i = 1; i <= n; i++) hid[at[i] SUBSEP par[i]] = 1
        for (i = 1; i <= n; i++)
          if (!((at[i] SUBSEP id[i]) in hid) && (!(id[i] in ok) || (id[i] in out))) exit 70 }' /proc/self/mountinfo || exit 70
rm -rf "$st"
cd "$root"
pivot_root . .old
mount -t proc proc /proc
# No nested user namespace: it could mount its own proc or sysfs.
echo 0 > /proc/sys/user/max_user_namespaces
umount -l /.old
umount /proc
rmdir /.old
mount -o remount,ro /
# This shell stays PID 1 and the tool runs as its child, so a signal that
# ends the tool reads as 128+n, never as 0.
rc=0
/usr/bin/setpriv --no-new-privs --inh-caps=-all --bounding-set=-all /usr/bin/env -i -C "$cwd" "$@" || rc=$?
exit $rc
'''


class SandboxError(ValueError):
    pass


def _path(p: str) -> str:
    # mountinfo escapes space, tab, newline and backslash; the sandbox's
    # mount check compares plain paths, so none may appear. No symlink in
    # it either: a bind would follow it to wherever it points.
    if not os.path.isabs(p) or any(c in p for c in " \t\n\\\0") or p != os.path.normpath(p):
        raise SandboxError(f"not a plain absolute path (no space, tab, newline or backslash): {p!r}")
    if p != os.path.realpath(p):
        raise SandboxError(f"not a real path (a symlink in it): {p!r}")
    return p


def command(argv: Sequence[str], cwd: str, env: Dict[str, str], root_parent: str, ro: Sequence[str] = (),
            rw: Sequence[str] = (), tmp: Sequence[str] = (), unshare: str = UNSHARE) -> List[str]:
    """The argv that runs argv in the sandbox. Every path must exist on the
    host (a mount point inside a read-only input is not created). ro
    entries are mounted first, so an rw or tmp path may lie inside one."""
    _path(os.path.realpath(root_parent))
    root = _path(os.path.realpath(tempfile.mkdtemp(prefix=".sandbox-", dir=root_parent)))
    specs = [f"ro={_path(p)}" for p in ro] + [f"rw={_path(p)}" for p in rw] + [f"tmp={_path(p)}" for p in tmp]
    for p in list(ro) + list(rw):
        if root == p or root.startswith(p.rstrip("/") + "/"):
            # The sandbox's own mounts would come back in through the bind.
            raise SandboxError(f"the sandbox root {root} lies inside the bound path {p}")
    for name in env:
        if not name or "=" in name or not name.replace("_", "a").isalnum():
            raise SandboxError(f"bad environment name {name!r}")
    if not argv or not os.path.isabs(argv[0]):
        raise SandboxError("the program must be an absolute path")
    return [unshare, "--user", "--map-root-user", "--mount", "--net", "--pid", "--fork", "--kill-child", "--",
            "/bin/sh", "-c", SCRIPT, "sandbox", root, _path(cwd), *specs, "--",
            *[f"{k}={v}" for k, v in env.items()], *argv]


def run(argv: Sequence[str], cwd: str, env: Dict[str, str], ro: Sequence[str] = (), rw: Sequence[str] = (),
        tmp: Sequence[str] = (), unshare: str = UNSHARE, **kw) -> subprocess.CompletedProcess:
    """subprocess.run of argv in the sandbox, its root in a fresh temporary
    directory outside every bound path, removed afterwards."""
    parent = tempfile.mkdtemp(prefix="blfx-sandbox-")
    try:
        return subprocess.run(command(argv, cwd, env, parent, ro, rw, tmp, unshare), **kw)
    finally:
        shutil.rmtree(parent, ignore_errors=True)


def probe_command(root_parent: str, unshare: str = UNSHARE) -> List[str]:
    """A sandboxed /usr/bin/true: proves the namespaces, the mounts and
    pivot_root work on this machine."""
    return command(["/usr/bin/true"], "/", {}, root_parent, unshare=unshare)


def main(argv: Sequence[str]) -> int:
    if list(argv) != ["probe"]:
        print("usage: docs_sandbox.py probe", file=sys.stderr)
        return 2
    with tempfile.TemporaryDirectory() as d:
        return subprocess.run(probe_command(d), stdin=subprocess.DEVNULL, timeout=60).returncode


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
