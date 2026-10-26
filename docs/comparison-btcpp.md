# actree vs BehaviorTree.CPP (reference comparison)

> Nature: 스펙이 아니라 참고 / 배경 문서다. README처럼 무엇이든 참조할 수 있고
> 요구사항/설계/구현 계층에 속하지 않으며, 어떤 설계 문서도 이 문서에 의존하면
> 안 된다. BehaviorTree.CPP(BT.CPP)는 참고 대상일 뿐이며 actree의 의존성이
> 아니다.
>
> Snapshot: BT.CPP v3.8.7 및 v4.10.0과 비교했다. 기능 목록은 시간이 지나며
> 달라지므로, 각 행을 신뢰하기 전에 고정된 버전을 기준으로 다시 확인하라.

## Purpose and scope

actree는 행동 트리 엔진의 코어를 다시 구현한다. BT.CPP는 가장 잘 알려진 C++ BT
라이브러리이자 actree의 의미론적 참고 기준이므로, 이 문서는 actree의 코어가
BT.CPP v3와 v4에 비해 무엇을 다루는지, 그리고 그만큼 중요하게도 actree가
의도적으로 어디서 갈라지는지를 여러 각도에서 기록한다.

이 문서는 actree의 **코어 스펙**을 BT.CPP가 실제로 제공하는 기능과 비교한다.
코어 엔진은 이제 구현되어 있으므로, 코어에 대해서는 `present` 행이 오늘 실제로
제공되는 기능이기도 하다(노드 매니페스트만이 아직 `proposed`로 남은 유일한
항목이다).

## How to read the tables

각 actree 셀은 다음 중 하나를 쓴다:

- `present` - actree 코어 스펙에 있음.
- `roadmap` - 계획되어 있으나 상세히 명세되지 않음(features.md 9절 참고).
- `non-goal` - 설계상 의도적으로 제외함.
- `replaced` - 다른 actree 메커니즘 또는 계획된 하위 시스템이 대신 다룸.
- `none` - 없으며 현재 계획도 없음.

## Summary (the big picture)

- **코어 실행 엔진**(status, 노드 모델, control/decorator 동작, 블랙보드와 포트,
  서브트리와 스코프, 비동기 모델)은 v3와 v4 양쪽과 동등하거나 거의 동등하다.
- **v4**와의 격차가 v3보다 큰데, v4가 그 위에 큰 기능 집합을 더했기 때문이다:
  사전/사후 조건과 `SKIPPED` status를 갖춘 스크립팅 언어, 테스트용 노드 치환,
  이벤트 구동 wake-up 메커니즘, 그리고 Groot2 관측(observability) 스택.
- 편의용 **내장 노드**가 이제 대부분 갖춰졌으므로, actree에 아직 없는 것은 주로
  **도구 하위 시스템**(actree가 계획한 웹 모니터 / 원격 편집이 대신하며, 이것이
  프로젝트의 존재 이유다)과 몇 가지 **의도적 비목표**(특히 스크립팅과
  `SKIPPED`)이고, 사소하거나 큐 기반인 노드 몇 개만이 아직 추가되지 않았거나
  비목표로 남아 있다.

## 1. Status model

| | BT.CPP v3 | BT.CPP v4 | actree |
|---|---|---|---|
| Idle / Running / Success / Failure | yes | yes | present |
| `SKIPPED` | no | yes (사전 조건과 짝을 이룸) | non-goal |

## 2. Async model and node bases

| BT.CPP | actree | Note |
|---|---|---|
| SyncActionNode | ActionNode | present (동기) |
| AsyncActionNode (v3) / ThreadedAction (v4) | ThreadedActionNode | present (스레드 기반) |
| StatefulActionNode | StatefulActionNode | present (틱 기반, 기본) |
| CoroActionNode (v3; v4에서는 레거시로 유지) | - | none (코루틴 변형은 제외) |
| WakeUp signal (v4: emitWakeUpSignal / sleepUntilWakeUp) | - | none (actree는 단순 틱 루프를 쓴다; 백로그 후보) |

