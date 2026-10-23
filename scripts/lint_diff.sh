#!/usr/bin/env bash
# Run clang-tidy only on the translation units a change touches. A changed .cpp
# is linted directly; a changed header is covered by linting the TUs (headers
# are checked via HeaderFilterRegex), so if any include/ header changed we lint
# the whole tree. Skips cleanly when clang-tidy is absent.
#
# Usage: scripts/lint_diff.sh [BASE]   (BASE defaults to HEAD)
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"
BASE="${1:-HEAD}"

mapfile -t changed < <(git diff --name-only "$BASE" -- 'src/*.cpp' 'tests/*.cpp' \
  'include/**/*.h' 'include/*.h' 2>/dev/null || true)
if [ "${#changed[@]}" -eq 0 ]; then
  echo "lint: no C++ changes to check."
  exit 0
fi

# A header change can affect any TU -> lint everything; otherwise just the .cpp.
cpps=()
header_changed=0
for f in "${changed[@]}"; do
  case "$f" in
    *.h) header_changed=1 ;;
    src/*.cpp|tests/*.cpp) cpps+=("$f") ;;
  esac
done

if [ "$header_changed" -eq 1 ]; then
  exec "$ROOT/scripts/lint.sh"          # whole tree
fi
exec "$ROOT/scripts/lint.sh" "${cpps[@]}"
