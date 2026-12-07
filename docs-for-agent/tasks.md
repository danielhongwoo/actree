# Task board

`actree`의 실행 가능한 할 일 목록 - [`prd.md`](../docs/requirements/prd.md)
로드맵 아래의 세분화된 계층이다. 진행 중인 것, 최근에 끝난 것, 다음에 대기 중인
것을 추적한다.

- 큰 그림의 범위는 [`prd.md`](../docs/requirements/prd.md)에; 확정된 결정은
  [`decisions.md`](../docs/decisions.md)에; 아직 결정되지 않은 설계는
  [`design-backlog.md`](../docs/design-backlog.md)에 있다.
- "Done"은 빠른 진행 파악을 위해 최근 마일스톤만 나열한다; 완전하고 권위 있는
  기록은 git 이력과 `decisions.md`다. 목록이 한없이 자라게 두지 말고 오래된
  항목을 잘라 낸다. 각 항목은 게이트 증거(테스트 수와 diff 커버리지 결과)를
  적는다.
- 여러 세션 / 워크트리에 걸쳐 작업하기: [`sessions.md`](sessions.md) 참고. `Now`
  항목은 `owner:`를 갖고 [`active/`](active)에 인계 노트가 있다; 시작하기 전에
  점유하고, 끝나면 반납한다.

## Now (in progress)

- **Repo-wide review and cleanup** - owner: main (local session, 2026-12-08).
  코드와 문서 전체를 검토해 의미 없는 주석, 장황한 주석, 중복을 정리한다.
  노트: [`active/review-cleanup.md`](active/review-cleanup.md).

## Done (recent milestones)

- **공개 저장소 + 첫 CI 실행** (2026-12-07) - `github.com/danielhongwoo/actree`
  (public)에 `main`과 `v0.1.0`을 푸시하고 MIT 라이선스를 추가했다. 첫 실행은
  Linux/Windows 작업 9개와 CodeQL이 실패했다 - `src/protocol.cpp`에 `<ostream>`
  포함이 빠져 있었고 macOS libc++에서만 간접 포함으로 통과하던 것(`50e6c31`로
  수정). 수정 뒤 CI 13개 작업(MSVC, ubuntu:20.04, ASan+UBSan, TSan 포함)과
  CodeQL이 모두 통과. CodeQL 경고 37건은 모두 닫았다: vendored yyjson의 품질
  경고 31건은 업로드 전 필터로, 프로젝트 코드의 6건은 검토 후 소스의 면제
  주석으로(`8146dc1`).
- **Protocol spec v1 + producer** (2026-11-03) - P2 웹 모니터의 첫 단계.
  `protocol.md`를 written으로: 틱 단위 배치 메시지(`hello`/`tree`/`tick`/
  `halt`/`end`), 라이브 스트림 = JSON Lines 로그, 전위 순회 노드 인덱스, 런
  수명과 예외 틱 규칙, 생산자 불변식과 소비자 위반 처리, 관찰 전용 요청 봉투
  (`resync`). 스펙 리뷰 6라운드(페르소나 6종, 14회)로 blocker 전부 해결.
  core.md 가산 변경: `index()`, `childCount()`/`child(i)`, `category()` 계약,
  `Tree::tickIndex()`, 틱 인덱스 규칙, 스레드 계약, `uid()` 격하. 구현: 코어
  확장 + `actree::protocol` 생산자(`Producer`, `JsonLinesWriter`) + 스펙의
  소비자 규칙을 구현한 테스트 내 로그 검증기 + `monitor_log` 예제. 테스트
  283개(신규 34개), 코드 리뷰 4회(blocker 3건 해결), clang-tidy 경고 0, 변경
  줄 커버리지는 면제 줄 6개(도달 불가 return, OOM 경로)만. 남긴 제약은
  design-backlog 10번(동기 로그 싱크, 로테이션/재개 없음). 모든 `.en.md`
  재번역 + 별도 리뷰.
- **CI 확장 + 패키징** (2026-10-27) - clang-tidy(경고 0), 커버리지 아티팩트와
  PR 변경 줄 게이트, ASan+UBSan, TSan, Release 빌드, clang-format(23 고정, 전체
  재포맷), 헤더 독립 컴파일, 문서 링크/한영 쌍 검사, Windows MSVC(경고는 아직
  비치명), CodeQL. `cmake --install`과 `find_package(actree)`/`actree::actree`
  지원, consumer 테스트가 두 방식 모두 검사.
- **문서 언어 정책: 한국어 기준** (2026-10-27) - `docs/`와 `docs-for-agent/`
  아래 모든 문서가 이제 기본 파일 이름의 한국어 문서이고 그 옆에 영어 번역
  `.en.md`가 있다. ASCII 검사, PostToolUse 훅, doc-check 스킬, CLAUDE.md,
  리뷰어 에이전트, 모든 상호 링크를 전환했고, 영어만 있던 문서 15개를 번역해
  리뷰했다. 옛 `ko/` 디렉터리와 `.ko.md` 파일은 없앴다.
