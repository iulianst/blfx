#!/usr/bin/env python3
"""The documentation tools' pinned state, checked (stdlib only).

One implementation for both readers: check_tools.py's `docs` profile
(imported, as the runner user) and docs_tools_install.sh (run as a script,
as root, before and after it installs). So the lock grammar and the tree
rules cannot drift between the install and the check.

The doxygen tree /opt/blfx-docs/<dir>, against ci/docs-doxygen.lock: walked
without following symlinks; every regular file listed with its sha256 (the
wrapper `doxygen` included, whose sha256 must also be that of
ci/docs-doxygen-wrapper.sh), every symlink listed with its exact target,
relative and resolving inside the tree, every directory a parent of a
listed entry, nothing unlisted. Every entry, the tree's parent and its parent
are owned by root; every regular file and directory has no group or other
write bit and no setuid or setgid bit. Symlinks are exempt from the mode rule
only: Linux reports every symlink's own mode as 0777 and never uses it.

The venv /opt/blfx-docs/venv: walked the same way, the same owner and mode
rules; its only symlinks are the interpreter links venv makes (bin/python,
bin/python3 -> /usr/bin/python3, bin/python3.12, lib64); pyvenv.cfg exactly
as `python3 -m venv --without-pip` writes it there; every other file listed,
with a matching sha256 and size, by the RECORD of an installed package
(compiled .pyc files in __pycache__ excepted), so a dropped-in .pth or
sitecustomize.py, or an edited module, fails; the completion marker, written
last by the install, present with its fixed text and mode 0644. Then
`pip freeze --all` equal to ci/docs-requirements.txt, pip included.

Before dpkg-deb -x writes anything, the .debs' data archives are read with
tarfile: members are files, directories or symlinks only, named under `./`
with no `..` component, and no member lies under a path that any of the
archives makes a symlink (dpkg-deb -x would write through it).

Usage (the install script's modes, as root):
  docs_tools_check.py parse <lock> <requirements> <wrapper>
  docs_tools_check.py tree <base> <lock> <wrapper> [<tree dir>]
  docs_tools_check.py debs <data tar>...
  docs_tools_check.py venv <venv> <requirements> (--marker | --no-marker)
  docs_tools_check.py mark <venv>
Exit 0 when the check passes, 1 with one line per finding, 2 on a usage error.
"""

from __future__ import annotations

import base64
import csv
import hashlib
import io
import os
import re
import stat
import subprocess
import sys
import tarfile
from typing import Callable, Dict, List, NamedTuple, Optional, Sequence, Tuple

DOCS_BASE = "/opt/blfx-docs"
DOCS_PYTHON = (3, 12)         # the lock's compiled wheels are cp312 builds
DOCS_LOCK = "docs-doxygen.lock"
DOCS_WRAPPER = "docs-doxygen-wrapper.sh"
DOCS_REQUIREMENTS = "docs-requirements.txt"
VENV_MARKER = ".blfx-docs-complete"
VENV_MARKER_TEXT = b"blfx docs venv: installed and checked\n"
VENV_LINKS = {"bin/python": "python3", "bin/python3": "/usr/bin/python3", "bin/python3.12": "python3",
              "lib64": "lib"}
SITE = "lib/python3.12/site-packages"
# A child gets this environment and nothing else.
CLEAN_ENV = {"PATH": "/usr/bin:/bin", "LC_ALL": "C", "PIP_CONFIG_FILE": "/dev/null"}


def pyvenv_cfg(venv: str) -> bytes:
    """pyvenv.cfg as noble's python3.12 venv writes it (measured)."""
    return ("home = /usr/bin\ninclude-system-site-packages = false\nversion = 3.12.3\n"
            "executable = /usr/bin/python3.12\n"
            f"command = /usr/bin/python3 -m venv --without-pip {venv}\n").encode()


class LockError(Exception):
    pass


class DoxygenLock(NamedTuple):
    dir: str
    debs: Tuple[Tuple[str, int, str], ...]     # (pool path, size, sha256)
    files: Dict[str, str]                      # tree path -> sha256
    links: Dict[str, str]                      # tree path -> target


