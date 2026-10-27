#!/usr/bin/env bash
# Check that every public header compiles on its own: a translation unit that
# includes only that header must build. This catches a header that relies on
# something another header happened to include first.
#
# Uses $CXX (default c++) with C++17 and the project's warning flags.
# Usage: scripts/check_headers.sh
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"
CXX="${CXX:-c++}"

failed=0
count=0
for h in include/actree/*.h; do
  count=$((count + 1))
  if ! echo "#include \"actree/$(basename "$h")\"" |
      "$CXX" -std=c++17 -Wall -Wextra -Werror -Iinclude -x c++ \
        -fsyntax-only -; then
    echo "NOT SELF-CONTAINED: $h"
    failed=1
  fi
done
[ "$failed" -eq 0 ] && echo "OK: $count headers compile on their own"
exit "$failed"
