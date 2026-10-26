# Spec review checklist

`actree` 스펙([`docs/spec/`](../docs/spec) 아래의 문서)을 리뷰하기 위한 공통
기준. 사람 리뷰어와 `spec-reviewer` 서브에이전트가 모두 이 목록을 쓰므로, 여기서
"좋은 스펙"이 무엇을 뜻하는지에 대한 단일 진실 공급원이다.

리뷰어는 각 발견을 **blocker**(스펙이 완료되기 전에 반드시 해결하거나 명시적으로
정당화해야 함 - 리뷰 게이트는 블로킹이다) 또는 **minor**(고칠 가치는 있지만
게이트는 아님)로 분류한다. 모든 발견은 해당 절을 인용하고 구체적인 수정안을
제시하는 것이 좋다.

## Lenses

### A. Template completeness

- 공통 템플릿을 따른다: Purpose / Scope and non-goals / Core concepts /
  Normative behavior / Interface / Open questions.
- 각 절이 존재하고 실질적인 내용이 있다(또는 이유와 함께 명시적으로 N/A로
  표시되어 있다). 자리표시자나 빈 절을 말없이 남겨 두지 않는다.

### B. Normativity and testability

- 규범 문장은 모호하지 않고 개별적으로 테스트 가능하다(읽는 사람이 그것으로부터
  테스트를 쓸 수 있다). MUST / MUST NOT / SHOULD를 선호하고 일관되게 쓴다.
- 경계 사례에 정의된 결과가 있다: 빈 자식, Idle일 때 vs Running일 때의
  `halt()`, 래치된 결과 이후의 반복 틱, failure/`Running` 전파, 리셋 이후 재진입.
- 명세하는 동작에 대해 `Status` 상태 기계(Idle / Running / Success / Failure)에
  빈틈이 없다.

### C. Consistency with existing specs and decisions

- 용어가 BT 도메인과 기존 문서에 맞는다(Leaf / Control / Decorator 노드; `Status`
  값; 포트 / 블랙보드 용어).
- 동료 스펙(`core.md`, `tree-format.md`, 계약 문서)이나
  [`decisions.md`](../docs/decisions.md)의 확정된 결정과 모순되지 않는다.
- 이미 확정된 것을 말없이 다시 결정하지 않는다; 결정을 재검토한다면 그렇다고
  밝힌다.

### D. Feasibility and constraints (at least a shallow check)

- C++17로, 벤더링한 JSON 파서(yyjson) 외의 서드파티 의존성 없이 구현 가능하다.
- 기존 아키텍처와의 상호작용과 리스크를 고려했다: 단일 스레드 틱 모델, 블랙보드
  (한정된 `std::variant` + 뮤텍스, 복사를 반환하는 접근자),
  `ThreadedActionNode` 계약, `Result<T>` 오류 처리, 팩토리 / JSON 빌드 경로.
- 메모리 / 예외 태세를 지킨다(할당은 빌드 시점에 선행; 예외, 재귀, 동적 할당,
  `std::function`에 대한 MISRA C++:2023 기반의 제약, 그리고 `std::any` 금지).
- 새로운 제약은 모두 올바른 자리에 기록한다: 요구사항 범위는
  [`prd.md`](../docs/requirements/prd.md)에, 설계 과제는
  [`design-backlog.md`](../docs/design-backlog.md)에.

### E. Doc layering and house rules

- 설계 계층에 머문다: 구현 세부 사항 없음(스펙으로 제시되는 코드 조각, 파일
  경로, 빌드/테스트 결과, 구현 상태 없음).
- 상위 계층 문서는 하위 계층 문서를 참조하지 않는다.
- 한국어로 작성한다(기준 문서, 기본 파일 이름). 영어 번역 `.en.md`는 ASCII
  전용이다(`scripts/check_docs_ascii.py`로 강제한다).
- 작성 상태(status)를 다른 스펙처럼 상단에 HTML 주석(`<!-- status: ... -->`)으로
  기록했다.

### F. Scope and open questions

- 범위와 비목표가 명시적이다; 경계가 분명하다.
- 진짜 불확실한 것은 모호한 표현으로 덮어 버리지 말고 Open questions 아래에
  담는다.
