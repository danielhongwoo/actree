# Chapter 5 - Long-running actions

*이 문서는 영문 원본 [05-async-actions.md](../05-async-actions.md)의 한글 번역이다. 내용이 다르면 영문 원본이 기준이다.*

목표: 끝나기까지 여러 틱이 걸리는 액션을 작성하고, 애플리케이션의 메인 루프에서
트리를 구동하고, 실행 중인 액션을 깔끔하게 멈춘다.

## Why not just block?

로봇이 방을 가로질러 이동하는 데는 몇 초가 걸린다. 액션의 `tick()`이 로봇이
도착할 때까지 블로킹한다면 트리 전체가 멈춘다. 다른 어떤 노드도 배터리 경고나
장애물에 반응할 수 없다. 행동 트리는 이 문제를 `RUNNING` status로 푼다.

> 일을 조금만 하고, `RUNNING`을 반환하고, 다음 틱에 이어간다.

매 틱이 짧게 유지되므로 트리는 계속 반응할 수 있다. 스레드도 코루틴도 필요
없다.

## StatefulActionNode

`StatefulActionNode`는 여러 틱에 걸치는 액션의 뼈대를 제공한다. `tick()` 대신
세 개의 콜백을 구현한다.

| 콜백 | 호출 시점 | 반환 |
|---|---|---|
| `onStart()` | 한 번의 실행에서 첫 틱(노드가 idle이었을 때) | 계속하려면 `RUNNING`, 바로 끝내려면 `SUCCESS`/`FAILURE` |
| `onRunning()` | `RUNNING`인 동안 이어지는 매 틱 | `RUNNING`, `SUCCESS`, `FAILURE` |
| `onHalted()` | `RUNNING` 중에 중단되었을 때(선택) | 없음 - 여기서 정리한다 |

틱 사이의 진행 상황은 멤버 변수에 둔다. 노드가 나중에 다시 실행될 수 있도록
`onStart()`에서 초기화한다.

## The program

```cpp
#include <iostream>
#include <string>

#include "actree/actree.h"

using namespace actree;

// Moves one step per tick toward a goal. It never blocks: each tick does a
// little work and returns RUNNING until the goal is reached.
class MoveTo : public StatefulActionNode {
 public:
  using StatefulActionNode::StatefulActionNode;

  Status onStart() override {
    goal_ = getInput<int>("goal").value_or(0);
    pos_ = 0;
    std::cout << "  [" << name() << "] start, goal " << goal_ << "\n";
    return Status::Running;
  }

  Status onRunning() override {
    ++pos_;
    std::cout << "  [" << name() << "] at " << pos_ << "\n";
    return pos_ >= goal_ ? Status::Success : Status::Running;
  }

  void onHalted() override {
    std::cout << "  [" << name() << "] halted at " << pos_ << "\n";
  }

 private:
  int goal_ = 0;
  int pos_ = 0;
};

int main() {
  ActionTreeFactory factory;
  factory.registerNodeType<MoveTo>("MoveTo");

  Result<Tree> built = factory.createTreeFromJson(R"({
    "root": { "type": "Sequence", "children": [
      { "type": "MoveTo", "name": "to-kitchen", "ports": { "goal": 3 } },
      { "type": "MoveTo", "name": "to-door",    "ports": { "goal": 2 } }
    ] }
  })");
  if (!built) {
    std::cerr << "build error: " << built.error() << "\n";
    return 1;
  }
  Tree& tree = built.value();

  // The application's main loop: one tick per cycle.
  for (int cycle = 1; cycle <= 10; ++cycle) {
    Status s = tree.tickOnce();
    std::cout << "cycle " << cycle << ": " << toString(s) << "\n";
    if (s != Status::Running) {
      break;
    }
    // ... the rest of the application's frame: sensors, rendering, sleep ...
  }

  // Interrupting: start again, then halt mid-way.
  std::cout << "--- run again, halt after 2 cycles ---\n";
  tree.tickOnce();
  tree.tickOnce();
  tree.halt();
  std::cout << "root status after halt: " << toString(tree.root()->status()) << "\n";
  return 0;
}
```

출력:

```
  [to-kitchen] start, goal 3
cycle 1: RUNNING
  [to-kitchen] at 1
cycle 2: RUNNING
  [to-kitchen] at 2
cycle 3: RUNNING
  [to-kitchen] at 3
  [to-door] start, goal 2
cycle 4: RUNNING
  [to-door] at 1
cycle 5: RUNNING
  [to-door] at 2
cycle 6: SUCCESS
--- run again, halt after 2 cycles ---
  [to-kitchen] start, goal 3
  [to-kitchen] at 1
  [to-kitchen] halted at 1
root status after halt: IDLE
```

## How RUNNING travels up

- cycle 1에서 `to-kitchen`은 `RUNNING`을 반환한다. `Sequence`도 어느 자식이
  실행 중인지 **기억한 채** `RUNNING`을 반환한다.
- cycle 2-3에서 `Sequence`는 (첫 자식부터 다시 시작하지 않고) 곧바로
  `to-kitchen`으로 돌아간다. `to-kitchen`의 `onRunning()`이 호출된다.
- cycle 3에서 `to-kitchen`이 성공하므로, **같은 틱 안에서** `Sequence`가 다음으로
  넘어가 `to-door`를 시작한다.
