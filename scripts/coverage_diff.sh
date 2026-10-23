#!/usr/bin/env bash
# Show which lines ADDED/CHANGED by a diff are left uncovered by the test suite.
# This is the "why did coverage drop on this change?" routine: instead of a
# whole-file percentage, it lists the exact new lines no test exercises, so you
# can decide to cover them (normative / error path) or exempt them (defensive /
# trivial / vendored). See the coverage note in the code-review checklist.
#
# Usage: scripts/coverage_diff.sh [BASE]
#   BASE  git ref to diff against (default: HEAD, i.e. uncommitted changes).
#         Use e.g. "HEAD~1", "main", or a commit SHA.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"
BASE="${1:-HEAD}"
BUILD=build-coverage

if command -v xcrun >/dev/null 2>&1 && xcrun --find llvm-cov >/dev/null 2>&1; then
  LLVM_COV="xcrun llvm-cov"
  LLVM_PROFDATA="xcrun llvm-profdata"
elif command -v llvm-cov >/dev/null 2>&1; then
  LLVM_COV="llvm-cov"; LLVM_PROFDATA="llvm-profdata"
else
  echo "coverage_diff.sh needs llvm-cov (Clang source-based coverage)." >&2
  exit 1
fi

# Build + run instrumented, producing line-level lcov data.
cmake -S . -B "$BUILD" -DACTREE_COVERAGE=ON -DCMAKE_BUILD_TYPE=Debug >/dev/null
cmake --build "$BUILD" -j >/dev/null
LLVM_PROFILE_FILE="$BUILD/actree.profraw" "$BUILD/actree_tests" >/dev/null
$LLVM_PROFDATA merge -sparse "$BUILD/actree.profraw" -o "$BUILD/actree.profdata"

LCOV="$BUILD/coverage.lcov"
$LLVM_COV export "$BUILD/actree_tests" -instr-profile="$BUILD/actree.profdata" \
  -format=lcov -ignore-filename-regex='(_deps/|/tests/|googletest|third_party)' \
  include src >"$LCOV"

# Cross-reference the diff's added lines (per file) with the lcov "DA:line,hits"
# records, and print added lines whose hit count is 0.
git diff --unified=0 "$BASE" -- 'include/**/*.h' 'src/**/*.cpp' 'include/*.h' 'src/*.cpp' \
  | awk -v root="$ROOT" -v lcov="$LCOV" '
    # Build a map of uncovered lines (hits==0) per source file from the lcov.
    BEGIN {
      while ((getline line < lcov) > 0) {
        if (line ~ /^SF:/)       { sf = substr(line, 4) }
        else if (line ~ /^DA:/)  {
          split(substr(line, 4), a, ",")
          if (a[2] == 0) uncovered[sf "\t" a[1]] = 1
        }
      }
    }
    /^\+\+\+ b\// { file = substr($0, 7); next }   # current file path (repo-rel)
    /^@@/ {
      # @@ -old +newstart[,count] @@
      hunk = $0; sub(/^.*\+/, "", hunk); split(hunk, h, " ")
      split(h[1], se, ","); cur = se[1] + 0; next
    }
    /^\+/ && !/^\+\+\+/ {
      abs = root "/" file
      if ((abs "\t" cur) in uncovered) { print file ":" cur; found = 1 }
      cur++
    }
    END {
      if (!found) print "All added/changed lines in include/ and src/ are covered."
      exit(found ? 1 : 0)   # nonzero when any changed line is uncovered
    }'
