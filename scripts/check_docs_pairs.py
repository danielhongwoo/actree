#!/usr/bin/env python3
"""Check that every doc under docs/ and docs-for-agent/ has both languages.

Under `docs/` and `docs-for-agent/` the Korean text is authoritative at
`<name>.md` and the English translation is the sibling `<name>.en.md` (see
CLAUDE.md "Documentation rules"). This checks that:

  1. every Korean `<name>.md` has its `<name>.en.md` sibling, and every
     `<name>.en.md` has its Korean `<name>.md`;
  2. each `.en.md` opens (title, then the first paragraph) with the
     translation note naming its Korean original:
       *This is the English translation of the Korean original
       [<name>.md](<name>.md). On any divergence the Korean wins.*
  3. no Korean `<name>.md` is left without any Hangul, which would mean
     English text was put in the authoritative file by mistake.

Usage:
  python3 scripts/check_docs_pairs.py
Exits 1 and prints each problem if any; 0 otherwise.
"""
import glob
import os
import re
import sys

DOC_DIRS = ("docs", "docs-for-agent")
HANGUL = re.compile(r"[가-힣]")


def note_for(original):
    return ("*This is the English translation of the Korean original "
            "[%s](%s). On any divergence the Korean wins.*"
            % (original, original))


def first_paragraph_after_title(text):
    lines = text.splitlines()
    i = 0
    while i < len(lines) and not lines[i].startswith("# "):
        i += 1
    i += 1
    while i < len(lines) and not lines[i].strip():
        i += 1
    para = []
    while i < len(lines) and lines[i].strip():
        para.append(lines[i].strip())
        i += 1
    return " ".join(para)


def main():
    problems = []
    for d in DOC_DIRS:
        for path in sorted(glob.glob(os.path.join(d, "**", "*.md"),
                                     recursive=True)):
            if path.endswith(".en.md"):
                korean = path[:-len(".en.md")] + ".md"
                if not os.path.exists(korean):
                    problems.append("%s: no Korean original %s"
                                    % (path, korean))
                text = open(path, encoding="utf-8").read()
                want = note_for(os.path.basename(korean))
                if first_paragraph_after_title(text) != want:
                    problems.append("%s: does not open with the translation "
                                    "note:\n    %s" % (path, want))
            else:
                english = path[:-len(".md")] + ".en.md"
                if not os.path.exists(english):
                    problems.append("%s: no English translation %s"
                                    % (path, english))
                text = open(path, encoding="utf-8").read()
                if not HANGUL.search(text):
                    problems.append("%s: Korean original contains no Korean"
                                    % path)
    for p in problems:
        print(p)
    if problems:
        print("\n%d doc pair problem(s)." % len(problems))
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