- **Unit-test review** - 모든 테스트의 의도와 필요성이 분명한지 점검
  (`d83b473`: 공허한 테스트 4개 수정, 중복 13개 제거, 의도를 이름에 반영;
  `976a3aa`: 테스트가 없던 스펙 규칙을 커버 - ReactiveFallback, ForceFailure,
  KeepRunningUntilFailure는 테스트가 0개였음 - 248개 테스트, 그룹마다 뮤테이션
  검사). 테스트가 고정하고 있었지만 스펙이 정의한 적 없던 동작을 규범으로
  만들었다(`96d5b47`, +ko); 그 과정에서 실제 버그 하나가 드러났다 - Switch가
  종료 결과에서 자식을 리셋하지 않던 것(`8ae2bb7`, 이제 BT.CPP와 일치).
- **Core wrap-up** - CI(Linux gcc/clang, ubuntu:20.04, macOS), 소비자 CMake
  옵션, 할당 없는 Parallel(`5098e01`). v0.1.0 태그는 사용자가 코어가 완성됐다고
  판단한 2026-10-27에 만들었다(248개 테스트 통과).

- **Injectable clock + tick time** - core.md "Time" 스펙(`8e6297a`)과
  구현(`e6009ad`): Clock / ManualClock, 틱당 한 번 읽어 감소하지 않는 tick
  time으로 누적, tick time 기반의 Timeout/Delay, 엄격한 숫자 포트 변환,
  `examples/clock.cpp`, 문서(+ko).

- **Built-in node: TryCatch** - 오류 처리를 위한 Control 노드: 자식 `0..N-2`가
  try 본문(`Sequence`처럼 순서대로 실행)이고 마지막 자식이 catch다. try 자식이
  모두 성공하면 -> `Success`(catch 건너뜀); 첫 try `Failure`는 뒤의 try 자식들을
  건너뛰고, 같은 틱에 catch를 정리 작업으로 실행하며, catch 자체의 결과와 무관하게
  `Failure`를 반환한다. catch 확정은 종료 결과나 `halt()`에서 지워지는 실행 로컬
  래치다; 재진입은 try 본문에서 다시 시작하고, `N >= 2`는 빌드 시점에 강제한다.
  스펙(리뷰됨; blocker 1개 해결 - 같은 틱의 failure->catch 인계; `tree-format.md`
  JSON 형태 항목 추가), 구현, 테스트 14개(총 125개), diff 커버리지 클린(면제
  줄 없음), 그리고 새 `try_catch` 예제의 데모.
- **Built-in node: ParallelAll** - 어떤 자식도 조기에 중단하지 않고 모든 자식을
  완료까지 틱하는 Control 노드(`Parallel`의 예측 가능한 형제): 매 틱 아직
  완료되지 않은 모든 자식을 한 번씩 틱하고, 이미 충분히 실패했더라도 모두
  종료될 때까지 `Running`을 반환하며, 그 뒤 실패한 자식 수가 실패 임계값에
  도달하면 `Failure`, 아니면 `Success`를 반환한다. 포트 `failure_count`(기본
  1; 음수는 자식 수에 상대적; 없거나 정수가 아니면 기본값으로 읽음)는
  `[1, child count]`로 클램프된다; `success_count`는 없다. 스펙(리뷰됨; blocker
  2개 해결 - 포트 기본값과 임계값 클램프), 구현, 테스트 17개(총 111개), diff
  커버리지 클린(유일한 방어적 도달 불가 `Idle` 분기는 면제), 그리고
  async/parallel 예제의 데모.
- **Built-in node: RunOnce** - 자식을 완료까지 한 번 실행한 뒤 그 종료 결과를
  래치하고, 노드의 수명 동안 자식을 다시 틱하지 않고 그 결과를 리플레이하는
  decorator. 래치는 노드의 기록된 status이므로, 틱 전에 강제된 종료 결과도
  똑같이 래치된다; 완료된 `RunOnce`에 대한 `halt()`는 의도된 no-op이고(종료
  status가 halt를 넘어 살아남음), 진행 중의 halt는 Idle로 리셋하고 재진입 시
  다시 실행한다. 스펙(리뷰됨), 구현, 테스트 7개(총 94개), diff 커버리지 클린
  (추가된 include/src 줄 모두 커버), 그리고 decorators 예제의 데모.
- **Examples suite** - 단일 JSON 러너 예제를 `examples/` 아래의 독립적인 개념별
  앱(제어 흐름, async/Parallel, reactive, decorator, 시간, 블랙보드, 서브트리,
  프로그래밍 방식 빌드)으로 분리하여 모든 내장 노드 계열을 다룸; 공유 데모
  Leaf 노드는 `examples/demo_nodes.h`에. 이제 CLAUDE.md의 상시 규칙: 새로운 주요
  기능은 예제와 함께 출시한다.
