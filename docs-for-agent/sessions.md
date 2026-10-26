# Session protocol (multi-session work)

맥락을 잃거나 서로 충돌하지 않으면서 이 프로젝트를 여러 CLI 세션(그리고 git
워크트리)에 걸쳐 운영하는 방법. 원칙: **마스터 상태는 어느 한 세션이 아니라
파일에 산다.** 어떤 세션이든 이 파일들을 읽고 한 태스크의 "지휘자"가 되어 자신의
진행 상황을 다시 써 넣는다 - 그래서 새 세션(컴팩션 이후, 또는 다른 머신/워크트리
에서)이 깔끔하게 재개할 수 있고, 병렬 세션들이 서로의 길을 막지 않는다.

## The shared state (all committed, all in the repo)

- [`tasks.md`](tasks.md) - 보드(Now / Done / Next / Later / Parking lot). 무엇이 진행 중이고 누가
  소유하는지를 말하는 유일한 장소.
- [`active/`](active) - 진행 중인 태스크마다 하나의 인계 노트
  (`active/<task>.md`): 재개 지점, 내려진 결정, 다음 단계. 이것이 다른 세션은 볼
  수 없는 세션 로컬 / 개인 메모리를 대체한다.
- [`docs/decisions.md`](../docs/decisions.md), [`docs/spec/`](../docs/spec) -
  영속적인 단일 진실 공급원(결정과 스펙).

## Claiming a task

1. `tasks.md`를 읽는다. `Now`(자기 것이라면) 또는 `Next`에서 태스크를 고른다.
2. 소유를 표시한다: `tasks.md`의 `Now` 항목은 `owner: <name/branch>`를
   갖는다. 다른 세션이 이미 소유한 태스크는 시작하지 않는다.
3. `active/<task>.md`를 만들고(아래 템플릿 참고) 커밋해서, 다른 세션이 즉시 그
   점유를 볼 수 있게 한다.

## While working

- 컨텍스트를 가볍게 유지한다: 읽기, 검색, 리뷰, 그리고 범위가 한정된 구현까지도
  **서브에이전트**에 위임한다(그들의 컨텍스트는 일회용이며 결론만 돌아온다).
  지휘자는 결정과 계획을 쥐고, 원시 작업은 쥐지 않는다.
- 의미 있는 단계마다 `active/<task>.md`를 최신으로 유지한다(무엇이 끝났고, 다음은
  무엇이며, 어떤 결정이 있었는지). 이 세션이 컴팩션되거나 끊기면, 다음 세션은 이
  파일 + 보드에서 재개한다.

## Handing off / handing back

- **Handoff**(잠시 멈춤, 컴팩션, 또는 다른 세션으로 넘김): 재개 지점을
  `active/<task>.md`에 쏟아 넣고 커밋한다. 그 파일이 이어받는 쪽과의 계약이다.
- **Handback**(태스크 완료): 결과를 `tasks.md`의 Done에 접어 넣고(한 줄 + 커밋
  해시), `active/<task>.md`를 삭제하고, `Now` 항목을 제거한다. 전체 기록은 git
  이력과 `decisions.md`에 산다.

## Parallel sessions

- 세션당 태스크 하나; 독립적인 태스크들은 **세션당 git 워크트리 하나**(태스크당
  브랜치)를 써서 빌드와 편집이 서로 간섭하지 않게 한다.
- 소유 세션만 자기 태스크의 파일을 편집한다; 보드(`tasks.md`)는 머지 충돌을
  피하기 위해 한 번에 한 세션만 편집한다(점유하고 나서 즉시 커밋). 가능하면
  공유 문서 편집보다 태스크별 파일을 선호한다.

## active/<task>.md template

```
# <task name>

owner: <session/branch>
status: <spec | implementing | review | blocked>

## Resume point
<what state the task is in; the single next action>

## Decisions / context
<non-obvious choices made, links to the spec/decisions driving them>

## Next steps
1. ...
```
