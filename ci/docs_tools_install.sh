#!/bin/sh
# Install the documentation tools, as root, by hand, once per runner distro;
# no workflow runs this. It adds /opt/blfx-docs/<dir> (the .debs pinned by
# ci/docs-doxygen.lock, unpacked with dpkg-deb -x, plus the wrapper) and
# /opt/blfx-docs/venv (exactly ci/docs-requirements.txt, hash-checked wheels).
# No apt, no dpkg -i, nothing written outside /opt/blfx-docs but its temp
# dir /root/blfx-docs-in.* (removed on exit). Every check is
# ci/docs_tools_check.py's, the one check_tools.py's docs profile runs.
# Each target is judged alone: absent, it is installed; present and passing
# its check (the venv also needs its completion marker, written last), it is
# kept; present and failing, the install stops. doxygen is unpacked into
# .staging-<dir>, checked, then moved; the venv is claimed by mkdir and built
# in place. A failed run removes what it claimed; a killed run can leave
# .staging-<dir> or a venv without its marker: remove those by hand.
#
#   docs_tools_install.sh hashes <input>...   print each input's sha256
#   docs_tools_install.sh install <lock> <wrapper> <requirements> <check> \
#       <lock sha256> <wrapper sha256> <requirements sha256> <check sha256>
#
# Inputs: the committed blobs (LF) of a reviewed commit, gzip -n, base64, as
# arguments (stdin does not reach `wsl -u root`); each sha256 is of the blob
# itself; a `\r` is refused. Git Bash on the host, distro in D:
#
#   SHA=<reviewed commit>
#   blob() { MSYS_NO_PATHCONV=1 git -C <repository> show "$SHA:$1"; }
#   b64()  { blob "$1" | gzip -9n | base64 -w0; }
#   hsh()  { blob "$1" | sha256sum | cut -d' ' -f1; }
#   I=$(b64 ci/docs_tools_install.sh); L=$(b64 ci/docs-doxygen.lock)
#   W=$(b64 ci/docs-doxygen-wrapper.sh); R=$(b64 ci/docs-requirements.txt)
#   C=$(b64 ci/docs_tools_check.py)
#   boot='set -eu
#   d=$(mktemp -d /root/blfx-docs-in.XXXXXX); trap "rm -rf $d" EXIT
#   printf %s "$1" > "$d/b"; base64 -d "$d/b" > "$d/g"
#   { gzip -dc "$d/g"; echo $? > "$d/r"; } | head -c 1048576 > "$d/i.sh"
#   [ "$(cat "$d/r")" = 0 ] && [ "$(wc -c < "$d/i.sh")" -lt 1048576 ] || exit 1
#   s=$(sha256sum < "$d/i.sh"); [ "${s%% *}" = "$2" ] || { echo "install script hash mismatch" >&2; exit 1; }
#   shift 2; sh "$d/i.sh" "$@"'
#
# First (prints, changes nothing; compare each line with hsh of its path):
#
#   MSYS_NO_PATHCONV=1 wsl.exe -d "$D" -u root -e sh -c "$boot" \
#     sh "$I" "$(hsh ci/docs_tools_install.sh)" hashes "$L" "$W" "$R" "$C"
#
# Then (installs):
#
#   MSYS_NO_PATHCONV=1 wsl.exe -d "$D" -u root -e sh -c "$boot" \
#     sh "$I" "$(hsh ci/docs_tools_install.sh)" install "$L" "$W" "$R" "$C" \
#     "$(hsh ci/docs-doxygen.lock)" "$(hsh ci/docs-doxygen-wrapper.sh)" \
#     "$(hsh ci/docs-requirements.txt)" "$(hsh ci/docs_tools_check.py)"
#
# Then `python3 -I ci/check_tools.py docs` as the runner user.

if [ "${1:-}" != --clean-env ]; then
  exec /usr/bin/env -i PATH=/usr/sbin:/usr/bin:/sbin:/bin LC_ALL=C HOME=/nonexistent \
    PYTHONDONTWRITEBYTECODE=1 PIP_CONFIG_FILE=/dev/null /bin/sh "$0" --clean-env "$@"
fi
shift
cd /
set -eu
umask 022
BASE=/opt/blfx-docs
ARCHIVE=http://archive.ubuntu.com/ubuntu
PY=/usr/bin/python3
CAP=1048576
CR=$(printf '\r')
tmp= staging= venv_claimed=

die() { echo "docs_tools_install: $*" >&2; exit 1; }

cleanup() {
  [ -z "$tmp" ] || rm -rf "$tmp"
  [ -z "$staging" ] || rm -rf "$staging"
  [ -z "$venv_claimed" ] || rm -rf "$BASE/venv"
}
trap cleanup EXIT
trap 'exit 1' HUP INT TERM

