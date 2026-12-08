#!/usr/bin/env bash
# Check that the project's C++ sources match .clang-format. Exits nonzero and
# lists each violation when a file is not formatted. Skips cleanly (exit 0)
# when clang-format is not installed, so it is safe in hooks.
#
# clang-format output differs between major versions; CI pins the version
# (see .github/workflows/ci.yml). Use the same major version locally.
#
# Usage: scripts/format_check.sh [--fix] [FILE...]
#   no FILE: every C++ file under include/, src/, tests/, examples/
#   --fix:   rewrite the files in place instead of checking
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

fix=0
if [ "${1:-}" = "--fix" ]; then
  fix=1
  shift
fi

# Homebrew's llvm is keg-only (not on PATH), so look there as well.
CLANG_FORMAT=""
for c in clang-format /opt/homebrew/opt/llvm/bin/clang-format \
         /usr/local/opt/llvm/bin/clang-format; do
  if command -v "$c" >/dev/null 2>&1 || [ -x "$c" ]; then CLANG_FORMAT="$c"; break; fi
done
if [ -z "$CLANG_FORMAT" ]; then
  echo "format: clang-format not found; skipping (install LLVM to enable)."
  exit 0
fi

files=("$@")
if [ "${#files[@]}" -eq 0 ]; then
  while IFS= read -r f; do files+=("$f"); done < <(
    git ls-files 'include/*.h' 'src/*.cpp' 'tests/*.h' 'tests/*.cpp' \
      'examples/*.h' 'examples/*.cpp')
fi
if [ "${#files[@]}" -eq 0 ]; then
  exit 0
fi

if [ "$fix" -eq 1 ]; then
  "$CLANG_FORMAT" -i "${files[@]}"
  exit 0
fi

if ! "$CLANG_FORMAT" --dry-run -Werror "${files[@]}"; then
  echo "format: run scripts/format_check.sh --fix to reformat." >&2
  exit 1
fi
