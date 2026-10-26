# Chapter 4 - Sharing data: the blackboard

*이 문서는 영문 원본 [04-blackboard.md](../04-blackboard.md)의 한글 번역이다. 내용이 다르면 영문 원본이 기준이다.*

목표: 노드에서 노드로, 그리고 트리와 C++ 코드 사이에서 데이터를 전달한다.

## The problem

3장에서 모든 포트 값은 JSON에 적힌 고정 리터럴이었다. 하지만 값은 실행 중에야
알 수 있는 경우가 많다. 한 노드가 무언가를 **측정**하고 뒤의 노드가 그것을
**사용**한다. 노드끼리 서로를 알아서는 안 되므로, 데이터를 둘 공유 장소가
필요하다.

## The blackboard

**블랙보드**는 트리의 노드들이 공유하는 키/값 저장소다. 키는 문자열이고, 값은
정해진 타입 중 하나다: `bool`, `int`, `long`, `unsigned`, `unsigned long`,
`float`, `double`, `std::string`.

노드는 블랙보드 키를 직접 쓰지 않는다. 여전히 포트를 쓰며, 포트가 어디를
가리킬지는 JSON이 정한다.

| JSON의 포트 값 | 의미 |
|---|---|
| `"hello"`, `42`, `true` | **리터럴**(3장과 같다) |
| `"{battery}"` | 블랙보드 항목 `battery`에 대한 **참조** |

**문자열 전체**가 중괄호로 감싸져 있을 때만 참조다. 노드 코드는 두 경우 모두
같다 - `level`이 리터럴 `23`이든 참조 `{battery}`이든 `getInput<int>("level")`은
동작한다. 이것이 노드를 재사용 가능하게 만든다. 데이터가 어디서 와서 어디로
가는지는 노드가 아니라 트리가 정한다.

**쓰기**를 하려면 노드가 `setOutput("port", value)`를 호출한다. 값은 포트가
참조하는 블랙보드 항목에 저장된다. JSON에 포트가 설정되지 않았으면
`setOutput`은 `false`를 반환한다.

## The program

`ReadBattery`는 배터리 잔량을 쓰고 `IsBatteryLow`는 그것을 읽는다. 둘은 오직
블랙보드 키 `battery`로만 연결된다.

```cpp
#include <iostream>
#include <string>

#include "actree/actree.h"

using namespace actree;

// Produces a value: writes the battery level to its "level" output port.
class ReadBattery : public ActionNode {
 public:
  using ActionNode::ActionNode;

 protected:
  Status tick() override {
    const int level = 23;  // pretend we asked the hardware
    std::cout << "  [ReadBattery] level = " << level << "\n";
    return setOutput("level", level) ? Status::Success : Status::Failure;
  }
};

// Consumes a value: compares the "level" input port to a "min" threshold.
class IsBatteryLow : public ConditionNode {
 public:
  using ConditionNode::ConditionNode;

 protected:
  Status tick() override {
    std::optional<int> level = getInput<int>("level");
    const int min = getInput<int>("min").value_or(30);
    if (!level) {
      return Status::Failure;
    }
    const bool low = *level < min;
    std::cout << "  [IsBatteryLow] " << *level << " < " << min << " ? "
              << (low ? "yes" : "no") << "\n";
    return low ? Status::Success : Status::Failure;
  }
};

int main() {
  ActionTreeFactory factory;
  factory.registerNodeType<ReadBattery>("ReadBattery");
  factory.registerNodeType<IsBatteryLow>("IsBatteryLow");
  factory.registerSimpleAction("Say", [](TreeNode& self) {
    std::cout << "  [Say] " << self.getInput<std::string>("message").value_or("") << "\n";
    return Status::Success;
  });

  // Seed the blackboard from C++ before building the tree.
  Blackboard::Ptr bb = Blackboard::create();
  (void)bb->set("robot", std::string("R2"));

  const char* json = R"({
    "root": {
      "type": "Sequence",
      "children": [
        { "type": "ReadBattery", "ports": { "level": "{battery}" } },
        { "type": "IsBatteryLow", "ports": { "level": "{battery}", "min": 30 } },
        { "type": "SetBlackboard", "ports": { "output_key": "mode", "value": "charging" } },
        { "type": "Say", "ports": { "message": "{robot}" } }
      ]
    }
  })";

  Result<Tree> built = factory.createTreeFromJson(json, bb);
  if (!built) {
    std::cerr << "build error: " << built.error() << "\n";
    return 1;
  }
  Status result = built.value().tickOnce();
  std::cout << "result: " << toString(result) << "\n";

  // Read back what the tree wrote. get() returns an optional variant.
  if (auto battery = bb->get("battery")) {
    std::cout << "battery = " << std::get<int>(*battery) << "\n";
  }
  if (auto mode = bb->get("mode")) {
    std::cout << "mode = " << std::get<std::string>(*mode) << "\n";
  }
  return 0;
}
```

