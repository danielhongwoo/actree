# Chapter 7 - Decorator nodes and error handling

*이 문서는 영문 원본 [07-decorators.md](../07-decorators.md)의 한글 번역이다. 내용이 다르면 영문 원본이 기준이다.*

목표: 자식 하나의 동작 방식을 바꾸고 - 재시도, 반복, 반전, 시간 제한 - 무언가
실패했을 때 정리 작업을 보장한다.

## Decorator nodes

**Decorator 노드**는 자식이 정확히 하나다. 자식을 틱한 뒤 결과를 바꾸거나, 자식을
틱할지와 몇 번 틱할지를 정한다. Decorator 노드를 쓰면 안쪽 노드를 건드리지 않고
어떤 서브트리에든 "세 번 재시도"나 "2초 후 포기"를 덧붙일 수 있다.

| Decorator 노드 | 포트 | 하는 일 |
|---|---|---|
| `Inverter` | - | `SUCCESS` <-> `FAILURE`. `RUNNING`은 그대로 통과 |
| `ForceSuccess` | - | 끝난 자식의 결과를 `SUCCESS`로 바꾼다 |
| `ForceFailure` | - | 끝난 자식의 결과를 `FAILURE`로 바꾼다 |
| `RetryUntilSuccessful` | `num_attempts`(기본 1, `-1` = 무한) | `FAILURE` 후 자식을 다시 틱한다. 최대 `num_attempts`번 시도 |
| `Repeat` | `num_cycles`(기본 1, `-1` = 무한) | `SUCCESS` 후 자식을 다시 틱해 `num_cycles`번 성공할 때까지 반복한다. 첫 `FAILURE`에서 실패 |
| `KeepRunningUntilFailure` | - | 자식이 성공하는 동안 `RUNNING`을 반환하고, 실패하면 `FAILURE`를 반환한다 |
| `RunOnce` | - | 자식을 한 번 끝까지 실행한 뒤, 다시 틱하지 않고 그 결과를 재현한다(`halt()`를 거쳐도 유지) |
| `Timeout` | `msec`(기본 0 = 즉시 실패) | 자식이 `msec` 밀리초 안에 끝나지 않으면 실패한다(자식은 halt) |
| `Delay` | `delay_msec`(기본 0) | 자식을 틱하기 전에 `delay_msec` 밀리초를 기다린다(그동안 `RUNNING` 반환) |

JSON에서 Decorator 노드는 원소가 하나인 `children` 배열을 가진 Control 노드처럼
쓴다.

## The program

`Flaky`는 설정한 횟수만큼 실패한 뒤 성공한다 - 항상 되지는 않는 네트워크 연결이나
잡기 동작을 흉내 낸다.

```cpp
#include <iostream>
#include <string>

#include "actree/actree.h"

using namespace actree;

// Fails on its first "fail_times" ticks, then succeeds.
class Flaky : public ActionNode {
 public:
  using ActionNode::ActionNode;

 protected:
  Status tick() override {
    ++calls_;
    const bool ok = calls_ > getInput<int>("fail_times").value_or(0);
    std::cout << "  [" << name() << "] attempt " << calls_ << " -> "
              << (ok ? "SUCCESS" : "FAILURE") << "\n";
    return ok ? Status::Success : Status::Failure;
  }

 private:
  int calls_ = 0;
};

void run(ActionTreeFactory& factory, const std::string& title, const std::string& json) {
  std::cout << "=== " << title << " ===\n";
  Result<Tree> built = factory.createTreeFromJson(json);
  if (!built) {
    std::cerr << "build error: " << built.error() << "\n";
    return;
  }
  Status s = built.value().tickWhileRunning();
  std::cout << "result: " << toString(s) << "\n";
}

int main() {
  ActionTreeFactory factory;
  factory.registerNodeType<Flaky>("Flaky");
  factory.registerSimpleAction("Say", [](TreeNode& self) {
    std::cout << "  [Say] " << self.getInput<std::string>("message").value_or("") << "\n";
    return Status::Success;
  });

  run(factory, "RetryUntilSuccessful", R"({
    "root": { "type": "RetryUntilSuccessful", "ports": { "num_attempts": 5 },
              "children": [ { "type": "Flaky", "name": "connect", "ports": { "fail_times": 2 } } ] }
  })");

  run(factory, "Inverter", R"({
    "root": { "type": "Inverter",
              "children": [ { "type": "Flaky", "name": "door-locked", "ports": { "fail_times": 1 } } ] }
  })");

  run(factory, "Repeat", R"({
    "root": { "type": "Repeat", "ports": { "num_cycles": 3 },
              "children": [ { "type": "Say", "ports": { "message": "beep" } } ] }
  })");

  run(factory, "TryCatch", R"({
    "root": { "type": "TryCatch", "children": [
      { "type": "Say", "ports": { "message": "grab the cup" } },
      { "type": "Flaky", "name": "lift-cup", "ports": { "fail_times": 1 } },
      { "type": "Say", "ports": { "message": "serve" } },
      { "type": "Say", "ports": { "message": "cleanup: open gripper" } }
    ] }
  })");
  return 0;
}
```