actree는 두 버전의 주류 비동기 모델(동기, 스레드 기반, 틱 기반)을 모두 다룬다.
코루틴 변형과 v4의 이벤트 구동 wake-up 최적화는 제외한다.

## 3. Control nodes

| Node | v3 | v4 | actree |
|---|---|---|---|
| Sequence | yes | yes | present |
| SequenceWithMemory (v3 이름: SequenceStar) | yes | yes | present |
| Fallback | yes | yes | present |
| ReactiveSequence / ReactiveFallback | yes | yes | present |
| Parallel | yes | yes | present |
| ParallelAll | no | yes | present |
| IfThenElse | yes | yes | present |
| WhileDoElse | yes | yes | present |
| Switch2..6 | yes | yes | present |
| ManualSelector | yes | yes | non-goal |
| TryCatch | no | yes | present |

## 4. Decorator nodes

| Node | v3 | v4 | actree |
|---|---|---|---|
| Inverter | yes | yes | present |
| ForceSuccess / ForceFailure | yes | yes | present |
| Repeat | yes | yes | present |
| RetryUntilSuccessful | yes | yes | present |
| KeepRunningUntilFailure | yes | yes | present |
| Timeout | yes | yes | present |
| Delay | yes | yes | present |
| RunOnce | no | yes | present |
| Loop (큐 소비자: Int/Bool/Double/String) | no | yes | none |
| ConsumeQueue | yes | yes | none |
| BlackboardPrecondition (Check Int/Double/String/Bool) | yes | no (스크립트 Precondition으로 대체) | non-goal |
| Precondition (스크립트) | no | yes | non-goal (스크립팅) |
| SkipUnlessUpdated / WaitValueUpdate (entry-updated) | no | yes | none |
| SubTree | yes | yes | present |
| SubTreePlus | yes | no (SubTree에 통합) | present (단일 SubTree + remap으로) |

## 5. Action / utility nodes

| Node | v3 | v4 | actree |
|---|---|---|---|
| AlwaysSuccess / AlwaysFailure | yes | yes | none (추가는 쉬움) |
| SetBlackboard | yes | yes | present |
| UnsetBlackboard | no | yes | none |
| Sleep | no | yes | none |
| Script / ScriptCondition | no | yes | non-goal (스크립팅) |
| TestNode (mock) | no | yes | replaced (계획된 결함 주입) |
| WasEntryUpdated | no | yes | none |
| PopFromQueue | yes | yes | none |

## 6. Scripting and pre/post conditions (v4's largest addition)

| Feature | v3 | v4 | actree |
|---|---|---|---|
| 사전 조건 `_skipIf` / `_failureIf` / `_successIf` / `_while` | no | yes | non-goal |
| 사후 조건 `_onSuccess` / `_onFailure` / `_onHalted` / `_post` | no | yes | non-goal |
| 표현식 엔진 + `registerScriptingEnums` | no | yes | non-goal |

이것이 가장 뚜렷한 차이점이다. actree는 실행 모델을 단순하고 명시적으로 유지하기
위해 내장 스크립팅 계층을 의도적으로 피한다. 이 프로젝트는 "구조가 불분명하다"는
불만에서 출발했고, 인라인 스크립트는 그 목표에 역행한다.

## 7. Blackboard and ports

| | BT.CPP v3/v4 | actree |
|---|---|---|
| 값 저장 | `Any` (RTTI 기반) | 경계가 있는 `std::variant` (RTTI 없음, 숨은 할당 없음) |
| 포트 참조 `{key}` 리매핑 | yes | present |
| 문자열 리터럴 변환 | yes (`convertFromString`) | present (`convertFromString`) |
| JSON 값 변환 | v4만 (JsonExporter) | none |
| 내부 동기화 | 내부 처리 | 뮤텍스 + 복사본을 반환하는 접근자 |

## 8. Subtrees and scope

