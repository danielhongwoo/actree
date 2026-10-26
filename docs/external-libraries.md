# External libraries

> Nature: 스펙이 아니라 참고 / 결정 기록이다. README처럼 무엇이든 참조할 수
> 있으며 요구사항/설계/구현 계층 밖에 있다. actree가 어떤 서드파티 라이브러리에
> 왜 의존하는지, 그리고 각 선택 뒤의 평가를 기록한다.

## Dependency policy

코어는 **의존성이 거의 없는** 상태를 지향한다. 서드파티 라이브러리는 다음을 모두
만족할 때만 코어에 채택한다:

- **단순성**: 작고 감사하기 쉬울 것; 무거운 템플릿/매크로 장치가 없을 것.
- **예외**: 정상 동작에 예외를 의존하지 않을 것(오류 코드 또는 no-throw 모드).
  반환 기반 오류 처리 태도와 일관되어야 한다.
- **할당**: 통제되지 않거나 요소별로 일어나는 동적 할당이 없을 것; 할당은
  유한하거나 빌드 시점에 앞당겨져야 한다(틱 경로에서는 절대 안 됨).
- **라이선스**: 관대한(permissive) 라이선스(MIT / BSD / 퍼블릭 도메인류).

테스트 전용 의존성(GoogleTest)은 이 정책의 적용 대상이 아니다. 배포되는
라이브러리에는 절대 들어가지 않는다.

## Current dependencies

| Library | Scope | Purpose | License | Status |
|---|---|---|---|---|
| yyjson 0.10.0 | core | 트리 정의 JSON 파싱 | MIT | 사용 중 (`third_party/yyjson`에 벤더링) |
| GoogleTest | tests only | 단위 테스트 (FetchContent) | BSD-3 | 사용 중 |

## JSON parser evaluation

트리 정의 형식은 JSON이다(`spec/tree-format.md` 참고). 파싱은 트리 빌드
시점(`createTreeFromJson`)에만 일어나고 틱 경로에서는 절대 일어나지 않으므로
빌드 시점 할당은 허용된다. 실제로 제약이 되는 것은 **예외 없음**, **통제된
할당**, **단순성**이다. 평가 당시에는 직접 작성한 파서(`src/json.cpp`)가
출발점이었고, 이 평가는 그것을 작고 잘 검증된 라이브러리로 대체하는 것에 관한
것이었다(결과는 아래 Decision 참고).

| Library | Lang / model | Exceptions | Allocation | Serialize | Size | Fit |
|---|---|---|---|---|---|---|
| jsmn | C / 토큰 | 없음 (오류 코드) | 없음 (호출자 토큰 버퍼) | no | ~470줄, 헤더 1개 | 가장 미니멀; 토큰 순회 글루 코드 필요; 파싱 전용 |
| yyjson | C / DOM (+mutable) | 없음 (오류 코드) | 기본은 C 런타임; 선택적 고정 풀 | yes | .c 1개 + .h 1개 | 최선의 균형: 견고함 + 직렬화 + 풀 사용 가능 |
| RapidJSON (SAX) | C++ / SAX (+DOM) | 없음 (ASSERT 설정 가능) | 풀 할당자 (유한) | yes (Writer) | 헤더 다수, 큼 | 견고하지만 가장 무거움; 매크로/템플릿 과다 |
| PicoJSON | C++ / DOM | 없음 (오류 문자열) | std 컨테이너 (통제 안 됨) | yes | 헤더 1개, 작음 | 단순하지만 할당 통제가 약함 |
| sheredom/json.h | C / DOM | 없음 | 단일 malloc 블록 | no | 헤더 1개, 작음 | 단순; 파싱 전용 |

기각(정책 위반):

- **nlohmann/json**: 기본적으로 예외를 쓰고 노드마다 무거운 할당
  (`std::map`/`std::string`)을 하며, 헤더가 ~24k줄이다. 정확히 피해야 할 프로필.
- **simdjson**: 빠르지만 SIMD 런타임 디스패치, 패딩된 입력 버퍼, 더 큰 바이너리를
  수반하고, 파싱 전용이다. 작은 행동 트리 JSON에는 과하다.
- **Glaze**: C++20 이상을 요구하는데 코어는 C++17이다.

### Recommendation

- **최선의 균형: yyjson** - 예외 없음(C 오류 코드), 단일 파일, 그리고 직렬화도
  된다(P2/P3에서 계획된 웹 전송에 재사용 가능). 기본적으로 C 런타임으로
  할당하지만, 파싱이 트리 빌드 시점에만 일어나므로(틱 경로가 아님) 그대로도
  정책에 부합한다. 파싱 시점의 결정성이 언젠가 필요해지면, 라이브러리 변경 없이
  yyjson을 **고정 메모리 풀**(`yyjson_read_max_memory_usage`로 크기를 정한
  `yyjson_alc_pool_init`) 위에서 돌릴 수 있다 - 현재는 그렇게 하지 않는다.
- **가장 미니멀: jsmn** - 할당 없음, 예외 없음, 아주 작음; 예측 가능한 메모리
  태도에 가장 가깝지만, 토큰 -> `NodeDef` 글루 코드를 직접 써야 하고 직렬화가
  없다는 대가가 있다.
- **RapidJSON (SAX)**은 괜찮은 견고한 선택지(no-throw 모드 + 풀 할당자 +
  직렬화)이지만 벤더링하고 감사하기에 가장 무겁다.

### Decision

**선택: yyjson (MIT).** 견고함, 예외 없음, 빌드 시점 전용 할당(나중에 결정성이
필요하면 풀 사용 가능), 그리고 계획된 웹 전송을 위한 직렬화의 최선의 균형이다.
`third_party/yyjson` 아래에 단일 `.c`/`.h` 쌍으로 벤더링했다(`actree`
라이브러리에 컴파일되어 들어가며, 헤더는 비공개 include로 공개 API의 일부가
아니다). 직접 작성했던 `src/json.cpp`와 `include/actree/json.h`는 제거했다. 공개
API(`createTreeFromJson -> Result<Tree>`)는 바뀌지 않았다: 파싱 오류는 여전히
오류 `Result`로 돌아오며, 절대 예외를 던지지 않는다.