sha_of() { # <file> -> sha256 on stdout
  out=$(sha256sum -- "$1") || die "sha256sum $1 failed"
  printf '%s\n' "${out%% *}"
}

unpack() { # <base64 of gzip> <out file>: each step's own exit status; size capped
  case $1 in ''|*[!A-Za-z0-9+/=]*) die "an input is not base64";; esac
  printf %s "$1" > "$2.b64" || die "write $2.b64 failed"
  base64 -d "$2.b64" > "$2.gz" || die "an input does not decode as base64"
  { gzip -dc -- "$2.gz" 2> /dev/null; echo $? > "$2.rc"; } | head -c "$CAP" > "$2" || die "head failed"
  [ "$(cat "$2.rc")" = 0 ] || die "an input does not decompress (or is over $CAP bytes)"
  n=$(wc -c < "$2") || die "wc failed"
  [ "$n" -lt "$CAP" ] || die "an input is $CAP bytes or more"
  rm -f "$2.b64" "$2.gz" "$2.rc"
}

root_dir() { # <path>: a real directory, root's, no group/other write, no setuid/setgid
  [ -d "$1" ] && [ ! -L "$1" ] || die "$1 is not a directory"
  bad=$(find "$1" -maxdepth 0 \( ! -user 0 -o ! -group 0 -o -perm /6022 \) -print) || die "find $1 failed"
  [ -z "$bad" ] || die "$1 is not owned by root:root or is group/other writable"
}

if [ "${1:-}" = hashes ]; then
  shift
  [ $# -ge 1 ] || die "usage: hashes <input>..."
  if [ "$(id -u)" = 0 ]; then tmp=$(mktemp -d /root/blfx-docs-in.XXXXXX); else tmp=$(mktemp -d); fi
  for a in "$@"; do unpack "$a" "$tmp/x"; sha_of "$tmp/x"; done
  exit 0
fi

[ $# -eq 9 ] && [ "$1" = install ] || die "usage: install <4 inputs> <4 sha256>"
shift
[ "$(id -u)" = 0 ] || die "install runs as root"
for h in "$5" "$6" "$7" "$8"; do
  case $h in *[!0-9a-f]*) die "not a sha256: $h";; esac
  [ ${#h} -eq 64 ] || die "not a sha256: $h"
done
root_dir /opt
[ -e "$BASE" ] || [ -L "$BASE" ] || mkdir -m 0755 "$BASE" || die "mkdir $BASE failed"
root_dir "$BASE"

tmp=$(mktemp -d /root/blfx-docs-in.XXXXXX) || die "mktemp failed"
HOME=$tmp; TMPDIR=$tmp; export HOME TMPDIR

# Decompress, then hash before anything reads the bytes.
i=1
for name in lock wrapper requirements check.py; do
  eval "b=\${$i}"; eval "want=\${$((i + 4))}"
  unpack "$b" "$tmp/$name"
  got=$(sha_of "$tmp/$name")
  [ "$got" = "$want" ] || die "$name: sha256 $got, expected $want"
  rc=0; grep -q -- "$CR" "$tmp/$name" || rc=$?
  case $rc in 0) die "$name holds a carriage return";; 1) ;; *) die "grep $name failed";; esac
  rc=0; grep -q -a '[^ -~]' "$tmp/$name" || rc=$?
  case $rc in 0) die "$name holds a byte that is not printable ASCII";; 1) ;; *) die "grep $name failed";; esac
  i=$((i + 1))
done
check() { "$PY" -I -B "$tmp/check.py" "$@"; }

