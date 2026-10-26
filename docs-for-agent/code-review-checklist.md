# Code review checklist

`actree` 코드 변경(`include/`, `src/`, `tests/`, `examples/`의 C++)을 리뷰하기
위한 공통 기준. 사람 리뷰어와 `code-reviewer` 서브에이전트가 모두 이 목록을
쓰므로, 여기서 "좋은 변경"이 무엇을 뜻하는지에 대한 단일 진실 공급원이다. 스펙
리뷰 체크리스트를 보완한다: 스펙은 코드보다 먼저 리뷰되고, 코드는 승인된 스펙에
대해 리뷰된다.

리뷰어는 각 발견을 **blocker**(변경이 완료되기 전에 반드시 해결하거나 명시적으로
정당화해야 함 - 리뷰 게이트는 블로킹이다) 또는 **minor**(고칠 가치는 있지만
게이트는 아님)로 분류한다. 모든 발견은 `file:line`을 인용하고 구체적인 수정안을
제시하는 것이 좋다. 막연한 우려보다 구체적인 실패 시나리오("빈 자식 목록이면
Sequence가 end()를 역참조한다")를 선호한다.

## Lenses

### A. Spec conformance

- 코드는 `docs/spec/` 아래의 승인된 스펙 - 동작, 인터페이스 이름, 계약 - 을
  구현한다. 스펙이 진실 공급원이다; 스펙을 먼저 바꾸지 않은 이탈은 blocker다.
- 규범 동작이 일치한다: status 규칙(Idle/Running/Success/Failure, Idle 반환
  없음), control/decorator 반환 규칙, 블랙보드/포트와 스코프 해석, 서브트리
  확장(미지의 이름/순환/깊이 빌드 오류), 그리고 관찰/계측 계약.
- 공개 API 이름이 스펙과 일치한다(예: `TreeNode`, `ActionTreeFactory`,
  `createTreeFrom*`, `Result<T>`).

### B. Error handling and exception posture

- 예상되는 실패는 던지지 않고 값(`Result<T>`)으로 반환한다
  (cpp-coding-guidelines 1절과 3.2절).
- 예외는 계약 위반(fail fast)에서만, 그리고 신뢰할 수 없는 경계(사용자 노드의
  `tick()`)에서만 쓰며, 경계에서는 잡아서 정의된 결과(`Status::Failure`)로
  변환한다.
- 규칙이 요구하는 곳에 `noexcept`(소멸자, 이동, 콜백/훅 경계 - 3.3절); 워커
  스레드나 `noexcept` 경계 밖으로 예외가 빠져나가지 않는다(-> `std::terminate`).
- 실패할 수 있는 반환은 `[[nodiscard]]`다.

### C. Memory and resource safety

- 틱/중단 경로에서 동적 할당이 없다; 할당은 트리 빌드 시점에 선행된다(3.1절).
  예측 가능한 메모리, 틱마다 힙을 휘젓지 않음.
- RAII와 명확한 소유권: `Tree`가 `unique_ptr`로 노드를 소유한다;
  control/decorator 노드는 소유하지 않는 raw 포인터를 가진다. 누수 없음, 댕글링
  없음, use-after-free 없음.
- Rule of 0/5; 멤버 초기화; 생성자/소멸자 안에서 가상 호출 없음.
- `ThreadedActionNode`는 소멸/중단 전에 워커를 join한다; 소유자는 실행 중인
  노드를 파괴하기 전에 중단한다.

### D. Restricted constructs (MISRA C++:2023-informed, section 3)

- `std::any` 없음; 블랙보드 값은 한정된 `std::variant` 타입 집합 안에 머문다.
  RTTI에 의존하지 않는다.
- 인터페이스, 함수 포인터, 또는 템플릿으로 충분한 곳에 `std::function`을 쓰지
  않는다(3.5절); 계측 훅은 타입 소거된 호출 가능 객체가 아니라 옵저버
  인터페이스를 쓴다.
- 무한정 재귀 없음; 파싱/빌드는 (완전히 확장된 트리에 대해) 최대 깊이를 강제하고
  틱 순회는 그 안에 머문다(3.4절).
- C 스타일 캐스트, `reinterpret_cast`, `const_cast` 없음(3.7절); 빠짐없는
  switch; 정해진 관례에 따른 센티널/정수.

### E. Concurrency (only where threads are involved)

- 코어 틱 루프는 단일 스레드로 유지된다; `ThreadedActionNode`만이 워커를
  도입한다.
- 워커는 블랙보드를 절대 건드리지 않는다; 입력은 틱 스레드에서 스냅샷하고, 결과는
  틱 스레드에서 쓴다; `halt()`는 협조적이다(신호 후 join).
- 데이터 레이스 없음; 스레드를 넘나드는 공유 상태는 동기화되거나 위 계약에 의해
  회피된다.

### F. Tests

- 테스트는 스펙의 규범 동작과 경계 사례를 다룬다: 빈 자식, Idle일 때 vs
  Running일 때의 `halt()`, 종료/래치된 결과 이후의 재틱, `Result` 오류 경로,
  스코프 격리와 양방향 리매핑, 서브트리 확장과 미지의 이름/순환/깊이 빌드 오류,
  그리고 (구현된 경우) 계측의 on-change/halt/forced-result 동작.
- 테스트는 단지 실행만 하는 것이 아니라 동작을 단언한다. 결정적이다(스레드
  테스트는 한정되어 있고 join한다).
- 버그 수정에는 수정 없이는 실패하는 테스트가 따라온다.
- **커버리지는 진단이지 목표가 아니다.** 백분율 할당량은 없다; 100%를 좇지
  않는다. 반드시 다루어야 하는 것(MUST): 모든 규범 동작과 모든 오류 경로(각
  `Result::failure`와 `LogicError`). 면제되는 것: 방어적인 `// unreachable` /
  `default:` 분기, 사소한 접근자와 `= default` 멤버, 벤더링한 서드파티 코드,
  그리고 `terminate`/OOM 경로. 커버리지 하락은 테스트되지 않은 경로를 찾아서
  "다룬다"(규범/오류 경로) 또는 "면제한다"(위 항목 중 하나)를 결정하라는
  신호이지 - 약한 테스트로 숫자를 부풀리라는 신호가 결코 아니다.
  `scripts/coverage.sh`를, 그리고 한 변경에 대해서는 `scripts/coverage_diff.sh`를
  실행하면 변경이 어떤 줄을 구체적으로 커버하지 못했는지 볼 수 있다. pre-commit
  훅은 `coverage_diff.sh`를 실행하고 커버되지 않은 변경 줄이 있으면 커밋을
  막는다; 의도적으로 면제한 줄은 `ACTREE_SKIP_COVERAGE=1`로 우회한다.

### G. Style and clarity

- Google C++ Style(포매팅과 네이밍), clang-format으로 적용; const 정확성;
  최소한의 깔끔한 공개 헤더.
- 변경이 주변 코드처럼 읽힌다: 관용구, 네이밍, 주석 밀도가 맞는다. 불필요한
  복잡성 없음.
