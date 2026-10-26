# Chapter 10 - Trees in code, and watching them run

*이 문서는 영문 원본 [10-code-and-instrumentation.md](../10-code-and-instrumentation.md)의 한글 번역이다. 내용이 다르면 영문 원본이 기준이다.*

목표: JSON 없이 트리를 빌드하고, 실행 중 모든 status 변화를 관찰하고, 테스트를
위해 바깥에서 노드의 결과를 덮어쓴다.

## Building a tree in C++

트리를 기술하는 일반적인 방법은 JSON이지만, factory는 실제로는 포맷에 독립적인
기술인 **`NodeDef`**로부터 빌드한다. 이것을 직접 채울 수 있다.

| `NodeDef` 필드 | JSON 대응 |
|---|---|
| `type` | `"type"` |
| `name` | `"name"` |
| `ports`(문자열-문자열 맵) | `"ports"` |
| `children` | `"children"` |
| `subtree_id`, `remap` | `SubTree`의 `"id"`, `"remap"` |

그리고 `factory.createTreeFromDefinition(root)`에 넘긴다. 여기서 포트 값은 JSON
값이 저장되는 것과 똑같이 문자열이다. 코드로 트리를 생성하거나, 파일을 따로
배포하지 않고 고정된 트리를 내장할 때 유용하다. 이름 붙은 트리가 있는 정의라면
`TreeSet`(`root`와 `trees` 맵)을 채워 대신 넘긴다.
[examples/programmatic.cpp](../../../examples/programmatic.cpp)를 보라.

## Watching a tree: TreeObserver

실행을 로깅하거나, 시각화하거나, 기록하려면 **observer**를 붙인다. observer의
`onStatusChange()`는 노드의 status가 바뀔 때마다 노드, 이전과 새 status, 틱
번호와 함께 호출된다. observer는 관찰만 한다. `const` 노드를 받으며 예외를 던져서는
안 된다.

## Steering a tree: PreTickHook

**pre-tick hook**은 각 노드의 틱 직전에 호출된다. status를 반환하면 틱을
**대체한다**(노드 자신의 `tick()`은 호출되지 않는다). `std::nullopt`를 반환하면
노드가 평소대로 틱된다. 테스트에서 고장을 주입하거나, 실제 하드웨어가 필요한 노드를
대체하거나, 디버거 같은 도구에서 트리를 일시 정지하는 데 쓴다.

둘 다 기본으로 꺼져 있으며, 쓰지 않을 때의 비용은 널 포인터 확인 하나뿐이다.

## The program

```cpp
#include <iostream>
#include <optional>
#include <string>

#include "actree/actree.h"

using namespace actree;

// Prints every status change: a minimal live log.
class PrintObserver : public TreeObserver {
 public:
  void onStatusChange(const TreeNode& node, Status previous, Status next,
                      uint64_t tick_index) noexcept override {
    std::cout << "  tick " << tick_index << ": " << node.name() << " "
              << toString(previous) << " -> " << toString(next) << "\n";
  }
};

// Forces any node named "check-sensor" to fail, without touching its code.
class FaultInjector : public PreTickHook {
 public:
  std::optional<Status> onPreTick(const TreeNode& node, uint64_t /*tick_index*/) noexcept override {
    if (node.name() == "check-sensor") {
      return Status::Failure;
    }
    return std::nullopt;  // tick normally
  }
};

int main() {
  ActionTreeFactory factory;
  factory.registerSimpleCondition("Check", [](TreeNode&) { return Status::Success; });
  factory.registerSimpleAction("Act", [](TreeNode&) { return Status::Success; });

  // Fallback { Check "check-sensor", Act "recover" }, assembled in C++.
  NodeDef check;
  check.type = "Check";
  check.name = "check-sensor";

  NodeDef recover;
  recover.type = "Act";
  recover.name = "recover";

  NodeDef root;
  root.type = "Fallback";
  root.name = "root";
  root.children = {check, recover};

  Result<Tree> built = factory.createTreeFromDefinition(root);
  if (!built) {
    std::cerr << "build error: " << built.error() << "\n";
    return 1;
  }
  Tree& tree = built.value();

  PrintObserver observer;
  tree.setObserver(&observer);

  std::cout << "--- normal run ---\n";
  tree.tickOnce();

  FaultInjector injector;
  tree.setPreTickHook(&injector);
  std::cout << "--- with the sensor check forced to fail ---\n";
  tree.tickOnce();
  return 0;
}
```

출력:

```
--- normal run ---
  tick 1: check-sensor IDLE -> SUCCESS
  tick 1: check-sensor SUCCESS -> IDLE
  tick 1: root IDLE -> SUCCESS
--- with the sensor check forced to fail ---
  tick 2: check-sensor IDLE -> FAILURE
  tick 2: recover IDLE -> SUCCESS
  tick 2: check-sensor FAILURE -> IDLE
  tick 2: recover SUCCESS -> IDLE
```

## Reading the log

- tick 1에서 `check-sensor`가 성공하므로 `Fallback`은 끝난다. 반환하기 전에
  `Fallback`은 다음 실행에 대비해 **자식들을 `IDLE`로 리셋한다** - 그것이
  `SUCCESS -> IDLE` 줄이다. 그다음 `root`가 `SUCCESS`를 기록한다. `recover`는
  틱되지 않으므로 나타나지 않는다.
- tick 2에서 hook이 `check-sensor`를 실행하지 않고 `FAILURE`로 강제하므로,
  `Fallback`은 `recover`로 넘어간다. `root`는 다시 `SUCCESS`다. status가 **바뀌지
  않았으므로** `root`에 대한 줄은 출력되지 않는다. observer는 틱이 아니라 변화를
  보고한다.
- 틱 번호는 트리에서 온다. `tickOnce()` 한 번마다 1씩 증가한다.

hook은 condition에 `RUNNING`을 강제할 수 없다(condition은 절대 `RUNNING`이 될 수
없다). 그렇게 하면 `tickOnce()`에서 `LogicError`로 보고된다.

## Lifetimes

`setObserver`와 `setPreTickHook`은 raw 포인터를 받으며, 트리는 이를 소유하지
않는다. 트리가 틱될 수 있는 동안 observer와 hook을 살려 두거나,
`setObserver(nullptr)` / `setPreTickHook(nullptr)`로 떼어 내라.

[examples/instrumentation.cpp](../../../examples/instrumentation.cpp)는 여러 틱에
걸친 트리에 observer와 고장을 주입하는 hook을 붙인다.

## Where to go from here

이제 코어 라이브러리의 모든 부분을 보았다. 여기서부터는:

- [features.ko.md](../../features.ko.md) - 모든 기능, 노드, API를 간결하게 정리한
  레퍼런스.
- [examples/](../../../examples/README.md) - 개념마다 하나씩 있는 실행 가능한 앱.
- [spec/ko/core.md](../../spec/ko/core.md)와
  [spec/ko/tree-format.md](../../spec/ko/tree-format.md) - 노드나 JSON 포맷의
  정확한 동작이 필요할 때 보는 엄밀한 규칙.

## Try it

- hook이 `recover`도 `FAILURE`로 강제하게 해 보라. `root`는 무엇을 보고하며,
  observer는 그에 대해 무엇을 출력하는가?
- observer로 노드별 틱 횟수를 세고 마지막에 요약을 출력해 보라.
- 2장의 트리를 JSON 대신 `NodeDef`로 빌드해 보라.

이전: [9장](09-multiple-files.md) -
[튜토리얼 목차](README.md)로 돌아가기
