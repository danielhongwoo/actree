# spec: core (execution engine)

<!-- status: written -->

## Purpose

행동 트리를 빌드하고 실행하는 엔진의 규범 스펙이다. status, 노드 모델, 내장
노드 동작, 그리고 데이터 흐름의 계약과 불변식을 정의한다.

## Scope and non-goals

- **Scope**: status, 노드 모델과 생명주기, 내장 노드의 반환 규칙, 블랙보드/포트
  및 블랙보드 스코프, 서브트리, 시간 소스, 팩토리(다중 문서 `include` 합성 포함),
  트리 실행.
- **Non-goals**: 스크립팅/사전-사후조건, SKIPPED status,
  로깅/시각화, 그리고 아직 명세되지 않은 추가 편의 노드(`ManualSelector` 등).
  시간에 관해서는: 벽시계 또는 달력 시간, 노드별 또는 서브트리별 시계, 한 틱
  안에서 시간이 흐르는 것, 그리고 트리가 스스로 깨어날 시각을 잡는 것(마감까지
  잠드는 것).
  노드 매니페스트와 구체적인 서브트리 표현(JSON)은
  [tree-format.md](tree-format.md)에서 다룬다.

## status

```cpp
enum class Status { Idle, Running, Success, Failure };
```

- status는 **노드가 틱될 때 반환하는 값**이다. `Success`/`Failure`는 종료
  상태이고, `Running`은 진행 중(다음 틱에서 계속)을 뜻한다.
- `Idle`은 초기/리셋 상태이며 **반환 값으로 사용되지 않는다**. `tick()`이
  `Idle`을 반환하면 `executeTick()`은 `LogicError`를 던진다(계약 위반).
- 부모는 자식의 반환 값으로부터 자신의 동작을 결정한다. 루트의 반환 값이 그
  틱에 대한 트리의 결과다.

## Node model

- 모든 노드는 `TreeNode`을 상속한다. 핵심 인터페이스:
  - `Status executeTick()`: `tick()`을 호출하고 그 결과를 status로 기록한다
    (유일한 공개 실행 경로).
  - `virtual Status tick()` (protected, 순수 가상): 각 노드의 실제 동작.
  - `virtual void halt()`: 노드를 어떤 status에서든 - `Running`이든 유지된
    종료 결과든 - `Idle`로 리셋하고, `Idle`이 아닌 모든 자손을 중단한다. 이미
    `Idle`인 노드에 대해서는 no-op다. 이것이 아래 내장 규칙들이 가리키는 일반
    halt 계약이다. (노드는 자신의 규칙이 그렇게 정하면 `halt()`를 가로질러
    래치된 종료 결과를 유지할 수 있다(MAY). `RunOnce`가 그렇게 하는 유일한 내장
    노드로, 리셋하지 않고 종료 status에 머문다 - 아래 그 규칙 참고.)
  - `status()`, `name()`, `uid()`, `index()`, `category() -> NodeCategory`,
    `registrationId()`, `config()`. `config()`는 노드에 설정된 포트 맵(포트 이름
    -> `NodeDef`에 담긴 그대로의 문자열; 리터럴 또는 블랙보드 참조 `{key}`;
    JSON 리터럴을 문자열로 바꾸는 규칙은 [tree-format.md](tree-format.md)의
    몫이다)과 노드가 속한 블랙보드 스코프를 노출한다. `SubTree` 노드의 포트 맵은
    비어 있다(경계 리매핑은 포트가 아니라 자식 스코프의 바인딩이다 - Subtrees
    참고).
  - `childCount() -> size_t`, `child(i) const -> const TreeNode*` (읽기 전용
    구조 순회; 아래 "노드 인덱스와 구조 순회" 참고).
  - `getInput<T>(key) -> std::optional<T>`, `setOutput<T>(key, value) -> bool`.
  - `tickTime() -> std::chrono::nanoseconds`: 현재 tick time("Time" 참조).
- **카테고리(`NodeCategory`)와 자식 수 불변식**(트리 생성 시 강제):
  - `Leaf`: 자식 0개.
  - `Control`: 자식 1개 이상.
  - `Decorator`: 자식 정확히 1개.
- 자식은 `unique_ptr`를 통해 `Tree`가 소유하고, control/decorator 노드는
  소유하지 않는 raw 포인터로 자식을 가리킨다.
- **노드 인덱스와 구조 순회.** 트리의 각 노드는 빌드 시 **노드 인덱스**
  `index()`를 받는다: 완전히 확장된 노드 그래프(서브트리 확장 후)의 전위 순회
  (pre-order) 순서로 0부터 매긴 정수이며, 루트가 0이다. `SubTree` 노드 자신도
  인덱스를 받고, 그 본문의 루트는 `SubTree`의 인덱스 + 1이다. 부모의 인덱스는
  자식의 인덱스보다 항상 작고, 형제는 선언 순서대로 인덱스가 커지며, 한 노드의
  자손은 그 노드 바로 뒤의 연속 구간을 이룬다. 인덱스는 **확장된 노드 그래프**
  (루트 정의에서 각 `SubTree`를 그것이 참조하는 트리로 바꾼 것; 노드 이름,
  포트 값, 참조되지 않은 이름 붙은 트리와는 무관하다)의 전위 순서로만 정해진다.
  따라서 확장된 그래프가 같은 두 빌드는 빌드 경로(`*FromJson`, `*FromFile`,
  `*FromDefinition`의 `NodeDef`/`TreeSet`), 프로세스, 재빌드와 상관없이 같은
  인덱스 배정을 가져야 한다(MUST)(배정 규칙의 변경은 계약 변경이다 -
  [protocol.md](protocol.md) 버저닝) - 그래서 로그, 모니터,
  리플레이는 노드를 인덱스로 가리킨다. 인덱스는 확장된 그래프가 같은 동안만
  안정적이다: 정의를 구조적으로 편집하면 편집 지점 뒤의 인덱스가 달라지며, 편집
  전후의 노드를 대응시키는 것은 여기서 다루지 않는다
  ([../design-backlog.md](../design-backlog.md) 3번). 트리에 속하지 않는 노드의
  `index()`는 0이다(의미 없음). `uid()`는 진단용 프로세스 로컬 식별자이며, 한
  트리 안에서의 고유성이나 프로세스/재빌드를 가로지르는 안정성은 보장하지
  않는다; 노드 식별에는 `index()`를 쓰는 것이 좋다(SHOULD). 노드는 자식을
  `childCount()` / `child(i)`로 노출한다: Leaf 노드는 0개, `i`는 자식 순서(=
  인덱스 순)이며, 범위 밖의 `i`에는 `nullptr`를 반환해야 한다(MUST). `index()`,
  `category()`, `childCount()`, `child(i)`는 할당하지 않고 예외를 던지지 않으며
  (MUST NOT), const 노드를 돌려주는 읽기 전용 순회이므로 옵저버와 호스트가 트리
  구조를 열거하는 데 쓸 수 있다(스레드 조건은 "Time"의 트리 스레드 규칙 참고).
  `Tree::nodes()`는 모든 노드를 담고 `nodes()[i]`의 `index()`가 `i`여야
  한다(MUST). 빌드가 끝난 뒤 트리의 구조(노드 집합, 자식 목록, 루트)를 바꾸는
  것은 계약 위반이다.

### Leaf node bases

- `ActionNode` (동기/비동기, `Running`을 반환할 수 있음), `ConditionNode`
  (항상 `Success`/`Failure`).
- `StatefulActionNode`: 비동기 표준. Idle에서는 `onStart()`, Running에서는
  `onRunning()`, Running 중 halt 시 `onHalted()`. 어느 것도 `Idle`을 반환할 수
  없다.
- `SimpleActionNode`/`SimpleConditionNode`: `std::function<Status(TreeNode&)>`
  래퍼.
- `ThreadedActionNode`: 틱 단위로 쪼갤 수 없는 진짜 블로킹 호출을 위한 옵트인
  액션이다. 아래 "Threaded actions"를 참조하라.

### Threaded actions (ThreadedActionNode)

기본 비동기 모델은 틱 기반(`StatefulActionNode`)이고 엔진 코어는 단일
스레드다. `ThreadedActionNode`는 **블로킹이면서 틱에 걸쳐 쪼갤 수 없는**
작업(블로킹 syscall, 느린 동기 라이브러리 호출)을 위한 **옵트인** 예외다. 그
작업을 워커 스레드에서 실행하고, 그동안 틱 루프는 계속 돌면서 완료를 폴링한다.

계약(규범):

