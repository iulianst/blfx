#!/usr/bin/env bash
# Runs each libFuzzer target of the fuzz job for a minute, in-process, from a
# fresh copy of its seed corpus. Environment: RUNNER_TEMP, PRESET and
# FUZZ_TARGETS (names, space separated).
#
# The repository is public and so is the job log, and a crash input is a
# reproducer for a bug that may be unfixed. libFuzzer prints the input
# ("Base64: ..."), the sanitizer report and the stack to stdout and stderr, so
# each target's stdout and stderr go to a file on the runner and the log gets
# only the exit code. The crash input itself is written under
# $RUNNER_TEMP/fuzz-artifacts and the output under $RUNNER_TEMP/fuzz-logs;
# nothing publishes either.
#
# A target runs under a neutral name ($RUNNER_TEMP/t/target, a link to it),
# in its own process group: the runner prints the name of every process it
# has to end when a job is cancelled. The step execs this script, so a
# cancel or the job's timeout signals it directly: on SIGINT, SIGTERM or
# SIGHUP it kills the running target's process group, starts nothing more,
# prints one fixed line and exits 1. DEBUGINFOD_URLS is dropped: with it
# set, the symbolizer asks a remote server about every crash's binaries.
set -euo pipefail
unset DEBUGINFOD_URLS
if [[ -z "${FUZZ_TARGETS//[[:space:]]/}" ]]; then
  echo "::error::no fuzz targets for $PRESET"
  exit 1
fi
b="$RUNNER_TEMP/b/$PRESET"
art="$RUNNER_TEMP/fuzz-artifacts"
logs="$RUNNER_TEMP/fuzz-logs"
neutral="$RUNNER_TEMP/t"
exe="$neutral/target"
child=""
stop() {
  trap '' INT TERM HUP
  if [ -n "$child" ]; then
    kill -KILL -- "-$child" 2>/dev/null || true
    wait "$child" 2>/dev/null || true
  fi
  rm -f "$exe"
  echo "::error::fuzz: stopped by a signal; nothing more was started"
  exit 1
}
trap stop INT TERM HUP
rm -rf "$art" "$logs" "$neutral"
mkdir -p "$art" "$logs" "$neutral"
failed=""
for t in $FUZZ_TARGETS; do
  work="$RUNNER_TEMP/fuzz-corpus/$t"
  rm -rf "$work"
  mkdir -p "$work"
  cp -R "$b/tests/fuzz/corpus/generated/$t/." "$work/"
  log="$logs/$t.log"
  ln -f "$b/bin/$t" "$exe" 2>/dev/null || cp -f "$b/bin/$t" "$exe"
  rc=0
  setsid "$exe" -max_total_time=60 -rss_limit_mb=2048 -timeout=25 -artifact_prefix="$art/$t-" "$work" > "$log" 2>&1 &
  child=$!
  wait "$child" || rc=$?
  child=""
  rm -f "$exe"
  if [ "$rc" -ne 0 ]; then
    echo "::error::fuzz target $t exited with $rc (output kept on the runner)"
    failed="$failed $t"
  else
    echo "fuzz target $t: exit 0"
  fi
done
if [ -n "$failed" ]; then
  echo "::error::failed:$failed"
  exit 1
fi