check parse "$tmp/lock" "$tmp/requirements" "$tmp/wrapper" > "$tmp/plan" || die "the inputs do not parse"
dir=$(sed -n 's/^dir //p' "$tmp/plan")
pip_line=$(sed -n 's/^pip //p' "$tmp/plan")
pip_ver=${pip_line% *}; pip_sha=${pip_line#* }
case $dir in doxygen-[0-9]*) ;; *) die "bad dir $dir";; esac
case $dir in */*|*[!A-Za-z0-9.+~-]*) die "bad dir $dir";; esac
case $pip_ver in [0-9]*) ;; *) die "bad pip version $pip_ver";; esac
case $pip_ver in *[!0-9A-Za-z.+!-]*) die "bad pip version $pip_ver";; esac
"$PY" -I -B -c 'import sys; sys.exit(sys.version_info[:2] != (3, 12))' || die "$PY is not Python 3.12"

# Each target: absent -> install; present and passing -> keep; else stop.
want_doxygen=1; want_venv=1
if [ -e "$BASE/$dir" ] || [ -L "$BASE/$dir" ]; then
  check tree "$BASE" "$tmp/lock" "$tmp/wrapper" || die "$BASE/$dir exists and differs from the lock; not touched"
  want_doxygen=
  echo "docs_tools_install: $BASE/$dir exists and matches the lock; kept"
fi
if [ -e "$BASE/venv" ] || [ -L "$BASE/venv" ]; then
  check venv "$BASE/venv" "$tmp/requirements" --marker \
    || die "$BASE/venv exists and is not a complete venv of the requirements; not touched"
  want_venv=
  echo "docs_tools_install: $BASE/venv exists and matches the requirements; kept"
fi
[ -n "$want_doxygen$want_venv" ] || { echo "docs_tools_install: nothing to do"; exit 0; }

if [ -n "$want_doxygen" ]; then
  # The .debs: size and sha256 checked before anything reads them, then
  # their data archives checked before dpkg-deb -x writes anything.
  mkdir "$tmp/deb"
  grep '^deb ' "$tmp/plan" > "$tmp/debs" || die "no deb line"
  while read -r kind pool size want; do
    f="$tmp/deb/${pool##*/}"
    curl -q -fsS --proto =http --max-redirs 0 --max-filesize "$size" -o "$f" "$ARCHIVE/$pool" \
      || die "download $pool failed"
    got=$(stat -c %s -- "$f") || die "stat $f failed"
    [ "$got" = "$size" ] || die "${pool##*/}: $got bytes, the lock says $size"
    got=$(sha_of "$f")
    [ "$got" = "$want" ] || die "${pool##*/}: sha256 $got, the lock says $want"
    dpkg-deb --fsys-tarfile "$f" > "$f.tar" || die "dpkg-deb --fsys-tarfile ${pool##*/} failed"
  done < "$tmp/debs"
  check debs "$tmp"/deb/*.tar || die "a .deb's data archive is refused"
  st="$BASE/.staging-$dir"
  mkdir -m 0755 "$st" || die "$st exists (left by a killed run?) or cannot be made"
  staging=$st
  while read -r kind pool size want; do
    dpkg-deb -x "$tmp/deb/${pool##*/}" "$st" || die "dpkg-deb -x ${pool##*/} failed"
  done < "$tmp/debs"
  [ ! -e "$st/doxygen" ] && [ ! -L "$st/doxygen" ] || die "a .deb holds ./doxygen"
  cp "$tmp/wrapper" "$st/doxygen" || die "copy the wrapper failed"
  chmod 0755 "$st/doxygen" || die "chmod the wrapper failed"
  chown -hR root:root "$st" || die "chown $st failed"
  chmod -R go-w "$st" || die "chmod $st failed"
  check tree "$BASE" "$tmp/lock" "$tmp/wrapper" "$st" || die "the staged doxygen tree differs from the lock"
  [ ! -e "$BASE/$dir" ] && [ ! -L "$BASE/$dir" ] || die "$BASE/$dir appeared meanwhile"
  mv -T -- "$st" "$BASE/$dir" || die "mv $st failed"
  staging=
  echo "docs_tools_install: installed $BASE/$dir"
fi

if [ -n "$want_venv" ]; then
  # The pip wheel: PyPI's path for a py3 wheel redirects to the file; its
  # sha256 is the requirements' pip hash.
  whl="$tmp/pip-$pip_ver-py3-none-any.whl"
  curl -q -fsS -L --proto =https --proto-redir =https --max-redirs 3 --max-filesize 20000000 -o "$whl" \
    "https://files.pythonhosted.org/packages/py3/p/pip/pip-$pip_ver-py3-none-any.whl" || die "download pip failed"
  got=$(sha_of "$whl")
  [ "$got" = "$pip_sha" ] || die "pip wheel: sha256 $got, the requirements say $pip_sha"
  # Claimed by mkdir, which fails if anything is there; removed on failure.
  mkdir -m 0755 "$BASE/venv" || die "$BASE/venv cannot be claimed"
  venv_claimed=1
  "$PY" -I -B -m venv --without-pip "$BASE/venv" || die "venv failed"
  rm -f "$BASE/venv/bin/activate" "$BASE/venv/bin/activate.csh" "$BASE/venv/bin/activate.fish" \
    "$BASE/venv/bin/Activate.ps1" || die "removing the activate scripts failed"
  "$PY" -I -B "$whl/pip" --python "$BASE/venv/bin/python" --isolated --disable-pip-version-check --no-input \
    install --no-cache-dir --require-hashes --no-deps --only-binary :all: -r "$tmp/requirements" \
    || die "pip install failed"
  chown -hR root:root "$BASE/venv" || die "chown the venv failed"
  chmod -R go-w "$BASE/venv" || die "chmod the venv failed"
  check venv "$BASE/venv" "$tmp/requirements" --no-marker || die "the new venv differs from the requirements"
  check mark "$BASE/venv" || die "writing the completion marker failed"
  check venv "$BASE/venv" "$tmp/requirements" --marker || die "the new venv fails its own check"
  venv_claimed=
  echo "docs_tools_install: installed $BASE/venv"
fi