_SHA256 = re.compile(r"[0-9a-f]{64}")
_LOCK_DIR = re.compile(r"doxygen-[0-9][0-9A-Za-z.+~-]*")
_POOL = re.compile(r"pool/[a-z]+/[a-z0-9]+/[a-z0-9][a-z0-9+.-]*/[A-Za-z0-9][A-Za-z0-9+.~_-]*_amd64\.deb")
_SIZE = re.compile(r"[1-9][0-9]{0,9}")
_COMPONENT = r"[A-Za-z0-9_+~-][A-Za-z0-9._+~-]*|\.[A-Za-z0-9_+~-][A-Za-z0-9._+~-]*|\.\.[A-Za-z0-9._+~-]+"
_TREE_PATH = re.compile(rf"(?:{_COMPONENT})(?:/(?:{_COMPONENT}))*")
_LINK_TARGET = re.compile(r"[A-Za-z0-9._+~/-]+")
_NAME = r"[A-Za-z0-9](?:[A-Za-z0-9._-]*[A-Za-z0-9])?"
_REQUIREMENT = re.compile(rf"({_NAME})==([0-9][0-9A-Za-z.+!-]*) --hash=sha256:([0-9a-f]{{64}})")
_FREEZE = re.compile(rf"({_NAME})==(\S+)")


def _lines(data: bytes, what: str) -> List[Tuple[int, str]]:
    """The non-comment lines of a pinned input: printable ASCII and LF only,
    ending in LF, no empty line; a full line starting with `#` is a comment."""
    if b"\r" in data:
        raise LockError(f"{what} holds a carriage return")
    if any(b != 0x0A and not 0x20 <= b <= 0x7E for b in data):
        raise LockError(f"{what} holds a byte that is not printable ASCII")
    if not data.endswith(b"\n"):
        raise LockError(f"{what} does not end with a newline")
    out = []
    for n, line in enumerate(data.decode("ascii").split("\n")[:-1], 1):
        if line.startswith("#"):
            continue
        if not line:
            raise LockError(f"{what}:{n}: empty line")
        out.append((n, line))
    return out


def parse_doxygen_lock(data: bytes, what: str = DOCS_LOCK) -> DoxygenLock:
    """`dir <name>` once; `deb <pool path> <size> <sha256>` at least once;
    `file <path> <sha256>` and `link <path> <target>`, each path once, the
    wrapper `doxygen` among the files. Fields are separated by one space."""
    dirs: List[str] = []
    debs: List[Tuple[str, int, str]] = []
    files: Dict[str, str] = {}
    links: Dict[str, str] = {}
    for n, line in _lines(data, what):
        f = line.split(" ")
        where = f"{what}:{n}"
        if f[0] == "dir" and len(f) == 2 and _LOCK_DIR.fullmatch(f[1]):
            dirs.append(f[1])
        elif f[0] == "deb" and len(f) == 4 and _POOL.fullmatch(f[1]) and _SIZE.fullmatch(f[2]) \
                and _SHA256.fullmatch(f[3]):
            if any(d[0].rsplit("/", 1)[1] == f[1].rsplit("/", 1)[1] for d in debs):
                raise LockError(f"{where}: the same .deb twice")
            debs.append((f[1], int(f[2]), f[3]))
        elif f[0] in ("file", "link") and len(f) == 3 and _TREE_PATH.fullmatch(f[1]) and (
                _SHA256.fullmatch(f[2]) if f[0] == "file" else _LINK_TARGET.fullmatch(f[2])):
            if f[1] in files or f[1] in links:
                raise LockError(f"{where}: {f[1]} is listed twice")
            (files if f[0] == "file" else links)[f[1]] = f[2]
        else:
            raise LockError(f"{where}: not a dir, deb, file or link line of the expected form")
    if len(dirs) != 1:
        raise LockError(f"{what}: {len(dirs)} dir lines, expected exactly one")
    if not debs:
        raise LockError(f"{what}: no deb line")
    if "doxygen" not in files:
        raise LockError(f"{what}: no file line for the wrapper doxygen")
    return DoxygenLock(dirs[0], tuple(debs), files, links)


def canonical_name(name: str) -> str:
    return re.sub(r"[-_.]+", "-", name).lower()