- **블랙보드 접근은 틱 스레드에 머문다**: 워커는 블랙보드를 건드리면 안 된다.
  입력은 작업이 시작될 때 틱 스레드에서 스냅샷으로 떠지고, 결과는 작업이
  완료될 때 틱 스레드에서 블랙보드에 쓰인다. (블랙보드는 내부적으로도 동기화되어
  있으나, 이 계약은 그것에 의존하는 대신 워커/틱 데이터 흐름을 명시적으로
  유지한다.)
- **시간은 틱 스레드에 머문다**: 워커는 `tickTime()`을 호출하거나 트리의 시계를
  읽으면 안 된다("Time" 참조). 대신 입력 스냅샷과 함께 틱 스레드에서 잡아 둔 값을
  쓴다.
- **큰 데이터는 사이드 채널로**: 블랙보드는 작은 제어 데이터를 나른다. 대량
  데이터는 사용자 소유의 사이드 채널(예: 불변 스냅샷에 대한 `shared_ptr`)을 통해
  워커로/워커로부터 전달되며, 그 스레드 안전성은 사용자의 책임이다.
- **Halt는 협력적이다**: `halt()`는 취소를 알린 다음 워커를 조인한다. 스레드는
  강제로 죽일 수 없다. 블로킹 호출이 취소될 수 없으면 `halt()`는 워커가
  반환할 때까지 블록된다 - 따라서 `ThreadedActionNode`는 취소 가능하거나
  경계가 있는 작업만 감싸야 한다. 트리 halt, 핫 리로드, 셧다운은 실행 중인
  워커를 먼저 조인해야 한다.
- **예외**: 예외가 워커 스레드를 탈출해서는 안 된다(그러면 `std::terminate`가
  호출된다). 워커가 예외를 잡아 `Status::Failure`를 보고한다.
- **결과 지연**: 완료는 워커가 끝나는 순간이 아니라 다음 틱(노드가 폴링될 때)에
  트리에 보이게 된다.
- **수명 주기 훅과 스레드 친화성**: `onStart()`는 워커를 띄우는 틱에, `work()`가
  시작되기 전에 틱 스레드에서 실행된다. `work()`는 워커 스레드에서 실행된다.
  `onComplete(result)`는 완료를 관찰하는 틱에, `work()`가 반환한 뒤 그 결과와
  함께 틱 스레드에서 실행된다(`work()`가 예외를 던졌거나 `Idle`을 반환했으면
  `Failure`). `halt()`로 끝난 활성화는 `onComplete()`에 결코 도달하지 않으며, 그
  결과는 버려진다. 입력 포트는 `onStart()`에서 읽어야 하고(MUST) 출력 포트는
  `onComplete()`에서 써야 한다(MUST) - 이 둘이 틱 스레드에서 실행되는 유일한
  훅이다. `work()`는 포트를 건드리면 안 된다(MUST NOT)(위의 블랙보드 규칙 참고).
- **종료 결과는 halt까지 유지된다**: 완료되면 노드는 종료 status를 유지하며 이후
  틱에서 워커를 다시 띄우지 않는다. `halt()`가 노드를 `Idle`로 리셋하며, 그 뒤의
  다음 틱이 새 활성화를 시작한다.

주의 사항: 워커는 입력 스냅샷에 대해 동작하며 실행 중에 이뤄진 블랙보드 변경을
보지 못한다(실행 중 반응성 없음). 각 활성화는 스레드 하나를 사용한다(경계가
있는 스레드 풀을 선호하라). 스레드 액션을 사용하는 서브트리는 더 이상 타이밍이
결정적이지 않다. 작업을 틱 단위로 쪼갤 수 있을 때는 언제나
`StatefulActionNode`를 사용하라.

## Built-in node return rules (normative)

Control 노드. 자신의 규칙이 달리 정하지 않는 한, Control 노드는 종료 status를
반환하는 틱에 모든 자식을 `Idle`로 리셋한다. 그래서 종료 결과를 유지하는
자식(예: `ThreadedActionNode`)이 부모의 다음 진입에서 그것을 재생하지 않는다.
달리 정하는 내장 노드가 하나 있다: `SequenceWithMemory`는 `Failure` 시 이미
성공한 자식들을 `Success`에 남겨 둔다(그것이 그 노드가 기억하는 진행이다).

- `Sequence`: 앞에서부터 틱한다. 자식이 `Failure`면 즉시 `Failure`(진행을
  리셋). 모두 `Success`면 `Success`. `Running` 위치를 기억한다.
- `SequenceWithMemory`: 동일하되, `Failure` 시 진행을 리셋하지 않는다: 실패한
  자식과 그 뒤의 자식들은 중단되고, 그 앞의 자식들은 `Success` status를
  유지하며, 다음 틱은 실패한 자식부터 재개한다. `Success` 시에는 `Sequence`처럼
  모든 자식이 리셋된다.
- `Fallback`: 자식이 `Success`면 즉시 `Success`. 모두 `Failure`면 `Failure`.
  `Running` 위치를 기억한다.
- `ReactiveSequence` / `ReactiveFallback`: 매 틱 처음부터 재평가한다. `Running`을
  반환하는 매 틱에서 `Running`인 자식이 아닌 모든 자식은 중단된다(그래서 이전
  틱에 `Running`이었다가 더 이상 선택되지 않는 자식은 그것을 선택 해제하는 틱에
  중단된다). 종료 결과에서는 모든 자식이 리셋된다.
- `Parallel`: 한 틱에 모든 자식을 틱한다. 성공 수 >= 성공 임계값이면 `Success`,
  실패 수 >= 실패 임계값(또는 성공 임계값을 더 이상 만족할 수 없는 경우)이면
  `Failure`, 그 외에는 `Running`. 임계값 포트: `success_count`(기본 -1 = 전체),
  `failure_count`(기본 1). 음수 값은 자식 수에 대한 상대값이다. 자식 수보다 큰
  `success_count`는 결코 만족될 수 없으며 계약 위반이다(틱될 때 `LogicError`).
- `ParallelAll`: 자신의 **모든** 자식을 평가한다(`Sequence`/`Fallback`처럼 먼저
  결판난 자식에서 즉시 끝내지 않는다). 다만 `Parallel`과 달리 각 자식을 **라운드당
  최대 한 번** 틱하고(라운드는 하나의 진입-판정 구간이다: 모든 자식이 `Idle`인
  상태부터 판정을 내고 자식들을 리셋하는 틱까지), 판정을 위해 **자식을 조기에
  중단하지 않는다** - 모든 자식을 먼저 완료까지 실행한 뒤 결정한다. 매 틱, 아직
  완료되지 않은 모든 자식을 한 번씩 틱한다. 종료 status에 도달한 자식은 다시
  틱되지 않고 그 결과가 라운드의 나머지 동안 기억된다. 어떤 자식이라도 아직
  `Running`이면 `Running`을 반환한다 - 실패가 임계값을 만족할 만큼 쌓인 뒤에도
  그렇다. 판정은 **마지막** 자식이 종료 status에 도달하는 틱에 내려진다(그래서
  전부 동기인 `ParallelAll`은 첫 틱에 결정한다): 모든 자식을
  `Idle`로 리셋하고(그래서 이후 진입이 전부 다시 실행한다) 실패한 자식 수 >= 실패
  임계값이면 `Failure`, 아니면 `Success`를 반환한다. 임계값 포트:
  `failure_count`(기본 1; 없거나 해석 불가하거나 비정수인 값은 기본값으로 읽힌다).
  음수 값은 자식 수에 대한 상대값으로 `child count + 1 + value`로 해석되므로,
  `-1`은 모든 자식이 실패해야 함을, `-2`는 하나를 뺀 전부를 뜻한다(`Parallel`의
  `success_count`에서 `-1` = "전체"인 것과 같은 방식). `ParallelAll`은 라운드 끝에
  항상 판정을 내므로, 유효 임계값은 두 결과가 모두 도달 가능하도록 1과 자식 수
  사이(포함)로 클램프된다: 낮은 끝은 자식 하나만 실패해도 실패하고, 높은 끝은 모든
  자식이 실패할 때만 실패한다. `success_count`는 없다. `ParallelAll`은 자식 1개
  이상을 받는다(일반 control 노드 범위). 자식이 하나면 그 자식의 종료 결과를 그대로
  전달한다. `halt()`는 일반 control-node halt이다(`Running`인 자식을 중단하고
  `Idle`로 리셋).
- `IfThenElse`: **자식 2개 또는 3개**. 자식 0은 컨디션(임의의 노드; 그
  `Success`/`Failure`가 분기를 선택하고, `Running`은 결정을 미룬다), 자식 1은
  `then` 분기, 자식 2는 선택적 `else` 분기다. 먼저 자식 0을 틱한다. 그것이
  `Running`인 동안 `Running`을 반환한다. 자식 0이 `Success`면 `then` 분기를
  실행하고, `Failure`면 `else` 분기를 실행한다(`else`가 없으면 즉시 `Failure`를
  반환). 선택된 분기는 **래치된다**: 래치된 동안 자식 0은 다시 틱되지 않으며,
  `Running` 분기는 틱을 가로질러 계속 `Running`을 반환한다. 분기가
  `Success`/`Failure`에 도달하면 노드는 그 status를 반환하고 리셋한다 - 분기
  자식을 중단하고 래치를 지운다. 그래서 다음 틱은 자식 0을 `Idle`부터
  재평가한다. 반응형이 아니다. `halt()`는 `Running`인 자식을 중단하고 래치를
  지운다.