- cycle 6에서 `to-door`가 성공하고, `Sequence`가 성공하고, 루프가 끝난다. 그러면
  `Sequence`는 첫 자식부터 다시 시작할 준비가 된다. 두 번째 실행이 그것을
  보여 준다.

즉 노드의 status는 `IDLE`(시작 전, 또는 리셋됨), `RUNNING`, `SUCCESS`,
`FAILURE` 중 하나다. `IDLE`은 틱에서 반환되는 일이 없다. 현재 실행에서 아직
틱되지 않은 노드를 나타낼 뿐이다.

## The tick loop is yours

actree는 스레드나 타이머를 소유하지 않는다. 언제 틱할지는 **사용자가** 정한다.

- `tree.tickOnce()`는 한 번 틱하고 즉시 반환한다. 자신의 루프(제어 루프, 게임
  프레임, 타이머 콜백)에서 호출한다. 애플리케이션에서 흔히 쓰는 방식이다.
- `tree.tickWhileRunning(sleep)`은 도구와 테스트를 위한 편의 함수다. 루트가 더
  이상 `RUNNING`이 아닐 때까지 틱하며, 틱 사이에 `sleep`(기본 1 ms)만큼 잔다.
  트리가 끝날 때까지 호출한 스레드를 블로킹한다.

## Stopping: halt()

`tree.halt()`는 트리를 중단한다. `RUNNING`인 모든 노드에 멈추라고 알리고(그
노드의 `onHalted()`가 실행된다) 모든 노드를 `IDLE`로 리셋한다(유일한 예외인
`RunOnce`는 7장에서 나온다). 다음 틱은 트리를 처음부터 시작한다. Control 노드도
스스로 자식을 halt한다 - 예를 들어 reactive 노드가 판단을 바꿀 때(다음 장)나
타임아웃이 발동할 때(7장). 액션이 도중에 끊길 때 반드시 해야 하는 정리 작업 -
모터 정지, 요청 취소 - 은 `onHalted()`에 둔다.

## Genuinely blocking calls: ThreadedActionNode

블로킹 라이브러리 호출처럼 작은 단계로 나눌 수 없는 작업도 있다.
`ThreadedActionNode`는 그런 작업을 워커 스레드에서 실행하고, 그동안 트리는 계속
틱한다(워커가 끝날 때까지 노드는 `RUNNING`을 반환한다).

| 콜백 | 실행 스레드 | 용도 |
|---|---|---|
| `onStart()` | 틱 스레드 | 입력 포트를 읽는다 |
| `work()` | 워커 스레드 | 블로킹 작업. `SUCCESS`/`FAILURE`를 반환한다. 블랙보드를 건드려서는 **안 된다**. `isHaltRequested()`를 확인하고, 설정되어 있으면 일찍 반환한다. |
| `onComplete(result)` | 틱 스레드 | 출력 포트를 쓴다 |

```cpp
// Wraps a blocking call (here: a sleep standing in for a slow library call).
class SlowQuery : public ThreadedActionNode {
 public:
  using ThreadedActionNode::ThreadedActionNode;

 protected:
  // Tick thread: read inputs here, never in work().
  void onStart() override { query_ = getInput<std::string>("query").value_or("?"); }

  // Worker thread: the blocking work. No blackboard access here.
  Status work() override {
    for (int i = 0; i < 5; ++i) {
      if (isHaltRequested()) {
        return Status::Failure;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    answer_ = "answer to " + query_;
    return Status::Success;
  }

  // Tick thread: write outputs here.
  void onComplete(Status result) override {
    if (result == Status::Success) {
      (void)setOutput("answer", answer_);
    }
  }

 private:
  std::string query_;
  std::string answer_;
};
```

`{ "type": "SlowQuery", "ports": { "query": "weather", "answer": "{reply}" } }`로
끝날 때까지 틱하면 블랙보드 항목 `reply`에 `"answer to weather"`가 남는다.

스레드는 강제로 죽일 수 없으므로, `halt()`는 halt 플래그를 설정한 뒤 `work()`가
반환하기를 **기다린다** - `isHaltRequested()`를 전혀 확인하지 않는 `work()`는
`halt()`를 블로킹시킨다. 아직 실행 중일 수 있는 트리는 파괴하기 전에 항상
halt하라. 작업을 틱 단위로 나눌 수 있다면 언제나 `StatefulActionNode`를 우선하라.

[examples/async_parallel.cpp](../../../examples/async_parallel.cpp)도 비슷한 여러
틱짜리 액션을 쓰고, [examples/threaded.cpp](../../../examples/threaded.cpp)는
`Timeout`이 halt하는 경우를 포함해 `ThreadedActionNode`를 실행한다.

## Try it

- `goal`이 `0`이면 `to-kitchen`의 `onStart()`가 `Status::Success`를 반환하게 하고,
  goal을 `0`으로 설정해 보라. 이제 실행은 몇 cycle이 걸리는가?
- 루프를 `tree.tickWhileRunning()`으로 바꿔 보라.

이전: [4장](04-blackboard.md) -
다음: [6장 - 변화에 반응하기와 동시에 여러 일 하기](06-reactive-parallel.md) -
[튜토리얼 목차](README.md)