def parse_requirements(data: bytes, what: str = DOCS_REQUIREMENTS) -> Dict[str, Tuple[str, str, str]]:
    """`name==version --hash=sha256:<hex>` per line, each name once, pip
    among them; returns canonical name -> (name, version, sha256)."""
    out: Dict[str, Tuple[str, str, str]] = {}
    for n, line in _lines(data, what):
        m = _REQUIREMENT.fullmatch(line)
        if not m:
            raise LockError(f"{what}:{n}: not a name==version --hash=sha256:<hex> line")
        key = canonical_name(m.group(1))
        if key in out:
            raise LockError(f"{what}:{n}: {m.group(1)} is listed twice")
        out[key] = (m.group(1), m.group(2), m.group(3))
    if "pip" not in out:
        raise LockError(f"{what}: no pip line")
    return out


def _sha256_file(path: str) -> str:
    with open(path, "rb") as fh:
        return hashlib.file_digest(fh, "sha256").hexdigest()


def _owner_mode(path: str, st: os.stat_result, owner: Tuple[int, int], errors: List[str],
                modes: bool = True) -> None:
    if (st.st_uid, st.st_gid) != tuple(owner):
        errors.append(f"{path}: owned by {st.st_uid}:{st.st_gid}, not {owner[0]}:{owner[1]}")
    if not modes:
        return
    if st.st_mode & (stat.S_IWGRP | stat.S_IWOTH):
        errors.append(f"{path}: group or other writable (mode {stat.S_IMODE(st.st_mode):04o})")
    if st.st_mode & (stat.S_ISUID | stat.S_ISGID):
        errors.append(f"{path}: setuid or setgid bit (mode {stat.S_IMODE(st.st_mode):04o})")


def _parents(path: str) -> List[str]:
    parts = path.split("/")[:-1]
    return ["/".join(parts[:i]) for i in range(1, len(parts) + 1)]


def _walk(root: str, owner: Tuple[int, int], errors: List[str]):
    """(files, links, dirs) under root, by lstat only, each relative path
    mapped to its stat; owner and mode rules applied on the way (symlinks:
    owner only); anything else is an error."""
    files: Dict[str, os.stat_result] = {}
    links: Dict[str, os.stat_result] = {}
    dirs: Dict[str, os.stat_result] = {}
    pending = [""]
    while pending:
        rel_dir = pending.pop()
        try:
            names = sorted(os.listdir(os.path.join(root, rel_dir) if rel_dir else root))
        except OSError as e:
            errors.append(f"{root}/{rel_dir}: cannot be listed ({e.strerror})")
            continue
        for name in names:
            rel = f"{rel_dir}/{name}" if rel_dir else name
            path = os.path.join(root, rel)
            st = os.lstat(path)
            if stat.S_ISLNK(st.st_mode):
                _owner_mode(path, st, owner, errors, modes=False)
                links[rel] = st
            elif stat.S_ISDIR(st.st_mode):
                _owner_mode(path, st, owner, errors)
                dirs[rel] = st
                pending.append(rel)
            elif stat.S_ISREG(st.st_mode):
                _owner_mode(path, st, owner, errors)
                files[rel] = st
            else:
                _owner_mode(path, st, owner, errors)
                errors.append(f"{path}: neither a regular file, a directory nor a symlink")
    return files, links, dirs


def _top(path: str, owner: Tuple[int, int], errors: List[str]) -> bool:
    """A directory that must exist as itself: lstat, owner, modes."""
    try:
        st = os.lstat(path)
    except FileNotFoundError:
        errors.append(f"{path}: missing")
        return False
    except OSError as e:
        errors.append(f"{path}: cannot be read ({e.strerror})")
        return False
    if not stat.S_ISDIR(st.st_mode):
        errors.append(f"{path}: not a directory")
        return False
    _owner_mode(path, st, owner, errors)
    return True