- `WhileDoElse`: **자식 2개 또는 3개**, `IfThenElse`의 **반응형** 대응물이다.
  자식 0은 컨디션(임의의 노드), 자식 1은 `do` 분기, 자식 2는 선택적 `else`
  분기다. 컨디션은 **매 틱 재평가된다** - `IfThenElse`와 달리 래치되지 않으므로,
  분기가 `Running`인 동안에도 매 틱 자식 0이 먼저 틱된다. 자식 0이 `Running`인
  동안에는 `Running`을 반환한다. 그 외에는 자식 0이 `Success`면 `do` 분기를
  선택하고 `Failure`면 `else` 분기를 선택하며, `else`가 없으면 아무 분기도
  선택하지 않는다. 선택된 분기가 아닌 분기로서 이전 틱이 `Running`으로 남겨둔
  것은 이번 틱에 중단된다 - 그래서 컨디션이 뒤집히면 이전에 실행 중이던 분기가
  멈추며, 여기에는 2자식 형태에서 컨디션이 `Failure`로 뒤집힐 때의 `Running`
  `do` 분기도 포함된다. 그런 다음 선택된 분기(있다면)가 틱되고 노드는 그
  status를 반환한다. `Running`인 선택된 분기는 `Running`을 반환한다(자식 0은
  다음 틱에 여전히 재평가된다). 선택된 분기가 종료 status를 반환하거나 `Failure`
  가 아무 분기도 선택하지 않으면, 노드는 모든 자식을 `Idle`로 리셋하고(자식 0
  포함, 그래서 다음 틱은 컨디션을 `Idle`부터 다시 틱한다) 그 status를 반환한다
  (else가 없는 경우에는 `Failure`). `halt()`는 `Running`인 자식들을 중단하고
  `Idle`로 리셋한다.
- `Switch`: **자식 2개 이상** - `N`개의 case 분기(`N >= 1`) 뒤에 정확히 하나의
  default 분기가 오므로, `children = N + 1`이다(default만 있는 `Switch`는
  허용되지 않는다). 포트 `variable`은 매치할 값을 담으며 문자열로 읽힌다. 포트
  `case_1 .. case_N`은 자식 `0 .. N-1`에 대한 문자열 case 값을 담는다. 마지막
  자식은 항상 default다. 매 틱, `variable`을 읽고 그 `case_i`가 문자열 비교로
  그것과 같은 첫 번째 자식(가장 낮은 인덱스)을 선택하거나, 아무것도 매치되지
  않으면 default 자식을 선택한다. 값으로 해석되지 않는 `variable`(없는 키,
  또는 문자열로 가져올 수 없는 저장 값)은 default를 선택한다. 없거나 비어 있는
  `case_i` 포트는 비어 있지 않은 `variable`과 그저 결코 매치되지 않는다.
  `Switch`는 래치를 보유하지 않는다: 매 틱 `variable`을 다시 읽고 다시
  선택하며, 선택된 자식이 종료 status를 반환한 후에도 그렇다. **variable에
  반응형**: 현재 `Running`인 자식이 없으면(첫 틱, 또는 종료 결과 이후) 선택된
  자식을 직접 틱한다. 어떤 자식이 `Running`인 동안 선택이 바뀌면, 그 실행 중인
  자식을 중단한 후 새 선택을 틱한다. 선택된 자식의 status를 반환한다. 종료
  결과에서는 모든 자식이 `Idle`로 리셋되므로(일반 Control 노드 규칙), 자신의
  결과를 유지하는 자식도 다시 선택되면 처음부터 다시 실행된다. `halt()`는 현재
  `Running`인 자식(있다면)을 중단하고 `Idle`로 리셋한다.
- `TryCatch`: **자식 2개 이상** - 자식 `0 .. N-2`가 **try** 본문이고 마지막
  자식(`N-1`)이 **catch**다(2자식 `TryCatch`는 try 자식 하나와 catch 하나). try
  본문을 `Sequence`처럼 순서대로 실행한다(앞에서부터 틱하고, `Running`인 try
  자식은 기억되어 다음 틱에 재개되며, 각 `Success`는 다음 try 자식으로 전진). 단
  한 가지 차이가 있다: try `Failure`는 맨 `Sequence`처럼 진행을 리셋하지 않고
  catch로 라우팅된다. 모든 try 자식이 성공하면 `Success`를 반환하고 catch는
  틱하지 않는다. try 자식이 `Failure`를 반환하는 틱에(이전에 `Running`이었다가
  실패하는 try 자식 포함 - 그것이 그 첫 실패이며 전진하지 않는다) catch로
  전환한다: 이후 try 자식들은 틱되지 않고, 노드는 catch 자식을 **같은 틱에**
  틱한다(`Sequence`가 한 틱 안에서 전진하듯). catch가 동기로 결판나면 노드는 그
  틱에 `Failure`를 반환하고, 아니면 `Running`을 반환하며 이후 틱에 catch를
  재개한다. catch가 종료 status(`Success` 또는 `Failure`)에 도달하면, catch 자신의
  결과와 **무관하게** `Failure`를 반환한다 - catch는 복구 경로가 아니라 정리이므로
  catch `Success`가 노드를 `Success`로 만들지 않는다. catch 단계는 **래치된다**
  (실행 로컬): 래치된 동안 try 본문은 다시 틱되지 않는다. 종료 결과(전부 성공한
  `Success` 또는 catch 후의 `Failure`)에서 노드는 모든 자식을 `Idle`로 리셋하고
  catch 래치를 지운다. 그래서 이후 진입은 try 본문부터 다시 시작한다. 반응형이
  아니다: `Running`인 try 자식은 재평가되지 않고 기다려진다. `halt()`는 `Running`인
  자식(try 자식이든 catch든)을 중단하고 `Idle`로 리셋하며 catch 래치를 지운다.

Decorator 노드:

- `Inverter`: `Success` <-> `Failure`, `Running`은 통과시킨다.
- `ForceSuccess`/`ForceFailure`: 자식이 `Running`이면 `Running`, 그 외에는 각각
  `Success`/`Failure`.
- `KeepRunningUntilFailure`: 자식이 계속 성공하는 동안 `Running`, 실패 시
  `Failure`. 자식은 매 `Success` 후에(그래서 다음 틱에 처음부터 다시 실행된다)
  그리고 종료시키는 `Failure`에서 `Idle`로 리셋된다. `Running`인 자식은
  `Running`으로 통과한다. `halt()`는 자식이 `Idle`이 아니면 자식을 중단한다.
- `RunOnce` (포트 없음): 자식을 한 번 완료까지 실행한 뒤 그 결과를 래치하고
  노드의 남은 수명 동안 재생한다. 진입 틱(아무것도 래치되지 않은 채 노드가
  `Idle`인 동안 수행되는 틱: 첫 틱, 또는 아래에 설명된 진행 중 `halt()` 리셋
  이후의 첫 틱)과 자식이 완료될 때까지의 이후 매 틱에서, 노드는 자식을 틱하고
  자식이 `Running`인 동안 `Running`을 반환한다. 노드가 종료 status를 처음
  기록하면 - 보통 자식이 `Success`나 `Failure`를 반환했기 때문이며(pre-tick 훅을
  통해 강제된 종료 결과도 동일하게 친다) - 그 status를 래치하고 완료된 것으로
  본다. 완료되면 모든 `executeTick()`이 래치된 종료 status를 기록하고(`status()`도
  그것을 보고하며) 자식은 다시 틱되지 않는다. 노드는 이후 결코 `Idle`이나
  `Running`으로 돌아가지 않는다. 래치는 노드 수명 동안 유지되며 `halt()`로 지워지지
  않는다: 완료된 `RunOnce`에 대한 `halt()`는 no-op다 - 기록된 status가 래치된 종료
  값에 머물러 status 변화도 옵저버 알림도 일으키지 않는다 - 그리고 halt 후 완료된
  `RunOnce`를 다시 선택하는 반응형 부모도 자식을 다시 실행하지 않고 래치된 결과를
  받는다. 이는 `halt()`가 노드를 `Idle`로 리셋한다는 일반 규칙에 대한 의도적이고
  노드 특유의 예외다(Node model 참고). 반면 첫 실행이 아직 진행 중일 때 - 자식이
  `Running`이고 아직 아무것도 래치되지 않았을 때 - 취해진 `halt()`는 자식을
  중단하고 노드를 `Idle`로 리셋한다(일반 halt). 그래서 이후 진입이 실행을
  처음부터 다시 시작한다. (actree에는 `SKIPPED` status가 없으므로, 완료된
  `RunOnce`는 skip을 보고하는 대신 자식의 실제 결과를 재생한다.)
