# Repo-wide review and cleanup

*This is the English translation of the Korean original [review-cleanup.md](review-cleanup.md). On any divergence the Korean wins.*

owner: main (local session, started 2026-12-08)
status: in progress

## Resume point

Reviewing and cleaning up all code and docs, area by area. Each area goes
through cleanup -> independent review -> build/test -> local commit.

## Decisions / context

Principles set by the user (2026-12-08):

- Scope: code (include/, src/, tests/, examples/, scripts/, CI) and all docs
  (docs/, docs-for-agent/, including the specs).
- Targets: meaningless comments, overly verbose comments, duplication.
- Allowed changes: comment/doc cleanup and behavior-preserving refactoring.
  Bugs and design problems are not fixed, only reported as a list.
- Commits: local commits per logical unit only. No push (the user decides
  after reviewing).
- Specs keep their normative content. A Korean doc edit is mirrored in the
  `.en.md` sibling.

## Next steps

1. Cleanup per area (public headers, src, tests, examples/scripts/CI, specs,
   other docs)
2. Independent review per area (information loss, meaning changes)
3. Full checks (build, tests, format, clang-tidy, coverage, doc checks), then
   report
