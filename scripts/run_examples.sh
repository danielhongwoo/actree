#!/usr/bin/env bash
# Run every built example app and fail if any exits nonzero.
# Usage: scripts/run_examples.sh [BUILD_DIR]   (default: build)
#
# An example's exit code reports only whether the demo ran (nonzero = a build
# error in the example itself); some demos end in FAILURE by design.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
# Resolve the build dir before changing directory, so a relative path means
# relative to where the script was called from.
BUILD="$(cd "${1:-build}" && pwd)"
cd "$ROOT"  # actree_example takes a repo-relative tree path
LOG="$(mktemp)"
trap 'rm -f "$LOG"' EXIT

failed=0
count=0
for app in "$BUILD"/actree_ex_*; do
  [ -x "$app" ] || continue
  count=$((count + 1))
  if ! "$app" >"$LOG" 2>&1; then
    echo "FAILED: $app"
    cat "$LOG"
    failed=1
  fi
done
count=$((count + 1))
if ! "$BUILD/actree_example" trees/sample.json >"$LOG" 2>&1; then
  echo "FAILED: $BUILD/actree_example trees/sample.json"
  cat "$LOG"
  failed=1
fi

if [ "$count" -lt 2 ]; then
  echo "no example apps found in $BUILD" >&2
  exit 1
fi
[ "$failed" -eq 0 ] && echo "OK: $count example apps ran"
exit "$failed"