def check_doxygen_tree(lock: DoxygenLock, wrapper: bytes, base: str = DOCS_BASE,
                       owner: Tuple[int, int] = (0, 0), tree: Optional[str] = None) -> List[str]:
    """Errors of the tree <base>/<lock.dir> (or `tree`, the install's staging
    directory) against the lock. `base` and `owner` are moved only by tests."""
    errors: List[str] = []
    want_wrapper = hashlib.sha256(wrapper).hexdigest()
    if lock.files["doxygen"] != want_wrapper:
        errors.append(f"{DOCS_LOCK}: the sha256 of doxygen is not that of {DOCS_WRAPPER} ({want_wrapper})")
    for p in (os.path.dirname(base), base):
        _top(p, owner, errors)
    tree = tree or os.path.join(base, lock.dir)
    if not _top(tree, owner, errors):
        return errors
    real_tree = os.path.realpath(tree)
    files, links, dirs = _walk(tree, owner, errors)
    for rel in links:
        path = os.path.join(tree, rel)
        target = os.readlink(path)
        if rel not in lock.links:
            errors.append(f"{path}: a symlink the lock does not list")
        elif target != lock.links[rel]:
            errors.append(f"{path}: symlink to {target}, the lock says {lock.links[rel]}")
        if os.path.isabs(target):
            errors.append(f"{path}: symlink to an absolute path ({target})")
        else:
            res = os.path.realpath(path)
            if os.path.commonpath([real_tree, res]) != real_tree:
                errors.append(f"{path}: symlink resolves outside the tree ({target})")
            elif not os.path.exists(res):
                errors.append(f"{path}: symlink resolves to nothing ({target})")
    for rel in files:
        path = os.path.join(tree, rel)
        if rel not in lock.files:
            errors.append(f"{path}: a file the lock does not list")
        elif _sha256_file(path) != lock.files[rel]:
            errors.append(f"{path}: sha256 differs from the lock")
    for rel in sorted(set(lock.files) | set(lock.links)):
        if rel not in files and rel not in links:
            errors.append(f"{tree}/{rel}: missing (the lock lists it)")
    implied = {p for rel in (*lock.files, *lock.links) for p in _parents(rel)}
    for rel in sorted(set(dirs) - implied):
        errors.append(f"{tree}/{rel}: a directory that holds nothing the lock lists")
    return errors


def _is_pyc(rel: str) -> bool:
    return rel.split("/")[-2:-1] == ["__pycache__"] and rel.endswith(".pyc")


def _records(venv: str, dist_infos: List[str], errors: List[str]) -> Dict[str, Optional[Tuple[str, int]]]:
    """venv-relative path -> (sha256 hex, size), or None for a RECORD itself,
    from every installed package's RECORD."""
    out: Dict[str, Optional[Tuple[str, int]]] = {}
    for di in dist_infos:
        record = f"{SITE}/{di}/RECORD"
        try:
            with open(os.path.join(venv, record), "rb") as fh:
                rows = list(csv.reader(io.StringIO(fh.read().decode("utf-8"))))
        except (OSError, UnicodeDecodeError, csv.Error) as e:
            errors.append(f"{venv}/{record}: cannot be read ({e})")
            continue
        for row in rows:
            if len(row) != 3:
                errors.append(f"{venv}/{record}: a row that is not path,hash,size: {row!r}")
                continue
            rel = os.path.normpath(f"{SITE}/{row[0]}")
            if os.path.isabs(row[0]) or rel == ".." or rel.startswith("../"):
                errors.append(f"{venv}/{record}: a path outside the venv: {row[0]}")
                continue
            if row[1] == "" and row[2] == "" and (rel == record or _is_pyc(rel)):
                entry = None           # the RECORD itself, or a .pyc pip compiled
            elif row[1].startswith("sha256=") and row[2].isdigit():
                try:
                    digest = base64.urlsafe_b64decode(row[1][7:] + "=" * (-len(row[1][7:]) % 4)).hex()
                except ValueError:
                    errors.append(f"{venv}/{record}: a hash that does not decode: {row[1]}")
                    continue
                entry = (digest, int(row[2]))
            else:
                errors.append(f"{venv}/{record}: a row without a sha256 and size: {row!r}")
                continue
            if rel in out and out[rel] != entry:
                errors.append(f"{venv}/{rel}: listed by two RECORDs with different hashes")
            out[rel] = entry
    return out


