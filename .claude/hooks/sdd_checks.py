#!/usr/bin/env python3
"""Spec-driven development advisory checks (PostToolUse hook).

Reads the hook JSON from stdin, inspects the edited file, and emits advisory
reminders (never blocks). See CLAUDE.md for the rules enforced here:
  - docs ASCII rule (English docs are ASCII only) on *.md
  - SDD sync reminder when implementation (src/, include/) changes
  - spec change procedure reminder when docs/spec/ changes
"""
import sys
import os
import json
import subprocess


def is_translation(rel):
    """English translation file under docs/ or docs-for-agent/: the `*.en.md`
    sibling of a Korean (authoritative) doc (mirrors
    scripts/check_docs_ascii.py). Translations follow the authoritative Korean,
    so the spec-change/implementation-sync reminders do not apply."""
    r = rel.replace(os.sep, "/")
    return (r.startswith(("docs/", "docs-for-agent/"))
            and r.endswith(".en.md"))


def main():
    try:
        data = json.load(sys.stdin)
    except Exception:
        return 0

    tool_input = data.get("tool_input") or {}
    tool_response = data.get("tool_response") or {}
    fp = tool_input.get("file_path") or tool_response.get("filePath")
    if not fp:
        return 0

    root = os.getcwd()
    fp_abs = os.path.abspath(fp)
    rel = os.path.relpath(fp_abs, root)
    if rel.startswith(".."):
        return 0  # outside the project

    notes = []

    # 1. docs ASCII rule (markdown only) - delegate to the shared script
    if rel.endswith(".md"):
        try:
            r = subprocess.run(
                [sys.executable, "scripts/check_docs_ascii.py", rel],
                capture_output=True, text=True)
            if r.returncode != 0:
                notes.append("[docs ASCII] " + r.stdout.strip())
        except Exception:
            pass

    # 2. SDD sync reminder (implementation changed)
    if rel.startswith("src/") or rel.startswith("include/"):
        notes.append(
            "[SDD] implementation changed (%s). If behavior/contract changed, "
            "update the matching docs/spec first and keep implementation in sync "
            "with the spec." % rel)

    # 3. spec change procedure reminder (Korean specs only; translations follow)
    if rel.startswith("docs/spec/") and not is_translation(rel):
        notes.append(
            "[SDD] spec changed (%s). Confirm the change procedure (agree on scope "
            "and contract impact) and sync implementation and tests to the spec." % rel)

    # 3b. translation reminder (English follows the authoritative Korean)
    if is_translation(rel):
        notes.append(
            "[i18n] English translation changed (%s). Keep it faithful to the "
            "authoritative Korean doc; the Korean wins on divergence." % rel)

    # 4. requirements feasibility reminder
    if rel == "docs/requirements/prd.md":
        notes.append(
            "[requirements] PRD changed (%s). For each new/changed requirement, run a "
            "shallow feasibility check (is it implementable? key risks/constraints?) and "
            "record constraints in docs/requirements/prd.md or docs/design-backlog.md." % rel)

    if notes:
        msg = "\n".join(notes)
        out = {
            "systemMessage": msg,
            "hookSpecificOutput": {
                "hookEventName": "PostToolUse",
                "additionalContext": msg,
            },
        }
        print(json.dumps(out, ensure_ascii=False))
    return 0


if __name__ == "__main__":
    sys.exit(main())
