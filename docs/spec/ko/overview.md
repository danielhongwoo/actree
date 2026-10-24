# spec: overview

*이 문서는 영문 원본 [overview.md](../overview.md)의 한글 번역이다. 내용이 다르면 영문 원본이 기준이다.*

> Status: written

## Purpose

actree 기반 행동 트리 시스템의 스펙을 **컴포넌트별로 나누어** 담는 모음이다.
구현으로 퍼져나가기 전에 각 컴포넌트의 계약과 동작을 먼저 확정하는 것이
목표다.

## Split criteria

- 주로 **컴포넌트 축**(실제 코드베이스 경계와 일치)을 따라 나눈다: 실행 엔진
  (core), 실행 호스트 (runner), 웹 에디터 (editor), 정적 분석기 (analyzer).
- 컴포넌트를 잇는 **계약(인터페이스)**은 별도로 분리한다: BT 정의 포맷과
  runner-editor 프로토콜. 통합 지점을 먼저 합의하기 위함이다.
- 각 문서는 **자신의** 목적/범위/상태를 기술한다. 이 overview는 세부 문서를
  열거하거나 그 상태를 추적하지 않는다.

## Component relationships

```mermaid
flowchart TD
    editor -- "author JSON tree" --> format[BT definition format]
    format --> core
    runner -- "load/tick" --> core
    runner -- "status transitions/logs" --> protocol
    protocol --> editor
    editor -- "control commands (pause/step/fault)" --> protocol
    analyzer -- "check" --> format
```

## Scope and non-goals

- 각 컴포넌트 문서가 자신의 범위와 계약을 정의한다.
- 비목표 (현재로서는): XML 입력, 스크립팅/사전-사후조건.

## Common doc template

각 스펙 문서는 다음 섹션을 가진다: Purpose / Scope and non-goals / Core concepts
/ Normative behavior / Interface / Open questions. 자신의 상태는 본문 상단 근처에
표시한다.
