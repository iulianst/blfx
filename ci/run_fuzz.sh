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
set -euo pipefail
if [[ -z "${FUZZ_TARGETS//[[:space:]]/}" ]]; then
  echo "::error::no fuzz targets for $PRESET"
  exit 1
fi
b="$RUNNER_TEMP/b/$PRESET"
art="$RUNNER_TEMP/fuzz-artifacts"
logs="$RUNNER_TEMP/fuzz-logs"
rm -rf "$art" "$logs"
mkdir -p "$art" "$logs"
failed=""
for t in $FUZZ_TARGETS; do
  work="$RUNNER_TEMP/fuzz-corpus/$t"
  rm -rf "$work"
  mkdir -p "$work"
  cp -R "$b/tests/fuzz/corpus/generated/$t/." "$work/"
  log="$logs/$t.log"
  rc=0
  "$b/bin/$t" -max_total_time=60 -rss_limit_mb=2048 -timeout=25 -artifact_prefix="$art/$t-" "$work" > "$log" 2>&1 || rc=$?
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
