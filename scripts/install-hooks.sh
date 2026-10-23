#!/usr/bin/env bash
# Install the repo's git hooks into .git/hooks (git does not do this itself).
# Run once after cloning: scripts/install-hooks.sh
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
HOOK_DIR="$(git -C "$ROOT" rev-parse --git-path hooks)"

for hook in "$ROOT"/scripts/hooks/*; do
  name="$(basename "$hook")"
  cp "$hook" "$HOOK_DIR/$name"
  chmod +x "$HOOK_DIR/$name"
  echo "installed: $HOOK_DIR/$name"
done
