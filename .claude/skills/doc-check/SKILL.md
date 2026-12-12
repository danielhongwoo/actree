---
name: doc-check
description: Verify the English project docs use only ASCII characters (no smart quotes, em dashes, arrows, bullets, or other non-ASCII punctuation). The PostToolUse hook already runs this check on every .md file changed with Write or Edit, so use this skill to scan all docs at once, or to check .md files changed another way (a script, sed, a git operation). Wraps scripts/check_docs_ascii.py.
---

# doc-check

Checks that the **English** docs use **only ASCII characters**. Under `docs/`
and `docs-for-agent/` the authoritative docs are Korean (default file name
`<name>.md`, UTF-8 Korean allowed) and the English translation is the sibling
`<name>.en.md`; only the `.en.md` files are checked there. Every other markdown
file (README.md, CLAUDE.md, examples/README.md) is English and is checked.
Non-ASCII punctuation (smart quotes, em dash, arrows, bullets, ellipses) is not
allowed in English text. See CLAUDE.md for the rule.

## When to use

- To scan all docs at once, for example before a commit.
- After changing a doc (.md) without the Write or Edit tool (a script, `sed`,
  a git operation). The PostToolUse hook (`.claude/hooks/sdd_checks.py`) runs
  the same check after every Write and Edit, so those need no second run.

## Run

Check all docs:

    python3 scripts/check_docs_ascii.py

Check specific files (Korean files passed explicitly are skipped):

    python3 scripts/check_docs_ascii.py docs/foo.en.md README.md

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
