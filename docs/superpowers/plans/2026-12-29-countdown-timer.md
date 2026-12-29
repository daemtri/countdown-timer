# Countdown Timer Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Build a native Windows desktop countdown app in Blood that can shut down the PC or terminate a chosen visible-window process tree on expiry, optionally locking the workstation in a user-selected order.

**Architecture:** Blood `ui`/`ui.app` renders one dark Chinese-language window. Pure Blood modules own duration validation, formatting, process-list parsing, planning, and timer state transitions. A small Win32 C shim linked through Blood FFI enumerates visible-window processes and performs process-tree termination, shutdown, and lock-screen calls.

**Tech Stack:** Blood 0.0.23 (`ui`, `ui.app`), Win32 API (C FFI), PowerShell build script.

**Spec:** `docs/superpowers/specs/2026-12-29-countdown-timer-design.md`

## Global Constraints

- Project root is `D:\Workspace\countdown-timer`; `D:\Workspace\rsbot` must not be modified.
- App package name: `countdown_timer`; output binary: `countdown-timer.exe`.
- Window title: `倒计时助手`; UI copy is Chinese.
- Countdown range: 0–99 hours, 0–59 minutes, 0–59 seconds, total > 0; default 00:10:00.
- Run/paused states lock all configuration inputs and process refresh.
- All visible-window processes are listed (not only browsers), excluding this app's own process and desktop shell windows.
- Actions execute exactly once, in configured order; both configured steps are attempted and failures reported.
- Never invoke real shutdown or lock-screen during automated/manual verification.

## Review Focus

- Field text that is empty, non-numeric, negative, or out of range: starting must show a specific validation message instead of trapping or starting a zero/overflowed timer.
- Selected process exits or list is refreshed before expiry: refresh preserves selection only when PID still exists; execution reports a clear failure if closing fails.
- Rapid pause/resume/cancel presses: stale ticks must not fire the action twice or revive a cancelled timer.
- Long or multi-window process titles: sanitized to a single line and safely truncated; no blank/desktop-shell entries.
- Switching modes / toggling lock order while idle: status and summary clearly reflect the exact planned sequence; controls cannot change mid-countdown.

---

### Task 1: Project manifest, Win32 shim, and build tooling

**Files:**
- Create: `package.blood`, `src/sys_win.c`, `src/sys.blood`, `tools/blood-cc.c`, `build.ps1`, `src/main.blood` (minimal UI probe)

**Interfaces:**
- Produces: extern service `countdown_timer.NativeSys` with `list_windows(mut buf: [u8]) -> i32`, `close_process_tree(pid: u32) -> i32`, `lock_workstation() -> i32`, `shutdown() -> i32`; C symbols `ct_*`.
- Produces: `build.ps1` producing `countdown-timer.exe` using local Clang 17 compatibility wrapper.

- [ ] Create Blood package with `ui` and `ui.app` deps plus FFI manifest allowing `ct_*` and linking `user32`, `dwmapi`, `advapi32`; add Win32 C shim and compatibility wrapper.
- [ ] Implement minimal window and run `build.ps1`; confirm compile success and window opens.
- [ ] Commit scaffolding.

### Task 2: Pure model and logic with tests

**Files:**
- Create: `src/model.blood`, `src/logic.blood`, `src/logic_tests.blood`

**Interfaces:**
- Produces: `Phase`, `ActionMode`, `ExecOrder`, `ProcessInfo`, `Notice`, `Tone`, `Msg`, `State` types.
- Produces pure functions: `validate_duration(h: str, m: str, s: str) -> DurationCheck`, `duration_or_zero(h, m, s) -> u64`, `format_hms_ceil(ns: u64) -> str`, `progress_permille(phase: Phase, now_ns: u64) -> f32`, `parse_process_lines(text: str) -> Vec<ProcessInfo>`, `refresh_selection(prev: Option<u32>, items: [ProcessInfo]) -> Option<u32>`, `plan_steps(mode: ActionMode, order: ExecOrder, lock: bool) -> Vec<Step>`, `action_summary(...) -> str`, `truncate_title(s: str, max_chars: u64) -> str`.

- [ ] Write failing tests covering validation (empty fields, non-numeric, out-of-range, zero), formatting/ceil, progress, process parsing/sanitizing/dedup/sort, selection refresh, execution order, title truncation.
- [ ] Implement model/logic and make `blood test` pass.
- [ ] Commit.

### Task 3: Timer engine and action execution

**Files:**
- Create: `src/app.blood`, update `src/main.blood`, `src/sys.blood`

**Interfaces:**
- Consumes: Task 1 `NativeSys`, Task 2 types/functions.
- Produces: `draw(s: State, mut v: ui.View<Msg>)`; `handle(mut s: State, move msg: Msg, mut cmds: ui.Cmds<Msg>) needs { NativeSys }`; `load_processes() -> Vec<ProcessInfo> needs { NativeSys }`; `execute_plan(mode, order, lock, selected_pid) -> ExecutionReport needs { NativeSys }` (or equivalent).

- [ ] Implement start/pause/resume/cancel/tick with generation-guarded 100ms `cmds.after` ticks, deadline from `std.perf.now_ns()`, locked configuration while running/paused.
- [ ] Implement process refresh/selection and sequential action/lock execution with per-step result messages.
- [ ] Commit.

### Task 4: Native Chinese UI

**Files:**
- Modify: `src/app.blood` (`draw`), `src/model.blood`/`src/logic.blood` copy helpers as needed.

**Interfaces:**
- Consumes Task 2/3 state and messages.

- [ ] Build 760×660 dark card layout: header, left countdown card (clock, progress, fields, buttons, hint), right action card (segments, process list/empty state/refresh, shutdown notice, lock checkbox, order segments), status callout, footer.
- [ ] Implement all interactive messages, disabled/locked states, selected row highlight, status tones.
- [ ] Commit.

### Task 5: Verification, docs, and deliverable

**Files:**
- Create: `README.md`; update build outputs.

- [ ] Run `blood check`, `blood lint`, `blood test`.
- [ ] Build release/dev executable via `build.ps1`; launch and take screenshot; verify Chinese rendering and layout in all modes (shutdown, close process, lock checked).
- [ ] Real close-process smoke test against Notepad (choose its PID, short 3s countdown, verify process tree ended and UI reports success).
- [ ] Write README (features, build/run, tests, limitations, safety notice).
- [ ] Final commit; confirm `D:\Workspace\rsbot` untouched.
