# Chapter 8 - Reusing trees: subtrees

*이 문서는 영문 원본 [08-subtrees.md](../08-subtrees.md)의 한글 번역이다. 내용이 다르면 영문 원본이 기준이다.*

> Status: written

목표: 트리에 이름을 붙이고, 한 트리를 다른 트리 안에서 쓰고, 둘 사이의 경계를
어떤 데이터가 넘나드는지 정확히 제어한다.

## Named trees

지금까지 모든 문서는 `"root"` 아래에 트리 하나를 담았다. 대신 문서는 `trees`
객체에 **이름 붙은 트리** 여러 개를 담고, `root`로 시작할 트리의 이름을 지정할 수
있다.

```json
{
  "root": "Main",
  "trees": {
    "Main":  { ... },
    "Fetch": { ... }
  }
}
```

어느 트리 안에서든 내장 **`SubTree`** 노드가 그 자리에 이름 붙은 트리를 끼워
넣는다.

```json
{ "type": "SubTree", "id": "Fetch" }
```

`id`는 끼워 넣을 트리의 이름이다. 서브트리는 트리를 빌드할 때 확장된다. 틱
시점의 `SubTree` 노드는 얇은 통과 노드일 뿐이며, 같은 이름 붙은 트리를 여러 곳에서
쓸 수 있다. `SubTree`는 자기 트리가 반환하는 것을 그대로 반환한다.

`SubTree`가 존재하지 않는 트리를 가리키거나, 트리들이 서로를 순환적으로 사용하면
(직접 또는 다른 트리를 거쳐 자기 자신을 포함하는 트리) 빌드가 실패한다(에러
`Result`).

## Each subtree gets its own scope

서브트리는 재사용을 위한 것이므로, 자신을 쓰는 트리의 데이터를 실수로 덮어써서는
안 된다. 그래서 각 `SubTree`는 **자기만의 블랙보드 스코프**를 가진다. 서브트리
안에서 쓴 키는 기본적으로 그 서브트리에 **비공개**이며 부모에게 보이지 않는다.

데이터는 `SubTree` 노드의 `remap`으로 지정한 곳에서만 경계를 넘는다. `remap`은
서브트리 **안쪽**의 키를 그것이 **바깥쪽**에서 뜻하는 것에 대응시킨다.

| `remap` 항목 | 의미 |
|---|---|
| `"item": "{cup}"` | 서브트리의 `item`은 부모의 `cup` **그 자체**다. 읽기와 쓰기가 양방향으로 통한다 |
| `"item": "blue plate"` | 서브트리의 `item`은 읽기 전용 리터럴 `"blue plate"`다 |
| 나열되지 않은 키 | 서브트리에 비공개 |

## The program

`Fetch`는 재사용 가능한 트리다. 자신의 `item`을 알리고, 가져온 것을 `report`에
보고한다. 또한 `scratch`에 비공개 메모를 쓴다. `Main`은 이것을 서로 다른 입력으로
두 번 사용한다.

```cpp
#include <iostream>
#include <string>

#include "actree/actree.h"

using namespace actree;

int main() {
  ActionTreeFactory factory;
  factory.registerSimpleAction("Say", [](TreeNode& self) {
    std::cout << "  [Say] " << self.getInput<std::string>("message").value_or("<unset>") << "\n";
    return Status::Success;
  });

  const char* json = R"({
    "root": "Main",
    "trees": {
      "Main": {
        "type": "Sequence",
        "children": [
          { "type": "SetBlackboard", "ports": { "output_key": "cup", "value": "red cup" } },
          { "type": "SubTree", "id": "Fetch", "name": "fetch-cup",
            "remap": { "item": "{cup}", "report": "{last_fetched}" } },
          { "type": "SubTree", "id": "Fetch", "name": "fetch-plate",
            "remap": { "item": "blue plate", "report": "{last_fetched}" } },
          { "type": "Say", "ports": { "message": "{last_fetched}" } },
          { "type": "Say", "ports": { "message": "{scratch}" } }
        ]
      },
      "Fetch": {
        "type": "Sequence",
        "children": [
          { "type": "SetBlackboard", "ports": { "output_key": "scratch", "value": "private note" } },
          { "type": "Say", "ports": { "message": "{item}" } },
          { "type": "SetBlackboard", "ports": { "output_key": "report", "value": "{item}" } }
        ]
      }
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
  [Say] red cup
  [Say] blue plate
  [Say] blue plate
  [Say] <unset>
result: SUCCESS
```

## Reading the output

1. `fetch-cup`은 `item`을 부모의 `{cup}`에 대응시키므로, 안쪽의 `{item}`은
   `"red cup"`을 읽는다.
2. `fetch-plate`는 `item`을 리터럴에 대응시키므로, `{item}`은 `"blue plate"`를
   읽는다.
3. 둘 다 `report`를 부모의 `{last_fetched}`에 대응시키므로, 서브트리 안의 쓰기가
   부모에 도달한다. 두 번째 쓰기가 이긴다: `"blue plate"`.
4. `scratch`는 remap되지 않았다. 각 `Fetch` 인스턴스는 그것을 **자기** 스코프에
   썼으므로 부모의 `{scratch}`는 존재하지 않고, `Say`는 기본값 `<unset>`을
   출력한다.

같은 이름 붙은 트리의 두 인스턴스는 완전히 독립적이다. 노드 객체도 따로, 비공개
스코프도 따로다.

## Guidelines

- 이름 붙은 트리를 함수처럼 다뤄라. remap된 키는 파라미터와 결과이고, 비공개 키는
  지역 변수다.
- 서브트리에 필요한 것만 remap하라. 기본 격리 덕분에 두 서브트리가 `target`이나
  `result` 같은 흔한 키 이름으로 충돌하지 않는다.
- 리터럴 remap은 읽기 전용이다. 안쪽 노드가 그 키에 쓰려고 하면 `setOutput`에서
  `false`를 받는다(`SetBlackboard`는 실패한다).
- 스코프 규칙은 포트를 통해 접근하는 키에 적용된다. C++ 쪽(`tree.blackboard()`
  또는 넘겨준 블랙보드)은 루트 트리의 스코프다.

[examples/subtree.cpp](../../../examples/subtree.cpp)가 같은 메커니즘을 보여 준다.

## Try it

- `fetch-plate`에서 `"report": "{last_fetched}"`를 지워 보라. 서브트리 뒤의 첫
  `Say`는 무엇을 출력하는가?
- `remap` 하나에 `"scratch": "{scratch}"`를 추가해 보라. 무엇이 달라지는가?
- `Fetch` 안에 `{ "type": "SubTree", "id": "Fetch" }`를 추가하고 빌드 에러를
  읽어 보라.

이전: [7장](07-decorators.md) -
다음: [9장 - 트리를 여러 파일로 나누기](09-multiple-files.md) -
[튜토리얼 목차](README.md)
