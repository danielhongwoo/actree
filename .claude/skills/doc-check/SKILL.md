---
name: doc-check
description: Verify project documentation uses only ASCII characters (no smart quotes, em dashes, arrows, bullets, or other non-ASCII punctuation). Use after editing any .md file, or run to scan all docs. Wraps scripts/check_docs_ascii.py.
---

# doc-check

Checks that project docs use **only ASCII characters**. Docs are written in
English; non-ASCII punctuation (smart quotes, em dash, arrows, bullets,
ellipses) is not allowed. See CLAUDE.md for the rule.

## When to use

- After editing a doc (.md) to confirm it follows the rule.
- To scan all docs at once.

## Run

Check all docs:

    python3 scripts/check_docs_ascii.py

Check specific files:

    python3 scripts/check_docs_ascii.py docs/foo.md README.md

Exit code 0 = pass, 1 = violation (prints the offending files and the
characters as U+XXXX).

## Fixing violations

Replace the reported non-ASCII characters with ASCII per the CLAUDE.md rule:

- em dash -> `-`
- arrows -> `->`, `<->`
- bullets -> `*`
- ellipsis -> `...`
- smart quotes -> plain quotes `"..."`

Re-run to confirm it passes.
