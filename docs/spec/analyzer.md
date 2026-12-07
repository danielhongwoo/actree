# spec: analyzer (static analyzer)

<!-- status: scaffold (draft, node manifest is a prerequisite). Focused on purpose, scope, and open questions. -->

## Purpose

선언적 BT(JSON)를 **실행하지 않고 검사하여** 문제를 조기에 발견하는 린터다.
CI와 웹 에디터(인라인 경고)에 연결된다.

## Scope and non-goals

- **Scope**: 아래의 검사 항목들과 그 심각도 분류.
- **Non-goals**: 런타임 동작 검증(= runner), 일반적인 타입 추론(매니페스트
  선언 범위 안에서만).

## Checks (severity error/warning)

- 정의되지 않은 노드 타입 (error) - 매니페스트 없이도 가능
- 포트 존재 여부/타입 불일치 (error) - 매니페스트 필요
- 블랙보드 def-use: 읽기만 하고 쓰지 않는 키 = 미초기화 (error); 쓰기만 하고
  읽지 않는 키 = 미사용 (warning) - 매니페스트 필요
- 서브트리 경계(`remap`)를 가로지르는 데이터 흐름 검증 (error) - 매니페스트 필요
- 무한 재시도 패턴 (`-1` 등) (warning, 휴리스틱)
- 실패 처리 누락 (Fallback 없이 FAILURE가 루트까지 전파됨) (warning, 휴리스틱)

## Architecture

- 순수 함수: `analyze(TreeSet definition, node registry/manifest) ->
  diagnostics`.
- 인스턴스화나 틱이 필요 없다. 이미 파싱된 트리 정의(`TreeSet`: 진입 트리와
  이름 붙은 트리들, core.md "factory and tree")를 입력으로 받는다.

## Limits

- 블랙보드 키는 문자열로 주소 지정되고 런타임에 해석되므로, 타입 검사의
  정밀도는 매니페스트 선언의 정밀도를 넘지 못한다.
- 런타임에 계산되는 키와 진짜 무한 루프(정지 문제)는 패턴/휴리스틱으로만
  탐지할 수 있다.

## Prerequisite

- 노드 매니페스트 ([tree-format.md](tree-format.md)).

## Open questions

- 심각도 커스터마이즈 (프로젝트별 규칙 on/off)
- 진단 출력 포맷 (CI용 텍스트 vs 에디터용 구조화 JSON)
- 상세 설계 - [../design-backlog.md](../design-backlog.md)
