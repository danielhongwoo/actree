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

- (진행 중인 작업 없음)

## Done (recent milestones)

- **저장소 전체 검토와 정리 + 확인된 버그 6건 수정** (2026-12-08) - 코드와 문서
  전체에서 의미 없는 주석, 장황한 주석, 중복을 정리했다(주석/문서 정리와 동작
  불변 리팩터링, `0c5e311`..`f35e536`). 이어서 검토에서 확인된 버그 6건을
  고쳤다(`c5783fb` 스펙, `bad4468` 구현, `5aaeaf6` 스크립트): 실수 포트 값의
  정밀도 손실, `unsigned` 변환의 음수/범위 밖 값 수용, 중복 JSON 키, 쓰이지 않는
  `SubTree` 빌더 등록, 무시되던 필드, clang-format을 못 찾고 건너뛰던
  `format_check.sh`. 사용자 결정으로 트리 문서는 엄격하게 검사한다(정의되지
  않은 필드, 자리가 틀린 필드, 타입이 틀린 필드, 중복 키는 모두 에러). 검토에서
  나온 파서의 깊이 제한 없는 재귀, 파싱 시점의 `SubTree` `id` 누락, NUL 뒤
  절단도 함께 고쳤다. 테스트 296개(신규 13개), 스펙 리뷰 2회와 코드 리뷰
  2회(blocker 전부 해결), clang-tidy 경고 0, 변경 줄 커버리지 통과. 남긴 것은
  core.md Open questions(숫자 변환의 표기 허용 범위, 0에 가까운 값, 숫자 로캘)와
  아래 Parking lot.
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
- 이보다 앞선 마일스톤(내장 노드, 시계, 서브트리, 계측 훅, 도구 정비 등)은 git
  이력과 `decisions.md`에 있다.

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
- 2026-12-08 검토에서 남긴 것(고치지 않음):
    - `readFile`은 열기만 검사한다. 디렉터리 경로를 주면
      `JSON parse error: input length is 0`으로 실패해 원인(파일을 읽을 수
      없음)을 알려 주지 않는다.
    - 확인하지 않은 사소한 의심: `blackboard.h` 클래스 주석의 "no hidden
      allocation" 표현, `protocol.cpp` `emitEndOnError`의 `run_active_ = false`
      중복, `convert.h`의 쓰지 않는 `<stdexcept>`,
      ReactiveSequence/ReactiveFallback의 도달 불가 `return Running`.
    - 동작 불변 리팩터링 후보: `control_nodes.h`의 Parallel/ParallelAll,
      Sequence 계열, ReactiveSequence/ReactiveFallback, ForceSuccess/
      ForceFailure의 중복(공개 클래스 구조가 바뀜); `blackboard.h`의
      setValue/get/contains, `convert.h`의 숫자 특수화, `factory.h`의
      registerSimpleAction/Condition; 스크립트마다 반복되는 llvm 도구 찾기와
      커버리지 빌드 단계.

## Workflow

- 스펙 작성과 코드 모두 멀티 에이전트 루프를 쓴다(CLAUDE.md 참고): 작성자가
  초안 작성/구현 -> `spec-reviewer` 또는 `code-reviewer` 서브에이전트가 공유
  체크리스트에 대해 리뷰(블로킹 게이트) -> 사용자가 스펙을 승인하고, 그다음 최종
  diff를 승인 -> 커밋.
