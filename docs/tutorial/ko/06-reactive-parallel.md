# Chapter 6 - Reacting to change and doing things at once

*이 문서는 영문 원본 [06-reactive-parallel.md](../06-reactive-parallel.md)의 한글 번역이다. 내용이 다르면 영문 원본이 기준이다.*

> Status: written

목표: 실행 중인 트리가 condition의 변화를 알아차리게 하고, 여러 액션을 같은
틱들 동안 함께 실행한다.

## The problem with remembering

5장에서 `Sequence`는 실행 중인 자식을 **기억했다가** 다음 틱에 곧바로 그
자식으로 돌아갔다. 효율적이지만, 실행 중인 자식보다 앞에 있는 condition은
**다시 확인되지 않는다**는 뜻이기도 하다. 로봇이 "배터리 괜찮나?"를 한 번 확인한
뒤 한 시간 동안 순찰한다면, 배터리가 떨어지는 것을 알아차리지 못한다.

**Reactive** Control 노드가 이 문제를 푼다. 이 노드들은 **매 틱마다 첫 자식부터**
자식을 다시 평가한다. 앞쪽 자식의 답이 바뀌면 즉시 반응해 실행 중이던 자식을
halt한다.

## The program

같은 트리를 두 번 실행한다. 한 번은 `Sequence`로, 한 번은 `ReactiveSequence`로.
cycle 3 직전에 애플리케이션이 블랙보드 항목 `battery_ok`를 `false`로 바꾼다. 마치
센서가 틱 사이에 변화를 보고한 것처럼.

```cpp
#include <iostream>
#include <string>

#include "actree/actree.h"

using namespace actree;

// Same idea as chapter 5: one step per tick toward "goal".
class MoveTo : public StatefulActionNode {
 public:
  using StatefulActionNode::StatefulActionNode;
  Status onStart() override {
    goal_ = getInput<int>("goal").value_or(0);
    pos_ = 0;
    return Status::Running;
  }
  Status onRunning() override {
    ++pos_;
    std::cout << "  [" << name() << "] at " << pos_ << "\n";
    return pos_ >= goal_ ? Status::Success : Status::Running;
  }
  void onHalted() override { std::cout << "  [" << name() << "] halted at " << pos_ << "\n"; }

 private:
  int goal_ = 0;
  int pos_ = 0;
};

// Runs a tree, flipping the "battery_ok" blackboard entry to false before the
// given cycle - as if a sensor reported a change between ticks.
void run(ActionTreeFactory& factory, const std::string& title, const std::string& json) {
  std::cout << "=== " << title << " ===\n";
  Blackboard::Ptr bb = Blackboard::create();
  (void)bb->set("battery_ok", true);
  Result<Tree> built = factory.createTreeFromJson(json, bb);
  if (!built) {
    std::cerr << "build error: " << built.error() << "\n";
    return;
  }
  Tree& tree = built.value();
  for (int cycle = 1; cycle <= 10; ++cycle) {
    if (cycle == 3) {
      std::cout << "  (battery drops)\n";
      (void)bb->set("battery_ok", false);
    }
    Status s = tree.tickOnce();
    std::cout << "cycle " << cycle << ": " << toString(s) << "\n";
    if (s != Status::Running) {
      break;
    }
  }
}

int main() {
  ActionTreeFactory factory;
  factory.registerNodeType<MoveTo>("MoveTo");
  factory.registerSimpleCondition("IsBatteryOk", [](TreeNode& self) {
    const bool ok = self.getInput<bool>("ok").value_or(false);
    std::cout << "  [IsBatteryOk] " << (ok ? "yes" : "no") << "\n";
    return ok ? Status::Success : Status::Failure;
  });

  run(factory, "Sequence (checks the battery once)", R"({
    "root": { "type": "Sequence", "children": [
      { "type": "IsBatteryOk", "ports": { "ok": "{battery_ok}" } },
      { "type": "MoveTo", "name": "patrol", "ports": { "goal": 4 } }
    ] }
  })");

  run(factory, "ReactiveSequence (checks the battery every tick)", R"({
    "root": { "type": "ReactiveSequence", "children": [
      { "type": "IsBatteryOk", "ports": { "ok": "{battery_ok}" } },
      { "type": "MoveTo", "name": "patrol", "ports": { "goal": 4 } }
    ] }
  })");
  return 0;
}
```

출력:

```
=== Sequence (checks the battery once) ===
  [IsBatteryOk] yes
cycle 1: RUNNING
  [patrol] at 1
cycle 2: RUNNING
  (battery drops)
  [patrol] at 2
cycle 3: RUNNING
  [patrol] at 3
cycle 4: RUNNING
  [patrol] at 4
cycle 5: SUCCESS
=== ReactiveSequence (checks the battery every tick) ===
  [IsBatteryOk] yes
cycle 1: RUNNING
  [IsBatteryOk] yes
  [patrol] at 1
cycle 2: RUNNING
  (battery drops)
  [IsBatteryOk] no
  [patrol] halted at 1
cycle 3: FAILURE
```

