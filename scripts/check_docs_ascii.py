#!/usr/bin/env python3
"""Check that project docs use only ASCII characters.

English docs must stay within printable ASCII (plus tab, newline, carriage
return). This rejects non-ASCII punctuation that sneaks in from editors: smart
quotes, em dashes, arrows, bullets, ellipses, etc.

Korean translation files are exempt (they hold UTF-8 Korean): any file inside a
`ko/` directory or with a `.ko.md` suffix (see CLAUDE.md "Bilingual docs"). The
exemption is applied even to files passed explicitly, so the PostToolUse hook
(which passes the edited path) skips them too.

This is the single source of truth for the docs ASCII rule (see CLAUDE.md).
It is used by: the doc-check skill, the PostToolUse hook, manual runs, and CI.

Usage:
  python3 scripts/check_docs_ascii.py [FILE ...]
If no FILE is given, scans README.md, CLAUDE.md, docs/**/*.md, and
docs-for-agent/**/*.md.
Exits 1 and prints violations if any file has non-ASCII characters; 0 otherwise.
"""
import sys
import os
import re
import glob

# Allowed: tab/newline/CR and printable ASCII.
ALLOWED = re.compile(r'[\t\n\r\x20-\x7e]')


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
    files = [p for p in ("README.md", "CLAUDE.md") if os.path.exists(p)]
    files += sorted(glob.glob("docs/**/*.md", recursive=True))
    files += sorted(glob.glob("docs-for-agent/**/*.md", recursive=True))
    return files


def is_translation(path):
    """Korean translation files are exempt from the ASCII rule: any file inside
    a `ko/` directory or with a `.ko.md` suffix (see CLAUDE.md "Bilingual
    docs"). Applied to explicit paths too, so the hook skips them."""
    p = path.replace(os.sep, "/")
    parts = p.split("/")
    return "ko" in parts[:-1] or p.endswith(".ko.md")


def main(argv):
    files = argv[1:] if len(argv) > 1 else default_targets()
    violations = 0
    for f in files:
        if not f.endswith(".md"):
            continue
        if is_translation(f):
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
