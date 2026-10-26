# Chapter 9 - Splitting a tree across files

*이 문서는 영문 원본 [09-multiple-files.md](../09-multiple-files.md)의 한글 번역이다. 내용이 다르면 영문 원본이 기준이다.*

목표: 재사용 가능한 트리를 라이브러리 파일에 두고, 디스크에서 트리를 로드하고,
파일 시스템이 아닌 다른 곳에서 문서를 공급한다.

## Why split

프로젝트가 커지면 JSON 문서 하나로는 관리하기 어려워지고, 팀은 공통 트리("어떤
장소로 이동", "물건 집기")를 여러 미션에서 공유하고 싶어 한다. actree에서는 문서가
다른 문서를 **include**할 수 있다. include된 모든 문서의 이름 붙은 트리는 마치 같은
파일에 쓰인 것처럼 `SubTree`에서 쓸 수 있다.

## The files

자신의 작업 디렉터리에(자체 `trees/` 디렉터리가 있는 actree 저장소 바깥에) 다음
구조를 만든다.

```
trees/
|-- mission.json
`-- lib/
    |-- navigation.json
    `-- arm.json
```

`trees/lib/navigation.json` - 라이브러리 문서. 이름 붙은 트리만 있고 `root`는
없다.

```json
{
  "trees": {
    "GoTo": { "type": "Say", "ports": { "message": "{place}" } }
  }
}
```

`trees/lib/arm.json` - 또 다른 라이브러리로, 그 자신도 `GoTo`를 쓴다.

```json
{
  "include": ["navigation.json"],
  "trees": {
    "PickUp": {
      "type": "Sequence",
      "children": [
        { "type": "SubTree", "id": "GoTo", "remap": { "place": "{item}" } },
        { "type": "Say", "ports": { "message": "grab" } }
      ]
    }
  }
}
```

`trees/mission.json` - 로드하는 문서인 **엔트리 문서**. 두 라이브러리를 모두
include하며 `root`를 반드시 지정해야 한다.

```json
{
  "include": ["lib/navigation.json", "lib/arm.json"],
  "root": "Mission",
  "trees": {
    "Mission": {
      "type": "Sequence",
      "children": [
        { "type": "SubTree", "id": "GoTo", "remap": { "place": "kitchen" } },
        { "type": "SubTree", "id": "PickUp", "remap": { "item": "cup" } },
        { "type": "SubTree", "id": "GoTo", "remap": { "place": "table" } }
      ]
    }
  }
}
```

include 경로는 **그것을 담은 파일 기준의 상대 경로**다. `mission.json`은
`lib/navigation.json`이라고 쓰지만, (이미 `lib/`에 있는) `arm.json`은 그냥
`navigation.json`이라고 쓴다.

## The program

```cpp
#include <iostream>
#include <string>

#include "actree/actree.h"

using namespace actree;

int main(int argc, char** argv) {
  const std::string path = argc > 1 ? argv[1] : "trees/mission.json";

  ActionTreeFactory factory;
  factory.registerSimpleAction("Say", [](TreeNode& self) {
    std::cout << "  [Say] " << self.getInput<std::string>("message").value_or("") << "\n";
    return Status::Success;
  });

  Result<Tree> built = factory.createTreeFromFile(path);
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
  [Say] kitchen
  [Say] cup
  [Say] grab
  [Say] table
result: SUCCESS
```

`createTreeFromFile`은 엔트리 파일을 읽고, 모든 `include`를 따라가고, 모든 이름
붙은 트리를 병합한 뒤, `root`가 선택한 트리를 빌드한다.

## The rules

- **네임스페이스는 하나다.** 도달 가능한 모든 문서의 이름 붙은 트리가 하나의 평면
  이름 집합을 공유한다. `lib::GoTo` 같은 접두사는 없다.
- **여러 번 include되어도 괜찮다.** 여기서 `navigation.json`에는 두 번
  도달한다(`mission.json`에서 직접, 그리고 `arm.json`을 거쳐). 같은 문서는 한 번만
  병합되므로 충돌이 아니다.
- **서로 다른 두 문서에 같은 이름이 있으면 에러다.** 다른 파일도 `GoTo`를
  정의했다면, 조용히 하나를 고르는 대신 빌드가 실패한다:
  `duplicate tree name [GoTo] defined in more than one document`. 둘 중 하나의
  이름을 바꿔라.
- **include 순환은 에러다.** 파일이 자기 자신을 include하는 경우도 포함한다.
- **엔트리 문서의 `root`만 유효하다.** 라이브러리는 `root`를 생략할 수 있고,
  `root`가 있더라도 그 파일이 include될 때는 무시된다.
- **도달한 모든 문서를 검사한다.** include된 트리에 에러가 있으면, 그 트리를
  아무도 쓰지 않더라도 빌드 에러다.
- **`include`는 최상위에서만 쓸 수 있다** - 노드 안에는 올 수 없다.
- **모든 일은 빌드 시점에 일어난다.** 완성된 트리는 파일 하나에 쓴 트리와 똑같이
  틱된다.

## Filesystem safety

`createTreeFromFile`은 **엔트리 파일의 디렉터리(와 그 하위 디렉터리) 안의**
파일만 읽는다. 절대 경로 include나, `..` 또는 심볼릭 링크로 디렉터리를 벗어나는
include는 거부된다.

```
build error: cannot resolve include [../outside.json] from [.../trees/mission.json]: include [../outside.json] escapes the allowed directory
```

없는 파일도 에러다(`cannot open file [...]`). 따라서 어떤 디렉터리에서 트리를
로드해도 프로그램이 머신의 다른 곳에 있는 임의의 파일을 읽게 되지는 않는다.

## Parsing without building

`ActionTreeFactory::parseDefinitionFromFile(path)`는 include를 따라가 병합된
정의(`TreeSet`)를 반환하되 노드는 만들지 않는다 - 트리를 검사하거나 검증하는
도구에 유용하다.

## Documents that are not files

앞 장들의 일반 `createTreeFromJson(text)`는 다른 문서를 가져올 방법이 없으므로,
비어 있지 않은 `include`를 가진 문서를 거부한다.

```
a document declaring "include" requires a resolver (use createTreeFromFile, or createTreeFromJson / parseDefinitionFromJson with a resolver)
```

문서가 메모리, 데이터베이스, 네트워크에서 올 때는 **resolver**를 넘긴다.
resolver는 include 참조를 문서로 바꿔 주는 함수다.

```cpp
#include <iostream>
#include <map>
#include <string>

#include "actree/actree.h"

using namespace actree;

int main() {
  ActionTreeFactory factory;
  factory.registerSimpleAction("Say", [](TreeNode& self) {
    std::cout << "  [Say] " << self.getInput<std::string>("message").value_or("") << "\n";
    return Status::Success;
  });

  // Documents held in memory, e.g. received from an editor or a database.
  std::map<std::string, std::string> docs = {
      {"greetings", R"({ "trees": { "Hello": { "type": "Say", "ports": { "message": "hello" } } } })"},
  };

  SourceResolver resolver = [&docs](const std::string& ref,
                                    const std::string& /*from*/) -> Result<ResolvedDocument> {
    auto it = docs.find(ref);
    if (it == docs.end()) {
      return Result<ResolvedDocument>::failure("unknown document [" + ref + "]");
    }
    return ResolvedDocument{ref, it->second};  // id = the name, text = the JSON
  };

  const std::string entry = R"({
    "include": ["greetings"],
    "root": { "type": "SubTree", "id": "Hello" }
  })";

  Result<Tree> built = factory.createTreeFromJson(entry, resolver);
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
  [Say] hello
result: SUCCESS
```

resolver가 받는 것:

- `ref` - 쓰인 그대로의 include 문자열(`"greetings"`).
- `from` - include를 담은 문서의 식별자(텍스트로 넘긴 엔트리 문서는 빈 문자열).

resolver는 `ResolvedDocument{id, text}`를 반환하거나, 문서를 찾을 수 없으면 에러
`Result`를 반환한다. **`id`**는 비어 있으면 안 되며 문서를 유일하고 안정적으로
식별해야 한다. actree는 이것으로 "두 번 도달한 같은 문서"를 알아보고 순환을
감지한다. 참조가 (파일 경로처럼) 상대적일 수 있다면 `from`을 써서 해석하고 정규화된
`id`를 반환하라.

여기의 엔트리 문서는 `include`가 단일 트리 형태에서도 동작함을 보여 준다. `root`는
인라인 노드이고, 그 `SubTree`가 include된 이름을 쓴다.

[examples/multi_file.cpp](../../../examples/multi_file.cpp)는 두 파일로
`createTreeFromFile`을, 그리고 `parseDefinitionFromFile`과 사용자 정의 resolver를
보여 준다.

## Try it

- `arm.json`에 `GoTo` 트리를 추가하고 에러를 읽어 보라.
- `navigation.json`이 `arm.json`을 include하게 해 보라. 어떤 에러가 나는가?
- resolver 프로그램에서 `"missing"`도 include해 보라.

이전: [8장](08-subtrees.md) -
다음: [10장 - 코드로 만드는 트리와 실행 관찰](10-code-and-instrumentation.md) -
[튜토리얼 목차](README.md)