def check_venv_tree(venv: str, owner: Tuple[int, int] = (0, 0), marker: bool = True) -> List[str]:
    """Errors of the venv's files against what venv and the RECORDs say
    (module docstring). `marker`: the completion marker must be present."""
    errors: List[str] = []
    if not _top(venv, owner, errors):
        return errors
    files, links, _ = _walk(venv, owner, errors)
    for rel in sorted(links):
        target = os.readlink(os.path.join(venv, rel))
        if VENV_LINKS.get(rel) != target:
            errors.append(f"{venv}/{rel}: symlink to {target}, not one venv makes")
    for rel in sorted(set(VENV_LINKS) - set(links)):
        errors.append(f"{venv}/{rel}: missing (venv makes it)")
    dist_infos = sorted(r.split("/")[-2] for r in files
                        if r.startswith(SITE + "/") and r.count("/") == SITE.count("/") + 2
                        and r.endswith(".dist-info/RECORD"))
    if not dist_infos:
        errors.append(f"{venv}/{SITE}: no installed package")
    records = _records(venv, dist_infos, errors)
    for rel in sorted(files):
        path = os.path.join(venv, rel)
        st = files[rel]
        if rel == "pyvenv.cfg":
            with open(path, "rb") as fh:
                if fh.read() != pyvenv_cfg(venv):
                    errors.append(f"{path}: not as venv writes it")
        elif rel == VENV_MARKER:
            with open(path, "rb") as fh:
                if fh.read() != VENV_MARKER_TEXT or stat.S_IMODE(st.st_mode) != 0o644:
                    errors.append(f"{path}: not the completion marker the install writes")
        elif rel in records:
            entry = records[rel]
            if entry is not None and (st.st_size != entry[1] or _sha256_file(path) != entry[0]):
                errors.append(f"{path}: sha256 or size differs from its RECORD")
        elif _is_pyc(rel):
            pass
        else:
            errors.append(f"{path}: a file no RECORD lists")
    for rel in sorted(set(records) - set(files)):
        errors.append(f"{venv}/{rel}: missing (a RECORD lists it)")
    if "pyvenv.cfg" not in files:
        errors.append(f"{venv}/pyvenv.cfg: missing")
    if marker and VENV_MARKER not in files:
        errors.append(f"{venv}/{VENV_MARKER}: missing (the install did not finish)")
    return errors


def _run(argv: Sequence[str]) -> Tuple[int, str, str]:
    p = subprocess.run(list(argv), capture_output=True, text=True, stdin=subprocess.DEVNULL,
                       env=dict(CLEAN_ENV), cwd="/", timeout=300)
    return p.returncode, p.stdout, p.stderr


Run = Callable[[Sequence[str]], Tuple[int, str, str]]


def run_checked(argv: Sequence[str], run: Run, errors: List[str]) -> Optional[str]:
    try:
        rc, out, err = run(argv)
    except (OSError, subprocess.SubprocessError, ValueError) as e:
        errors.append(f"{' '.join(argv)}: did not run ({e})")
        return None
    if rc != 0:
        tail = (err or out).strip().splitlines()[-1:] or [""]
        errors.append(f"{' '.join(argv)}: exit {rc} {tail[0]}".rstrip())
        return None
    return out


def check_venv(venv: str, requirements: Dict[str, Tuple[str, str, str]], run: Run = _run,
               owner: Tuple[int, int] = (0, 0), marker: bool = True) -> Tuple[List[str], List[str]]:
    """The venv's files (check_venv_tree), its Python minor, and `pip
    freeze --all` equal to the lock: no package missing, extra or at
    another version."""
    lines: List[str] = []
    errors = check_venv_tree(venv, owner, marker)
    py = f"{venv}/bin/python"
    out = run_checked([py, "-I", "-B", "-c", "import sys; print('%d.%d' % sys.version_info[:2])"], run, errors)
    want = "%d.%d" % DOCS_PYTHON
    if out is not None:
        if out.strip() != want:
            errors.append(f"{py}: Python {out.strip() or '(nothing printed)'}, not {want}")
        else:
            lines.append(f"venv: {py} (Python {want})")
    out = run_checked([py, "-I", "-B", "-m", "pip", "--isolated", "--disable-pip-version-check", "--no-input",
                       "freeze", "--all"], run, errors)
    if out is None:
        return lines, errors
    got: Dict[str, Tuple[str, str]] = {}
    for line in out.splitlines():
        m = _FREEZE.fullmatch(line)
        if not m:
            errors.append(f"{py} pip freeze: a line that is not name==version: {line!r}")
            continue
        got[canonical_name(m.group(1))] = (m.group(1), m.group(2))
    for key in sorted(set(requirements) | set(got)):
        if key not in got:
            errors.append(f"venv: {requirements[key][0]}=={requirements[key][1]} is not installed")
        elif key not in requirements:
            errors.append(f"venv: {got[key][0]}=={got[key][1]} is installed but not in {DOCS_REQUIREMENTS}")
        elif got[key][1] != requirements[key][1]:
            errors.append(f"venv: {got[key][0]} {got[key][1]} is installed, {DOCS_REQUIREMENTS} pins "
                          f"{requirements[key][1]}")
    if not errors:
        lines.append(f"venv: {len(got)} packages, exactly {DOCS_REQUIREMENTS}, files as their RECORDs")
    return lines, errors


