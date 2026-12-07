# Repo-wide review and cleanup

owner: main (local session, started 2026-12-08)
status: review (사용자 검토 대기)

## Resume point

정리와 동작 불변 리팩터링은 끝났고 모두 로컬 커밋이다(푸시하지 않음). 다음
행동은 사용자의 검토다: 커밋을 확인해 푸시할지 정하고, 아래 "Findings (not
fixed)" 가운데 무엇을 태스크로 올릴지 정한다. 그 뒤 이 노트를 지우고 `tasks.md`의
`Now` 항목을 Done으로 옮긴다.

## Decisions / context

사용자가 정한 원칙(2026-12-08):

- 범위: 코드(include/, src/, tests/, examples/, scripts/, CI) + 문서 전체
  (docs/, docs-for-agent/, 스펙 포함).
- 대상: 의미 없는 주석, 너무 장황한 주석, 중복.
- 수정 권한: 주석/문서 정리와 동작이 바뀌지 않는 리팩터링까지. 버그와 설계
  문제는 고치지 않고 목록으로 보고한다.
- 커밋: 논리 단위로 로컬 커밋만 한다. 푸시하지 않는다(사용자가 검토 후 결정).
- 스펙은 규범 내용을 바꾸지 않는다. 한국어 문서를 고치면 `.en.md`도 같이 고친다.

진행 방식: 영역별 정리 에이전트(주석/문서만 수정) -> 코드 토큰이 바뀌지 않았는지
기계 검사 -> 영역별 독립 검토(정보 손실, 한영 불일치) -> 지적 사항 반영 ->
빌드/테스트/문서 검사 -> 로컬 커밋.

## Result

로컬 커밋(`origin/main` = `8146dc1` 위):

- `0c5e311` 헤더와 소스의 주석 정리(주석만 변경)
- `22bf930` 테스트의 주석 정리(주석만 변경)
- `3bf9995` 예제와 스크립트의 주석 정리
- `22998d9` 스펙의 비규범 중복 문단 제거(규범 문장은 그대로, 한영 동시)
- `4b67aa1` README, 안내 문서, 튜토리얼의 반복 제거(한영 동시)
- `fd54426` 리팩터링: factory의 내장 노드 등록을 `registerNodeType<T>()`로,
  parse/create 함수의 반복을 헬퍼 둘로, protocol의 `changes` 배열 쓰기를 헬퍼
  하나로(동작 변화 없음)

검증: 테스트 283개 통과, 예제 16개 실행, 헤더 13개 독립 컴파일, clang-format,
clang-tidy 경고 0, 변경 줄 커버리지 통과, 문서 ASCII/링크/한영 쌍 검사 통과.

## Findings (not fixed)

확인된 버그(작은 프로그램으로 재현함):

- `src/factory.cpp` `jsonScalarToString`: 실수 포트 값을 `std::to_string(double)`
  으로 문자열화해 소수 6자리에서 잘린다(`1e-7` -> `"0.000000"`,
  `123456789.123456789` -> `"123456789.123457"`).
- `include/actree/convert.h` `convertFromString<unsigned>`: `"-1"`이
  `4294967295`가 되고(`std::stoul`이 음수 부호를 받아들임), `"4294967296"`이
  `0`이 된다(`static_cast<unsigned>` 절단). `unsigned long`도 `"-1"`을 받아들인다.
- 한 문서 안의 중복 JSON 키(포트 키, `trees`의 트리 이름)는 조용히 마지막 값이
  이긴다. 문서 사이의 중복 트리 이름은 에러인 것과 어긋난다.

의심 사항(확인 필요):

- `registerBuilder("SubTree", ...)`가 받아들여지지만 빌드 때 내장 처리에 가려진다.
- SubTree 노드의 `ports`, SubTree가 아닌 노드의 `id`/`remap`이 조용히 무시된다.
- `readFile`은 열기만 검사한다: 읽기 오류가 부분 텍스트의 성공으로 돌아간다.
- `scripts/format_check.sh`는 `/opt/homebrew/opt/llvm/bin`을 찾지 않아 이 Mac에서
  PATH 없이 실행하면 조용히 건너뛴다(`lint.sh`는 찾는다).
- `tests/test_leaf_nodes.cpp`의 100 ms / 200 ms 벽시계 한도는 ASan/TSan에서
  흔들릴 수 있다.
- `blackboard.h` 클래스 주석의 "no hidden allocation"은 `std::string` 값과 복사
  반환 때문에 오해를 살 수 있다.
- 사소한 것: `protocol.cpp` `emitEndOnError`의 `run_active_ = false` 중복,
  `convert.h`의 쓰지 않는 `<stdexcept>`, ReactiveSequence/ReactiveFallback의
  도달 불가 `return Running`.

문서의 빈틈과 불일치:

- `docs/features.md`에 IfThenElse, WhileDoElse, Switch, SetBlackboard와 SubTree
  절이 없다.
- `docs/cpp-coding-guidelines.md`의 "3.7" 제목만 수준 3이다(3.1-3.6은 수준 4).
- `docs/spec/tree-format.md`(한국어)에는 규범 키워드 표기가 0개인데 영어판에는
  4개다. protocol "Encoding"은 한국어가 (MUST) 하나, 영어가 둘이다.
- `docs/spec/analyzer.md`의 "서브트리 지원이 먼저 필요" 문장과
  `analyze(NodeDef ...)` 시그니처가 낡았다.
- 계층 규칙: core.md가 코딩 가이드라인을 링크하고, runner.md가 `.so`,
  uWebSockets를 말하며, design-backlog 7/9/10과 decisions.md가 구현 항목을
  이름으로 든다.
- 이미 결론이 난 항목이 Open questions에 남아 있다(tree-format의 `lib::Grasp`,
  core의 스크립팅/SKIPPED). XML import는 tree-format의 Open questions에 있지만
  다른 문서에서는 비목표다.
- 튜토리얼 05에 "`work()`는 `tickTime()`을 부르면 안 된다"가 빠져 있다.

남긴 중복(동작 불변 리팩터링 후보, 손대지 않음):

- `control_nodes.h`: ParallelNode와 ParallelAllNode의 `addChild`/`halt`/
  `checkCompletedSize`/`clearCompleted`; Sequence 계열의 `current_` + `halt()`;
  ReactiveSequence/ReactiveFallback의 "하나만 빼고 중단" 루프; ForceSuccess와
  ForceFailure. 공개 클래스의 구조를 바꾸게 되어 미뤘다.
- `blackboard.h`의 setValue/get/contains(잠금 + 리맵 해석), `convert.h`의 숫자
  특수화 여섯 개, `factory.h`의 registerSimpleAction/Condition.
- 테스트: 기록용 옵저버 셋, PreTickHook 픽스처 여섯, 상수 결과 Leaf 등록, 빌드
  상용구, TimeoutRig와 DelayRig, Parallel/ParallelAll 등 쌍둥이 테스트. 파일별로
  독립된 작은 픽스처라 그대로 두는 편을 권한다.
- 예제: TrueForTicks와 FalseForTicks, ApproachObject와 RunFor, JSON 빌드 상용구.
- 스크립트: llvm 도구 찾기와 커버리지 빌드 단계가 스크립트마다 반복된다.

## Next steps

1. 사용자: 로컬 커밋 검토, 푸시 여부 결정.
2. 사용자: 위 발견 사항 가운데 고칠 것을 골라 `tasks.md`의 Next로 올린다.
3. 반납: Done 항목 추가, `Now` 항목과 이 노트 삭제.
