# Protocol spec (P2 web monitor, step 1)

owner: main (local session, started 2026-11-02)
status: spec

## Resume point

`docs/spec/protocol.md` 초안 작성 중. 다음 행동: 초안 완성 -> 페르소나별
spec-reviewer 병렬 리뷰 -> blocker 해결 -> 사용자 스펙 승인.

## Decisions / context

- 범위: 모니터링 이벤트(runner -> monitor)와 로그 포맷(JSON Lines, 라이브
  스트림과 동일한 메시지)을 규범화. 제어 명령(핫 리로드/디버그/결함 주입)은
  요청/응답 봉투만 예약하고 구체 스키마는 Open questions.
- 안정적 노드 ID = 완전히 확장된 트리의 전위 순회 인덱스(루트 0). 코어가
  빌드 시 부여하고 `Tree::nodes()`가 그 순서를 따른다 - core.md에 가산적으로
  추가(백로그 8의 "안정적 노드 ID" 항목 해소).
- 틱 이음새는 와이어 포맷에서 틱 단위 메시지(`tick`)로 흡수한다: 생산자
  (runner)가 `tickOnce`를 구동하므로 코어에 onTickBegin/End 훅이 당장 필요
  없다. 수동적 기록기(호스트가 틱을 구동하는 경우)는 미결로 남긴다.
- 결정적 재실행은 이번 범위 밖(백로그 8). 목표는 타임라인 재생(스크럽).

## Next steps

1. protocol.md 초안 + core.md 가산 변경(노드 인덱스, 자식 순회)
2. 페르소나 리뷰(프로토콜/백엔드, 프런트엔드 모니터, 로보틱스 호스트, 코어
   메인테이너, 기록/리플레이 QA, 문서/프로세스) -> 수정 -> 재리뷰
3. 사용자 스펙 승인 -> 구현 범위 합의(코어 확장 + 프로토콜 인코더 + 테스트)
