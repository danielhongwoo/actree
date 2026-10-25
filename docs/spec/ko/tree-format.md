# spec: tree-format (BT definition format) [contract]

*이 문서는 영문 원본 [tree-format.md](../tree-format.md)의 한글 번역이다. 내용이 다르면 영문 원본이 기준이다.*

> Status: written

## Purpose

BT를 선언하기 위한 **데이터 포맷 계약**이다. core(파싱), editor(작성),
runner(로딩), analyzer(검사)가 공유한다. 이 포맷을 고정해 두면 네 컴포넌트가
독립적으로 발전할 수 있다.

## Scope and non-goals

- **Scope**: JSON 트리 표현, 포트/블랙보드 참조 표기, 서브트리 표현(이름 붙은
  트리, `SubTree` 노드, 경계 리매핑), 그리고 (제안 중인) 노드 매니페스트.
- **Non-goals**: XML 입력(현재 없음), 스크립팅.

## JSON schema

노드는 다음 필드를 가진 JSON 객체다.

| Field | Required | Description |
|---|---|---|
| `type` | yes | 등록 ID(내장 ID 또는 사용자가 등록한 ID) |
| `name` | no | 인스턴스 이름(기본값은 `type`) |
| `ports` | no | 포트 이름 -> 값(string/number/boolean, 내부적으로 문자열로 보관) |
| `children` | no | 자식 노드 배열 |

- 최상위는 `{"root": <node>}` 이거나 `<node>` 객체 자체다. 재사용 가능한/이름
  붙은 트리는 아래 "Subtrees"를 참고하라. 거기서는 `root`가 최상위 `trees`
  객체에 정의된 트리를 이름으로 가리킬 수도 있다.
- 자식 수는 카테고리 규칙을 따른다(Control >= 1, Decorator = 1, Leaf = 0).
  위반 시 트리 생성이 에러 Result를 반환한다.
- `{key}` 형태의 포트 값은 블랙보드 참조(리매핑)다. 그 외에는 모두 리터럴이다.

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

### Built-in node ports

이 노드들의 규범 동작은 [core.md](../core.md)에 있다. 여기서는 JSON 형태만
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

- `SetBlackboard`: leaf action. 포트 `output_key`는 쓸 엔트리를 지정하고,
  `value`는 저장할 리터럴 또는 복사할 `{src}` 참조다.

```json
{ "type": "SetBlackboard", "ports": { "output_key": "answer", "value": "42" } }
```

## Subtrees

서브트리는 다른 트리 안에서 재사용되는 트리다. 핵심 의미(자식 스코프, 기본
격리, 양방향 바인딩, 정적 확장, 재귀는 빌드 에러)는 [core.md](../core.md)의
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

- `trees`가 있으면 `root`는 반드시 `trees`의 엔트리를 가리키는 문자열이어야
  한다.
- 단일 트리 형태(`{"root": <node>}`와 맨 `<node>`)도 여전히 유효하며, 루트
  스코프만 가진 익명 트리 하나를 기술한다. 이들은 `trees`가 필요 없다.
- 트리 이름은 문서 내에서 유일하다. 알 수 없는 이름을 참조하는 `SubTree`
  (`trees` 객체가 없는 단일 트리 형태에서 쓰인 `SubTree`를 포함), 또는 `trees`
  간 사이클(트리가 직접 또는 전이적으로 자기 자신에 도달)은 트리 생성이 에러
  Result를 반환하게 한다(core.md 참고).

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
- 인라인 포트: `type`/`name`/`children`을 예약어로 두고 나머지 키를 포트로
  해석(`ports` 래퍼 생략)

이들은 현재 스키마를 깨지 않는 추가적 변경이다.

## Open questions

- 노드 매니페스트를 도입할지, 그리고 그 포맷
- 간소화된 스키마를 채택할지
- 서브트리 편의 기능(연기, 추가적): 같은 이름 자동 전달(autoremap)과 `{@key}`
  같은 명시적 루트/전역 스코프 참조. 기본 격리 기준선 자체는 이미
  결정됐다(core.md 참고).
- BT.CPP XML 호환 import를 제공할지
