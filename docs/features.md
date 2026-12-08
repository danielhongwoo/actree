# Actree - Features

C++17 행동 트리(BT) 코어 엔진 `actree`가 제공하는 기능을 설명한다. 유일한
서드파티 의존성은 작게 벤더링한 JSON 파서 하나이며, 비동기 액션을 단일 틱 기반
방식으로 처리하는(코루틴 없음) 간단한 실행 모델을 지향하고, 진짜 블로킹 호출을
위한 선택적 스레드 기반 노드를 더한다. 아직 지원하지 않는 것은 9절 참고.

- 공개 헤더: `#include "actree/actree.h"` (개별 헤더도 가능)
- 네임스페이스: `actree`
- 빌드: C++17, CMake 정적 라이브러리 타깃 `actree`

BT가 처음인가? 아래 "0. Core concepts"부터 시작하거나, 같은 개념을 실행 가능한
프로그램으로 차근차근 쌓아 가는 단계별 [튜토리얼](tutorial/README.md)을 따라가라.

---

## 0. Core concepts

행동 트리가 처음이라면 이 절을 위에서 아래로 읽으라. 뒤 내용은 앞 내용 위에
쌓인다.

### What is a behavior tree

행동 트리(BT)는 로봇이나 게임 AI를 위해 **"지금 무엇을 할지"를 트리 구조로
표현**한다. 엉킨 if/else와 상태 기계(FSM)의 전이 폭발을 피하면서 의사결정을
모듈처럼 조립할 수 있게 해준다.

### Tick: how a tree runs

트리는 정적 데이터 구조가 아니라 **주기적으로 실행**된다. 트리의 루트를 일정
주기로 "틱"하면 그 신호가 자식들로 흘러 내려가 노드가 실행된다. 한 틱은 트리를
위에서 아래로 한 번 훑는 것이다. "노드를 틱한다" = "노드를 한 번 실행한다".

### The value a node returns

틱되면 노드는 다음 중 하나를 **반환**한다:

