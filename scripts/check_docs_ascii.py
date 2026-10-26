#!/usr/bin/env python3
"""Check that the English project docs use only ASCII characters.

English docs must stay within printable ASCII (plus tab, newline, carriage
return). This rejects non-ASCII punctuation that sneaks in from editors: smart
quotes, em dashes, arrows, bullets, ellipses, etc.

Which files are English (see CLAUDE.md "Documentation rules"):
  - under `docs/` and `docs-for-agent/`, Korean is the authoritative language
    and the default file name (`<name>.md`) holds the Korean text; the English
    translation is the sibling `<name>.en.md`. Only the `.en.md` files are
    checked there; the Korean files are skipped (they hold UTF-8 Korean).
  - every other markdown file (README.md, CLAUDE.md, examples/README.md, ...)
    is English and is checked.
The classification is applied even to files passed explicitly, so the
PostToolUse hook (which passes the edited path) skips Korean files too.

This is the single source of truth for the docs ASCII rule (see CLAUDE.md).
It is used by: the doc-check skill, the PostToolUse hook, manual runs, and CI.

Usage:
  python3 scripts/check_docs_ascii.py [FILE ...]
If no FILE is given, scans README.md, CLAUDE.md, examples/README.md,
docs/**/*.en.md, and docs-for-agent/**/*.en.md.
Exits 1 and prints violations if any checked file has non-ASCII characters;
0 otherwise.
"""
import sys
import os
import re
import glob

# Allowed: tab/newline/CR and printable ASCII.
ALLOWED = re.compile(r'[\t\n\r\x20-\x7e]')

# Directories whose default-named markdown files are Korean (authoritative).
KOREAN_DIRS = ("docs/", "docs-for-agent/")


def scan(path):
    try:
        text = open(path, encoding="utf-8").read()
    except Exception:
        return {}
    bad = {}
    for ch in text:
        if not ALLOWED.match(ch):
            bad[ch] = bad.get(ch, 0) + 1
    return bad


def default_targets():
    files = [p for p in ("README.md", "CLAUDE.md", "examples/README.md")
             if os.path.exists(p)]
    files += sorted(glob.glob("docs/**/*.en.md", recursive=True))
    files += sorted(glob.glob("docs-for-agent/**/*.en.md", recursive=True))
    return files


def is_english(path):
    """True if `path` is an English doc that must be ASCII-only. Under the
    Korean-authoritative directories only `*.en.md` files are English; every
    markdown file elsewhere is English. Applied to explicit paths too, so the
    hook skips the Korean files."""
    p = os.path.relpath(os.path.abspath(path), os.getcwd()).replace(os.sep, "/")
    if not p.endswith(".md"):
        return False
    if p.startswith(KOREAN_DIRS):
        return p.endswith(".en.md")
    return True


def main(argv):
    files = argv[1:] if len(argv) > 1 else default_targets()
    violations = 0
    for f in files:
        if not is_english(f):
            continue
        bad = scan(f)
        if bad:
            violations += 1
            disp = ", ".join("U+%04X(%s)x%d" % (ord(k), k, v)
                             for k, v in list(bad.items())[:20])
            print("%s: non-ASCII chars: %s" % (f, disp))
    if violations:
        print("FAIL: %d file(s) violate the ASCII-only rule "
              "(replace with ASCII: -, ->, <->, *, ..., \"...\")" % violations)
        return 1
    print("OK: all checked docs use only ASCII")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
