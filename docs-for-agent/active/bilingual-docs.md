# Bilingual docs (English authoritative, Korean translation)

owner: main session
status: foundation done; prd/overview/core translated + reviewed; rest later

## Decision

Docs become bilingual: English is the single source of truth, Korean is a
translation that follows it (on divergence, English wins). Scope: the
requirements (prd) and the design specs. Convention:
- requirements: `docs/requirements/prd.md` (en) + `docs/requirements/prd.ko.md`
  (ko, `.ko.md` suffix).
- specs: `docs/spec/<name>.md` (en) + `docs/spec/ko/<name>.md` (ko, in a `ko/`
  subdir mirroring the English file names).

## Resume point

Foundation is in place (one commit pending user approval):
- `docs/prd.md` -> `docs/requirements/prd.md` (git rename); all references fixed
  (README, CLAUDE.md, spec-reviewer agent, hook, tasks, spec-review-checklist,
  features, design-backlog). Bare prose mentions of "prd.md" left as-is
  (filename unchanged).
- `scripts/check_docs_ascii.py`: exempts Korean translation files (any `ko/`
  directory or `*.ko.md`), applied even to explicit paths so the hook skips
  them. Verified (is_translation unit check + full scan pass).
- `.claude/hooks/sdd_checks.py`: requirements reminder path updated to
  `docs/requirements/prd.md`; translation files (`ko/`, `*.ko.md`) now get an
  `[i18n]` "keep faithful to English" reminder instead of the spec-sync one.
- `CLAUDE.md`: "Bilingual docs" policy added; Language/characters + Check
  bullets updated.
- Memory `docs-ascii-only` updated with the exemption.

**Policy (user, 2026-10-24):** translate a doc only after its English is
reviewed/stable, not on every change, to avoid throwaway re-translation during
review churn. The Korean may lag; the English is authoritative.

**Now translating (user, 2026-10-24), in this order:** prd -> spec/overview ->
spec/core (judged stable enough). The remaining specs are left for later; this
is not a bulk translation.

## Translation order (en -> ko)

Done (translated + reviewed by a separate agent, no blockers):
- [x] docs/requirements/prd.md    -> docs/requirements/prd.ko.md   (55 lines)
- [x] docs/spec/overview.md       -> docs/spec/ko/overview.md      (44)
- [x] docs/spec/core.md           -> docs/spec/ko/core.md          (435)

Later (remaining specs, translate when their English is stable / on request):
- [ ] docs/spec/protocol.md       -> docs/spec/ko/protocol.md      (34)
- [ ] docs/spec/analyzer.md       -> docs/spec/ko/analyzer.md      (49)
- [ ] docs/spec/editor.md         -> docs/spec/ko/editor.md        (39)
- [ ] docs/spec/runner.md         -> docs/spec/ko/runner.md        (48)
- [ ] docs/spec/tree-format.md    -> docs/spec/ko/tree-format.md   (209)

Process per doc: a translator agent writes the Korean file (faithful to the
English, same structure/headings/anchors, code and identifiers untranslated);
then a separate reviewer agent checks accuracy, completeness, terminology
consistency, and formatting against the English source. Resolve blockers, then
commit (small batches or one-by-one).

## Notes / conventions for translators

- Keep all code blocks, identifiers, file paths, JSON keys, and node type names
  verbatim (English). Translate prose only.
- Preserve heading structure and any cross-reference link targets (links still
  point at the English docs unless a Korean counterpart exists).
- Korean files are UTF-8 and exempt from the ASCII check; do not ASCII-ize them.
- The English remains authoritative: if a translation reveals an error/ambiguity
  in the English, fix the English first, then translate.
