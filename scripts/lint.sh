#!/usr/bin/env bash
# Run clang-tidy over the whole project (library + tests) using the build's
# compile_commands.json. The library is held to a zero-warning baseline; test
# TUs use tests/.clang-tidy. Skips cleanly (exit 0) when clang-tidy is not
# installed, so it is safe in hooks on machines without it. Any warning fails
# the run (--warnings-as-errors='*'), so the exit status is the verdict.
#
# Usage: scripts/lint.sh
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

CLANG_TIDY=""
for c in clang-tidy /opt/homebrew/opt/llvm/bin/clang-tidy \
         /usr/local/opt/llvm/bin/clang-tidy; do
  if command -v "$c" >/dev/null 2>&1 || [ -x "$c" ]; then CLANG_TIDY="$c"; break; fi
done
if [ -z "$CLANG_TIDY" ]; then
  echo "lint: clang-tidy not found; skipping (install LLVM to enable)."
  exit 0
fi

# Ensure a compile database exists.
if [ ! -f build/compile_commands.json ]; then
  cmake -S . -B build >/dev/null
fi

# Default to every translation unit; or lint only the files passed as args.
files=("$@")
if [ "${#files[@]}" -eq 0 ]; then
  files=(src/*.cpp tests/*.cpp)
fi

status=0
for f in "${files[@]}"; do
  if ! "$CLANG_TIDY" -p build --quiet --warnings-as-errors='*' "$f"; then
    status=1
  fi
done
exit "$status"
