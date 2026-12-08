# spec: tree-format (BT definition format) [contract]

<!-- status: written -->

## Purpose

BT를 선언하기 위한 **데이터 포맷 계약**이다. core(파싱), editor(작성),
runner(로딩), analyzer(검사)가 공유한다. 이 포맷을 고정해 두면 네 컴포넌트가
독립적으로 발전할 수 있다.

## Scope and non-goals

- **Scope**: JSON 트리 표현, 포트/블랙보드 참조 표기, 서브트리 표현(이름 붙은
  트리, `SubTree` 노드, 경계 리매핑), 다중 문서 합성(`include`), 그리고 (제안
  중인) 노드 매니페스트.
- **Non-goals**: XML 입력(현재 없음), 스크립팅.

## JSON schema

노드는 다음 필드를 가진 JSON 객체다.

| Field | Required | Description |
|---|---|---|
| `type` | yes | 등록 ID(내장 ID 또는 사용자가 등록한 ID) |
| `name` | no | 인스턴스 이름(기본값은 `type`) |
| `ports` | no | 포트 이름 -> 값(string/number/boolean, 문자열로 보관) |
| `children` | no | 자식 노드 배열 |

- 최상위는 `{"root": <node>}` 이거나 `<node>` 객체 자체다. 최상위 객체에 `root`,
  `trees`, `include` 중 하나라도 있으면 문서 형태로 읽고, 하나도 없으면 그 객체
  자체를 노드로 읽는다. 재사용 가능한/이름 붙은 트리는 아래 "Subtrees"를
  참고하라. 거기서는 `root`가 최상위 `trees` 객체에 정의된 트리를 이름으로
  가리킬 수도 있다.
- 자식 수는 카테고리 규칙을 따른다(Control >= 1, Decorator = 1, Leaf = 0).
  위반 시 트리 생성이 에러 Result를 반환한다.
- `{key}` 형태의 포트 값은 블랙보드 참조(리매핑)다. 그 외에는 모두 리터럴이다.
- 포트 값은 문자열로 보관된다: string은 그대로, boolean은 `true` 또는 `false`,
  number는 문서에 적힌 표기 그대로다(`3`은 `3`, `0.10`은 `0.10`, `1e-7`은
  `1e-7`). number를 다른 표기로 바꿔 보관해서는 안 된다(MUST NOT). 그래서 값의
  정밀도를 잃지 않는다. `remap`의 값에도 같은 규칙이 적용된다. number의 값
  범위는 빌드할 때 검사하지 않는다: 그 문자열을 읽는 노드가 포트 타입에 맞게
  변환할 때 판단한다(core.md "blackboard and port").

```json
{
  "root": {
    "type": "Sequence",
    "children": [
      { "type": "SaySomething", "ports": { "message": "hi" } },
      { "type": "RetryUntilSuccessful", "ports": { "num_attempts": 3 },
        "children": [ { "type": "ApproachObject" } ] }
    ]
  }
}
```

포맷은 표준 JSON이다: object/array/string/number/boolean/null과 일반적인
이스케이프(`\n \t \" \\ \uXXXX`).

### Strict documents

