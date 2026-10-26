# spec: editor (web editor)

<!-- status: scaffold (draft). Focused on purpose, scope, and open questions. Detailed behavior to be written later. -->

## Purpose

BT를 **작성/시각화/모니터링/디버깅**하는 브라우저 UI다. 설치 없이 크로스
플랫폼으로 동작하며, 유료 데스크톱 도구(Groot2)를 대체하는 자체 제작 도구다.

## Scope and non-goals

- **Scope**: 트리 그래프 편집(노드 추가/연결/삭제), 포트와 블랙보드 키 편집,
  라이브 모니터 뷰(노드 status를 색으로 표시), 리플레이 타임라인(스크럽/되감기),
  디버그 제어(일시정지/스텝/브레이크포인트/결함 주입), analyzer 경고의 인라인
  표시.
- **Non-goals**: 트리 실행(= runner), 엔진 로직(= core).

## Core concepts / data

- 편집 결과는 [tree-format.md](tree-format.md)의 JSON으로 저장/전송된다.
- 노드 팔레트와 포트 자동완성은 **노드 매니페스트**에 의존한다(tree-format
  참조).
- runner와의 라이브 연동은 [protocol.md](protocol.md)를 따른다.

## Normative behavior (to be written)

- 오프라인 편집(파일로 저장/불러오기) 모드와 attach 편집(runner에 접속해
  라이브 모니터/핫 리로드) 모드.
- 모니터/리플레이/디버그 뷰는 같은 status 전이 데이터를 공유한다.

## Open questions

- 프런트엔드 스택 선택 (TS + 그래프 라이브러리 등)
- 오프라인 편집과 attach 편집 사이의 경계와 전환
- 매니페스트 기반 자동완성/검증의 범위
- 디버그 UI와 runner 제어 명령의 매핑 -
  [../design-backlog.md](../design-backlog.md)