- `Repeat` (포트 `num_cycles`, 기본 1, -1 = 무한): 자식이 주어진 횟수만큼
  성공할 때까지 반복한다. 자식 실패 시 즉시 `Failure`. 자식은 사이클 사이에
  `Idle`로 리셋된다. `Running`인 자식은 사이클을 세지 않고 노드를 `Running`으로
  만들며, 그 사이클은 다음 틱에 이어진다. 지금까지 완료한 사이클 수는 `halt()`
  시와 노드 자신의 종료 결과 시에 잊히므로, 매 진입은 0부터 시작한다.
- `RetryUntilSuccessful` (포트 `num_attempts`, 기본 1, -1 = 무한): 자식 실패 시
  재시도한다. 성공 시 `Success`, 소진 시 `Failure`. 자식은 시도 사이에 `Idle`로
  리셋된다. `Running`인 자식은 시도를 소비하지 않고 노드를 `Running`으로 만들며,
  그 시도는 다음 틱에 이어진다. 지금까지 사용한 시도 수는 `halt()` 시와 노드
  자신의 종료 결과 시에 잊히므로, 매 진입은 0부터 시작한다.
- `Timeout`과 `Delay`는 다음 용어를 공유한다. **실행(run)**은 진행 중인 실행이
  없을 때 노드의 실제 틱(강제된 결과가 아닌)에서 시작한다. 그 진입 틱에서 노드는
  포트를 `int` 밀리초로 읽고 - 없거나, 정수가 아니거나, 음수이거나, 범위를
  벗어난 값은 0으로 읽는다 - 현재 tick time("Time" 참조)을 실행의 시작으로
  삼는다. 둘 다 실행 동안 고정된다. **경과(elapsed)** 시간은 현재 tick time에서
  시작을 뺀 값이며, (밀리초로 반올림하지 않고) 전체 정밀도로 포트 값과 비교한다. 실행은 노드가 종료
  status를 반환하거나 중단(halt)될 때 끝난다. 자식의 종료 결과는 자식을 리셋하지
  않고 그대로 전달되므로, 자신의 결과를 유지하는 자식(`ThreadedActionNode`)은
  중단될 때까지 다음 실행에서 그것을 재생한다. `halt()`는 자식이 `Idle`이
  아니면 자식을 중단하고(그래서 종료 결과를 가진 자식도 리셋된다), 진행 중인
  실행을 끝내고, 노드를 `Idle`로 리셋한다. pre-tick
  훅이 노드 자신에게 강제한 결과는 실행을 시작하지도 끝내지도 않는다.
- `Timeout` (포트 `msec`, 기본 0): 자식이 실행될 수 있는 시간을 제한하는
  Decorator 노드다. 실행의 매 틱에서, 진입 틱을 포함해 먼저 비교한다: 경과가
  `msec` 이상이면 자식을 중단하고(`Running`이면), `Failure`를 반환하고, 자식을
  틱하지 않은 채 실행을 끝낸다. 그렇지 않으면 자식을 틱하고 자식의 status를
  반환한다. 따라서 `msec`가 0이면 진입 틱에서 실패한다. 제한은 노드가 틱될
  때만 확인되므로, 그 정밀도는 트리를 얼마나 자주 틱하느냐에 달려 있다.
- `Delay` (포트 `delay_msec`, 기본 0): 자식을 지연시키는 Decorator 노드다.
  경과가 `delay_msec`보다 작은 동안에는 자식을 틱하지 않고 `Running`을
  반환한다. 경과가 `delay_msec`에 도달한 첫 틱부터 자식을 틱하고 자식의
  status를 반환하며, 자식이 `Running`으로 머무는 동안 계속 그것을 틱한다(실행
  안에서 지연이 다시 적용되지 않는다). `delay_msec`가 0이면 진입 틱부터 자식을
  틱한다. 경과 시간은 실행을 가로질러 이월되지 않으므로, 노드를 중단했다가
  이후에 다시 선택하는 반응형 부모는 노드가 전체 지연을 다시 대기하게 만든다.

Action 노드:

- `SetBlackboard` (포트 `output_key`, `value`): `output_key`가 지정하는 블랙보드
  항목에 쓴 다음 `Success`를 반환한다. `output_key`는 리터럴 키 이름이며(`{ref}`
  가 아님), 노드 자신의 스코프에서 해석되고 쓰이므로, 그 키에 대한 경계 바인딩이
  존중된다. `value`는 리터럴(문자열로 저장됨)이거나 `{src}` 참조다: `src`의 현재
  값이 저장된 `BlackboardValue`로 변경 없이 복사된다(그래서 그 대안이 보존된다 -
  단, 경계를 가로질러 리터럴 바인딩으로 해석된 `src`는 문자열로 읽히고 그대로
  복사된다). `SetBlackboard`는 복사 소스 `{src}`에 값이 없거나(복사할 것이 없음)
  쓰기가 거부되면(예: `output_key`가 읽기 전용 리터럴 바인딩 키로 해석되는 경우)
  `Failure`를 반환한다. 쓰기 가능한 키에 쓰인 리터럴 `value`는 항상 성공한다.
  `output_key` 또는 `value` 포트가 없는 것은 잘못된 구성이며 `Failure`를
  반환한다. Leaf 노드(자식 없음)다.

자식 수 규칙. 일반 카테고리 규칙(Leaf 0, Decorator 1, Control >= 1) 외에, 내장
노드 타입은 더 엄격한 자식 수 범위를 선언할 수 있다(MAY)(`IfThenElse` = 2 또는
3; `WhileDoElse` = 2 또는 3; `Switch` >= 2; `TryCatch` >= 2). 빌드는 동일한 빌드
타임 구조 검사의
일부로 부착된 자식 수를 그 범위에 대해 검증해야 하며(MUST), 위반 시 오류
`Result`를 반환한다.

## blackboard and port

- `Blackboard`: 문자열 키 -> `BlackboardValue` 저장소. 여기서
  `BlackboardValue`는 고정된 내장 값 타입들(`convertFromString`이 지원하는
  타입들)에 대한 경계가 있는 `std::variant`다. `std::any`가 없으므로 RTTI가 없고
  숨은 할당이 없다. 저장소는 내부적으로 동기화되며(mutex) `get`은 값을 복사로
  반환하므로, 여러 스레드에서 접근해도 안전하다. 각 블랙보드는 선택적으로 **부모
  스코프**를 가진다(아래 Scope 참조). `set<T>`(`T`는 `BlackboardValue`
  대안이어야 함) / `setValue` / `get` / `contains` / `clear`. `set`/`setValue`는
  쓰기가 거부되면(예: 읽기 전용 리터럴에 바인딩된 키) `false`를 반환한다.
  `clear`는 로컬 스코프의 비공개 항목만 제거한다. 바인딩된 키를 따라 부모
  스코프로 들어가지 않는다.
- 포트 값은 **리터럴**이거나 **블랙보드 포인터 `{key}`**다. `getInput<T>`는
  리터럴을 `convertFromString<T>`로 파싱하고, `{key}`에 대해서는 노드의
  스코프에서 그것을 조회한다(T로 저장되어 있으면 그대로, 문자열이면 변환).
- `convertFromString<T>` 내장 지원: string, int, long, unsigned, unsigned
  long, float, double, bool. 커스텀 타입은 특수화로 확장하라. 변환에 실패하면
  `getInput`은 빈 `std::optional`을 반환해야 한다(MUST).
