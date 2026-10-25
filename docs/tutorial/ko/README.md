# Actree tutorial

*이 문서는 영문 원본 [README.md](../README.md)의 한글 번역이다. 내용이 다르면 영문 원본이 기준이다.*

> Status: written

actree로 행동 트리를 만드는 법을 단계별로 안내한다. 각 장은 하나의 개념을
소개하고, 컴파일해 실행할 수 있는 완전한 프로그램과 그 프로그램이 출력하는
내용을 보여 준다. 장은 순서대로 읽는다. 뒤의 장은 앞의 장을 전제로 한다.

행동 트리(BT) 경험은 필요 없다. 기본적인 C++(클래스, 람다, `std::optional`)에는
익숙해야 한다. 라이브러리가 제공하는 모든 것을 간결하게 정리한 레퍼런스는
[features.ko.md](../../features.ko.md)를 보라. 이 튜토리얼은 그 내용을
차근차근 따라가는 길잡이다.

## Chapters

| # | 장 | 배우는 것 |
|---|---|---|
| 1 | [첫 번째 트리](01-first-tree.md) | 라이브러리 빌드, 액션 등록, JSON에서 트리 로드, 틱, 빌드 에러 처리 |
| 2 | [제어 흐름: Sequence와 Fallback](02-control-flow.md) | status가 트리 위로 전달되는 방식, "이것들을 모두 하라" 대 "이것들을 차례로 시도하라" |
| 3 | [직접 노드 작성하기](03-custom-nodes.md) | Action 노드와 Condition 노드 클래스, 입력 포트, 리터럴 값, 사용자 정의 포트 타입 |
| 4 | [데이터 공유: 블랙보드](04-blackboard.md) | 출력 포트, `{key}` 참조, C++에서 블랙보드 초기화와 읽기 |
| 5 | [오래 걸리는 액션](05-async-actions.md) | `RUNNING`, `StatefulActionNode`, 애플리케이션 틱 루프, `halt()`, `ThreadedActionNode` |
| 6 | [변화에 반응하기와 동시에 여러 일 하기](06-reactive-parallel.md) | reactive Control 노드, `Parallel`, `ParallelAll` |
| 7 | [Decorator 노드와 에러 처리](07-decorators.md) | 재시도, 반복, 반전, 타임아웃, 정리 작업을 보장하는 `TryCatch` |
| 8 | [트리 재사용: 서브트리](08-subtrees.md) | 이름 붙은 트리, `SubTree`, 스코프, `remap` |
| 9 | [트리를 여러 파일로 나누기](09-multiple-files.md) | `include`, `createTreeFromFile`, 사용자 정의 문서 소스 |
| 10 | [코드로 만드는 트리와 실행 관찰](10-code-and-instrumentation.md) | `NodeDef`, observer, pre-tick hook |

## How to run the chapter programs

각 장의 프로그램은 공개 헤더 `actree/actree.h`만 사용하는 `.cpp` 파일 하나다.
먼저 저장소 루트에서 라이브러리를 한 번 빌드한다.

```sh
cmake -S . -B build && cmake --build build
```

그다음 장의 프로그램을 라이브러리와 함께 컴파일한다. 예를 들면:

```sh
c++ -std=c++17 -Iinclude first_tree.cpp build/libactree.a -o first_tree
./first_tree
```

1장에서는 자신의 CMake 프로젝트에서 actree를 쓰는 방법도 보여 준다.

[examples/](../../../examples/README.md) 아래의 개념별 완성 예제 앱은 좋은
길잡이다. 대부분의 장은 같은 개념을 보여 주는 예제를 가리킨다.
