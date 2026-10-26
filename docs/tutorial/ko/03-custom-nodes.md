# Chapter 3 - Writing your own nodes

*이 문서는 영문 원본 [03-custom-nodes.md](../03-custom-nodes.md)의 한글 번역이다. 내용이 다르면 영문 원본이 기준이다.*

목표: Action 노드와 Condition 노드를 클래스로 작성하고, **입력 포트**를 통해
JSON에서 설정한다.

## Lambdas vs. classes

`registerSimpleAction`(1장)은 아주 작은 노드에 편리하다. 노드에 상태가 있거나,
메서드가 여럿이거나, 여러 프로젝트에서 재사용하고 싶다면 대신 클래스를 작성한다.
Leaf 노드용 기반 클래스는 두 가지다.

| 기반 클래스 | 용도 | 허용되는 반환 값 |
|---|---|---|
| `ActionNode` | 무언가를 한다 | `SUCCESS`, `FAILURE`, `RUNNING` |
| `ConditionNode` | 부작용 없이 예/아니오 질문에 답한다 | `SUCCESS`(예), `FAILURE`(아니오) |

Condition 노드는 절대 `RUNNING`을 반환해서는 안 된다. 즉시 답한다.
(Condition 노드의 람다 형태인 `registerSimpleCondition(id, fn)`도 있다.)

노드 클래스에 필요한 것은 정확히 두 가지다.

1. 생성자 `(std::string name, NodeConfig config)`. 가장 쉬운 방법은 기반
   생성자를 상속하는 것이다: `using ActionNode::ActionNode;`.
2. 매 틱 실행되는 동작인 `Status tick()`의 override.

클래스는 `factory.registerNodeType<MyClass>("MyId")`로 등록한다.

## Ports: configuring a node from JSON

노드는 **포트**를 통해 파라미터를 읽는다. 포트는 JSON의 `ports` 객체에 주는
이름 붙은 값이다.

```json
{ "type": "Greet", "ports": { "who": "Alice", "times": 2 } }
```

노드 안에서 `getInput<T>("port")`는 포트를 읽어 `T`로 변환한다.

```cpp
std::optional<int> times = getInput<int>("times");
```

반환 타입은 `std::optional<T>`이며, JSON에 포트가 설정되지 않았거나 값을 `T`로
변환할 수 없으면(예: `int`로 읽는 `"three"`) **비어 있다**. 그래서 흔히 쓰는
패턴이 두 가지다.

- 기본값이 있는 선택 포트: `getInput<int>("times").value_or(1)`
- 필수 포트: optional을 확인하고 비어 있으면 `FAILURE`를 반환한다.

JSON 포트 값은 문자열, 숫자, 불리언일 수 있다. 값은 텍스트로 저장되고 읽을 때
변환되므로 `getInput<int>`에게 `2`와 `"2"`는 같다. JSON 실수는 정규화된 형태로
저장되므로(`1.5`는 `"1.500000"`이 된다), 정확한 텍스트가 필요하면 따옴표로
감싸라(`"1.5"`). 내장 변환은 `std::string`, `bool`, `int`, `long`, `unsigned`,
`unsigned long`, `float`, `double`에 대해 있다.

## The program

```cpp
#include <iostream>
#include <string>

#include "actree/actree.h"

using namespace actree;

// A synchronous action: does its work inside one tick.
class Greet : public ActionNode {
 public:
  using ActionNode::ActionNode;  // inherit the (name, NodeConfig) constructor

 protected:
  Status tick() override {
    // Read the "who" port. It is optional, so fall back to a default.
    std::string who = getInput<std::string>("who").value_or("stranger");
    // Read a required numeric port. A missing or non-numeric value is an error.
    std::optional<int> times = getInput<int>("times");
    if (!times) {
      std::cout << "  [" << name() << "] missing or bad 'times' port\n";
      return Status::Failure;
    }
    for (int i = 0; i < *times; ++i) {
      std::cout << "  [" << name() << "] hello, " << who << "\n";
    }
    return Status::Success;
  }
};

// A condition: answers a yes/no question and must never return RUNNING.
class IsDaytime : public ConditionNode {
 public:
  using ConditionNode::ConditionNode;

 protected:
  Status tick() override {
    bool daytime = getInput<bool>("daytime").value_or(true);
    std::cout << "  [" << name() << "] " << (daytime ? "yes" : "no") << "\n";
    return daytime ? Status::Success : Status::Failure;
  }
};

int main() {
  ActionTreeFactory factory;
  factory.registerNodeType<Greet>("Greet");
  factory.registerNodeType<IsDaytime>("IsDaytime");

  const char* json = R"({
    "root": {
      "type": "Sequence",
      "children": [
        { "type": "IsDaytime", "ports": { "daytime": true } },
        { "type": "Greet", "name": "greet-alice", "ports": { "who": "Alice", "times": 2 } },
        { "type": "Greet", "name": "greet-nobody", "ports": { "times": "three" } }
      ]
    }
  })";

  Result<Tree> built = factory.createTreeFromJson(json);
  if (!built) {
    std::cerr << "build error: " << built.error() << "\n";
    return 1;
  }
  Status result = built.value().tickOnce();
  std::cout << "result: " << toString(result) << "\n";
  return 0;
}
```