- 숫자 타입(int, long, unsigned, unsigned long, float, double)으로의 변환은
  `T`가 담을 수 없는 값을 받았을 때 실패해야 하며, 잘리거나 한 바퀴 돌아간
  다른 값으로 성공해서는 안 된다(MUST NOT). (float/double이 가장 가까운 표현
  가능한 값으로 반올림하는 것은 여기에 해당하지 않는다.) 다음 값은 변환에
  실패해야 한다(MUST):
  - 빈 문자열, 그리고 숫자 뒤에 다른 문자가 붙은 값(`50ms`).
  - 정수 타입(int, long, unsigned, unsigned long)에 대한, 소수점이나 지수가 있는
    값(`3.0`, `1e3`)과 그 밖에 10진 숫자가 아닌 문자가 든 값(`0x10`, `inf`).
    숫자 앞의 부호와 공백은 아래에서 따로 다룬다.
  - `T`의 범위를 넘는 값: 정수 타입은 최댓값보다 크거나 최솟값보다 작은
    값(`unsigned`에 대한 `4294967296` 등), float/double은 `T`로 바꾸면 무한대가
    되는 값(`1e999`). 범위는 플랫폼의 `T`가 정한다.
  - 부호 없는 타입(unsigned, unsigned long)에 대한 `-` 부호가 붙은 값(`-1`,
    `-0`).

  숫자 타입 `T`에 대해, JSON number 문법으로 적은 값(tree-format.md의 number
  포트 값이 이 형태로 보관된다)은 위 실패 조건에도 아래의 정해지지 않은 경우에도
  해당하지 않으면 받아들여야 한다(MUST). 다음은 정해지지 않았다(Open
  questions):
  - JSON number 문법 밖의 표기를 받아들이는지: 숫자 앞의 공백, `+` 부호, 앞자리
    0(`007`), 그리고 float/double에 대한 16진 표기, `inf`/`nan`, 숫자 없는
    소수점(`1.`, `.5`).
  - 0에 너무 가까워 float/double의 정규 값으로 표현되지 않는 값(`1e-400` 등)의
    처리.
  - 호스트 프로세스의 숫자 로캘(`LC_NUMERIC`)이 "C"가 아닐 때의 동작. 위 규칙은
    "C" 로캘을 기준으로 한다.

  트리 문서는 정해지지 않은 동작에 의존해서는 안 된다(MUST NOT).

### Scope

블랙보드는 단일 전역이 아니라 **스코프**별 단위다. 함수의 지역 변수처럼,
서브트리는 자신의 스코프를 가지며 자신의 경계에서 명시적으로 리맵하는 키를 통해
서만 외부와 데이터를 교환한다.

- 트리는 단일 **루트 스코프**를 가진다. 각 서브트리 인스턴스는 하나의 **자식
  스코프**를 도입하므로, 스코프는 **체인**을 이룬다: 자식 -> 부모 -> ... ->
  루트. 노드가 속하는 스코프는 트리 빌드 시 고정되며 트리가 실행되는 동안
  바뀌지 않는다.
- **해석(Resolution).** 노드의 포트 참조 `{key}`는 그 노드가 속한 스코프에
  대해 해석되어야 한다(MUST):
  - `key`가 **바인딩된 키**(이 스코프의 경계에서 부모 스코프의 키로 리맵됨)이면,
    접근은 부모 스코프의 바인딩된 키로 리디렉션되며, 체인을 따라 재귀적으로
    올라간다.
  - 그 외에는 `key`는 이 스코프에 로컬인 **비공개 키**다.

  해석은 체인을 걸어 단일 대상 스코프와 키로 간다. 그 대상이 값을 보유하지
  않으면, 읽기는 없는 비공개 키와 정확히 똑같이 빈 `std::optional`을 반환한다:
  바인딩되었으나 설정되지 않은 키는 오류가 아니라 "없음"이다.
- **바인딩은 양방향이다.** 경계 리매핑은 자식 스코프 키를 하나의 부모 스코프
  키에 읽기(`getInput`)와 쓰기(`setOutput`) 모두에 대해 바인딩한다: 바인딩된
  키를 읽으면 부모의 값을 읽고, 바인딩된 키를 쓰면 부모의 값을 쓴다. 경계 항목은
  대신 자식 키를 부모 키가 아니라 **리터럴**에 바인딩할 수 있다: 이것은 읽기
  전용 입력이며, 포트 리터럴처럼 해석되고(저장된 문자열은 읽는 노드의 `T`에
  따라 `convertFromString`으로 변환되므로, 정확 타입 블랙보드 매치에 결코
  참여하지 않는다), 그것에 대한 `setOutput`은 바깥으로 전파되지 않고 `false`를
  반환한다.
- **스코프 간 동기화.** 체인을 가로질러 `{key}`를 해석하는 것은 각 스코프의
  블랙보드를 한 번에 한 홉씩 독립적으로 잠근다. 스코프 간 원자성은 없다(멀티 홉
  읽기나 쓰기는 하나의 원자적 연산이 아니다). 이는 전역 락을 도입하지 않고 블랙
  보드별 보장을 유지한다.
- **기본적으로 격리.** 경계에 나열되지 않은 키는 비공개다: 그것은 그 스코프
  에만 존재하며 부모와 형제 서브트리에게 보이지 않는다. 리맵된 키만 경계를
  가로지르며, 함수 매개변수와 같다.
- 서브트리가 없는 트리는 루트 스코프만 가지며 모든 노드가 그것을 공유하여,
  단일 평평한 블랙보드와 동일하게 동작한다.
- 경계 리매핑(자식 키 <-> 부모 키 또는 리터럴)의 **선언 구문**과 서브트리
  표현은 [tree-format.md](tree-format.md)에서 정의된 계약이다.

## Subtrees

**서브트리**는 이름 붙은 트리를 다른 트리 안에서 재사용하게 해준다. `SubTree`
노드는 트리를 이름으로 참조한다. 트리 빌드 시 그것은 확장되어 참조된 트리의
루트가 서브트리의 본문이 되고, 그 본문을 위해 새로운 **자식 스코프**(Scope
참조)가 생성된다.

규범 동작:

- **카테고리와 구조.** `SubTree`는 **Decorator** 카테고리 노드다: 그 단일 자식은
  참조된 트리의 루트이며, `children` 배열이 아니라 확장에 의해 공급된다(`SubTree`
  는 `children`을 선언해서는 안 된다(MUST NOT)). 카테고리/자식 수 불변식은 확장된
  본문에 대해 검사되며(정확히 자식 하나), 참조된 트리 자신의 노드들은 다른 노드와
  마찬가지로 빌드 시 검증된다 - 그래서 알 수 없거나, 비어 있거나, 그 외에 잘못
  형성된 참조 트리는 생성을 오류 `Result`로 실패하게 만든다.
- **패스스루 시맨틱.** `SubTree`는 자신의 본문을 반영하는 것을 넘어 자기 자신의
  status를 보유하지 않는다: 그것을 틱하면 본문을 틱하고 본문의 status를 변경
  없이 반환하며, 어떤 래치도 추가하지 않는다. 본문이 종료 status를 반환한
  `SubTree`를 다시 틱하는 것은 본문이 하는 대로 한다(본문이 자신의 재진입을
  관장한다). `halt()`는 일반 halt 계약(Node model 참고)을 따른다: 본문이
  `Idle`이 아니면 본문을 중단하고 - 종료 결과를 가진 본문도 리셋된다 -
  `SubTree`를 `Idle`로 리셋한다. `SubTree` 자신이 `Idle`일 때만 no-op다.
- **스코프 생성.** 각 `SubTree` 인스턴스는 `SubTree` 노드가 속한 스코프를 부모로
  하는 자식 스코프 하나를 생성한다. 같은 이름 붙은 트리의 두 인스턴스는 두 개의
  독립된 스코프를 얻는다. 키는 Scope 규칙에 따라 해석된다. `SubTree` 경계에서
  리맵된 키만 부모 스코프로 넘어간다.
- **정적 확장과 재귀.** 확장은 틱 타임이 아니라 트리 빌드 시 일어난다. 해석될 수
  없는(알 수 없는 트리 이름) 서브트리 참조, 또는 사이클을 이루는(트리가 직접
  또는 전이적으로 자기 자신에 도달하는) 서브트리 참조는 트리 생성을 오류
  `Result`로 실패하게 만들어야 한다(MUST). 엔진은 틱 타임에 서브트리로 결코
  확장하거나 재귀하지 않는다. 빌드된 트리는 유한한 노드 그래프다.
- **깊이 제한.** 트리는 경계가 있는 최대 깊이를 가진다. 확장이 참조된 각 트리를
  인라인하므로, 깊이 제한은 소스 중첩이 아니라 **완전히 확장된** 노드 그래프
  (틱 타임 순회가 실제로 내려가는 깊이)에 대해 강제되어야 한다(MUST). 그것을
  초과하는 것은 사이클/알 수 없는 이름 오류와 같은 부류의 빌드 타임 오류
  `Result`다. 문서 텍스트를 읽을 때는 한 트리 안의 소스 중첩에도 같은 한계를
  같은 세는 법으로 적용해야 한다(MUST): 그보다 깊게 중첩된 문서는 그 트리가
  빌드되지 않더라도 오류 `Result`다. 그래서 아주 깊게 중첩된 문서가 읽는 쪽의
  자원을 소진하지 못한다.
- **수명.** `SubTree`의 본문과 자식 스코프는 트리가 빌드될 때 생성되어 트리의
  수명 동안 산다. 서브트리에 관한 어떤 것도 틱 경로에서 생성되거나 확장되지
  않는다.