출력:

```
=== RetryUntilSuccessful ===
  [connect] attempt 1 -> FAILURE
  [connect] attempt 2 -> FAILURE
  [connect] attempt 3 -> SUCCESS
result: SUCCESS
=== Inverter ===
  [door-locked] attempt 1 -> FAILURE
result: SUCCESS
=== Repeat ===
  [Say] beep
  [Say] beep
  [Say] beep
result: SUCCESS
=== TryCatch ===
  [Say] grab the cup
  [lift-cup] attempt 1 -> FAILURE
  [Say] cleanup: open gripper
result: FAILURE
```

`RetryUntilSuccessful`과 `Repeat`는 자식이 즉시 끝나는 한 **한 틱 안에서**
반복한다는 점에 주목하라. 자식 자체가 `RUNNING`을 반환할 때만 `RUNNING`을
반환하고 다음 틱에 이어간다.

## Timeouts

`Timeout`은 자신의 실행이 시작된 첫 틱부터의 경과 시간을 트리의 **tick time**으로
잰다. 트리는 `tickOnce`마다 시계를 한 번 읽으며, 기본 시계는 시스템의 steady
시계이므로 이것은 실제 시간이다. 끝나지 않는 액션을 감싸면:

```cpp
// Never finishes on its own.
class Spin : public StatefulActionNode {
 public:
  using StatefulActionNode::StatefulActionNode;
  Status onStart() override { return Status::Running; }
  Status onRunning() override { return Status::Running; }
  void onHalted() override { std::cout << "  [" << name() << "] halted\n"; }
};
```

```json
{ "type": "Timeout", "ports": { "msec": 50 },
  "children": [ { "type": "Spin", "name": "wait-for-reply" } ] }
```

`tickWhileRunning(std::chrono::milliseconds(10))`으로 틱하면 약 50 ms 후에
다음을 출력한다.

```
  [wait-for-reply] halted
result: FAILURE
```

타임아웃은 decorator가 틱될 때만 확인되므로, 그 정밀도는 트리를 얼마나 자주
틱하느냐에 달려 있다.

## Controlling time

여기서는 50 ms를 기다려도 괜찮지만, 10분짜리 타임아웃을 테스트하는 데 10분이
걸려서는 안 된다. 트리에 **`ManualClock`을** 주면 시간이 언제 흐를지 직접 정할
수 있다. 이 시계는 0에서 시작하고, `advance()`(또는 `set()`)로 즉시 움직인다.
루프는 `tickOnce`로 직접 돌려라 - `tickWhileRunning`은 실제 시간으로 잠들기
때문에 수동 시계가 움직이는 것을 결코 보지 못한다.