- **Built-in node: Delay** - 자식을 미루는 decorator: 진입 시 `delay_msec`과
  시작 시각을 래치하고, 실시간 지연이 지날 때까지 자식을 틱하지 않고 `Running`을
  반환하며, 그 뒤에는 매 틱 자식을 틱하고(지연은 다시 적용되지 않음), 종료
  결과에서 Idle로 돌아가 다음 진입 시 다시 기다린다. 없거나/해석되지 않거나/
  정수가 아닌 포트는 기본값 0(대기 없음)으로 읽는다. 구현 + 테스트 9개(총
  87개); 코드 리뷰 루프(blocker 없음)(`6947fbf` 스펙).
- **Built-in node: WhileDoElse** - IfThenElse의 reactive 대응물: 조건을 매 틱
  재평가하고(래치하지 않음), 조건이 뒤집히면 선택 해제된 실행 중 분기를
  중단하며, 종료 결과(또는 else 없는 Failure)는 조건을 포함한 모든 자식을 Idle로
  리셋한다. 스펙, 구현, 테스트 12개(총 78개); 코드 리뷰 루프(blocker 없음)
  (`3ad801a` 스펙).
- **Built-in nodes: IfThenElse, Switch, SetBlackboard** - 스펙(리뷰됨)과 구현;
  ControlNode 자식 수 범위 훅; 테스트 65개(`72b12e2` 스펙).
- **yyjson JSON parser** - 손으로 짠 파서를 벤더링한 yyjson(MIT)으로 교체;
  의존성 정책을 `external-libraries.md`에 기록(`0ae384b`).
- **Coverage tooling + standard** - `scripts/coverage.sh`, 변경별
  `scripts/coverage_diff.sh`, 그리고 리뷰 체크리스트의 커버리지 노트
  (`1acef1a`, `08930a2`).
- **clang-tidy policy + automation** - `.clang-tidy`를 다듬어 경고 0의 깨끗한
  라이브러리 베이스라인 확보(비활성화/NOLINT는 코딩 가이드라인에 문서화),
  `tests/.clang-tidy` 오버라이드, 그리고 pre-commit 훅과 코드 루프에 연결된
  `scripts/lint.sh` / `lint_diff.sh`.
- **Tests split by topic** - `tests/test_*.cpp` + `test_helpers.h` (`adee55c`).
- **Subtree + blackboard scope** - 스펙(리뷰됨)과 구현; 테스트 38개
  (`ab2e3ff` 스펙, `3e52cb9` 구현).
- **Observation and instrumentation hooks** - 스펙과 구현(status 변경 옵저버 +
  틱 전 오버라이드 훅), 테스트 45개(`90d54b5` 스펙, `892f711` 구현).
- **Multi-agent review workflow** - `spec-reviewer`와 `code-reviewer`
  서브에이전트 및 공유 체크리스트(`233fbb8`, `4afc97b`).
- **BT.CPP v3/v4 comparison** - 참고 문서(`022b27a`).
- **Blackboard storage = bounded `std::variant` + mutex** (`8973957`).

## Next (queued, ready to start)

- **Built-in nodes: complete.** 대기 중이던 편의 노드는 모두 완료됐다
  (`RunOnce`, `ParallelAll`, `TryCatch`; `ManualSelector`는 비목표로 제외).
  더 이상 계획된 내장 노드는 없다 - 다음 방향들은 설계나 선행 조건이 필요하다
  (아래 `Later`와 `prd.md`의 로드맵 참고).

## Later (needs design or a prerequisite)

- [`design-backlog.md`](../docs/design-backlog.md) 참고: 대화형 디버거(1), 노드
  매니페스트 + 정적 분석기(2), 핫 리로드 상태 보존(3), 블랙보드 빌드 시점 슬롯
  해석 / 템플릿화된 `Blackboard<Types...>`(4), 순서도 / 제어 흐름 뷰(5).
- 로드맵 단계 P2(웹 모니터)와 P3(원격 편집 / 핫 리로드) -
  [`prd.md`](../docs/requirements/prd.md) 참고.

## Parking lot (decided-not-now / minor)

- Google 스타일 PascalCase 네이밍은 아직 적용하지 않았다(포매팅만, 네이밍은
  아님) - 대규모 이름 변경이라 미룸.

## Workflow

- 스펙 작성과 코드 모두 멀티 에이전트 루프를 쓴다(CLAUDE.md 참고): 작성자가
  초안 작성/구현 -> `spec-reviewer` 또는 `code-reviewer` 서브에이전트가 공유
  체크리스트에 대해 리뷰(블로킹 게이트) -> 사용자가 스펙을 승인하고, 그다음 최종
  diff를 승인 -> 커밋.