구체적인 JSON 표현(트리에 어떻게 이름을 붙이는지, `SubTree` 노드와 그 경계
리매핑을 어떻게 쓰는지)은 [tree-format.md](tree-format.md)에서 정의된
계약이다.

## Time

시간 기반 동작(`Timeout`, `Delay`)은 시스템 시계 대신 트리가 가진 **시계
(clock)**에서 시간을 읽는다. 그래서 테스트, 시뮬레이션, 리플레이는 잠들지 않고
시간을 제어할 수 있고, 기본값은 실시간 동작을 유지한다. 경과 시간을 재는 사용자
노드는 `tickTime()`을 쓰는 것이 좋다(SHOULD). 다른 시간 소스(직접 읽은 시스템 시계,
`ThreadedActionNode` 워커의 완료 시각)로 내린 결정은 리플레이로 재현되지 않는다.

규범 동작:

- **Clock.** 하나의 연산 `now() noexcept`를 가진 추상 인터페이스(계측 탭처럼
  가상 디스패치)이며, 임의의 원점으로부터의 `std::chrono::nanoseconds` 읽기 값을
  반환한다. 한 시계의 연속한 읽기 값 사이의 차이만 쓰인다. 읽기는 예외를 던지면
  안 되며(MUST NOT) 할당하지 않는 것이 좋다(SHOULD NOT). 이전보다 낮은 읽기
  값(시뮬레이터 리셋, 반복 재생되는 로그)은 허용되며 에러가 아니다.
- **기본값과 ManualClock.** 시계를 공급하지 않으면 트리는 플랫폼의 단조(steady)
  시계를 쓰므로 타이머가 실시간으로 동작한다. 기본값은 할당을 추가하지 않는다.
  코어는 `ManualClock`도 제공한다. 호스트가 `set(std::chrono::nanoseconds)
  noexcept`와 `advance(std::chrono::nanoseconds) noexcept`로 읽기 값을
  제어하며(테스트, lockstep 시뮬레이션, 리플레이용), 0에서 시작하고, 트리가 틱
  스레드에서 읽는 동안 임의의 스레드에서 설정할 수 있다.
- **시계 공급.** `setClock(Clock*)`은 시계를 설치하고 `setClock(nullptr)`은
  기본값으로 되돌린다. 트리는 그것을 소유하지 않으며, 호출자가 트리를 틱할 수
  있는 동안 살려 둔다. 루트 틱 사이에 호출할 수 있으며(MAY), 루트가 `Running`인
  동안에도 그렇다. 틱 안에서 호출하는 것은 계약 위반이며 `LogicError`로 보고되어야
  한다(MUST)(`setClock`에서 던져지므로, 노드 코드에서라면 `tickOnce` 밖으로
  전파되고, `noexcept` 탭에서라면 프로그램이 종료된다).
- **Tick time.** 각 `tickOnce`는 루트를 틱하기 전에 시계를 정확히 한 번 읽어야
  한다(MUST). 다른 어떤 트리 연산도 시계를 읽지 않는다. 트리는 자신의 **tick
  time**을 감소하지 않는 시간축으로 유지한다: 트리를 빌드하거나 시계를 공급한
  뒤의 첫 읽기는 아무것도 더하지 않고, 이후의 각 읽기는
  `max(0, reading - previous reading)`을 더한다. 그 차이와 누적 합은 오버플로하는
  대신 표현 가능한 최댓값에서 포화한다. 따라서 시계가 멈추면 시간도 멈추고,
  뒤로 가는 걸음은 0으로 치며(시계가 이전 값을 따라잡을 때까지 기다리지 않고,
  시계가 다시 앞으로 가는 즉시 타이머가 재개된다), 시계를 바꿔도 트리의 시간은
  뛰지도 되감기지도 않는다. 마지막 틱과 `setClock` 뒤 첫 틱 사이의 구간은 (같은
  시계로 바꿔도) 세지 않는다. tick time은 0에서 시작한다. 한 루트 틱 동안 틱되거나
  중단되는 모든 노드는 `tickTime()`으로 그 틱의 값을 보아야 한다(MUST). 이
  문서의 모든 경과 시간 규칙은 tick time의 차이다.
- **틱 바깥.** 루트 틱 사이에 `tickTime()`(트리나 노드의)은 마지막 tick time을
  반환한다(첫 `tickOnce` 전에는 0). tick time은 `tickOnce`를 통해서만
  진행하며(`tickWhileRunning`의 각 반복은 한 번의 `tickOnce`다), 따라서 다른
  방식으로 틱된 노드(예: `root()`에 대한 `executeTick()`)는 마지막 tick time을 본다. 어떤
  트리에도 속하지 않는 노드는 트리 시간축이 없다: 각 `tickTime()` 호출이 기본
  시계를 새로 읽으므로, 그 값은 원점이 임의이며 한 틱 안에서도 다를 수 있다.
- **트리 스레드.** (이 문서의 다른 곳에서는 "틱 스레드"라고 부른다.) 트리의
  연산 - `tickOnce`, `tickWhileRunning`, `halt`, `setClock`, `tickIndex()`,
  트리나 그 노드의 `tickTime()`, 그리고 노드의 가변 상태를 읽는 모든 접근
  (`status()` 등) - 은 트리를 구동하는 스레드에서 쓰이며, 시계는 `tickOnce`
  안에서만 읽힌다. 호스트는 이 연산들을 직렬화한다(각 연산은 다음 연산이
  시작하기 전에 끝난다). 그 직렬화 아래에서 이들은 서로 다른 스레드에서 실행될
  수 있다(MAY). 예를 들어 다중 스레드 executor의 연속한 타이머 콜백이다. 실행
  중인 `tickOnce`나 `halt`와 동시에 일어나는 `setClock`, `tickTime()`,
  `tickIndex()`, `status()` 읽기는 정의되지 않는다. 틱 안에서 호출된 `setClock`만
  (`LogicError`로) 검출된다. 어떤 트리에도 속하지 않는 노드에는 스레드 제약이
  없다. 빌드 뒤 바뀌지 않는 구조 정보 - `index()`, `uid()`, `name()`,
  `registrationId()`, `category()`, `childCount()` / `child(i)`, `config()`의
  포트 맵, `Tree::nodes()`와 `root()` - 는 위 직렬화 대상이 아니며, 그 `Tree`
  객체가 읽기와 동시에 이동되거나 파괴되지 않는 한 어느 스레드에서 읽어도
  된다(MAY). `Tree`를 이동해도 노드 객체의 주소와 그 구조 정보는 유지되어야
  하며(MUST), 이동된 뒤의 원본 `Tree`는 노드가 없다. 빌드 뒤 등록 ID를 바꾸는
  것은 계약 위반이다.

호스트를 위한 참고(정보성):

- 트리는 시계를 절대 진행시키지 않는다. `tickWhileRunning`은 독립 실행되는
  실시간 호스트를 위한 편의 기능이다: 호출한 스레드를 블록하고 실시간으로
  잠든다. 자체 루프나 시간 소스 - ROS executor 타이머, 시뮬레이터 스텝 콜백,
  `ManualClock` - 를 가진 호스트는 `tickOnce`를 직접 호출한다. 그 루프를
  블록하면 시계가 진행하지 못할 수 있으므로(예: 같은 스레드의 콜백이 공급하는
  ROS sim-time 시계), 대기 중인 타이머가 영영 만료되지 않는다.
- 시계는 시작 시점에 유효하지 않을 수 있다(sim time 아래의 ROS 시계는 첫
  `/clock` 메시지 전까지 0을 읽는다). 그동안 트리를 틱하면 그 0이 기준이 되고,
  이후 실제 시각으로의 도약이 경과로 세어져 실행 중인 타이머를 만료시킨다.
  시계가 유효해진 뒤에야 틱을 시작하거나 시계를 공급하라.
- 기록과 리플레이: 각 `tickOnce` 뒤에 `tickTime()`을 저장한다. 리플레이하려면
  각 `tickOnce` 전에 기록된 값으로 설정한 `ManualClock`을 공급한다. 이것은 첫
  `tickOnce`부터 기록한 한 트리 인스턴스를, 첫 `tickOnce` 전에 `ManualClock`을
  받는 새로 빌드한 트리에 리플레이할 때 값을 정확히 재현한다(그러면 두 시간축
  모두 0에서 시작한다). 핫 리로드 같은 재빌드는 0에서 새 시간축을 시작한다.

## Observation and instrumentation

