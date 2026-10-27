#!/usr/bin/env python3
"""Check the relative links in the project's markdown docs.

For every markdown link `[text](target)` outside code (fenced blocks and
inline code spans are ignored), this checks:

  1. the target file or directory exists (relative to the linking file);
  2. a `#fragment` names a heading in the target markdown file (GitHub's
     anchor rules: lowercase, punctuation dropped, spaces -> `-`, repeats get
     `-1`, `-2`, ...);
  3. the language direction under `docs/` and `docs-for-agent/`
     (see CLAUDE.md "Documentation rules"): a Korean doc (`<name>.md`) links to
     the Korean files, and an English translation (`<name>.en.md`) links to the
     `.en.md` siblings. Only links between docs in those directories are held
     to this rule.

External links (http, https, mailto) are not fetched.

Usage:
  python3 scripts/check_docs_links.py [FILE ...]
If no FILE is given, scans every tracked-style markdown file: README.md,
CLAUDE.md, and the markdown under docs/, docs-for-agent/, examples/, and
.claude/. Exits 1 and prints each problem if any link is broken; 0 otherwise.
"""
import glob
import os
import re
import sys

DOC_DIRS = ("docs/", "docs-for-agent/")

LINK = re.compile(r"!?\[(?:[^\]\\]|\\.)*\]\(([^()\s]+)(?:\s+\"[^\"]*\")?\)")
FENCE = re.compile(r"^\s*(```|~~~)")
INLINE_CODE = re.compile(r"(`+)(?:(?!\1).)+?\1")
HEADING = re.compile(r"^\s{0,3}(#{1,6})\s+(.*?)\s*#*\s*$")
HTML_ANCHOR = re.compile(r"<a\s+(?:name|id)=\"([^\"]+)\"")


def default_targets():
    files = [p for p in ("README.md", "CLAUDE.md") if os.path.exists(p)]
    for d in ("docs", "docs-for-agent", "examples", ".claude"):
        files += glob.glob(os.path.join(d, "**", "*.md"), recursive=True)
    return sorted(f for f in files if "/worktrees/" not in f)


def prose_lines(text):
    """Yields (line_number, line) for lines outside fenced code blocks, with
    inline code spans blanked out."""
    in_fence = None
    for n, line in enumerate(text.splitlines(), 1):
        m = FENCE.match(line)
        if m:
            if in_fence is None:
                in_fence = m.group(1)
            elif m.group(1) == in_fence:
                in_fence = None
            continue
        if in_fence is None:
            yield n, INLINE_CODE.sub(lambda c: " " * len(c.group(0)), line)


def slug(heading):
    """GitHub's heading anchor."""
    s = re.sub(r"`|\*\*|__|\[|\]\([^)]*\)", "", heading)  # code/emphasis/links
    s = s.strip().lower()
    s = re.sub(r"[^\w\- ]", "", s)
    return s.replace(" ", "-")


_anchor_cache = {}


def anchors(path):
    if path not in _anchor_cache:
        found = set()
        counts = {}
        text = open(path, encoding="utf-8").read()
        in_fence = None
        for line in text.splitlines():
            m = FENCE.match(line)
            if m:
                if in_fence is None:
                    in_fence = m.group(1)
                elif m.group(1) == in_fence:
                    in_fence = None
                continue
            if in_fence is not None:
                continue
            h = HEADING.match(line)
            if h:
                base = slug(h.group(2))
                n = counts.get(base, 0)
                counts[base] = n + 1
                found.add(base if n == 0 else "%s-%d" % (base, n))
            for a in HTML_ANCHOR.findall(line):
                found.add(a)
        _anchor_cache[path] = found
    return _anchor_cache[path]


def in_doc_dirs(path):
    p = os.path.relpath(path).replace(os.sep, "/")
    return p.startswith(DOC_DIRS)


def check_file(path):
    problems = []
    text = open(path, encoding="utf-8").read()
    src_is_en = path.endswith(".en.md")
    for n, line in prose_lines(text):
        for m in LINK.finditer(line):
            target = m.group(1)
            if re.match(r"^[a-z][a-z0-9+.-]*:", target):  # http:, mailto:, ...
                continue
            file_part, _, frag = target.partition("#")
            if file_part:
                resolved = os.path.normpath(
                    os.path.join(os.path.dirname(path), file_part))
            else:
                resolved = path
            where = "%s:%d" % (path, n)
            if not os.path.exists(resolved):
                problems.append("%s: broken link -> %s" % (where, target))
                continue
            if frag and resolved.endswith(".md") and os.path.isfile(resolved):
                if frag not in anchors(resolved):
                    problems.append("%s: no heading for anchor -> %s"
                                    % (where, target))
            if (file_part and resolved.endswith(".md")
                    and in_doc_dirs(path) and in_doc_dirs(resolved)):
                dst_is_en = resolved.endswith(".en.md")
                own_original = resolved == os.path.normpath(
                    path[:-len(".en.md")] + ".md")
                if src_is_en and not dst_is_en and not own_original:
                    problems.append("%s: English doc links to Korean file -> %s"
                                    " (link the .en.md sibling)"
                                    % (where, target))
                elif not src_is_en and dst_is_en:
                    problems.append("%s: Korean doc links to English file -> %s"
                                    " (link the Korean file)"
                                    % (where, target))
    return problems


def main(argv):
    targets = argv[1:] or default_targets()
    problems = []
    for p in targets:
        if p.endswith(".md") and os.path.isfile(p):
            problems += check_file(p)
    for line in problems:
        print(line)
    if problems:
        print("\n%d link problem(s)." % len(problems))
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