`Sequence`에서는 `IsBatteryOk`가 한 번만 실행되고 순찰은 상관없이 계속된다.
`ReactiveSequence`에서는 condition이 매 틱 실행되며, 그것이 실패하면 실행 중이던
`patrol`이 **halt되고**(그 `onHalted()`가 출력한다) 노드는 실패한다.

## The reactive family

| 노드 | 매 틱 다시 확인하는 것 | 전형적인 용도 |
|---|---|---|
| `ReactiveSequence` | 첫 자식부터 모든 자식 | "이 condition들이 유지되는 **동안** X를 계속하라" |
| `ReactiveFallback` | 첫 자식부터 모든 자식 | "지금 적용되는 가장 높은 우선순위의 선택지를 하라". 우선순위가 높은 자식이 성공하기 시작하면 실행 중인 낮은 우선순위 자식을 halt한다 |
| `WhileDoElse` | 자신의 condition(자식 0) | condition이 유지되는 동안 "do" 분기를, 아니면 "else" 분기를 실행한다. condition이 바뀌면 실행 중이던 분기를 halt한다. 분기가 끝나면 `WhileDoElse`는 그 결과를 반환한다(스스로 반복하지 않는다) |

경험칙: reactive 노드에는 **condition**을 앞에 두고, 그 뒤에 **오래 걸리는 액션은
많아야 하나** 둔다. reactive 노드는 매 틱 앞쪽 자식을 다시 틱하므로, 앞쪽 액션이
`RUNNING`을 반환하면 그 뒤의 것들을 halt하게 된다.
[examples/reactive.cpp](../../../examples/reactive.cpp)를 보라.

## Doing several things at once: Parallel

`Parallel`은 매 틱 **모든** 자식을 틱한다(같은 스레드에서 하나씩 차례로 -
"병렬"은 실행 기간이 시간상 겹친다는 뜻이지 여러 코어에서 실행된다는 뜻이
아니다). 포트로 설정하는 두 임계값에 따라 끝난다.

| 포트 | 기본값 | 의미 |
|---|---|---|
| `success_count` | `-1`(모든 자식) | 이만큼의 자식이 성공하면 성공한다 |
| `failure_count` | `1` | 이만큼의 자식이 실패하면 실패한다 |

음수 값은 자식 수를 기준으로 센다(`-1` = 전부). 또한 실패한 자식이 너무 많아
`success_count`에 더 이상 도달할 수 없게 되면 즉시 실패한다. 끝난 자식은 같은
실행 안에서 다시 틱되지 않는다. 노드가 결론을 내리면 아직 실행 중인 자식은
**halt된다**.

경주 - 어느 팔이든 목표에 도달하는 즉시 성공한다.

```json
{ "type": "Parallel", "ports": { "success_count": 1 }, "children": [
  { "type": "MoveTo", "name": "left-arm",  "ports": { "goal": 2 } },
  { "type": "MoveTo", "name": "right-arm", "ports": { "goal": 4 } }
] }
```

`tickWhileRunning()`으로 틱하면:

```
  [left-arm] at 1
  [right-arm] at 1
  [left-arm] at 2
  [right-arm] halted at 1
result: SUCCESS
```

## ParallelAll: wait for everyone

`ParallelAll`은 자식을 절대 일찍 멈추지 않는다. 끝나지 않은 자식을 **모두** 끝날
때까지 틱한 뒤, 실패한 자식이 `failure_count`(기본 `1`)개 이상이면 `FAILURE`를,
아니면 `SUCCESS`를 반환한다. 무슨 일이 있어도 모든 분기가 끝나야 할 때 쓴다 -
예를 들어 서로 독립적인 여러 정리 단계.
[examples/async_parallel.cpp](../../../examples/async_parallel.cpp)가 둘을
비교한다.

## Try it

- reactive 실행에서 루프의 `break`를 지우고 cycle 5 직전에 `battery_ok`를 다시
  `true`로 바꿔 보라. 순찰은 멈췄던 곳에서 이어지는가, 처음부터 다시 시작하는가?
  (힌트: `onStart()`는 무엇을 하는가?)
- 경주를 `"success_count": -1`로 바꿔 보라. 언제 끝나는가?
- `Parallel` 자식 하나가 즉시 실패하게 해 보라. 다른 자식은 어떻게 되는가?

이전: [5장](05-async-actions.md) -
다음: [7장 - Decorator 노드와 에러 처리](07-decorators.md) -
[튜토리얼 목차](README.md)