프로젝트의 차별화 요소와 검증 목표 - 시각화, 레코드/리플레이, 대화형 디버깅,
결함 주입 - 를 지원하기 위해, 코어는 두 개의 선택적이고 수동적인 훅을 제공한다.
둘 다 **옵트인이며 기본적으로
꺼져 있다**: 어느 것도 등록되지 않으면, 트리의 결과와 status 시퀀스는 이 문서의
다른 곳에서 명세된 동작과 동일해야 한다(MUST). 이들은 타입 소거된 콜러블이 아니라
옵저버 인터페이스(가상 디스패치)로 표현되므로, 활성화해도 숨은 할당이 추가되지
않는다.

단일 status 옵저버와 단일 pre-tick 훅은 **트리 스코프**다: 틱이 시작되기 전에
설정되고 실행 동안 고정되며, 모든 노드의 `executeTick`에서 도달 가능하고, 트리가
틱되는 동안 재바인딩되지 않는다. 둘 다 트리 스레드에서(루트 틱 안, 또는 status 옵저버의 경우 루트 틱 사이의
`Tree::halt()` 안) 실행되므로, 블랙보드 접근과 동일한 일관된 단일 스레드 뷰를 본다.

### Status-change observation

코어는 노드의 기록된 status가 **변할** 때마다 - 새로 기록된 status가 노드의 이전
status와 다를 때 - 옵저버에게 알린다. 변하지 않은 status를 기록하는
`executeTick`(예: `Running`에 머무는 노드)은 알리지 **않는다**. `halt()`에 의해
일어나는 전이(`Running -> Idle` 또는 `Success`/`Failure -> Idle` 리셋)는 status
변화이며 관찰된다. 그래서 소비자는
반응형 형제가 노드를 중단한 후 그 노드가 `Running`에 멈춰 있는 것을 결코 보지
않는다.

각 알림은 노드 참조(식별은 `index()`; `uid()`는 진단용), 이전 status, 새 status, 그리고 현재 틱 인덱스를 나른다. **틱 인덱스**는 트리 수준의
단조 카운터다: 트리를 빌드할 때 0이고, 각 `tickOnce`는 시계 읽기와 루트 틱보다
먼저 이를 1 증가시켜야 하며(MUST)(그래서 첫 루트 틱의 알림은 1을 나른다), 루트
틱이 시작된 뒤 예외로 끝나도 틱 인덱스와 tick time의 전진은 유지된다(루트가
없어 틱이 시작되지 못한 호출은 아무것도 바꾸지 않는다). `Tree::tickIndex()`는
현재 값을 반환한다(루트 틱 사이에는 마지막 틱의 인덱스). 루트 틱 밖에서 일어난
알림(예: 루트 틱 사이의 `Tree::halt()`)은 마지막 틱 인덱스(첫 `tickOnce` 전에는
0)를 나른다. `tickOnce`가 아닌 경로(예: 노드에 대한 직접 `executeTick()`)는 틱
인덱스를 전진시키지 않는다. 하나의 틱 인덱스 안에서 노드는 한 번도 관찰되지 않거나 여러
번 관찰될 수 있다(반응형 control 노드는 자식을 재틱한다). 노드의 최초 알림의
이전 status는 `Idle`이다.

Status 관찰은 **읽기 전용**이다: 옵저버는 status 값과 const 노드 참조를 받으며,
그것으로 노드의 status, 트리 구조, 블랙보드를 바꿔서는 안 된다(MUST NOT). 이
금지는 타입으로 강제되지 않는다(`config()`의 블랙보드 스코프는 const 노드
참조로도 쓰기 가능하다).

### Pre-tick override hook

노드의 `tick()`이 호출되기 전에, 코어는 그 노드의 `executeTick`마다 한 번 pre-tick
훅에 문의한다. 훅은 틱이 정상적으로 진행되게 하거나, **강제 결과**를 공급할 수
있으며, 후자의 경우 그 `executeTick`에 대해 `tick()`이 호출되지 않는다. 이것은
결함 주입(선택한 노드를 `Failure`로 강제하여 오류 처리를 검증), 테스트 대체
(노드의 동작을 스텁 결과로 교체), 그리고 디버거를 위한 일시정지/중단점 제어의
토대다.

강제 결과에 대한 규범 규칙:

- 그것은 실제 반환과 동일한 경로를 통해 노드의 status로 기록된다: 종료 결과의
  동일한 래치, 동일한 `halt()` 시맨틱, 그리고 `tick()`이 그것을 반환했을 때와
  정확히 똑같이 status 변화 옵저버를 발동한다. 하나의 `executeTick` 안에서의
  순서: 훅이 해석되고, 그다음 status가 기록되고, 그다음 옵저버에게 알린다.
- 그것은 대상 노드가 반환하도록 허용된 값이어야 한다(MUST). `ConditionNode`(항상
  `Success`/`Failure`)에 `Running`을 강제하거나, 임의의 노드에 `Idle`을 강제하는
  것은 계약 위반(`LogicError`)이며, 이는 `tick()`이-`Idle`을-반환해서는-안-된다
  규칙과 일관된다.
- 결과가 강제될 때, 그 `executeTick`에 대해 노드의 `tick()`과 그 생명주기 진입
  점은 실행되지 않는다: `StatefulActionNode`에 대한 `onStart`/`onRunning`가 없고,
  `ThreadedActionNode`에 대한 워커가 시작되지 않는다. 훅은 이전의 실제 틱이 이미
  시작한 작업을 취소하지 않으므로, 강제 결과는 노드가 진행 중이 아닐 때만 사용
  되어야 한다(그렇지 않으면 먼저 그것을 `halt()`하라).

"노드의 결과를 바꾸는 것"은 이 강제 결과에 국한된다. 훅은 트리 구조를 결코
변이시키지 않는다. 그것은 `SKIPPED` status를 도입하지 않는다(non-goals 참조):
"이 노드를 건너뛰기"는 강제 `Success`/`Failure`로 표현된다.

### Scope of the core's role

탭들은 `Tree`에 설치되며(`setObserver` / `setPreTickHook`), 기본적으로 꺼져 있다.
코어는 status 변화 스트림과 pre-tick 훅 포인트만 제공한다. 레코드/리플레이 저장,
전송, 그리고 시각화 프로토콜은 코어 바깥, 러너/모니터에 산다. 타임라인 재생은
status 스트림에 각 틱의 tick time을 더한 것 위에 세워진다("Time" 참조). 결정적
재실행에는 코어에서 더 많은 것이 필요하다(Open questions 참조).

## factory and tree

- `ActionTreeFactory`: 내장 노드를 자동 등록한다. `registerNodeType<T>(id)`,
  `registerSimpleAction/Condition`, `registerBuilder`, `isRegistered`. 내장 ID는
  팩토리가 만들어질 때부터 등록되어 있으며 `SubTree`도 그중 하나다
  (`isRegistered("SubTree")`는 참이다). 이미 등록된 ID로 다시 등록하는 것은
  계약 위반이며 `LogicError`를 던져야 한다(MUST). 따라서 `SubTree`를 포함한 내장
  ID는 사용자가 다른 노드로 바꿀 수 없다.
- 생성은 **반환 기반**이다(예외가 아님):
  - `createTreeFromJson(text) -> Result<Tree>` (비어 있지 않은 `include`를 선언한
    문서는 거부)
  - `createTreeFromJson(text, resolver) -> Result<Tree>` (`include`를 따라감)
  - `createTreeFromFile(path) -> Result<Tree>` (파일시스템 편의; `include`를
    따라감)
  - `createTreeFromDefinition(NodeDef) -> Result<Tree>` (단일 익명 트리)
  - `createTreeFromDefinition(TreeSet) -> Result<Tree>` (이름 붙은 트리 + 서브트리)
  - `parseDefinitionFromJson(text) -> Result<TreeSet>` (비어 있지 않은 `include`를
    선언한 문서는 거부)
  - `parseDefinitionFromJson(text, resolver) -> Result<TreeSet>` (`include`를
    따라가며 병합된 이름 붙은 트리 테이블을 반환)
  - `parseDefinitionFromFile(path) -> Result<TreeSet>` (파일시스템 편의;
    `include`를 따라감)
  - `NodeDef`는 파싱된 단일 노드 트리 IR(익명 트리 하나)이고, `TreeSet`은 진입
    트리와 `SubTree` 참조를 확장하는 데 쓰이는 이름 붙은 트리 테이블이다.
  - 문서 텍스트를 읽는 진입점(`createTreeFromJson`, `createTreeFromFile`,
    `parseDefinitionFromJson`, `parseDefinitionFromFile`)은 모두 tree-format.md
    "Strict documents"를 위반한 문서에 에러 Result를 반환해야 한다(MUST).
    `include`로 도달한 문서도 포함한다.
  - `createTreeFromDefinition`은 "Strict documents"의 자리 규칙을 빌드하는
    (루트에서 확장되는) 모든 `NodeDef`에 적용해야 한다(MUST): 타입이 `SubTree`인
    `NodeDef`에 포트나 자식이 있거나 서브트리 id가 비어 있으면, 또는 다른 타입의
    `NodeDef`에 서브트리 id나 경계 리매핑이 있으면 에러 Result를 반환한다.
    `NodeDef`에는 "필드가 없음"이 따로 없으므로 비어 있지 않은 값이 있는지로
    판단한다. 루트에서 도달하지 않는 이름 붙은 트리는 다른 빌드 검사와
    마찬가지로 검사하지 않는다(문서 텍스트 경로가 도달한 문서 전체를 검사하는
    것과 다르며, 의도된 차이다).
