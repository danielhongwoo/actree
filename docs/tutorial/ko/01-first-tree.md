# Chapter 1 - Your first tree

*이 문서는 영문 원본 [01-first-tree.md](../01-first-tree.md)의 한글 번역이다. 내용이 다르면 영문 원본이 기준이다.*

목표: 라이브러리를 빌드하고, JSON에서 노드 하나짜리 트리를 로드하는 프로그램을
작성해 실행하고, 무언가 잘못되면 어떻게 되는지 확인한다.

## What a behavior tree is, in one paragraph

행동 트리는 **에이전트(로봇, 게임 캐릭터, 서비스)가 지금 무엇을 해야 하는지**를
노드의 트리로 기술한다. 트리를 함수처럼 호출하지 않는다. 대신 트리를
**틱(tick)**한다. 틱은 루트로 보내는 신호이며, 루트는 이를 자식에게 전달하고,
자식은 약간의 일을 한 뒤 **status를 반환**해 위로 돌려준다. 트리는 보통 일정한
주기로 반복해서 틱한다. 각 노드는 매 틱에 다음 중 하나로 답한다.

| Status | 의미 |
|---|---|
| `SUCCESS` | 내 일을 해냈다. |
| `FAILURE` | 내 일을 해내지 못했다. |
| `RUNNING` | 아직 끝나지 않았다 - 나중에 다시 틱해 달라. |

이것이 계약의 전부다. 이 튜토리얼의 나머지는 어떤 노드가 있는지, 노드가 자식의
답을 어떻게 조합하는지, 데이터를 어떻게 공유하는지에 관한 것이다.

## Step 1: build the library

저장소 루트에서:

```sh
cmake -S . -B build && cmake --build build
```

이렇게 하면 정적 라이브러리 `build/libactree.a`가 만들어진다(테스트와 예제 앱도
함께 빌드된다). 공개 헤더는 `include/` 아래에 있다.

## Step 2: the program

다음을 `first_tree.cpp`로 저장한다.

```cpp
#include <iostream>

#include "actree/actree.h"

using namespace actree;

int main() {
  // 1. A factory knows how to create every node type by name.
  ActionTreeFactory factory;

  // 2. Register our own action under the ID "SayHello".
  factory.registerSimpleAction("SayHello", [](TreeNode&) {
    std::cout << "Hello, behavior tree!\n";
    return Status::Success;
  });

  // 3. Describe the tree in JSON: a single node of type "SayHello".
  const char* json = R"({ "root": { "type": "SayHello" } })";

  // 4. Build it. Building can fail, so it returns a Result.
  Result<Tree> built = factory.createTreeFromJson(json);
  if (!built) {
    std::cerr << "build error: " << built.error() << "\n";
    return 1;
  }
  Tree& tree = built.value();

  // 5. Tick it once and look at the result.
  Status result = tree.tickOnce();
  std::cout << "result: " << toString(result) << "\n";
  return 0;
}
```

컴파일하고 실행한다.

```sh
c++ -std=c++17 -pthread -Iinclude first_tree.cpp build/libactree.a -o first_tree
./first_tree
```

`-pthread`는 actree가 쓰는 스레드 라이브러리를 링크한다. 일부 Linux 툴체인에서는
필요하고, 다른 곳에서는 있어도 해가 없다. CMake 프로젝트에서는 자동으로
적용된다(아래 참고).

출력:

```
Hello, behavior tree!
result: SUCCESS
```

## What just happened

1. **`ActionTreeFactory`**는 노드 타입의 레지스트리다. 내장 노드(`Sequence`,
   `Fallback`, `Inverter`, ... - 다음 장들에서 만난다)는 이미 알고 있다. 직접
   만든 동작은 트리가 쓰기 전에 등록해야 한다.
2. **`registerSimpleAction(id, fn)`**은 동작이 함수인 액션을 등록한다. **ID**는
   JSON에서 `"type"`으로 쓰는 문자열이다. 함수는 노드 자신(`TreeNode&`, 여기서는
   사용하지 않음)을 받아 `Status`를 반환한다.
3. **JSON**은 트리의 모양을 기술한다. 각 노드는 `type`을 가진 객체이고,
   `{"root": <node>}`는 트리가 시작하는 노드를 표시한다.
4. **`createTreeFromJson`**은 JSON을 파싱해 그 안의 모든 노드마다 노드 객체를
   만든다. 결과는 자신의 모든 노드를 소유하는 `Tree`다.
5. **`tickOnce()`**는 루트에 틱을 한 번 보내고 루트의 status를 반환한다.

## Step 3: when something goes wrong

actree는 예상 가능한 실패 - 잘못된 JSON, 알 수 없는 노드 타입, 자식 수가 틀린
노드 - 를 예외를 던지는 대신 **`Result<T>`**로 보고한다. `Result`는 값 또는 에러
메시지 중 하나를 담는다.

| 호출 | 의미 |
|---|---|
| `if (built)` / `built.hasValue()` | 성공했는가? |
| `built.value()` | 값(성공했을 때만 유효) |
| `built.error()` | 에러 메시지(실패했을 때만 의미 있음) |

`registerSimpleAction` 호출을 지우고 프로그램을 다시 실행해 보자.

```
build error: no node type registered with ID [SayHello]
```

트리가 만들어지지 않았으므로 아무것도 틱되지 않았다. `value()`를 호출하기 전에
항상 `Result`를 확인하라.

## Using actree from your own CMake project

라이브러리는 CMake 타깃 `actree`다. 사용하는 한 가지 방법은 저장소를
하위 디렉터리로 추가하는 것이다.

```cmake
add_subdirectory(path/to/actree actree)
add_executable(my_app main.cpp)
target_link_libraries(my_app PRIVATE actree)
```

두 번째 인자는 actree의 빌드 디렉터리 이름이다. `path/to/actree`가 프로젝트 소스
트리 바깥에 있으면 CMake가 이 인자를 요구한다. 타깃을 링크하면 include
디렉터리, C++17 요구 사항, 스레드 라이브러리도 함께 추가된다. `add_subdirectory`로 쓰면 actree는 라이브러리만 빌드한다. 예제와
테스트(GoogleTest를 내려받음)는 `ACTREE_BUILD_EXAMPLES` / `ACTREE_BUILD_TESTS`를
`ON`으로 설정하지 않는 한 꺼져 있다.

## Try it

- `SayHello`가 `Status::Failure`를 반환하게 하고 출력된 결과를 확인하라.
- JSON을 망가뜨리고(닫는 중괄호 하나를 지운다) 에러 메시지를 읽어 보라.
- 노드에 `"name": "greeter"`를 추가하고 람다 안에서 `node.name()`을 출력하라
  (`[](TreeNode&)`를 `[](TreeNode& node)`로 바꾼다).

다음: [2장 - 제어 흐름: Sequence와 Fallback](02-control-flow.md) -
[튜토리얼 목차](README.md)
