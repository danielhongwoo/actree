# Chapter 2 - Control flow: Sequence and Fallback

*이 문서는 영문 원본 [02-control-flow.md](../02-control-flow.md)의 한글 번역이다. 내용이 다르면 영문 원본이 기준이다.*

> Status: written

목표: 여러 액션을 조합해 하나의 결정을 만들고, status가 트리 위로 어떻게
전달되는지 이해한다.

## Leaf nodes and Control nodes

1장의 트리에는 노드가 하나뿐이었다. 실제 트리에는 두 종류의 노드가 있다.

- **Leaf 노드**는 자식이 없다. 실제 일을 하거나(**Action 노드**: "문을 연다")
  질문에 답한다(**Condition 노드**: "문이 열려 있나?"). 이것들은 직접 작성한다.
- **Control 노드**는 자식이 하나 이상이다. 스스로는 일을 하지 않고, 이전 자식이
  반환한 값에 따라 **다음에 어느 자식을 틱할지** 결정한다. 이것들은 actree가
  제공한다.

가장 중요한 Control 노드 두 가지는 `Sequence`와 `Fallback`이다.

## Sequence: "do all of these, in order"

`Sequence`는 자식을 왼쪽에서 오른쪽으로 틱한다.

- 자식이 `SUCCESS`를 반환 -> 다음 자식으로 넘어간다.
- 자식이 `FAILURE`를 반환 -> 멈추고 `FAILURE`를 반환한다(남은 자식은 틱하지
  않는다).
- 모든 자식이 `SUCCESS`를 반환 -> `SUCCESS`를 반환한다.

첫 실패에서 멈추는 논리 AND라고 생각하면 된다.

## Fallback: "try these, in order, until one works"

`Fallback`(Selector라고도 한다)은 그 거울상이다.

- 자식이 `FAILURE`를 반환 -> 다음 자식을 시도한다.
- 자식이 `SUCCESS`를 반환 -> 멈추고 `SUCCESS`를 반환한다.
- 모든 자식이 `FAILURE`를 반환 -> `FAILURE`를 반환한다.

첫 성공에서 멈추는 논리 OR라고 생각하면 된다. 자식은 우선순위 순서로 나열한다.
선호하는 계획을 먼저, 대안(fallback)을 그 뒤에 둔다.

(두 노드는 `RUNNING`도 처리한다. 아직 끝나지 않은 자식이 있으면 Control 노드는
`RUNNING`을 반환하고, 다음 틱에 바로 그 자식에서 이어간다. 5장에서 다룬다.)

## The program

로봇이 방에 들어가려 한다. 계획 A: 문으로 들어간다. 계획 B: 창문으로 기어
들어간다. 각 계획은 `Sequence`이고, `Fallback`이 둘 중에서 고른다.

```
Fallback
|-- Sequence "open-door-plan"
|   |-- walk-to-door
|   |-- open-door        (fails: the door is locked)
|   `-- walk-through
`-- Sequence "window-plan"
    |-- walk-to-window
    `-- climb-through
```

```cpp
#include <iostream>
#include <string>

#include "actree/actree.h"

using namespace actree;

int main() {
  ActionTreeFactory factory;

  // A tiny palette of leaf nodes. Each prints its instance name.
  factory.registerSimpleAction("Succeed", [](TreeNode& self) {
    std::cout << "  " << self.name() << " -> SUCCESS\n";
    return Status::Success;
  });
  factory.registerSimpleAction("Fail", [](TreeNode& self) {
    std::cout << "  " << self.name() << " -> FAILURE\n";
    return Status::Failure;
  });

  const char* json = R"({
    "root": {
      "type": "Fallback",
      "children": [
        { "type": "Sequence", "name": "open-door-plan",
          "children": [
            { "type": "Succeed", "name": "walk-to-door" },
            { "type": "Fail",    "name": "open-door" },
            { "type": "Succeed", "name": "walk-through" }
          ] },
        { "type": "Sequence", "name": "window-plan",
          "children": [
            { "type": "Succeed", "name": "walk-to-window" },
            { "type": "Succeed", "name": "climb-through" }
          ] }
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
  walk-to-door -> SUCCESS
  open-door -> FAILURE
  walk-to-window -> SUCCESS
  climb-through -> SUCCESS
result: SUCCESS
```

## Reading the trace

1. `Fallback`이 첫 자식 `open-door-plan`을 틱한다.
2. 그 `Sequence`는 `walk-to-door`(`SUCCESS`, 계속)를 틱하고, 이어서
   `open-door`(`FAILURE`)를 틱한다. Sequence는 멈추고 - `walk-through`는 **전혀
   틱되지 않는다** - `FAILURE`를 반환한다.
3. `Fallback`은 `FAILURE`를 보고 다음 자식 `window-plan`을 시도한다.
4. 그 자식들이 모두 성공하므로 `window-plan`은 `SUCCESS`를 반환하고,
   `Fallback`도 `SUCCESS`를 반환한다.

이 모든 일이 `tickOnce()` **한 번**의 호출 안에서 일어났다.

새 JSON 필드 두 개가 등장했다.

| 필드 | 의미 |
|---|---|
| `name` | 인스턴스 이름. 로그에 유용하다. 기본값은 `type`. |
| `children` | 자식 노드들, 순서대로. |

## The node registration ID vs. the instance name

`"type": "Succeed"`는 **어떤 종류의 노드**를 만들지 고른다(등록한 ID).
`"name": "walk-to-door"`는 **이 특정 인스턴스**에 이름표를 붙인다. 등록한 타입
하나를 여러 인스턴스에 쓸 수 있고, 각 인스턴스는 자기 이름을 가진다 - 몇 줄의
C++로 이름이 서로 다른 노드 다섯 개를 만든 방법이 이것이다.

## A variation: SequenceWithMemory

`Sequence`는 실패하면 진행 상황을 잊는다. 다음에 틱되면 첫 자식부터 다시
시작한다. 반면 `SequenceWithMemory`는 이미 성공한 자식을 다시 실행하지 않고
**실패한 자식부터 이어간다**. 앞의 단계를 다시 하는 것이 낭비이거나 잘못일 때
쓴다. 두 동작을 나란히 보려면
[examples/sequence_fallback.cpp](../../../examples/sequence_fallback.cpp)를 보라.

## Try it

- 두 계획의 순서를 바꿔 보라. 이제 어떤 액션이 실행되는가?
- `open-door`를 `Succeed`로 바꿔 보라. 어떤 액션이 건너뛰어지는가?
- 모든 leaf를 `Fail`로 만들어 보라. 루트는 무엇을 반환하는가?

이전: [1장](01-first-tree.md) -
다음: [3장 - 직접 노드 작성하기](03-custom-nodes.md) -
[튜토리얼 목차](README.md)