문서는 엄격하게 검사한다. 조용히 무시되는 필드는 없다. 문서가 아래 중 하나에
해당하면 문서 텍스트를 읽는 모든 진입점(트리 생성과 정의 파싱; core.md "factory
and tree")이 에러 Result를 반환해야 한다(MUST). `include`로 도달한 문서에도
똑같이 적용된다(Includes 참고).

- **object가 아닌 최상위.** 문서의 최상위 값은 object여야 한다.
- **빠진 필수 필드.** 노드에는 `type`이, `SubTree` 노드에는 `id`도 있어야 한다.
  그래서 `{}`도 에러다(`type`이 없는 노드로 읽힌다).
- **너무 깊은 중첩.** 한 트리 안에서 노드의 중첩(`children`)이 최대 트리
  깊이(core.md "Subtrees")를 넘으면 에러다. 그 트리가 빌드되지 않더라도
  마찬가지다.
- **정의되지 않은 필드.** 각 object는 이 스펙이 그 자리에 정의한 필드만 가질 수
  있다. 문서 형태의 최상위는 `root`, `trees`, `include`만, `SubTree`가 아닌
  노드는 `type`, `name`, `ports`, `children`만, `SubTree` 노드는 `type`, `id`,
  `name`, `remap`만 허용한다. 따라서 `SubTree` 노드의 `ports`와 `children`,
  `SubTree`가 아닌 노드의 `id`와 `remap`도 에러다. 필드가 있는지로 판단하므로
  값이 비어 있어도(`"remap": {}`) 에러다.
- **타입이 틀린 필드.** `type`, `name`, `id`는 string이어야 한다. `ports`와
  `remap`은 값이 string/number/boolean인 object, `children`은 노드의 array,
  `trees`는 트리 이름 -> 노드의 object, `include`는 string의 array, `root`는
  string 또는 노드여야 한다.
- **중복 키.** 한 object 안에 같은 키가 두 번 나오면 에러다. 문서 최상위, 노드,
  `ports`, `remap`, `trees`에 모두 적용된다(뒤에 나온 값이 앞의 값을 조용히
  덮어쓰지 않는다). 키는 이스케이프를 해석한 뒤의 문자열로 비교한다.

### Built-in node ports

이 노드들의 규범 동작은 [core.md](core.md)에 있다. 여기서는 JSON 형태만
고정한다.

- `IfThenElse`: 자식 2개(condition, then) 또는 3개(condition, then, else)인
  control 노드. 특수 포트 없음.

```json
{ "type": "IfThenElse", "children": [
  { "type": "IsDoorOpen" },
  { "type": "WalkThrough" },
  { "type": "OpenDoor" }
] }
```

- `WhileDoElse`: `IfThenElse`와 같은 JSON 형태 - 자식 2개(condition, do) 또는
  3개(condition, do, else)인 control 노드, 특수 포트 없음. 동작만 다르다
  (reactive: condition을 매 틱 재평가). core.md 참고.

```json
{ "type": "WhileDoElse", "children": [
  { "type": "IsEnemyVisible" },
  { "type": "Engage" },
  { "type": "Patrol" }
] }
```

- `Switch`: `N`개의 case 분기와 마지막 default 분기 하나를 가진 control
  노드(`children` 길이는 `N + 1`이라 `N`은 자식 수로 정해진다). 포트
  `variable`은 매칭할 값이고, 포트 `case_1 .. case_N`은 자식 `0 .. N-1`의 case
  값을 준다. 마지막 자식은 항상 default다(`case_i`가 없다). `variable`이 어느
  case와도 매칭되지 않으면 실행된다.

```json
{ "type": "Switch",
  "ports": { "variable": "{color}", "case_1": "red", "case_2": "green" },
  "children": [
    { "type": "HandleRed" },
    { "type": "HandleGreen" },
    { "type": "HandleDefault" }
  ] }
```

- `TryCatch`: 자식 2개 이상인 control 노드 - 자식 `0 .. N-2`가 try 본문이고
  마지막 자식이 catch다. 특수 포트 없음.

```json
{ "type": "TryCatch", "children": [
  { "type": "RiskyStep" },
  { "type": "DependentStep" },
  { "type": "Cleanup" }
] }
```

- `SetBlackboard`: Leaf 액션. 포트 `output_key`는 쓸 엔트리를 지정하고,
  `value`는 저장할 리터럴 또는 복사할 `{src}` 참조다. 두 포트 모두 필수다: 하나라도
  없으면 틱 시 실패한다(core.md 참고).

```json
{ "type": "SetBlackboard", "ports": { "output_key": "answer", "value": "42" } }
```

## Subtrees

서브트리는 다른 트리 안에서 재사용되는 트리다. 핵심 의미(자식 스코프, 기본
격리, 양방향 바인딩, 정적 확장, 재귀는 빌드 에러)는 [core.md](core.md)의
"Subtrees"와 "Scope"에서 규범으로 정한다. 이 섹션은 JSON 표현만 고정한다.

### Named trees

트리를 재사용하려면 최상위 `trees` 객체에서 이름을 붙이고 `root`가 그중 하나를
이름으로 가리키게 한다:

```json
{
  "root": "Main",
  "trees": {
    "Main": {
      "type": "Sequence",
      "children": [
        { "type": "FindBall" },
        { "type": "SubTree", "id": "Grasp", "remap": { "target": "{ball}" } }
      ]
    },
    "Grasp": {
      "type": "Sequence",
      "children": [
        { "type": "Approach", "ports": { "to": "{target}" } },
        { "type": "CloseGripper" }
      ]
    }
  }
}
```

- `root`가 문자열이면 트리를 가리킨다: 자족적인 문서에서는 그 문서 `trees`의
  엔트리를, `include`를 쓰면 병합 집합의 임의의 트리를 가리킨다(Includes 참고).
  `root`가 필수인지는 문서의 역할에 달려 있다: 엔트리 문서(직접 빌드되는 문서)는
  반드시 `root`를 선언해야 하고(MUST), `include`를 통해서만 도달한 문서는
  생략해도 된다(MAY)(Includes 참고).
- 단일 트리 형태(`{"root": <node>}`와 맨 `<node>`)도 여전히 유효하며, 루트
  스코프만 가진 익명 트리 하나를 기술한다. 이들은 `trees`가 필요 없다.
- 트리 이름은 문서 내에서 유일하다(그리고 `include`를 쓰면 병합 집합 전체에서
  유일하다 - Includes 참고). 알 수 없는 이름을 참조하는 `SubTree`(`trees` 객체가
  없는 단일 트리 형태에서 쓰인 `SubTree`를 포함), 또는 `trees` 간 사이클(트리가
  직접 또는 전이적으로 자기 자신에 도달)은 트리 생성이 에러 Result를 반환하게
  한다(core.md 참고).

### The `SubTree` node

`SubTree` 노드는 이름 붙은 트리를 제자리에서 확장하고 그 트리를 위한 자식
스코프를 만든다.

| Field | Required | Description |
|---|---|---|
| `type` | yes | 리터럴 `"SubTree"` |
| `id` | yes | 확장할 `trees` 내 트리의 이름 |
| `name` | no | 인스턴스 이름(기본값은 `id`) |
| `remap` | no | 경계 리매핑: 서브트리 키 -> 값 |
| `children` | - | 허용 안 됨. `SubTree`는 명시적 자식이 없다 |
| `ports` | - | 허용 안 됨. 경계를 넘는 데이터는 `remap`으로 준다 |

### Boundary remapping (`remap`)

`remap`은 서브트리 **내부**에서 보이는 키를 **외부**(부모 스코프)에서
바인딩되는 대상으로 매핑한다:

- `"inner": "{outer}"`는 서브트리의 `inner` 키를 부모 스코프 키 `outer`에
  양방향으로 바인딩한다(`inner`의 읽기와 쓰기가 `outer`로 간다). 포트에 쓰이는
  것과 같은 `{...}` 참조 표기다.
- `"inner": "literal"`은 읽기 전용 리터럴을 `inner`로 넣는다. 포트 리터럴처럼
  해석되며(문자열이 읽는 노드의 타입에 맞게 변환된다), 따라서 `inner`에 대한
  `setOutput`은 바깥으로 전파되지 않고 `false`를 반환한다.
- `remap`에 나열되지 않은 서브트리 키는 서브트리 스코프에 사적이다(기본 격리).
  `remap`이 없는 것과 빈 `remap: {}`는 동등하다: 완전 격리. 서브트리 내부에서
  한 번도 참조되지 않는 키에 대한 `remap` 엔트리도 허용된다(죽은 매핑은 에러가
  아니다).

서브트리 내부에서 노드는 일반 `{inner}` 포트 표기로 이 키들을 참조한다. 해석은
core.md의 Scope 규칙을 따른다.

## Includes (multi-document trees)

큰 트리 집합은 여러 JSON 문서로 나누어 로드 시점에 합성할 수 있다. 선택적 최상위
`include` 필드는 다른 문서들을 나열하며, 그 문서들의 이름 붙은 트리가 이 문서의
트리 네임스페이스로 병합된다. 이 섹션은 JSON 표현과 합성 규칙을 고정한다. C++
로딩 인터페이스(로더 추상화와 파일시스템 편의)는 [core.md](core.md) "factory
and tree"에 있다. 합성은 전적으로 트리 빌드 시점에 일어난다: `include`는 확장에
사용할 수 있는 이름 붙은 트리가 무엇인지에만 영향을 주고, 틱 시점 동작, 스코프
규칙, 상태 머신에는 영향을 주지 않는다.

```json
{
  "include": ["grasp.json", "nav/navigation.json"],
  "root": "Main",
  "trees": {
    "Main": { "type": "Sequence", "children": [
      { "type": "SubTree", "id": "Grasp", "remap": { "target": "{ball}" } },
      { "type": "SubTree", "id": "Navigate" }
    ] }
  }
}
```

```json
// grasp.json - a library document: only `trees`, no `root`
{ "trees": { "Grasp": { "type": "Sequence", "children": [ ... ] } } }
```

- `include`는 문서 최상위에서만(즉 `root`/`trees`와 나란히) 유효하며, 노드 안에는
  둘 수 없다. 값은 참조 문자열의 배열이다. `"include": []`는 아무것도 참조하지
  않으며, `include`가 없는 문서 형태의 문서와 동등하다.
- 참조를 어떻게 해석할지는 로더의 몫이다. 기본 파일시스템 로더에서는 **참조하는
  문서 기준 상대경로**로 해석되지만, 다른 로더(인메모리나 네트워크 소스, 예를
  들어 웹 에디터)는 다르게 해석할 수 있다. 포맷은 파일시스템을 강제하지 않는다.
  로더는 또한 해석된 각 문서에 안정적인 **식별자(identity)**를 부여하며, 이는
  아래의 병합 및 사이클 규칙에 쓰인다. 이를 정의하는 resolver 계약은 core.md
  "factory and tree"에 있다.
- **하나의 flat 네임스페이스로 병합.** 도달 가능한 모든 문서(엔트리 문서와
  `include`를 통해 전이적으로 도달하는 모든 문서)의 이름 붙은 `trees`가 트리
  이름을 키로 하는 하나의 네임스페이스로 병합된다. 문자열 `root`와 모든 `SubTree`의
  `id`는 이 병합 집합에서 해석되므로, 한 문서의 `SubTree`가 다른 문서에 정의된
  트리를 참조할 수 있다. 네임스페이스는 flat하고 전역적이다: 문서별 접두사나
  수식된 이름(`lib::Grasp` 같은 것)이 없으므로, 문서 간 이름 충돌은 이름 변경으로
  해소한다(그래서 아래의 중복 이름 에러가 있다). `SubTree`의 `id`는 그 `SubTree`가
  속한 문서 기준이 아니라 병합 집합 전체에서 해석된다 - referrer 기준 상대인 것은
  `include` 참조뿐이다. `include`는 두 최상위 형태 모두와 결합한다: 이름 붙은 트리
  형태(문자열 `root`)와 단일 트리 형태(`SubTree` 노드가 병합된 이름을 참조하는
  인라인 노드 `root`). 병합과 중복 이름/사이클 검사는 어느 트리를 `root`가
  선택하든 상관없이 `include`로 도달 가능한 문서 집합 전체에 적용된다: 선택된
  `root`가 전혀 참조하지 않는 include된 문서의 에러도 여전히 빌드 에러다.
- **엔트리 문서가 루트를 선택한다.** 직접 빌드되는 문서가 엔트리 문서다. 엔트리
  문서는 반드시 `root`를 선언해야 하며(MUST), `root`가 없는 엔트리 문서는 트리
  생성이 에러 Result를 반환하게 한다. `include`를 통해서만 도달한 문서는 자신의
  이름 붙은 `trees`만 기여한다. 이런 문서는 `root`를 생략해도 되며(MAY),
  선언하더라도 그 `root`는 무시된다. 이름 붙은 `trees`를 정의하지 않는(예를
  들어 단일 트리 형태인) 도달 문서는 아무 이름도 기여하지 않는다. 이는
  허용된다(no-op include일 뿐 에러가 아니다). 무시되는 `root`와 단일 트리 형태의
  도달 문서도 "Strict documents"의 검사는 받는다(문서 전체가 검사 대상이다).
  다만 빌드되지 않으므로 빌드할 때의 검사(등록되지 않은 `type`, 자식 수, 알 수
  없는 트리 이름)는 받지 않는다.
- **중복 이름은 에러다.** 서로 다른 식별자를 가진 두 문서가 같은 트리 이름을
  정의하면 트리 생성이 에러 Result를 반환한다(조용한 덮어쓰기 없음) - 한 문서
  안에서의 유일성 규칙을 병합 집합에 적용한 것이다. 문서를 식별자로 키잉하므로,
  **같은** 문서를 둘 이상의 include 경로로 도달하는 경우(다이아몬드: 엔트리가 B와
  C를 include하고 둘 다 D를 include)는 한 번만 병합되며 중복이 아니다.
- **include는 전이적일 수 있고, 사이클은 에러다.** include된 문서가 다시
  `include`를 선언할 수 있다. include 그래프의 사이클(문서가 식별자 기준으로 직접
  또는 전이적으로 자기 자신에 도달, 직접 self-include 포함), 또는 로더가 공급할 수
  없는 참조는 트리 생성이 에러 Result를 반환하게 한다. include 사이클(문서
  사이)은 서브트리 참조 사이클(트리 사이)과 구별되며, 둘 다 빌드 시점 에러다.
  core.md "Subtrees"의 깊이 한계와 사이클/알 수 없는 이름 검사는, 트리가 문서들에
  어떻게 분산되어 있든, 완전히 병합되고 완전히 확장된 노드 그래프에 적용된다.
  include 체인 자체도 같은 깊이 한계로 한정된다: 하나의 include 경로에 있는 문서
  수(엔트리 문서가 깊이 1이고 중첩된 `include` 하나마다 1을 더한다)는 최대 트리
  깊이를 넘을 수 없다. 그래서 새 문서를 계속 만들어내는 resolver가 한없이
  재귀할 수 없다. 이를 넘으면 트리 생성이 에러 Result를 반환한다.

## Node manifest (proposed, not settled)

노드 매니페스트는 각 노드 타입이 자신의 포트를 선언하는 선언이다. 정적 분석, 웹
에디터 자동완성/검증, 자동 문서 생성을 함께 가능하게 하는 기반 기능이다(BT.CPP
`providedPorts()` 참고).

- 포트 속성(제안): 이름, 방향(input/output/inout), 타입, 필수 플래그, 기본값,
  설명.
- 미정: 어디에 선언하는지(C++의 `providedPorts()` vs 외부 JSON), 타입을 어떻게
  표기하는지, analyzer/editor가 읽는 포맷.
- **가변 포트 집합**을 수용해야 한다: `Switch`는 `case_1 .. case_N`을 쓰는데
  `N`이 자식 수에 따라 달라지므로, 고정 포트 목록으로는 표현할 수 없다.

## Simplification (on hold)

현재 스키마를 깨지 않는 추가적 축약 후보:

- 포트 없는 leaf 노드를 문자열로: `"OpenFridge"` (= `{ "type": "OpenFridge" }`)
- 인라인 포트: 노드 필드 이름(`type`, `name`, `children`, `ports`, `id`,
  `remap`)을 예약어로 두고 나머지 키를 포트로 해석(`ports` 래퍼 생략). 지금은
  그런 키가 에러이므로("Strict documents") 유효한 기존 문서의 의미는 바뀌지
  않는다.

## Open questions

- 노드 매니페스트를 도입할지, 그리고 그 포맷
- 간소화된 스키마를 채택할지
- 서브트리 편의 기능(연기, 추가적): 같은 이름 자동 전달(autoremap)과 `{@key}`
  같은 명시적 루트/전역 스코프 참조. 기본 격리 기준선 자체는 이미
  결정됐다(core.md 참고).
- 파일시스템 resolver의 경로 traversal 제한(core.md "factory and tree"는 이를
  엔트리 문서의 디렉터리 서브트리로 제한한다고 정의한다)을 완화할지 - 예를 들어
  절대 참조나 엔트리 문서 상위의 공유 라이브러리 디렉터리를 허용할지.
  파일시스템이 아닌 로더는 영향받지 않는다.