```cpp
#include <chrono>
#include <iostream>

#include "actree/actree.h"

using namespace actree;

// Never finishes on its own.
class Spin : public StatefulActionNode {
 public:
  using StatefulActionNode::StatefulActionNode;
  Status onStart() override { return Status::Running; }
  Status onRunning() override { return Status::Running; }
  void onHalted() override { std::cout << "  [" << name() << "] halted\n"; }
};

int main() {
  ActionTreeFactory factory;
  factory.registerNodeType<Spin>("Spin");
  Result<Tree> built = factory.createTreeFromJson(R"({
    "root": { "type": "Timeout", "ports": { "msec": 50 },
              "children": [ { "type": "Spin", "name": "wait-for-reply" } ] }
  })");
  if (!built) {
    std::cerr << "build error: " << built.error() << "\n";
    return 1;
  }
  Tree& tree = built.value();

  ManualClock clock;      // starts at 0; we decide when time passes
  tree.setClock(&clock);  // the tree reads it once per tickOnce

  Status s = Status::Running;
  while (s == Status::Running) {
    s = tree.tickOnce();
    std::cout << "t = " << std::chrono::duration_cast<std::chrono::milliseconds>(
                               tree.tickTime()).count()
              << " ms: " << toString(s) << "\n";
    clock.advance(std::chrono::milliseconds(20));  // 20 ms per tick, instantly
  }
  return 0;
}
```

즉시 나오는 출력:

```
t = 0 ms: RUNNING
t = 20 ms: RUNNING
t = 40 ms: RUNNING
  [wait-for-reply] halted
t = 60 ms: FAILURE
```

`Delay`도, 시뮬레이터도 같은 방식으로 동작한다. 매 틱 전에 시계를 시뮬레이션
시간으로 설정하면 된다. 그 시간이 뒤로 가면(시뮬레이터 리셋) 트리는 그 차이를
0으로 세므로, 실행 중인 타이머는 멈추지 않고 진행해 온 만큼을 유지한다.
[examples/clock.cpp](../../../examples/clock.cpp)는 시간 진행, 리셋, 그리고
기록된 tick time의 리플레이를 보여 준다.

## Error handling with TryCatch

`TryCatch`는 **마지막 자식이 "catch"**이고 나머지 자식이 "try" 본문인 Control
노드다.

- try 자식들은 `Sequence`처럼 순서대로 실행된다.
- 모두 성공하면 `TryCatch`는 `SUCCESS`를 반환하고 catch는 실행되지 않는다.
- 하나가 실패하면 남은 try 자식은 건너뛰고 **catch가 실행된다**.
  `TryCatch`는 catch가 끝나면 - catch 자신이 무엇을 반환했든 - `FAILURE`를
  반환한다.

catch는 복구가 아니라 **정리**용이다. 실패 경로에서 무언가가 반드시 일어나도록
(그리퍼 놓기, 밸브 잠그기) 보장하면서도 실패는 여전히 위로 보고한다. 대신 복구를
하려면(계획 B를 시도하고 성공을 보고) `Fallback`을 쓴다. 위의 TryCatch 실행과
비교해 보라. `serve`는 건너뛰었고, `cleanup`은 실행되었으며, 결과는 여전히
`FAILURE`다.

자유롭게 조합할 수 있다. 첫 자식이 `TryCatch`인 `Fallback`은 "정리가 보장된 계획
A를 시도하고, 안 되면 계획 B"가 된다.

[examples/decorators.cpp](../../../examples/decorators.cpp),
[examples/time.cpp](../../../examples/time.cpp),
[examples/try_catch.cpp](../../../examples/try_catch.cpp)를 보라.

## Try it

- `connect`의 `num_attempts`를 `2`로 설정해 보라. 결과는 무엇인가?
- 기존 `RetryUntilSuccessful`을 옮겨 `TryCatch` 안의 `lift-cup` 노드를 감싸 보라.
  정리 작업은 여전히 실행되는가?
- `Timeout` 안에서 `Spin`을 `Delay`(`"delay_msec": 100`)로 감싸 보라. 자식이
  한 번이라도 틱되는가?
- `ManualClock` 프로그램에서 20 ms 대신 50 ms씩 진행해 보라. `Timeout`은 몇 번째
  틱에서 실패하는가?

이전: [6장](06-reactive-parallel.md) -
다음: [8장 - 트리 재사용: 서브트리](08-subtrees.md) -
[튜토리얼 목차](README.md)