- **다중 문서 합성(`include`).** `SourceResolver`는 `include` 참조를 문서로
  해석한다: `(ref, from) -> Result<ResolvedDocument>`이며, `ResolvedDocument`는
  `{ id, text }`다. `ref`는 식별자가 `from`인 문서에 적힌 그대로의 참조
  문자열이고, resolver는 참조된 문서의 `text`와 안정적인 canonical `id`를
  반환한다(두 해석이 같은 문서를 가리키는 것은 그 `id`가 같을 때 그리고
  그때뿐이다). `id`는 비어 있지 않아야 한다(MUST) - 빈 식별자는 인메모리 엔트리
  문서를 위해 예약되어 있다 - 그리고 빈 `id`를 반환하는 resolver는 생성이 에러
  Result를 반환하게 한다. 합성은 `id`를 키로 삼아, 둘 이상의 경로로 도달한
  문서를 중복 제거하고(한 번만 병합, 중복 아님), include 사이클을 검출하며(현재
  include 경로에 이미 있는 `id`로 재진입 - 직접 self-include 포함 - 은 에러
  Result), include 경로를 한정하며(트리의 최대 깊이보다 깊은 경로 - 엔트리
  문서가 깊이 1이고 중첩된 `include` 하나마다 1을 더한다 - 는 에러 Result;
  Subtrees의 깊이 한계 참고), 또한 그 문서 자신의 `include` 엔트리를 해석할 때
  넘기는 `from`으로 쓴다. 엔트리
  문서의 식별자는 진입 호출에 따라 다르다: `createTreeFromFile(path)` /
  `parseDefinitionFromFile(path)` 경로에서는 엔트리 파일의 canonical 경로다(그리고
  엔트리 자신의 `include` 엔트리에 대한 `from`이 된다). bare
  `createTreeFromJson(text, resolver)` / `parseDefinitionFromJson(text, resolver)`
  경로에서는 엔트리 텍스트가 resolver를 거치지 않고 직접 주어지므로, 엔트리는
  resolver가 만들어내는 모든 `id`와 구별되는 고유 식별자를 가지며, 자신의
  `include` 엔트리는 빈 `from`으로 해석된다(resolver가 이를 엔트리 컨텍스트로
  해석한다). 합성(`include`를 따라가고, 이름 붙은 트리 테이블을 병합하고, 중복
  이름과 사이클을 검출하는 일)은 전적으로 resolver를 통해 이루어지며 자체적으로
  I/O를 하지 않는다. 따라서 호스트 무관(파일시스템, 인메모리, 네트워크)이다. 해석
  실패(not found, 읽기 에러, 거부된 참조)는 에러 Result를 반환하며, 그 메시지는
  실패한 참조와 그 참조원 문서를 식별하는 것이 좋다(SHOULD). `include`는 문서
  텍스트 수준 지시자로, `*FromJson` / `*FromFile` 경로에서만 해석된다.
  `*FromDefinition` 진입점은 이미 병합된 구조를 받으므로 해석할 것이 없다. resolver
  없는 `createTreeFromJson(text)`와 `parseDefinitionFromJson(text)`는 비어 있지
  않은 `include`를 선언한 문서를 에러 Result로 거부하며, 그 메시지는 `include`에
  resolver가 필요함을 알리는 것이 좋다(SHOULD).
- **파일시스템 로더(`createTreeFromFile` / `parseDefinitionFromFile`).** 이들은
  파일시스템 resolver를 공급한다. 참조는 참조원 파일의 디렉터리를 기준으로
  해석되고 어휘적으로 정규화된다(디스크를 건드리지 않고 `..`를 해소). confinement
  검사는 이 정규화된 경로에 적용되며, 그다음 존재하는 컴포넌트의 symlink를 해소해
  문서의 canonical `id`를 만든다. confinement 루트는 엔트리 파일의 canonical 절대
  디렉터리이며(`id`에 쓰는 것과 같은 정규화), 한 번 계산해 로드 전체 동안
  고정된다(경로 traversal 가드). 정규화된 대상이 그 루트 밖으로 벗어나는 참조,
  symlink로 루트를 벗어나는 대상, 그리고 기본 정책상 절대 참조는 각각 트리 생성이
  에러 Result를 반환하게 한다. 대상이 존재하지 않는 참조는 confinement 에러가
  아니라 not-found 해석 실패다. 가드와 문서 식별자 양쪽의 경로 비교는 호스트
  플랫폼의 관례(대소문자와 구분자)를 따른다. 그래서 대소문자만 다른 두 경로 표기는
  대소문자 비구분 호스트에서는 한 문서(한 번만 병합)지만 대소문자 구분
  호스트에서는 둘(양쪽이 같은 트리 이름이면 중복 이름 에러)이다. 파일시스템이 아닌
  resolver는 자신의 `id`를 정의하므로 영향받지 않는다. `include` 포맷 계약과 이
  confinement 완화에 대한 open question은 [tree-format.md](tree-format.md)에
  있다.
- `Tree`: `tickOnce() -> Status`, `tickWhileRunning() -> Status`, `halt()`,
  `root()`, `blackboard()`, `nodes()`(노드 인덱스 순; Node model 참고), 그리고
  선택적 계측 탭
  `setObserver(TreeObserver*)` / `setPreTickHook(PreTickHook*)`(기본적으로 꺼짐;
  "Observation and instrumentation" 참조), 틱 인덱스 `tickIndex() -> uint64_t`
  ("Status-change observation" 참조), 그리고 시간 소스 `setClock(Clock*)` /
  `tickTime() -> std::chrono::nanoseconds`(기본은 시스템 단조 시계; "Time"
  참조). 코어는 `Clock`과 `ManualClock`도 제공한다.

## Open questions

- `convertFromString`의 숫자 변환이 JSON number 문법 밖의 표기(숫자 앞의 공백,
  `+` 부호, 앞자리 0, 그리고 float/double에 대한 16진 표기, `inf`/`nan`, 숫자
  없는 소수점)를 받아들일지, 0에 너무 가까워 float/double의 정규 값으로
  표현되지 않는 값을 실패로 볼지, 그리고 숫자 로캘(`LC_NUMERIC`)과 무관하게
  변환할지("blackboard and port"). 후보 규칙: JSON number 문법만 받아들이고
  로캘에 의존하지 않는다.
- 진행 중인 워커가 없는 `ThreadedActionNode`에 pre-tick 훅이 `Running`을
  강제하면 워커를 띄우지 않는다. 다음 실제 틱이 무엇을 반환하는지는 명시되지
  않았다(중단된 활성화 이후라면 그 활성화의 버려진 결과를 관찰할 수도 있다).
  후보 규칙: 다음 실제 틱이 `Failure`를 반환하는 계약 위반.
- 결정적 재실행이 tick time과 노드 인덱스 외에 코어에서 필요로 하는 것:
  결과가 강제된 노드를 그 사용자 halt 코드를 실행하지 않고 중단하는 것,
  블랙보드 쓰기를 기록하는 방법(강제된 리프는 자신의 쓰기를 건너뛴다), 그리고
  루트 틱을 스스로 구동하지 않는 수동적 기록기를 위한 틱 단위 이음매(틱
  시작/끝 알림) - [../design-backlog.md](../design-backlog.md). (status 스트림의
  와이어 형태와 tick time의 직렬화는 [protocol.md](protocol.md)가 정한다.)
- 완료되는 `ThreadedActionNode`가 다음 폴링을 기다리는 대신 즉각적인 재틱을
  촉발할 수 있도록 하는 선택적 이벤트 구동 **웨이크업 신호**(결과 지연을 줄인다;
  선택적, 기본적으로 꺼짐) - [../design-backlog.md](../design-backlog.md)
- 노드 매니페스트(포트 선언)를 도입할지 여부 -
  [tree-format.md](tree-format.md)
- 당분간 미뤄진 스코프 편의 기능: 동일 이름 자동 전달(autoremap)과 명시적
  루트/전역 스코프 접근 구문(예: `{@key}`). 기본적으로 격리(명시적 리매핑만)가
  채택된 기준선이며, 이들은 가산적일 것이다. 경계 리매핑 구문은 계약이다 -
  [tree-format.md](tree-format.md)
