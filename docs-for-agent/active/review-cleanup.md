# Repo-wide review and cleanup

owner: main (local session, started 2026-12-08)
status: in progress

## Resume point

코드와 문서 전체를 영역별로 검토해 정리하는 중. 영역마다 정리 -> 독립 검토 ->
빌드/테스트 -> 로컬 커밋 순서로 진행한다.

## Decisions / context

사용자가 정한 원칙(2026-12-08):

- 범위: 코드(include/, src/, tests/, examples/, scripts/, CI) + 문서 전체
  (docs/, docs-for-agent/, 스펙 포함).
- 대상: 의미 없는 주석, 너무 장황한 주석, 중복.
- 수정 권한: 주석/문서 정리와 동작이 바뀌지 않는 리팩터링까지. 버그와 설계
  문제는 고치지 않고 목록으로 보고한다.
- 커밋: 논리 단위로 로컬 커밋만 한다. 푸시하지 않는다(사용자가 검토 후 결정).
- 스펙은 규범 내용을 바꾸지 않는다. 한국어 문서를 고치면 `.en.md`도 같이 고친다.

## Next steps

1. 영역별 정리(공개 헤더, src, tests, examples/scripts/CI, 스펙, 그 밖의 문서)
2. 영역별 독립 검토(정보 손실, 의미 변경 여부)
3. 전체 검사(빌드, 테스트, 포맷, clang-tidy, 커버리지, 문서 검사) 후 보고