출력:

```
  [ReadBattery] level = 23
  [IsBatteryLow] 23 < 30 ? yes
  [Say] R2
result: SUCCESS
battery = 23
mode = charging
```

## What to notice

- **두 노드 모두 포트 이름이 `level`**이지만, 그 이름은 각 노드에 국한된다.
  JSON이 둘을 같은 항목 `{battery}`에 연결한다. `IsBatteryLow`의 `level`을 다른
  키로 가리키면 C++를 전혀 바꾸지 않고도 둘의 연결이 끊어진다.
- **포트는 자유롭게 섞을 수 있다**: `IsBatteryLow`는 `level`을 블랙보드에서,
  `min`을 리터럴에서 읽는다.
- **`SetBlackboard`**는 C++ 없이 값을 쓰는 내장 액션이다. `output_key`는 항목
  이름이고, `value`는 리터럴(문자열로 저장됨) 또는 복사할 `{src}` 참조다.
- **C++ 쪽**도 같은 블랙보드를 공유한다.
  - `Blackboard::create()`로 하나를 만든다. 트리가 그것을 쓰도록
    `createTreeFromJson`의 두 번째 인자로 넘긴다. (넘기지 않으면 트리가 자기
    것을 만든다. 어느 경우든 `tree.blackboard()`가 그것을 반환한다.)
  - `bb->set(key, value)`로 쓴다. 값은 블랙보드 타입 중 하나여야 하므로 문자열
    리터럴은 `std::string(...)`으로 감싼다. `set`은 `bool`을 반환하며
    `[[nodiscard]]`로 표시되어 있다. `(void)`는 반환 값을 일부러 무시한다는
    뜻이다.
  - `bb->get(key)`는 `std::optional<BlackboardValue>`를 반환하며, 키가 없으면
    비어 있다. `BlackboardValue`는 `std::variant`이므로 `std::get<T>`나
    `std::get_if<T>`로 읽는다.

## Types and conversion

`setOutput("level", 23)`은 `int`를 저장한다. `getInput<int>`로 다시 읽으면 그대로
돌려준다. **문자열**로 저장된 값(예: `SetBlackboard`가 쓴 값이나 리터럴)은 리터럴
포트와 마찬가지로 읽을 때 변환된다 - 그래서 문자열 `"23"`에 대한
`getInput<int>`도 `23`을 돌려준다. `int` 항목을 다른 타입(예: `double`)으로 읽으면
빈 optional이 나온다. 저장된 값은 문자열일 때만 변환된다.

## Branching on data

내장 Control 노드 두 개가 데이터에 따라 분기를 고른다.

- `IfThenElse`는 자식이 2개 또는 3개다: condition, "then" 분기, 그리고 선택적인
  "else" 분기.
- `Switch`는 `variable` 포트를 `case_1`, `case_2`, ...와 비교해 일치하는 자식을
  틱한다. 마지막 자식은 기본(default) 분기다.

```json
{ "type": "Switch",
  "ports": { "variable": "{signal}", "case_1": "red", "case_2": "green" },
  "children": [
    { "type": "Stop" },
    { "type": "Go" },
    { "type": "WaitForSignal" }
  ] }
```

[examples/blackboard.cpp](../../../examples/blackboard.cpp)가 둘 다 실행하고,
[examples/ports.cpp](../../../examples/ports.cpp)는 사용자 정의 노드가
`setOutput` / `getInput`으로 데이터를 주고받는 모습을 보여 준다.

## Try it

- `ReadBattery`가 `57`을 보고하도록 바꿔 보라. 이제 트리는 무엇을 반환하는가?
- `ReadBattery`의 포트에서 `"level": "{battery}"`를 지워 보라. 왜 실패하는가?
- C++에서 `bb->set("battery", 10)`으로 초기화하고 `ReadBattery` 노드를 지워 보라.

이전: [3장](03-custom-nodes.md) -
다음: [5장 - 오래 걸리는 액션](05-async-actions.md) -
[튜토리얼 목차](README.md)