출력:

```
  [IsDaytime] yes
  [greet-alice] hello, Alice
  [greet-alice] hello, Alice
  [greet-nobody] missing or bad 'times' port
result: FAILURE
```

condition은 통과하고, `greet-alice`는 두 포트를 읽어 두 번 인사하며,
`greet-nobody`는 `"three"`가 `int`가 아니라서 실패한다 - 그래서 `Sequence`
전체가 실패한다. 잘못된 포트 값은 빌드 에러가 **아니라는** 점에 주목하라. 포트는
틱하는 동안 읽히므로, 값이 없을 때 그것이 무엇을 뜻하는지는 노드가 정한다.

## One instance per node

factory는 JSON의 노드마다 **별도의 객체**를 만든다. 여기서는 인스턴스마다 하나씩
`Greet` 객체가 두 개 존재하므로 멤버 변수는 인스턴스별 상태다. 노드 객체는
자신의 `Tree`가 살아 있는 동안 살아 있으므로 틱 사이에 상태를 유지할 수 있다
(5장이 이것에 기댄다).

## Custom port types

포트를 직접 정의한 타입으로 읽으려면 `actree` 네임스페이스 안에서
`convertFromString<T>`를 특수화한다. 잘못된 입력에는 예외를 던진다. `getInput`이
그 예외를 빈 optional로 바꾼다.

```cpp
#include <iostream>
#include <string>

#include "actree/actree.h"

// A custom type that a port can be read as.
struct Point2D {
  double x = 0;
  double y = 0;
};

// Teach actree to parse "x;y" into a Point2D. The specialization must be in
// namespace actree. Throw on bad input: getInput turns that into nullopt.
namespace actree {
template <>
inline Point2D convertFromString<Point2D>(const std::string& str) {
  const auto sep = str.find(';');
  if (sep == std::string::npos) {
    throw RuntimeError("expected \"x;y\", got [" + str + "]");
  }
  return Point2D{std::stod(str.substr(0, sep)), std::stod(str.substr(sep + 1))};
}
}  // namespace actree

using namespace actree;

class MoveTo : public ActionNode {
 public:
  using ActionNode::ActionNode;

 protected:
  Status tick() override {
    std::optional<Point2D> goal = getInput<Point2D>("goal");
    if (!goal) {
      return Status::Failure;
    }
    std::cout << "  moving to (" << goal->x << ", " << goal->y << ")\n";
    return Status::Success;
  }
};

int main() {
  ActionTreeFactory factory;
  factory.registerNodeType<MoveTo>("MoveTo");
  Result<Tree> built = factory.createTreeFromJson(
      R"({ "root": { "type": "MoveTo", "ports": { "goal": "1.5;-2" } } })");
  if (!built) {
    std::cerr << "build error: " << built.error() << "\n";
    return 1;
  }
  Status result = built.value().tickOnce();
  std::cout << "result: " << toString(result) << "\n";
  return 0;
}
```

출력:

```
  moving to (1.5, -2)
result: SUCCESS
```

사용자 정의 타입은 이렇게 리터럴에서 읽을 수는 있지만, 내장 값 타입만 담는
블랙보드(다음 장)에 **저장**할 수는 없다.
[examples/ports.cpp](../../../examples/ports.cpp)는 서로 데이터를 주고받는
노드들과 함께 사용자 정의 포트 타입을 보여 준다.

## Try it

- `"daytime": false`로 설정해 보라. 어떤 노드가 실행되는가?
- `greet-nobody`에 올바른 `"times"`를 주고 `"who"`를 지워 보라. 무엇이
  출력되는가?
- 람다가 `Status::Running`을 반환하는 condition을 `registerSimpleCondition`으로
  등록하고 틱해 보라. condition이 `RUNNING`을 반환하는 것은 (잘못된 입력이
  아니라) 프로그래밍 에러이므로, status가 아니라 `tickOnce()`에서 던져지는
  예외(`actree::LogicError`)로 보고된다. `ConditionNode`를 직접 상속할 때는
  `SUCCESS`/`FAILURE`만 반환하도록 지키는 것이 작성자의 책임이다.

이전: [2장](02-control-flow.md) -
다음: [4장 - 데이터 공유: 블랙보드](04-blackboard.md) -
[튜토리얼 목차](README.md)