def check_deb_tars(paths: Sequence[str]) -> List[str]:
    """Errors of the .debs' data archives (`dpkg-deb --fsys-tarfile`) before
    dpkg-deb -x unpacks them all into one directory."""
    errors: List[str] = []
    kinds: Dict[str, str] = {}
    for path in paths:
        try:
            with tarfile.open(path, "r:") as tf:
                members = tf.getmembers()
        except (OSError, tarfile.TarError) as e:
            errors.append(f"{path}: not a readable tar ({e})")
            continue
        for m in members:
            name = m.name
            if name == ".":
                rel = ""
            elif name.startswith("./") and _TREE_PATH.fullmatch(name[2:].rstrip("/")):
                rel = name[2:].rstrip("/")
            else:
                errors.append(f"{path}: member {name!r} is not ./<path> without . or .. components")
                continue
            kind = "dir" if m.isdir() else "link" if m.issym() else "file" if m.isreg() else ""
            if not kind:
                errors.append(f"{path}: member {name!r} is neither a file, a directory nor a symlink")
                continue
            if rel and kinds.get(rel, kind) != kind:
                errors.append(f"{path}: member {name!r} is a {kind} here and a {kinds[rel]} in another archive")
            if rel:   # a path any archive makes a symlink stays one
                kinds[rel] = "link" if "link" in (kind, kinds.get(rel)) else kind
    for rel in sorted(kinds):
        for parent in _parents(rel):
            if kinds.get(parent) == "link":
                errors.append(f"./{rel}: lies under ./{parent}, which an archive makes a symlink")
                break
    return errors


def write_marker(venv: str) -> None:
    fd = os.open(os.path.join(venv, VENV_MARKER), os.O_WRONLY | os.O_CREAT | os.O_EXCL | os.O_NOFOLLOW, 0o644)
    with os.fdopen(fd, "wb") as fh:
        fh.write(VENV_MARKER_TEXT)
        fh.flush()
        os.fsync(fh.fileno())
    os.chmod(os.path.join(venv, VENV_MARKER), 0o644)


def _read(path: str) -> bytes:
    with open(path, "rb") as fh:
        return fh.read()


def main(argv: Optional[List[str]] = None) -> int:
    args = sys.argv[1:] if argv is None else argv
    errors: List[str] = []
    try:
        if len(args) == 4 and args[0] == "parse":
            lock = parse_doxygen_lock(_read(args[1]))
            req = parse_requirements(_read(args[2]))
            if lock.files["doxygen"] != hashlib.sha256(_read(args[3])).hexdigest():
                raise LockError("the lock's sha256 of doxygen is not the wrapper's")
            print("dir", lock.dir)
            for pool, size, sha in lock.debs:
                print("deb", pool, size, sha)
            print("pip", req["pip"][1], req["pip"][2])
            return 0
        if len(args) in (4, 5) and args[0] == "tree":
            lock = parse_doxygen_lock(_read(args[2]))
            errors = check_doxygen_tree(lock, _read(args[3]), args[1], (0, 0), args[4] if len(args) == 5 else None)
        elif len(args) >= 2 and args[0] == "debs":
            errors = check_deb_tars(args[1:])
        elif len(args) == 4 and args[0] == "venv" and args[3] in ("--marker", "--no-marker"):
            req = parse_requirements(_read(args[2]))
            _, errors = check_venv(args[1], req, marker=args[3] == "--marker")
        elif len(args) == 2 and args[0] == "mark":
            write_marker(args[1])
            return 0
        else:
            print(__doc__.split("Usage (", 1)[1].split("\nExit", 1)[0], file=sys.stderr)
            return 2
    except (OSError, LockError) as e:
        errors = [str(e)]
    for e in errors:
        print(f"docs_tools_check: {e}", file=sys.stderr)
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
