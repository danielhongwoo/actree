#!/usr/bin/env python3
"""Drop waived and vendored code-quality alerts from CodeQL SARIF files.

Usage: filter_sarif.py [--prefix DIR/]... FILE_OR_DIR...

Two kinds of results are removed before the SARIF is uploaded:

1. Results waived in the source with a `// codeql[rule-id] reason` comment on
   the line before (the CodeQL alert-suppression query marks them with an
   "inSource" suppression). Code scanning does not act on that mark by
   itself, so they are removed here.
2. Non-security results in vendored code, as described below.

The CodeQL workflow analyzes whatever the build compiles, which includes the
vendored third-party sources. Their code-quality findings (commented-out
code, goto, unused variables, ...) are not ours to fix and bury the alerts in
project code, so this script removes them from the SARIF before it is
uploaded. Security findings in vendored code stay: that code parses untrusted
input and a real vulnerability there must remain visible.

A vendored result is removed only when all of these hold:
  - its primary location is under one of the --prefix directories
    (default: third_party/), and
  - its rule is found in the SARIF rule metadata, and
  - the rule is not a security rule (no "security" tag and no
    "security-severity" property).
Anything else is kept, so an unexpected SARIF shape leaves alerts visible
rather than hiding them. Each FILE is rewritten in place; a DIR means every
*.sarif file directly inside it.
"""

import argparse
import json
import pathlib
import sys


def rule_table(run):
    """Maps rule id -> rule descriptor over the driver and all extensions."""
    table = {}
    tool = run.get("tool", {})
    components = [tool.get("driver", {})] + list(tool.get("extensions", []))
    for component in components:
        for rule in component.get("rules", []):
            rule_id = rule.get("id")
            if rule_id is not None:
                table.setdefault(rule_id, rule)
    return table


def is_security_rule(rule):
    properties = rule.get("properties", {})
    return ("security" in properties.get("tags", [])
            or "security-severity" in properties)


def primary_uri(result):
    locations = result.get("locations") or []
    if not locations:
        return None
    physical = locations[0].get("physicalLocation", {})
    return physical.get("artifactLocation", {}).get("uri")


def is_waived_in_source(result):
    suppressions = result.get("suppressions") or []
    return any(s.get("kind") == "inSource" for s in suppressions)


def is_vendored_quality(result, rules, prefixes):
    uri = primary_uri(result)
    if uri is None or not any(uri.startswith(p) for p in prefixes):
        return False
    rule_id = result.get("ruleId") or result.get("rule", {}).get("id")
    rule = rules.get(rule_id)
    if rule is None:
        return False
    return not is_security_rule(rule)


def filter_file(path, prefixes):
    sarif = json.loads(path.read_text(encoding="utf-8"))
    kept = waived = vendored = 0
    for run in sarif.get("runs", []):
        rules = rule_table(run)
        remaining = []
        for result in run.get("results", []):
            if is_waived_in_source(result):
                waived += 1
            elif is_vendored_quality(result, rules, prefixes):
                vendored += 1
            else:
                remaining.append(result)
        kept += len(remaining)
        run["results"] = remaining
    path.write_text(json.dumps(sarif), encoding="utf-8")
    print(f"{path}: kept {kept}, dropped {waived} waived in source and "
          f"{vendored} non-security alert(s) under {', '.join(prefixes)}")


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--prefix", action="append", default=None,
                        help="vendored directory, relative to the repository "
                             "root, with a trailing slash "
                             "(default: third_party/)")
    parser.add_argument("paths", nargs="+", type=pathlib.Path)
    args = parser.parse_args()
    prefixes = args.prefix or ["third_party/"]

    files = []
    for path in args.paths:
        if path.is_dir():
            files.extend(sorted(path.glob("*.sarif")))
        else:
            files.append(path)
    missing = [str(f) for f in files if not f.is_file()]
    if not files or missing:
        print("error: no SARIF file found"
              + (f": {', '.join(missing)}" if missing else ""),
              file=sys.stderr)
        return 1
    for path in files:
        filter_file(path, prefixes)
    return 0


if __name__ == "__main__":
    sys.exit(main())