- `SUCCESS` : 작업을 성공적으로 끝냄
- `FAILURE` : 실패함
- `RUNNING` : 아직 진행 중. "다음 틱에도 계속 평가해 달라"는 뜻(예: "아직 이동
  중")

(틱되기 전의 초기 상태는 `IDLE`이며, 반환 값으로는 절대 쓰이지 않는다.)

`RUNNING`이 핵심이다. 오래 걸리는 작업도 한 틱을 블로킹하지 않는다: `RUNNING`을
반환하고 이후 틱마다 조금씩 이어가므로 트리 전체가 반응성을 유지한다(이것이
BT가 비동기 작업을 다루는 기본 방식이다).

부모 노드는 **자식이 반환한 값을 보고** 다음에 무엇을 할지 결정한다. 그래서 값은
자식에서 부모로 위로 흐르고, 최상단 루트가 반환한 값이 그 틱에 대한 트리 전체의
결과다.

### Kinds of nodes (by child count)

노드는 가질 수 있는 자식 수에 따라 세 종류로 나뉜다.

- **Leaf node** : 자식이 없는 말단 노드. 실제 작업을 한다.
  - **Action node** : 실제 행동(이동, 파지 등)
  - **Condition node** : 참/거짓 검사(배터리 OK? 등)
- **Control node** : 자식이 여럿이며 **실행 순서와 조건**을 결정한다.
  - **Sequence** : 자식을 순서대로 실행. **모두 성공**해야 성공(논리 AND)
  - **Fallback** : 자식을 순서대로 실행. **하나라도 성공**하면 성공(논리 OR).
    Selector라고도 한다.
- **Decorator node** : 자식이 정확히 **하나**이며 그 결과를 변형/반복/제한한다
  (예: 성공과 실패를 뒤집는 Inverter, 반복하는 Repeat).

### A small example

"배터리가 괜찮으면 대상에 접근해 파지한다"를 트리로 쓰면:

```
Sequence
  - IsBatteryOk     (Condition node)
  - ApproachObject  (Action node)
  - Grasp           (Action node)
```

틱되면 `Sequence`는 자식을 위에서부터 실행한다.

- `IsBatteryOk`가 `FAILURE`면 `Sequence`는 즉시 `FAILURE`다(배터리 부족, 그래서
  중단).
- 성공하면 `ApproachObject`로 넘어간다. 이동이 끝나지 않았으면 `RUNNING`을
  반환하고 `Sequence`도 `RUNNING`을 반환하며 이 틱을 마친다. **다음 틱**에
  `ApproachObject`부터 다시 이어간다.
- 접근이 성공하고 나면 `Grasp`도 성공해야 `Sequence`가 `SUCCESS`로 끝난다.

### Passing data: blackboard and ports

노드 사이에서 값을 공유하려면 **Blackboard**라 부르는 공유 화이트보드(키-값
저장소)를 쓴다. 노드는 **포트**를 통해 블랙보드를 읽고(입력 포트) 쓴다(출력
포트). 예를 들어 한 노드가 측정한 배터리 값을 출력 포트로 블랙보드에 쓰면, 다른
노드가 입력 포트로 그것을 읽는다.

### A few more terms

아래 셋은 뒤에서 자주 나온다. 지금은 훑어만 두라.

- **halt / preemption** : `RUNNING` 노드를 중간에 멈추는 것. 상황이 바뀌어 다른
  분기로 전환할 때 일어난다.
- **reactive** : 매 틱 처음부터 재평가해 조건 변화에 즉시 반응하는 것
  (ReactiveSequence 등).
- **memory** : 이전 틱까지의 진행 위치를 기억했다가 거기서 이어가는 것
  (SequenceWithMemory).

> Note: 이들은 행동 트리 도메인에서 널리 쓰이는 표준 용어다. 같은 개념이 다른
> 이름으로도 불린다: **Fallback node**는 **Selector node**이기도 하고,
> **Control node**는 **Composite node**이기도 하다.

---

## 1. Status (`Status`)

```cpp
enum class Status { Idle, Running, Success, Failure };
```

`Status`는 **노드가 틱될 때 반환하는 값**이며 `tick()`이 이를 반환한다.
`tree.tickOnce()`의 반환 값은 루트 노드가 반환한 값이며, 관례상 이를 트리 전체의
결과로 본다. (노드는 마지막으로 반환한 값도 보관하며 `status()`로 얻을 수 있다.)

| Value | Meaning | Note |
|---|---|---|
| `Success` | 노드가 작업을 성공적으로 끝냄 | |
| `Failure` | 노드가 실패함 | |
| `Running` | 아직 진행 중. 다음 틱에 계속해 달라 | 비동기/오래 걸리는 액션이 반환 |
| `Idle` | 아직 틱 안 됨, 또는 halt로 이 상태로 리셋됨 | **반환 값으로 쓰이지 않음. `tick()`은 Idle을 반환하면 안 됨** |

헬퍼: `toString(Status)`(예: "SUCCESS"), `isCompleted(Status)`(Success 또는
Failure인지).

---

## 2. Node model

모든 노드는 `TreeNode`을 상속한다. 보통 `tick()`만 구현하면 된다.

```cpp
class TreeNode {
 public:
  Status executeTick();          // calls tick() and records the resulting status
  virtual void halt();           // stops a RUNNING node (and its subtree), resetting to Idle
  Status status() const;         // current status
  const std::string& name() const;
  uint16_t uid() const;
  const std::string& registrationId() const;   // the type ID registered with the factory
  template<class T> std::optional<T> getInput(const std::string& key) const;  // read an input port
  template<class T> bool setOutput(const std::string& key, const T& value);   // write an output port
 protected:
  virtual Status tick() = 0;     // the actual behavior each node implements
};
```

노드는 세 가지 구조적 카테고리(`NodeCategory`)로 나뉜다. 팩토리는 이 카테고리로
자식이 올바르게 연결됐는지 검사한다.

- **Leaf node**: 자식 0개(Action node, Condition node)
- **Control node (Composite node)**: 자식 1개 이상(Sequence, Fallback, Parallel
  등)
- **Decorator node**: 자식 정확히 1개(Inverter, Repeat 등)

### Class hierarchy

모든 노드는 공통 추상 베이스 `TreeNode`에서 출발한다. `TreeNode`은 공유
기능(`executeTick`을 통한 틱 처리, `halt`를 통한 중단, 포트 읽기/쓰기)을
제공하고, 실제 동작 `tick()`은 파생 클래스가 구현한다. 그 아래로 세 카테고리
베이스(`LeafNode` / `ControlNode` / `DecoratorNode`)가 갈라지고, 구체 노드가 각
카테고리 아래 붙는다. (BehaviorTree.CPP도 `TreeNode`을 뿌리로 하는 같은 구조를
쓴다.)

**Top level**: 공통 베이스와 세 카테고리 베이스.

```mermaid
classDiagram
    class TreeNode {
      <<abstract>>
      +executeTick() Status
      +halt()
      +status() Status
      #tick() Status*
    }
    class LeafNode { <<abstract>> }
    class ControlNode { <<abstract>> }
    class DecoratorNode { <<abstract>> }

    TreeNode <|-- LeafNode
    TreeNode <|-- ControlNode
    TreeNode <|-- DecoratorNode
```

**Leaf nodes** (section 3): 액션과 컨디션.

```mermaid
classDiagram
    class LeafNode { <<abstract>> }
    class ActionNode { <<abstract>> }
    class ConditionNode { <<abstract>> }

    LeafNode <|-- ActionNode
    LeafNode <|-- ConditionNode
    ActionNode <|-- StatefulActionNode
    ActionNode <|-- SimpleActionNode
    ActionNode <|-- ThreadedActionNode
    ActionNode <|-- SetBlackboardNode
    ConditionNode <|-- SimpleConditionNode
```

**Control nodes** (section 4).

```mermaid
classDiagram
    class ControlNode { <<abstract>> }

    ControlNode <|-- SequenceNode
    ControlNode <|-- SequenceWithMemoryNode
    ControlNode <|-- FallbackNode
    ControlNode <|-- ReactiveSequenceNode
    ControlNode <|-- ReactiveFallbackNode
    ControlNode <|-- ParallelNode
    ControlNode <|-- ParallelAllNode
    ControlNode <|-- IfThenElseNode
    ControlNode <|-- WhileDoElseNode
    ControlNode <|-- SwitchNode
    ControlNode <|-- TryCatchNode
```

**Decorator nodes** (section 5).

```mermaid
classDiagram
    class DecoratorNode { <<abstract>> }

    DecoratorNode <|-- InverterNode
    DecoratorNode <|-- ForceSuccessNode
    DecoratorNode <|-- ForceFailureNode
    DecoratorNode <|-- KeepRunningUntilFailureNode
    DecoratorNode <|-- RunOnceNode
    DecoratorNode <|-- RepeatNode
    DecoratorNode <|-- RetryNode
    DecoratorNode <|-- TimeoutNode
    DecoratorNode <|-- DelayNode
    DecoratorNode <|-- SubTreeNode
```

`SubTreeNode`는 이름 붙은 트리를 끼워 넣는 내장 노드다(7절 참고).

세 카테고리 베이스는 자식 수 규칙(0 / 1개 이상 / 정확히 1개)과 공통 halt 동작을
정의한다. 커스텀 노드를 작성하려면 보통 `ActionNode`, `ConditionNode`,
`StatefulActionNode` 중 하나를 상속한다(3절 참고).

---

## 3. Leaf nodes (the behavior you implement)

실제 "작업"과 "조건"은 아래 베이스를 상속해 만든다.

| Class | Role | What to implement |
|---|---|---|
| `ActionNode` | 액션. 동기 또는 비동기(`RUNNING` 반환 가능) | `Status tick()` |
| `ConditionNode` | 컨디션. 참/거짓 검사라 항상 `SUCCESS`/`FAILURE` | `Status tick()` |
| `StatefulActionNode` | **멀티 틱 비동기 액션을 쓰는 표준 방법** | `onStart()`, `onRunning()`, `onHalted()` |
| `SimpleActionNode` | 람다/함수로 즉석에서 만든 액션 | 생성 시 `std::function<Status(TreeNode&)>` |
| `SimpleConditionNode` | 람다/함수로 즉석에서 만든 컨디션 | 동일 |
| `ThreadedActionNode` | **옵트인**: 진짜 블로킹 호출을 워커 스레드로 감쌈 | `work()` (+ 선택적 `onStart()`/`onComplete()`) |

### Async action: `StatefulActionNode`

코루틴이나 별도 스레드 없이 **매 틱 조금씩 진행**함으로써 오래 걸리는
작업("서버에 요청을 보내고 응답을 기다린다" 같은)을 표현하는 표준 패턴이다. (BT
문헌의 비동기 액션 관례.) 이렇게 쪼갤 수 없는 블로킹 호출은 아래
`ThreadedActionNode` 참고.

생명주기:

- 첫 틱(status Idle) : `onStart()` 호출. `RUNNING`을 반환하면 비동기로 전환.
- 이후 틱(status Running) : `onRunning()` 호출. 끝나면 `SUCCESS`/`FAILURE`, 더
  필요하면 `RUNNING`.
- 진행 중 halt(선점)되면 : `onHalted()` 호출(필요하면 여기서 자원 정리).

```cpp
class ApproachObject : public actree::StatefulActionNode {
 public:
  using StatefulActionNode::StatefulActionNode;
  Status onStart() override   { sendGoal(); return Status::Running; }  // send request, start waiting
  Status onRunning() override { return arrived() ? Status::Success : Status::Running; }
  void   onHalted() override  { cancelGoal(); }   // cancel if stopped mid-way
};
```

### Blocking action: `ThreadedActionNode`

`StatefulActionNode`는 매 틱 조금씩 진행할 수 있는 작업을 담당한다. 그러나 어떤
작업은 **쪼갤 수 없는 블로킹 호출**(블로킹 시스템콜, 느린 동기 라이브러리 호출)
이라 직접 틱하면 트리 전체가 멈춘다. `ThreadedActionNode`는 그런 작업을 워커
스레드에서 실행하면서 트리는 계속 틱하게 하는 **옵트인** 노드다.

- `onStart()`는 워커 시작 전 **틱 스레드**에서 실행된다 - 여기서 입력 포트를
  읽어 담아 둔다.
- `work()`는 **워커 스레드**에서 실행된다 - 블로킹 작업을 한다. 블랙보드를
  **건드리면 안 되고**, `isHaltRequested()`를 폴링해 설정되면 즉시 반환해야 한다.
- `onComplete(Status)`는 워커가 끝난 뒤 **틱 스레드**에서 실행된다 - 여기서 출력
  포트를 쓴다.

```cpp
class BlockingCall : public actree::ThreadedActionNode {
 public:
  using ThreadedActionNode::ThreadedActionNode;
 protected:
  void   onStart() override          { request_ = getInput<std::string>("req").value_or(""); }
  Status work() override             { ok_ = doBlockingCall(request_); return ok_ ? Status::Success : Status::Failure; }
  void   onComplete(Status) override { setOutput("done", ok_); }
 private:
  std::string request_;
  bool ok_ = false;
};
```

꼭 필요할 때만, 작업을 틱으로 쪼갤 수 없을 때만 쓰라(그 외에는
`StatefulActionNode`를 선호). 주의: 워커는 `onStart()`에서 찍은 스냅샷만
본다(진행 중 블랙보드 반응성 없음). `halt()`는 취소를 신호한 뒤 워커를
**조인**하므로, 블로킹 호출을 취소할 수 없으면 `halt()`는 그것이 반환할 때까지
기다린다. 스레드 액션을 쓰는 서브트리는 더 이상 타이밍이 결정적이지 않다. 큰
데이터는 블랙보드가 아니라 사용자 소유의 사이드 채널로 전달하라.

---

## 4. Control nodes (Control node / Composite node)

자식이 여럿이며 실행 흐름을 제어한다. 괄호 안 이름은 등록 ID(JSON `type`에 쓰는
이름)다.

### Sequential execution

- **`Sequence`** - "모두 성공해야 함"(논리 AND). 자식을 앞에서부터 틱하고,
  **하나라도 실패하는 순간 즉시 `FAILURE`**가 되어 처음으로 돌아간다. 모두
  성공하면 `SUCCESS`. `RUNNING` 자식의 위치를 기억한다.
- **`SequenceWithMemory`** - `Sequence`와 같지만 **실패 시 진행을 리셋하지
  않는다**. 다음 틱에 실패한 자식부터 재시도하며, 이미 성공한 앞 자식들은 다시
  틱하지 않는다. (BT 문헌/BehaviorTree.CPP의 "memory" 시퀀스, 예전 이름
  SequenceStar.)

### Selection (Fallback = Selector)

- **`Fallback`** - "하나라도 성공하면 성공"(논리 OR, Selector라고도 함). 자식을
  앞에서부터 틱하고, **하나라도 성공하는 순간 즉시 `SUCCESS`**. 모두 실패하면
  `FAILURE`. `RUNNING` 자식의 위치를 기억한다.

### Reactive (react immediately to condition changes)

- **`ReactiveSequence`** - **매 틱 처음부터 재평가**하는 Sequence. 어떤 자식이
  `RUNNING`이면 나머지 자식은 halt(선점)된다. 앞쪽 조건이 바뀔 때 즉시 반응해야
  할 때 쓴다.
- **`ReactiveFallback`** - Fallback의 reactive 버전. 역시 매 틱 처음부터
  재평가한다.

### Parallel

- **`Parallel`** - 한 틱 안에서 **모든 자식을 평가**한다. 성공한 자식 수가
  **성공 임계**에 도달하면 `SUCCESS`, 실패가 **실패 임계**에 도달하면(또는 성공
  임계를 더 이상 달성할 수 없으면) `FAILURE`, 그 외에는 `RUNNING`.

Parallel 임계는 입력 포트로 조정한다(선택):

- `success_count` : 기본 `-1`(= 모든 자식이 성공해야 함)
- `failure_count` : 기본 `1`(= 하나라도 실패하면 실패)
- 음수 값은 자식 수 기준 상대값이다(`-1`은 전부, `-2`는 전부에서 하나 적게).

- **`ParallelAll`** - **`Parallel`의 예측 가능한 형제**: **자식을 조기에 halt하지
  않는다**. 모든 자식을 먼저 완료까지 틱하고(각 자식은 라운드당 정확히 한 번
  실행되고, 끝난 뒤 다시 틱되지 않음), 전부 끝날 때까지 `RUNNING`을 반환한다(이미
  충분히 실패했더라도). 그런 다음 최소 `failure_count`개의 자식이 실패했으면
  `FAILURE`, 아니면 `SUCCESS`를 반환한다. `success_count`는 없다.

- `failure_count` : 기본 `1`(음수는 자식 수 기준 상대값, `-1` = 전부 실패),
  `[1, child count]`로 클램프되어 두 결과 모두 도달 가능하다.

### Conditional branching

- **`IfThenElse`** - **자식 2개 또는 3개**: 자식 0이 조건, 자식 1이 `then` 분기,
  자식 2가 선택적 `else` 분기다. 조건이 `SUCCESS`면 `then`을, `FAILURE`면
  `else`를 실행한다(`else`가 없으면 `FAILURE`). 선택된 분기는 **래치된다**:
  분기가 `RUNNING`인 동안 조건을 다시 틱하지 않는다.
- **`WhileDoElse`** - `IfThenElse`의 **reactive** 버전(자식 2개 또는 3개).
  **매 틱 조건을 다시 평가**하고, 조건이 뒤집히면 실행 중이던 분기를 halt한 뒤
  다른 분기로 넘어간다(`else`가 없으면 `FAILURE`).
- **`Switch`** - **자식 2개 이상**: case 분기 `N`개 뒤에 default 분기 하나.
  포트 `variable`의 값을 `case_1 .. case_N`과 문자열로 비교해 처음 일치하는
  자식을, 일치하는 것이 없으면 마지막(default) 자식을 틱한다. 매 틱 `variable`을
  다시 읽으며, 자식이 `RUNNING`인 동안 선택이 바뀌면 그 자식을 halt하고 새
  선택을 틱한다.

```json
{ "type": "Switch",
  "ports": { "variable": "{mode}", "case_1": "patrol", "case_2": "charge" },
  "children": [
    { "type": "Patrol" },
    { "type": "GoCharge" },
    { "type": "Wait" }
  ] }
```

### Error handling

- **`TryCatch`** - **자식 2개 이상**: 자식 `0 .. N-2`가 **try** 본문
  (`Sequence`처럼 순서대로 실행)이고, 마지막 자식이 **catch**다. 모든 try 자식이
  성공하면 `SUCCESS`이고 catch는 건너뛴다. try 자식이 실패하면 이후 try 자식은
  건너뛰고 catch가 (같은 틱에) 정리용으로 실행된다. 그 뒤 노드는 catch 자신의
  결과와 무관하게 `FAILURE`를 반환한다. 스크립팅 없이 정리/롤백을 보장하는
  방법이다.

---

## 5. Decorator nodes (Decorator node)

**하나의** 자식을 감싸 그 결과를 바꾸거나 반복/제한한다.

| Registration ID | Behavior | Input ports |
|---|---|---|
| `Inverter` | 성공과 실패를 뒤집음(`SUCCESS` <-> `FAILURE`). `RUNNING`은 통과. | - |
| `ForceSuccess` | 자식이 `RUNNING`이면 `RUNNING`, 아니면 항상 `SUCCESS`. | - |
| `ForceFailure` | 자식이 `RUNNING`이면 `RUNNING`, 아니면 항상 `FAILURE`. | - |
| `KeepRunningUntilFailure` | 자식이 계속 성공하는 동안 `RUNNING`, 자식이 실패하면 `FAILURE`. | - |
| `RunOnce` | 자식을 종료 결과까지 한 번 실행한 뒤, 이후 매 틱 그 결과를 자식을 다시 실행하지 않고 재생한다. 래치는 `halt()`에도 유지된다. | - |
| `Repeat` | 자식이 `num_cycles`번 성공할 때까지 반복. 중간에 자식이 실패하면 즉시 `FAILURE`. | `num_cycles`(기본 1, `-1`은 무한) |
| `RetryUntilSuccessful` | 자식이 실패하면 최대 `num_attempts`번 재시도. 성공하면 `SUCCESS`, 모든 시도를 소진하면 `FAILURE`. | `num_attempts`(기본 1, `-1`은 무한) |
| `Timeout` | 자식이 tick time으로 `msec` 밀리초 안에 끝나지 않으면 자식을 halt하고 `FAILURE` 반환. 틱될 때만 확인하며, `0`이면 즉시 실패. | `msec`(기본 0) |
| `Delay` | 자식을 tick time으로 `delay_msec`만큼 미룬 뒤(자식을 틱하지 않고 `RUNNING` 반환), 완료까지 틱한다. | `delay_msec`(기본 0) |

---

## 6. Blackboard and ports (passing data between nodes)

### Blackboard

노드가 값을 주고받는 공유 키-값 저장소.

```cpp
auto bb = actree::Blackboard::create();
bb->set<int>("battery", 87);
```

API: `set<T>(key, value)`(`T`는 `BlackboardValue` 대안 중 하나여야 함),
`setValue(key, BlackboardValue)`, `get(key)`(값을 복사로 반환), `contains(key)`,
`clear()`. 내부적으로 경계가 있는 `std::variant`(`BlackboardValue`)를 저장하며 -
`std::any`가 없어 RTTI나 숨은 할당이 없다 - 스레드 안전하다(mutex).

### Port

노드 설정(`NodeConfig::ports`)의 각 엔트리는 **리터럴 값**이거나 **블랙보드 키를
가리키는 `{key}`**다. 이것이 BT가 노드를 블랙보드에 연결하는 표준 방식이다(포트
리매핑).

```cpp
template<class T> std::optional<T> getInput(key);   // input port: nullopt if missing or conversion fails
template<class T> bool setOutput(key, value);        // output port: writes to the blackboard
```

- `"message": "hello"` : 리터럴 값. `getInput<std::string>("message")`는
  `"hello"`.
- `"level": "{battery}"` : 블랙보드의 `battery` 엔트리를 가리킨다. 타입 `T`로
  저장돼 있으면 바로 읽고, `std::string`으로 저장돼 있으면 `convertFromString<T>`
  로 변환한다.

### Writing a value from the tree (`SetBlackboard`)

내장 액션 **`SetBlackboard`**는 C++ 코드 없이 트리에서 블랙보드에 값을 쓴다.

```json
{ "type": "SetBlackboard", "ports": { "output_key": "mode", "value": "patrol" } }
```

- `output_key` : 쓸 키의 이름(리터럴, `{key}` 형태가 아님).
- `value` : 리터럴(문자열로 저장) 또는 `{src}`(`src`의 현재 값을 타입 그대로
  복사).
- 쓰고 나면 `SUCCESS`. 포트가 빠졌거나, `{src}`에 값이 없거나, 쓸 수 없는 키면
  `FAILURE`.

### String conversion (`convertFromString<T>`)

포트에 문자열로 도착한 값을 타입으로 바꾸는 데 쓴다. 내장 지원: `std::string`,
`int`, `long`, `unsigned`, `unsigned long`, `float`, `double`,
`bool`(`true/false/1/0`). 사용자 타입은 `convertFromString<T>` 특수화를 추가하라.

---

## 7. Tree definition (JSON)

트리는 JSON으로 선언한다. 각 노드는 다음 필드를 가진 객체다.

| Field | Required | Description |
|---|---|---|
| `type` | yes | 등록 ID. 내장 노드 이름(Sequence 등) 또는 사용자가 등록한 액션/컨디션 이름. |
| `name` | - | 인스턴스 이름(생략 시 기본값은 `type`). |
| `ports` | - | 포트 이름과 값(string/number/boolean, 내부적으로 문자열로 보관). |
| `children` | - | 자식 노드 배열. Control 노드 1개 이상, Decorator 노드 정확히 1개, Leaf 노드 0개. |

최상위는 `{"root": <node>}` 또는 노드 객체 자체를 허용한다.

문서는 엄격하게 검사한다. 정의되지 않은 필드(필드 이름의 오타 포함), 타입이
틀린 필드, 한 객체 안에 두 번 나온 키가 있으면 트리 생성이 에러를 반환한다.
number 포트 값은 문서에 적힌 표기 그대로 보관되므로(`1e-7`은 `1e-7`) 정밀도를
잃지 않는다.

```json
{
  "root": {
    "type": "Sequence",
    "children": [
      { "type": "SaySomething", "ports": { "message": "hi" } },
      { "type": "RetryUntilSuccessful", "ports": { "num_attempts": 3 },
        "children": [ { "type": "ApproachObject" } ] }
    ]
  }
}
```

> 트리 포맷은 표준 JSON이며 벤더링한 yyjson 라이브러리로 파싱한다
> ([docs/external-libraries.md](external-libraries.md) 참고):
> object/array/string/number/boolean/null과 일반적인 이스케이프
> (`\n \t \" \\ \uXXXX`).

### Named trees and `SubTree`

문서는 `trees` 객체에 **이름 붙은 트리** 여러 개를 담고, `root`에 시작할 트리의
이름을 쓸 수 있다. 내장 **`SubTree`** 노드는 그 자리에 이름 붙은 트리를 끼워
넣으므로, 같은 트리를 여러 곳에서 재사용할 수 있다.

```json
{
  "root": "Main",
  "trees": {
    "Main": { "type": "Sequence", "children": [
      { "type": "SubTree", "id": "Fetch", "remap": { "item": "{cup}" } },
      { "type": "SubTree", "id": "Fetch", "remap": { "item": "blue plate" } }
    ] },
    "Fetch": { "type": "Sequence", "children": [ ... ] }
  }
}
```

| Field | Required | Description |
|---|---|---|
| `type` | yes | `"SubTree"` |
| `id` | yes | 끼워 넣을 트리의 이름 |
| `name` | - | 인스턴스 이름(생략 시 기본값은 `id`) |
| `remap` | - | 경계 리매핑: 서브트리 안의 키 -> 바깥의 값 |
| `children` | - | 허용 안 됨 |
| `ports` | - | 허용 안 됨. 경계를 넘는 데이터는 `remap`으로 준다 |

- 서브트리는 **빌드 시점에 확장**된다. 틱 시점의 `SubTree`는 자기 트리의 결과를
  그대로 돌려주는 통과 노드다.
- 각 `SubTree`는 **자기만의 블랙보드 스코프**를 가진다. 서브트리 안의 키는
  기본적으로 비공개이고, `remap`에 적은 키만 경계를 넘는다: `"item": "{cup}"`은
  부모의 `cup`과 같은 항목(읽기/쓰기)이고, `"item": "blue plate"`는 읽기 전용
  리터럴이다.
- 없는 트리 이름을 가리키거나, 트리가 `SubTree`를 통해 (직접 또는 다른 트리를
  거쳐) 자기 자신에 닿으면 빌드가 실패한다(에러 Result).

`examples/subtree.cpp` 예제(`./build/actree_ex_subtree`)를 참고.

### Splitting a tree across files (`include`)

큰 동작은 여러 JSON 문서로 나눌 수 있다. 문서는 최상위 `include` 배열에 다른
문서를 나열하며, 도달 가능한 모든 문서의 이름 붙은 트리(`trees`)가 **하나의 평면
네임스페이스**로 병합된다. 따라서 한 파일의 `SubTree`가 다른 파일에 정의된 트리를
확장할 수 있다.

```json
// patrol.json - a library document: named trees only, no root needed
{ "trees": { "Patrol": { "type": "Sequence", "children": [ ... ] } } }

// mission.json - the entry document: it MUST select the root
{
  "include": ["patrol.json"],
  "root": "Mission",
  "trees": {
    "Mission": { "type": "Sequence", "children": [
      { "type": "Say", "ports": { "message": "begin" } },
      { "type": "SubTree", "id": "Patrol" }
    ] }
  }
}
```

- `include`는 문서 최상위에서만 허용되며, 노드 안에서는 쓸 수 없다.
- include는 전이적일 수 있다. 여러 경로로 도달하는 문서(다이아몬드)는 한 번만
  병합된다.
- 에러(트리 빌드 시 에러 Result로 반환): 서로 다른 두 문서가 같은 트리 이름을
  정의하는 경우(조용한 덮어쓰기 없음), include 순환(자기 자신 include 포함),
  로드할 수 없는 참조.
- 합성은 전부 빌드 시점에 일어나며, 결과 트리는 단일 문서 트리와 똑같이 틱된다.

---

## 8. Factory and tree execution

### Registering nodes

액션/컨디션을 **JSON `type`과 동일한 문자열 ID** 아래 등록한다. 내장 노드는
자동으로 등록된다.

```cpp
actree::ActionTreeFactory factory;
factory.registerNodeType<MyAction>("MyAction");
factory.registerSimpleAction("Ok", [](actree::TreeNode&){ return Status::Success; });
factory.registerSimpleCondition("IsBatteryOk", [](actree::TreeNode&){ return Status::Success; });
```

또한: `registerBuilder(id, builder)`, `isRegistered(id)`.

### Creating a tree (return-based error handling)

생성 API는 예외를 던지지 않고 `Result<T>`를 반환한다. 잘못된 JSON, 알 수 없는
`type`, 잘못된 자식 수 등은 에러 Result로 전달된다(docs/cpp-coding-guidelines.md
참고).

```cpp
Result<Tree> built = factory.createTreeFromJson(jsonText);
if (!built) {
  std::cerr << built.error() << "\n";   // the failure reason
} else {
  Tree& tree = built.value();
  // ... use tree
}

Result<Tree>    b2  = factory.createTreeFromDefinition(nodeDef);              // from an in-memory IR (NodeDef)
Result<TreeSet> def = ActionTreeFactory::parseDefinitionFromJson(jsonText);  // parse only
```

`Result<T>` API: `hasValue()` / `explicit operator bool`, `value()`, `error()`.

### Loading multiple documents (files or a custom source)

일반 `createTreeFromJson(text)` / `parseDefinitionFromJson(text)`는 다른 문서를
가져올 방법이 없으므로 비어 있지 않은 `include`를 가진 문서를 거부한다. 다중 문서
트리를 로드하는 방법은 두 가지다.

```cpp
// 1) From the filesystem: includes resolve relative to the referring file.
Result<Tree>    t1 = factory.createTreeFromFile("trees/mission.json");
Result<TreeSet> d1 = ActionTreeFactory::parseDefinitionFromFile("trees/mission.json");

// 2) From any other source (in-memory, network, editor, ...): pass a resolver.
SourceResolver resolver = [&](const std::string& ref, const std::string& from)
    -> Result<ResolvedDocument> {
  // ref: the include string as written; from: id of the referring document
  // (empty for the in-memory entry document). Return a non-empty, stable id
  // that identifies the document, plus its JSON text, or an error Result.
  auto it = docs.find(ref);  // e.g. std::map<std::string, std::string> docs
  if (it == docs.end()) return Result<ResolvedDocument>::failure("no such doc: " + ref);
  return ResolvedDocument{ref, it->second};
};
Result<Tree>    t2 = factory.createTreeFromJson(entryJson, resolver);
Result<TreeSet> d2 = ActionTreeFactory::parseDefinitionFromJson(entryJson, resolver);
```

- **파일시스템 로딩**은 엔트리 파일의 디렉터리 하위 트리로 제한된다. 절대 경로
  참조와 `..` 또는 심볼릭 링크를 통한 탈출은 에러이며, 없는 파일은 읽기 에러다.
  문서의 식별자는 정규화된(심볼릭 링크를 해석한) 경로이므로, 같은 파일을 서로 다른
  경로로 표기해도 하나의 문서로 본다.
- **사용자 정의 resolver**: 반환하는 `id`가 다이아몬드 중복 제거, 순환 감지,
  이름 중복 검사에 쓰이는 문서 식별자다.
- 모든 실패(읽을 수 없는 참조, 트리 이름 중복, include 순환, 잘못된 트리)는 다른
  생성 API와 마찬가지로 에러 Result로 돌아온다.

`examples/multi_file.cpp` 예제(`./build/actree_ex_multi_file`)를 참고.

### Ticking

```cpp
Status s = tree.tickOnce();            // tick once
Status s = tree.tickWhileRunning();    // repeat until not RUNNING (short sleep between ticks)
tree.halt();                           // stop running nodes
```

- `tickOnce()`는 루트를 한 번 틱한다. 비동기 액션이 있으면 `RUNNING`을 반환할 수
  있고, 다음 주기에 `tickOnce()`를 다시 호출하면 이어간다.
- `tickWhileRunning()`은 "끝날 때까지" 루프를 대신 돌아 주는 편의 함수다.

접근자: `tree.root()`, `tree.blackboard()`, `tree.nodes()`.

### Time (clock)

시간 기반 노드는 시스템 시계를 직접 읽지 않고 트리의 **tick time**을 읽는다:

```cpp
ManualClock clock;                     // starts at 0; set() / advance()
tree.setClock(&clock);                 // not owned; nullptr restores the default
clock.advance(std::chrono::milliseconds(100));
tree.tickOnce();                       // reads the clock once
std::chrono::nanoseconds t = tree.tickTime();  // also node.tickTime()
```

- 트리는 **`tickOnce`마다 한 번** 시계를 읽고, 이전 읽기 이후의 차이 중 0
  이상인 것만 tick time에 더한다. tick time은 0에서 시작하며 줄어들지 않는다. 한
  틱 안의 모든 노드는 같은 값을 본다.
- 기본 시계는 steady 시계이므로 타이머는 실제 시간으로 동작한다. `ManualClock`을
  쓰면 테스트와 시뮬레이션이 정확하고 즉각적이 된다. ROS나 시뮬레이터 시계 같은
  다른 소스를 감싸려면 `Clock`(`now() noexcept`)을 구현한다.
- 뒤로 가는 시계(시뮬레이터 리셋)는 아무것도 더하지 않으므로 실행 중인 타이머는
  진행해 온 만큼을 유지한다. 틱 사이에 시계를 바꿔도 tick time은 뛰거나
  되감기지 않는다. 틱 안에서 `setClock`을 호출하면 `LogicError`다.
- 자체 루프나 시간 소스가 있다면 `tickOnce`를 직접 호출하라. `tickWhileRunning`은
  실제 시간으로 잠든다.
- 실행을 리플레이하려면 매 틱 뒤에 `tree.tickTime()`을 기록하고, 그 값들을
  `ManualClock`으로 새로 빌드한 트리에 다시 넣는다.

`examples/clock.cpp` 예제(`./build/actree_ex_clock`)를 보라.

### Observing and steering a running tree

트리에는 선택적인 훅 두 개를 붙일 수 있다. 둘 다 기본으로 꺼져 있다.

```cpp
struct Logger : actree::TreeObserver {
  void onStatusChange(const actree::TreeNode& node, Status previous, Status next,
                      uint64_t tick_index) noexcept override { /* log it */ }
};
struct FailGrasp : actree::PreTickHook {
  std::optional<Status> onPreTick(const actree::TreeNode& node,
                                  uint64_t tick_index) noexcept override {
    return node.name() == "grasp" ? std::optional<Status>(Status::Failure)
                                  : std::nullopt;
  }
};

Logger logger;
FailGrasp hook;
tree.setObserver(&logger);     // not owned; nullptr removes it
tree.setPreTickHook(&hook);    // not owned; nullptr removes it
```

- **`TreeObserver`** - 노드의 status가 바뀔 때마다(halt로 인한 리셋 포함)
  호출된다. 관찰만 해야 하며 트리를 바꾸면 안 된다. 로깅, 시각화, 기록에 쓴다.
- **`PreTickHook`** - 각 노드의 틱 직전에 호출된다. status를 반환하면 그 노드의
  `tick()` 대신 그 값이 결과가 되고, `std::nullopt`를 반환하면 평소대로 틱된다.
  강제하는 status는 그 노드가 반환할 수 있는 값이어야 한다(`Idle`이나 Condition
  노드의 `RUNNING`은 에러). 고장 주입, 테스트용 대체, 일시 정지에 쓴다.
- 트리는 둘을 소유하지 않는다. 트리가 틱되거나 halt될 수 있는 동안 살려 두거나
  `nullptr`로 떼어 낸다. 둘 다 예외를 던지면 안 된다(`noexcept`).

`examples/instrumentation.cpp` 예제(`./build/actree_ex_instrumentation`)를 참고.

### Recording a run (monitor log)

`protocol::Producer`는 트리의 실행을 모니터 프로토콜의 JSON 메시지로 바꾸고,
`protocol::JsonLinesWriter`는 그것을 한 줄에 하나씩(JSON Lines) 스트림에 쓴다.
호스트는 트리 대신 producer를 통해 틱하고 halt한다.

```cpp
std::ofstream log("run.jsonl");
actree::protocol::JsonLinesWriter writer(log);
actree::protocol::Producer producer(tree, writer);   // before the first tick

while (producer.tickOnce() == Status::Running) { /* ... */ }
producer.halt();     // back to Idle, recorded in the log
producer.endRun();
```

- 로그는 `hello`로 시작하고, 트리 스냅샷(`tree`) 뒤에 틱마다의 status
  변화(`tick`), 틱 사이의 중단(`halt`), 런의 끝(`end`)을 담는다. 스냅샷에 변화를 차례로 적용하면 어느
  시점의 노드 상태든 다시 만들 수 있다.
- producer는 트리의 observer 자리를 쓰므로, 붙어 있는 동안 `tree.setObserver`를
  호출하지 않는다. 직접 observer도 받으려면 `producer.setObserver(&logger)`를
  쓴다.
- 트리와 writer(그리고 writer의 스트림)는 producer보다 오래 살아야 한다.

`examples/monitor_log.cpp` 예제(`./build/actree_ex_monitor_log`)를 참고.

---

## 9. Not yet supported (later phases)

여기는 P1(코어 엔진) 범위라 다음은 아직 **지원하지 않는다**.

- **시각화**(P2: 웹 브라우저 모니터, 라이브 status 스트리밍). 실행 로그 기록은
  이미 된다(8절 "Recording a run").
- **원격 편집과 핫 리로드**(P3)
- **대화형 디버거와 정적 분석**(검증/디버그 도구 단계)

다음은 계획에 없다(비목표).

- **XML 입력**과 BehaviorTree.CPP 호환 XML import(JSON만 지원)
- **스크립팅과 사전/사후조건**(`_skipIf`, `_failureIf` 등) 및 `SKIPPED` status

전체 로드맵은 [`prd.md`](requirements/prd.md) 참고.
