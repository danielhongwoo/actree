# C++ coding guidelines

## Language standard

**C++17**을 대상으로 하며, 그 이후 표준(C++20/23)의 기능에 의존하지 않는다.
근거: C++17은 여러 툴체인과 생태계(예: ROS)에서 널리 사용 가능하므로, 여기에
머무르면 이 라이브러리를 다른 프로젝트에 도입하기 쉽다. 같은 이유로 코어는
의존성이 거의 없게 유지한다: 외부 라이브러리는 의존성 정책을 통과할 때에만
도입한다([external-libraries.md](external-libraries.md) 참고). 테스트는
GoogleTest를 가져올 수 있다.

## Style and rules

관심사에 따라 두 개의 별도 표준으로 나눈다:

- **코드 스타일** - 포매팅, 이름 짓기, 배치는
  **[Google C++ Style Guide](https://google.github.io/styleguide/cppguide.html)**를
  따르며, clang-format(Google 베이스)으로 강제한다. 여기에는 대소문자 규칙(타입과
  함수는 `PascalCase`, 변수는 `snake_case`, 멤버는 끝에 `_`를 붙임; 단순
  접근자는 멤버 이름을 그대로 쓸 수 있음), include 순서, 배치가 포함된다.
- **규칙(설계/안전)** -
  **[C++ Core Guidelines](https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines)**를
  기준선으로 따른다. 아래의 프로젝트별 규칙이 우선한다.

Google은 *스타일에 한해서만* 채택한다. Google의 스타일 외 규칙은 여기에 적용되지
않는다. 특히 Google의 예외 금지는 채택하지 **않는다** - 예외 정책은 Core
Guidelines와 아래 1절, 3절에서 온다.

## Project-specific rules

### 1. Prefer return-based error handling over exceptions (highest priority)

예상되는 실패(잘못된 입력, 알 수 없는 노드 ID, 포트 변환 실패 등)는 **던지지
않고 값으로 반환한다**. 호출자가 이를 지역적으로 처리할 수 있어야 한다.

- 실패할 수 있는 연산은 `Result<T>`(또는 `std::optional<T>`)를 반환한다.
  - C++17에는 `std::expected`가 없으므로 가벼운 `Result<T>`(값 또는 오류
    메시지/코드)를 정의한다.
- **예외가 허용되는 좁은 경우**: 프로그래밍 계약 위반(사전조건 위반, "절대
  일어나서는 안 되는" 불변식). 여기서는 `assert`/계약 위반 처리를 우선하고,
  진정으로 복구 불가능한 상황에만 예외를 사용한다. (Core Guidelines E.*:
  지역적으로 처리할 수 있는 오류에 예외를 쓰지 말 것.)

### 2. Other baseline principles (Core Guidelines summary)

- **RAII / 명확한 소유권**: 소유권은 `unique_ptr`/값으로 표현하고, 소유하지 않는
  참조는 raw 포인터/참조로 표현한다.
  - 이 프로젝트에서는 노드를 `Tree`가 `unique_ptr`로 소유하고, control/decorator
    노드는 **소유하지 않는 raw 포인터**로 자식을 참조한다. 그 수명은 `Tree`가
    보장한다.
- **const 정확성**, 적절한 곳에서는 값으로 전달/이동, 불필요한 할당 회피.
- 경고 없이 빌드한다: `-Wall -Wextra`(MSVC에서는 `/W4`)가 항상 켜져 있고, CI는
  `ACTREE_WERROR=ON`으로 경고를 오류로 취급한다.

### 3. Restricted constructs (MISRA C++:2023-informed)

기준선은 Core Guidelines(툴링이 강제하는 것)이다. 아래의 고위험 구성 요소는
추가로 **MISRA C++:2023**(C++17을 대상으로 하며 AUTOSAR C++14를 통합)에 근거한
더 엄격한 규칙을 따른다. 대상에 결정적 타이밍과 제한된 자원이 중요한 안전
관련 로보틱스가 포함되기 때문이다. 이 규칙들은 주로 설계와 코드 리뷰로
강제되며, 현재의 무료 툴링은 이를 검사하지 않는다.

#### 3.1 Dynamic allocation

일반 원칙: 모든 동적 할당은 초기화 중에 하고, 그 이후에는 하지 않는다. 시스템이
정상 상태(운영) 단계에 들어가면 더 이상의 힙 할당이나 해제는 없다. 이렇게 하면
운영 단계가 결정적으로 유지된다 - 할당자 지연 급증도, 시간이 지나며 쌓이는
단편화도 없다 - 이는 실시간 및 안전 관련 코드의 표준 요구사항이다. RAII
소유자(`unique_ptr`)를 우선하고, `malloc`/`free`는 절대 사용하지 않는다.

이 라이브러리에서 경계선은 트리 빌드 대 틱이다:

- **빌드 / 초기화**(할당 허용): JSON 파싱, 노드 인스턴스 생성, 블랙보드 크기
  설정. JSON 트리는 고정된 구조이므로 파싱된 뒤에는 인스턴스 수가 고정되며(여러
  분기에서 재사용되는 노드는 여러 JSON 항목이고, 따라서 여러 인스턴스다), 모든
  인스턴스는 여기서 생성된다.
- **틱 / 중단 / 콜백 핫 패스**(할당 없음): 이미 빌드된 트리를 틱하는 동안에는
  할당하면 안 된다.

앞당기기 어려운 한 가지 경우는 *팬아웃*이다: 노드 하나가 런타임에 가변적인 수의
하위 동작을 띄우는 경우(예: 감지된 객체마다 Pick 서브트리 하나)로, 그 수를 빌드
시점에 알 수 없다. 이는 빌드 시점에 용량을 예약하는 노드 하나 안에 반복을
캡슐화하여 처리한다. 그러면 핫 패스는 여전히 할당하지 않는다.

#### 3.2 Exceptions

1절(예상되는 실패는 반환 값으로)과 3.3절(`noexcept` 경계)의 규칙을 따른다. 정상적인
제어 흐름에 예외를 절대 사용하지 말고, 스레드 진입점, 틱 진입점, 콜백 경계로
예외가 잡히지 않은 채 빠져나가게 하지 않는다.

예외는 *어디서 오는가*에 따라 다룬다 - 모든 것을 `std::bad_alloc`처럼 취급하지
않는다:

- **예상되는 실패**(잘못된 입력, 알 수 없는 노드 ID, 변환 실패): 애초에 예외가
  아니다 - 값으로 반환한다(1절).
- **계약 위반**(절대 일어나서는 안 되는 불변식: `Idle`을 반환하는 `tick()`, 중복
  등록, 또는 `std::variant`에 대한 `std::get`의 값 형태처럼 던지는 STL API의
  오용): 버그다. 설계로 방지한다 - 사전조건을 검사하고 던지지 않는 API를
  우선한다 - 그래도 던져지면 빠르게 실패한다(`assert`/terminate). 계속 실행하기
  위해 잡지 않는다.
- **신뢰할 수 없는 외부 코드**(사용자 노드의 `tick()`, 플러그인): 격리 경계에서
  잡아 정의된 결과(`Status::Failure`와 보고)로 변환한다. 그래야 잘못 동작하는
  노드 하나가 프로세스를 죽일 수 없다. 외부 안전 계층이 최종 안전장치다.
- **`std::bad_alloc`(OOM)**: 복구 불가능 - terminate하게 둔다(3.3절 참고).
  오류를 되돌려 전달하려고 잡지 않는다. 복구 자체가 할당을 필요로 할 것이다.

따라서 `std::bad_alloc`과 계약 위반은 terminate해도 된다(전자는 복구 불가능,
후자는 버그). 신뢰할 수 없는 외부 코드에서 온 예외만 잡아서 변환한다.

신뢰할 수 없는 코드를 격리한다 - 잡아서 변환한다(이 경계는 의도적으로
`noexcept`가 아니며, 그래서 잡을 수 있다):

```cpp
Status runChild(TreeNode& child) {
  try {
    return child.tick();  // untrusted user code
  } catch (const std::exception& e) {
    reportFault(child, e.what());
    return Status::Failure;
  } catch (...) {
    reportFault(child, "unknown exception");
    return Status::Failure;
  }
}
```

계약 위반은 잡는 대신 방지한다 - 던지지 않는 API를 우선하고, 불변식에는
assert를 건다:

```cpp
// get_if returns nullptr when the variant holds another alternative; the
// value form std::get<int>(stored) would throw std::bad_variant_access.
if (const int* v = std::get_if<int>(&stored)) {
  use(*v);
}

// An invariant that must never happen: fail fast rather than throw-to-catch.
assert(result != Status::Idle && "tick() must not return Idle");
```

#### 3.3 noexcept

예외를 전면 금지하지는 않는다. 그래도 아래 세 곳은 표준 라이브러리와 안전하고
올바르게 상호작용하도록 **명시적으로 `noexcept`로 선언한다**.

`noexcept`는 사용되는 타입이 아니라 *실패의 종류*를 제한한다. 할당을 금지하는 것이
아니라, 빠져나가는 예외가 `std::terminate`를 호출한다는 뜻이다. 따라서
`noexcept` 함수는 `std::vector`, `std::string` 등을 자유롭게 사용할 수 있다:
`std::bad_alloc`을 잡아 반환 값으로 되돌려 전달하지 않는다. 이 경계들에서 OOM은
복구 불가능(terminate)으로 취급하며, 이는 경계를 예외 없이 유지하기 위해
받아들이는 트레이드오프다. 예상되는 실패와 논리 오류만 반환 값으로 보고하며,
그것들은 애초에 던져지지 않는다.

일반 함수(아래 세 경우 중 어느 것도 아닌 함수)는 완전히 `noexcept`로 표시하지
않는다. 할당하는 STL 타입(`std::any`, `std::vector`, `std::string`,
`std::function`)이 `std::bad_alloc`을 던질 수 있고, 모든 곳에서 OOM 시
terminate를 강제하고 싶지는 않기 때문이다.

##### 3.3.1 Destructors

`noexcept`(C++11부터 기본). 소멸자에서 던지지 않는다. 정리 실패는 로깅/무시로
흡수한다.

##### 3.3.2 Move constructor / move assignment

가능한 모든 곳에서 `noexcept`. `std::vector` 같은 컨테이너가 재할당 시 복사로
되돌아가지 않고 이동하도록 하기 위해 성능상 필요하다(Core Guidelines C.66).

##### 3.3.3 Callback/hook boundaries

라이브러리가 호출하는 콜백 타입(노드 status 변경 콜백, 틱 전 훅, 시계 읽기)은
계약상 `noexcept`다. 틱 도중 그 경계를 넘는 예외는 순회 상태를 망가뜨리므로,
콜백은 **예상되는 실패와 논리 오류를 던지지 않고 반드시 반환 값으로 보고해야
한다**. (시계 읽기에는 실패 채널이 없다: 실패하면 안 된다.)

##### Examples

`noexcept` 경계에서 허용되고 요구되는 것:

```cpp
// Allowed: noexcept does not forbid allocation. A std::bad_alloc that escapes
// here calls std::terminate, which is the accepted trade-off at this boundary.
void onStatusChange(const TreeNode& node, Status prev, Status next) noexcept
{
  log_.push_back(node.name() + ": " + toString(prev) + " -> " + toString(next));
}

// The other two cases: a destructor is noexcept (the default; never throw from
// it), and declare move operations noexcept so containers move instead of copy.
~MyNode() = default;
MyNode(MyNode&&) noexcept = default;
MyNode& operator=(MyNode&&) noexcept = default;
```

피해야 할 것:

```cpp
// Throwing an expected/logic error across a noexcept boundary: the exception
// escapes and calls std::terminate. Handle it locally or report it by return.
void onStatusChange(const TreeNode& node, Status, Status) noexcept
{
  if (node.name().empty())
    throw std::invalid_argument("empty name");   // -> std::terminate
}
```

#### 3.4 Recursion

제한 없는 재귀를 피한다. 파싱/빌드는 재귀할 수 있지만 최대 트리 깊이를 강제해야
한다(더 깊은 트리는 오류 `Result`로 거부). 그래야 스택 사용량이 제한된다.
틱 시점의 순회는 트리를 내려가며 같은 깊이 제한으로 제한된다. (필요하다면 더
엄격한 선택지: 명시적이고 미리 크기를 잡은 스택을 쓰는 반복 순회.) 근거: 스택
오버플로 위험이 없는 제한된 스택.

#### 3.5 std::function

MISRA C++:2023이 이를 제한하는 이유:

- 대상을 위해 힙 할당을 할 수 있다 - 숨겨진 비결정적 할당으로, 실시간과
  초기화-후-할당-없음 원칙에 적대적이다;
- 타입 소거가 구체적인 호출 가능 객체를 숨겨 정적 분석을 무력화한다;
- 비어 있는 것을 호출하면 `std::bad_function_call`을 던진다 - 추가적인 런타임
  오류 경로다.

이 라이브러리에서: `std::function`은 일회성 설정(예: 노드 등록 시 사용자 펑터
저장)에만 사용하며, 그 생성은 빌드 시점에 일어난다. 핫 패스에서는 절대 생성하지
말고, 타입 소거가 필요 없는 곳에서는 함수 포인터, 참조, 템플릿을 우선한다. 코어
노드 인터페이스는 `std::function`이 아니라 가상 호출로 디스패치한다.

정당한 사용 - 등록 시(빌드 시점)에 한 번 생성한다. 이후 매 틱 호출되지만 다시
생성되지는 않는다:

```cpp
// Setup time: the lambda is stored as a std::function once, here.
factory.registerSimpleAction("IsBatteryOk", [](TreeNode& n) {
  return n.getInput<int>("level").value_or(0) >= 20 ? Status::Success
                                                    : Status::Failure;
});
```

피해야 할 것 - 핫 패스에서 `std::function`을 생성하는 것(매 틱 힙 할당을 할 수
있다). 대상을 직접 호출하거나 한 번만 캡처한다:

```cpp
Status tick() override {
  // Avoid: a fresh std::function built every tick.
  std::function<bool(int)> ok = [t = threshold_](int v) { return v >= t; };
  return ok(level_) ? Status::Success : Status::Failure;
}
```

#### 3.6 std::any

MISRA C++:2023이 이를 제한하는 이유:

- 저장되는 객체를 위해 보통 힙 할당을 한다 - 숨겨진 비결정적 할당이다;
- 런타임 타입 식별(RTTI / `type_info`)에 의존하며, 이는 런타임 오버헤드를
  더하고 안전 빌드에서는 흔히 비활성화된다;
- 동적 타이핑이 정적 타입 검사를 무력화한다 - 잘못된 타입 접근은 런타임에서야
  드러난다(그리고 `any_cast`의 참조 형태는 던진다).

이 라이브러리에서: `std::any`를 사용하지 않는다. 대신 정적으로 타입이 정해진
저장소를 사용한다 - 값 타입은 컴파일 시점에 알려져 있다.

### 3.7 Other MISRA-informed rules

- **실패할 수 있는 반환에 `[[nodiscard]]`**: `Result<T>`와 모든 bool/status
  "검사" 반환에 `[[nodiscard]]`를 표시하여 호출자가 실패를 조용히 무시할 수 없게
  한다. 이것이 반환 기반 오류 처리(1절)를 실제로 안전하게 만드는 요소다.
- **캐스트**: C 스타일 캐스트, `reinterpret_cast`, `const_cast`를 쓰지 않는다.
  `static_cast`와 타입이 정해진 포트 변환을 사용하고, 캐스트가 필요 없는 설계를
  우선한다.
- **가상 함수 위생**: 생성자나 소멸자에서 가상 함수를 절대 호출하지
  않는다(거기서는 파생 클래스의 오버라이드가 적용되지 않는다). 모든
  오버라이드에 `override`를 유지하고 베이스 소멸자는 `virtual`로 둔다. 특수
  멤버는 0 또는 5의 규칙을 따른다.
- **`switch` 완전성**: 열거형(`Status`, `NodeCategory`)에 대한 `switch`는 모든
  열거자를 암묵적 fall-through 없이 처리한다. `-Wswitch`에 의존한다.
- **정수와 센티널**: 크기가 중요한 곳에서는 고정 폭 타입을 사용하고, 부호 있는
  타입과 없는 타입의 혼용을 피하며, 개수 값에 매직 센티널 의미를 겹쳐 부여하지 않는다.
  "`-1`은 무한 / 자식 수 기준 상대값"이라는 관례(`num_cycles`, `num_attempts`,
  `success_count`)는 맨 `-1`이 아니라 이름 있는 상수나 작은 태그 타입으로
  표현한다.
- **멤버 초기화**: 모든 멤버를 초기화한다(클래스 내 기본값 또는 생성자 초기화
  목록). 초기화되지 않은 멤버를 남기지 않는다.

## Enforcement

- **clang-format**: 저장소 루트의 `.clang-format`에 따른 통일된 포매팅.
  `scripts/format_check.sh`가 검사하고(`--fix`는 제자리 재포맷), pre-commit 훅은
  커밋되는 C++ 파일을, CI는 전체를 검사한다. clang-format의 출력은 메이저 버전마다
  달라지므로 CI는 버전을 고정한다. 로컬에서도 같은 메이저 버전을 쓴다.
- **clang-tidy**: 아래 clang-tidy 정책 참고.
- **컴파일러 경고**: `-Wall -Wextra`(MSVC는 `/W4`, CMake에서 설정); CI에서는
  `ACTREE_WERROR=ON`.
- **3절(제한된 구성 요소)**: 설계와 코드 리뷰로 강제한다. 현재의 무료 툴링은
  MISRA C++:2023을 완전히 검사하지 못한다(그러려면 적합성을 갖춘 상용 분석기가
  필요하다).

### clang-tidy policy

라이브러리(`include/`, `src/`)는 **깨끗한 clang-tidy 기준선**(경고 0개)을
유지하므로, clang-tidy가 커버리지와 나란히 변경 단위 게이트 역할을 할 수 있다.
활성화된 집합은 `cppcoreguidelines-* google-* modernize-* performance-*
readability-* bugprone-*`에서, 의도된 프로젝트 규칙과 충돌하거나 하우스
스타일에 비추어 소음인 검사를 뺀 것이다. 비활성화된 검사와 그 이유:

- `modernize-use-nodiscard` - `[[nodiscard]]`는 선택적으로 적용한다(3.7절:
  `Result<T>`와 실패할 수 있는 반환에). 모든 접근자에 붙이지 않는다.
- `google-runtime-int` - `long` / `unsigned long`은 의도된 `BlackboardValue`
  대안이다(`convertFromString`과 맞춘다).
- `cppcoreguidelines-pro-type-static-cast-downcast` - RTTI 없음 자세에서는
  `dynamic_cast` 대신 카테고리 검사 후 `static_cast`를 사용한다(3.7절).
- `cppcoreguidelines-pro-bounds-*`와
  `cppcoreguidelines-non-private-member-variables-in-classes` - 인덱스 접근과
  protected 베이스 클래스 멤버는 노드 계층에서 의도된 것이다.
- `performance-enum-size`, `readability-implicit-bool-conversion`,
  `readability-redundant-member-init`, `modernize-return-braced-init-list` -
  소음이거나 다른 하우스 규칙(예: "모든 멤버를 초기화한다")과 긴장 관계에 있다.
- `bugprone-easily-swappable-parameters` - 인접한 같은 타입의 매개변수 두 개가
  있으면 어디서든 발동하는데, 이는 정당한 시그니처에서 반복된다(`SourceResolver`의
  `(ref, from)`, 경로 포함 검사 `(root, path)`). 가치에 비해 너무 시끄럽다.

소수의 의도적인 단일 지점은 검사를 전역적으로 활성화한 채 `NOLINT`로 지역에서
면제한다: `Result<T>`의 암묵적 생성자(`explicit-constructor`), 프로세스 전역
uid 카운터(`avoid-non-const-global-variables`), 빌드 컨텍스트 참조
멤버(`avoid-const-or-ref-data-members`). 테스트 번역 단위는
`tests/.clang-tidy`를 통해 테스트 전용 검사 몇 가지를 완화한다(예: 최상위
`using namespace`, GoogleTest 본문 복잡도, `ASSERT_TRUE(has_value())` 뒤를
보지 못하는 `unchecked-optional-access`). 라이브러리는 전체 집합을 유지한다.

CodeQL 경고도 같은 방식으로 다룬다: 규칙은 전역으로 켜 두고, 검토한 뒤 의도된
것으로 판단한 지점만 경고가 걸린 줄의 바로 윗줄에 단독 주석
`// codeql[<rule-id>] <이유>`로 면제한다(예: 소유하지 않는 포인터를 저장하는
`Tree`의 setter에 대한 `cpp/stack-address-escape`). 이유를 반드시 함께 적되,
코드가 왜 그렇게 생겼는지는 면제 줄 위의 일반 주석에 짧게 적는다.
CodeQL 워크플로는 이 주석이 붙은 결과와 `third_party/` 아래의 품질(비보안)
결과를 업로드 전에 걸러 낸다(`scripts/filter_sarif.py`).

`scripts/lint.sh`는 경고를 오류로 취급하므로(`--warnings-as-errors='*'`) 종료
상태가 곧 판정이다. clang-tidy가 모든 곳에 설치되어 있지는 않다: 로컬에서는
있을 때만 실행하며(`scripts/lint_diff.sh`는 변경된 파일만 검사), 커버리지
스크립트와 같은 방식이다. CI는 전체 트리를 항상 검사한다.

## Error-handling pattern

실패할 수 있는 코드는 예외가 공개 API 경계를 절대 넘지 않도록 구성한다: 내부
헬퍼는 제어 흐름에 예외를 쓸 수 있지만, 공개 경계에서 잡아 `Result`로
반환한다. `assert`/예외는 계약 위반(절대 일어나서는 안 되는 불변식, 예: `Idle`을
반환하는 `tick()`, 중복 노드 등록)에만 남겨 둔다.
