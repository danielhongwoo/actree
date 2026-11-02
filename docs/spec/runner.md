# spec: runner (execution host)

<!-- status: scaffold (draft). Focused on purpose, scope, and open questions. Detailed behavior to be written later. -->

## Purpose

빌드된 BT를 로드해 실행(틱)하고, 외부(editor/monitor)에 **관찰과 제어**를
노출하는 호스트 프로세스다.

## Scope and non-goals

- **Scope**: 트리 로드, 틱 루프 구동, status 전이 로깅, 라이브 모니터 스트림,
  리플레이용 로그 기록, 원격 제어(핫 리로드), (이후) 대화형 디버거, 결함 주입.
- **Non-goals**: 노드 로직(= core), UI 렌더링(= editor), 메시지 포맷 정의
  (= [protocol.md](protocol.md)).

## Core premises (defined in core.md)

- **status 변경 콜백/시그널**: 노드 status 전이를 (틱 인덱스, 노드, 이전/새
  status)로 보고하는 훅이며, tick time은 틱당 한 번 읽는다(core.md "Time").
  모니터 스트림과 리플레이 로그의 원천이다. 와이어에서는 노드를 코어의 노드
  인덱스로 가리킨다([protocol.md](protocol.md)).
- **틱 전 오버라이드 훅**: 틱 직전에 값을 주입해 실제 틱을 대체한다.
  브레이크포인트와 결함 주입의 공통 메커니즘이다.

## Normative behavior (to be written)

- 로드: 단일 문서 트리는 `createTreeFromJson`으로; 여러 파일로 나뉜 트리는 그
  진입 파일로부터 `createTreeFromFile`로(`include`를 따라간다). 둘 다 `Tree`를
  낳는다.
- 틱 루프: 주기적 `tickOnce()`; 각 틱의 status 변화를 로그/스트림으로
  내보낸다(protocol.md의 틱 단위 메시지).
- 핫 리로드: 새 JSON을 받으면 데이터 주도 재빌드(등록된 노드 팔레트로부터
  재빌드). 프로세스는 유지하되 **트리를 재시작한다**(진행 중 상태는 보존하지
  않음). 값/파라미터 편집은 재시작 없이 적용하는 것을 목표로 한다. `.so`
  방식은 선택 사항이다.
- (TBD) 디버거 제어 게이트, 그리고 결함 주입이 적용되는 지점.

## Interface

- 외부 통신은 [protocol.md](protocol.md)를 따른다(기본 라이브 바인딩은
  WebSocket, 로그는 JSON Lines - protocol.md "Transport bindings").

## Open questions

- C++ 웹 서버/소켓 라이브러리 선택 (uWebSockets 등)
- 로그 보존/로테이션 정책(포맷 자체는 protocol.md가 정한다)
- 핫 리로드 안전성(트리 교체 시 진행 중 상태 처리)
- 대화형 디버거(일시정지 중 시간 정책 포함; 시계 메커니즘은 core.md "Time"에
  있음) / 결함 주입 설계 - [../design-backlog.md](../design-backlog.md)
- 단일 세션 vs 다중 관찰자, 그리고 제어 권한