| Feature | BT.CPP v3/v4 | actree |
|---|---|---|
| SubTree 노드 + 자식 스코프 | yes | present |
| 경계 포트 리매핑 | yes | present (양방향 또는 리터럴) |
| 기본 격리 | yes | present |
| autoremap (같은 이름 전달) | yes | 당분간 non-goal (보류, 추가적 확장) |

## 9. Tree definition format

| | BT.CPP v3 | BT.CPP v4 | actree |
|---|---|---|---|
| XML | yes (주) | yes (주) | none |
| JSON | no | yes (추가됨) | present (주) |
| 다중 파일 구성 (`include`) | yes (`<include>`) | yes (`<include>`) | present (`include`, JSON) |

actree는 의도적인 선택으로 JSON 네이티브다(웹 전송과 편집에 자연스럽게 맞는다). XML이나
BT.CPP 호환 가져오기는 목표로 하지 않는다.

## 10. Node substitution / testing

| Feature | v3 | v4 | actree |
|---|---|---|---|
| addSubstitutionRule / loadSubstitutionRuleFromJSON | no | yes | replaced |
| TestNode (노드를 mock으로 대체) | no | yes | replaced |

actree의 코어 스펙에는 치환 메커니즘이 없다. 개념적으로 비슷한 "결함
주입"(오류 처리를 검증하기 위해 노드를 강제로 실패시키는 것)은 로드맵(prd.md)에
검증/디버그 도구로 올라 있으며 아직 명세되지 않았다.

## 11. Observability and tooling

| Feature | v3 | v4 | actree |
|---|---|---|---|
| Cout / File / Minitrace 로거 | yes | yes (File v2) | replaced |
| Sqlite 로거 | no | yes | replaced |
| 실시간 모니터 | ZMQ publisher (Groot1) | Groot2 publisher + 프로토콜 | replaced |
| Tree observer | no | yes | replaced |

이 행은 actree가 따라가기보다 차별화하려는 지점이다. Groot(데스크톱 도구)와 C++
로거 대신, actree의 로드맵은 실시간 status 스트리밍과 원격 편집을 갖춘 브라우저
기반 모니터(P2/P3)다. 오늘의 코어 엔진에는 이 중 어느 것도 들어 있지 않다.

## 12. Extensibility, error handling, safety

| | BT.CPP v3/v4 | actree |
|---|---|---|
| registerNodeType / 빌더 | yes | present |
| 노드 매니페스트 (`providedPorts`) | yes | proposed, 미확정 |
| 플러그인 로딩 (registerFromPlugin / ROS) | yes | roadmap (P3, 선택) |
| 오류 처리 | 예외 | 반환 기반 `Result<T>` + 절제된 예외 |
| 코딩/안전 기준 | 일반 | C++ Core Guidelines + MISRA C++:2023을 참고한 규칙 |

## Where actree is intentionally different

- **스크립팅 없음, 사전/사후 조건 없음, `SKIPPED` 없음** - 단순하고 명시적인
  실행 모델을 지키기 위해 제외했다.
- 정상 경로에서 예외 대신 **반환 기반 오류 처리**(`Result<T>`).
- `Any` 기반 저장소 대신 **RTTI 없는, 할당이 적은 블랙보드**(유한한
  `std::variant`).
- XML 우선 대신 **JSON 네이티브**.
- Groot과 C++ 로거 스택 대신, 계획된 차별화 요소로서의 **웹 기반 모니터와 원격
  편집**.
- 유일한 스레드 기반 노드 타입에 대한 명시적 **스레드 계약**, 그리고 MISRA
  C++:2023을 참고한 안전 태도.

## Notes

- 코루틴 관련 설명: BT.CPP v3는 `CoroActionNode`(Boost 코루틴)를 제공한다. v4는
  `CoroActionNode`를 레거시로 유지하지만 주류 비동기는 `ThreadedAction` +
  `StatefulActionNode` + WakeUp signal이다. actree는 코루틴 변형을 제공하지
  않으며 나머지 비동기 모델은 다룬다.
- "roadmap" 행은 features.md 9절과 prd.md를, "non-goal" 행은 decisions.md와 각
  스펙의 Open questions를 따른다.
