# spec: protocol (runner <-> editor) [contract]

<!-- status: scaffold (draft). Focused on purpose, scope, and open questions. -->

## Purpose

실행 호스트(runner)와 웹 에디터/모니터(editor) 사이의 **메시지 및 로그 포맷
계약**이다. 이 계약 덕분에 두 컴포넌트가 독립적으로 발전할 수 있다.

## Scope and non-goals

- **Scope**: 모니터링 이벤트(status 전이), 로그 포맷(리플레이용), 제어
  명령(핫 리로드, 디버그, 결함 주입).
- **Non-goals**: UI 동작(= editor), 실행 로직(= runner).

## Message classes (to be written)

- **Monitoring (runner -> editor)**: status 전이 이벤트. 최소 필드(제안): 틱
  인덱스, 노드 uid, 이전 status, 새 status; tick time은 틱당 한 번 실린다
  (미결: 그 직렬화 형태, core.md "Time" 참조).
- **Log**: status 전이를 파일에 기록한다(제안: JSON Lines, 한 줄에 전이
  하나). 리플레이를 위해 라이브 스트림과 같은 데이터를 공유한다.
- **Control (editor -> runner)**: 핫 리로드(새 트리 JSON), 디버그
  (일시정지/재개/스텝/브레이크포인트), 결함 주입(대상 + 트리거 + 주입할
  결과).

## Open questions

- 전송(WebSocket 가정)과 인코딩(JSON)
- 메시지 스키마와 버저닝(호환성 관리)
- 초기 스냅샷(접속 시 현재 트리 구조/상태 전달)
- 제어 명령의 권한/인증
- 디버그/결함 주입 명령의 구체적 스키마 -
  [../design-backlog.md](../design-backlog.md)
