# Research: `RattleThreads`, `RattleFunction.Processor`, and MIR Memory Semantics vs. AArch64 `UMPromising`

- **Ticket**: [zeroae/rattle#4](https://github.com/zeroae/rattle/issues/4)
- **Parent Map**: [zeroae/rattle#1](https://github.com/zeroae/rattle/issues/1)
- **Feeds into**:
  - [#9](https://github.com/zeroae/rattle/issues/9) (Decide Armv8-MCA concurrency refinement architecture bridging MIR views to `AArch64User` `UMPromising`)
  - [#10](https://github.com/zeroae/rattle/issues/10) (Decide backend module layout and code-sharing seam between x86-64 and AArch64)
  - [#11](https://github.com/zeroae/rattle/issues/11) (Decide trusted AArch64 theorem specification: `IsCompiledFrom`, `MeetsClaim`, `IsHost`, `Subset`)
- **Context ADRs**: [ADR-0001-001](../adr/0001-001-baseline-first-multi-target-aarch64.md), [ADR-0001-002](../adr/0001-002-native-baseline-self-hosting-and-recheck.md)
- **Primary Sources Audited**:
  - `zeroae/rattle` (`main` / `wayfinder/1`): `rattle/logic/semantics/`, `rattle/compiler/backend/refinement/{function,threads,x86,linux}/`, `rattle/compiler/backend/codegen/baseline/src/intrinsic.rt`, `rattle/compiler/mir/src/operator.rt`
  - `@zeroae/antt-aarch64@0.1.0` (`zeroae/antt-aarch64` tag `v0.1.0`): `aarch64/AArch64/` and `aarch64-user/AArch64User/`
- **Status**: Complete

---

## Executive Summary

1. **Rattle MIR has NO `Relaxed` atomic ordering — only `acquire_release`, `seq_cst`, and `fence` (`seq_cst`), and plain data races are UB.** Every MIR atomic load acquires, every MIR atomic store releases, and `IsSafe` forbids all unsynchronized plain/plain and plain/atomic conflicts (`RattleLanguage.Syntax.Ordering`, `RattleMachine.History.record_access`, `RattleMachine.World.perform_atomic`). On ARMv8.2-A + `FEAT_LSE` (which `@zeroae/antt-aarch64@0.1.0` guarantees in baseline `ValidHostExists`), `LDAR`, `STLR`, `CASAL`/`SWPAL`/`LD*AL` (with **non-`XZR` destination `Rt`**, because `Rt = XZR` suppresses Acquire in `execAtomicMem`), and `DMB ISH` each map 1-to-1 to a single MIR atomic/fence step and give **RCsc** (sequentially consistent ordering among all `LDAR`/`STLR`/`*AL` accesses, strictly stronger than MIR `acquire_release` and matching MIR `seq_cst` on atomic-only interactions).
2. **`RattleFunction` (`Processor`, `Function`, `Cache`, `Simulation`) is 95% reusable for AArch64 with two targeted generalizations.** Single-function baseline proofs run MIR and CPU state side-by-side over flat sequential memory (`Cpu.bytes : ℕ → ℕ`) and never see store buffers, views, or promises. Only two x86-isms need generalizing in `RattleFunction`: (a) `IsAtomic.is_fence` (`Operations.antt:151-152`) requires a dummy private stack byte `updates (range address 1)` for x86's `LOCK ADD [stack], 0`, whereas AArch64 `DMB ISH` touches no memory and needs a memory-less `Access.fences` constructor; (b) `Agreement.antt`, `Operations.antt`, and `Proofs/{Blocks,Moves}.antt` hardcode `x86_64`, `little_endian`, `4096`, and `2^47`.
3. **`RattleThreads` CANNOT be reused as-is for AArch64: its entire ~60-file concurrency proof is structurally x86-TSO store-buffer-based.** `RattleThreads` models memory as `Buffered { ram; buffers : ThreadId → List Store }`, requires `buffers id ≡ []` (`CanAct.is_drained`) on locked updates and kernel barriers, uses forward prophecy `Foresight.Tags` (`due`) on future `ProcessStep.flushes` landings (`Endless/Dues.antt`), and maps `X86User`'s `Closed-Fair.drains` (buffer draining) into MIR's `IsFair.to_writes`. `@zeroae/antt-aarch64@0.1.0` instead uses pure mixed-size **`UMPromising`** (`initial`, 1-indexed append-only `log : List (Msg ℕ)`, per-agent 13-field `ThreadView`, per-register `RegViews`, and certified `Step.promise`).
4. **A promise-free intermediate machine CANNOT preserve soundness for full `AArch64User` runs by merely omitting `Step.promise`, AND even promise-free `UMPromising` breaks lockstep simulation.** `Step.promise` is unconditionally enabled in `AArch64User.Machine.Step` (no `Profile` switch disables it) and can fire even on data-race-free `LDAR`/`STLR` programs, allowing thread `T2` to observe `T1`'s promised write and emit a syscall *before* `T1`'s PC executes the store. Moreover, *even without promises*, `UMPromising` allows a thread `T2` with stale `ThreadView` to execute `LDAR x` at `tread = 0` *after* `T1` already appended `STLR x = 1` at `t = 1`. Soundness therefore requires either a **trace-reordering / promise-elimination reduction** (using `SeqCertify` for finite states and `Closed-Fair.drains` for infinite runs) or a **native `UMPromising` middle machine** with certificate/prophecy run-ahead.
5. **Two concrete soundness blockers exist in `@zeroae/antt-aarch64@0.1.0` that MUST be addressed before `IsCompiledFrom` is provable for AArch64 (requiring either upstream `@zeroae/antt-aarch64` releases or explicit theorem-statement decisions in `#9`/`#11`):**
   - **Blocker A (Fairness / Write-Visibility Liveness)**: `AArch64User.Machine.Properties.Closed-Fair` only requires `prom ≡ []` infinitely often (`drains`), NOT that reads eventually observe fulfilled writes in `m.log`. A spin-loop `while LDAR(flag) == 0 {}` has a valid `Closed-Fair` infinite run in `AArch64User@0.1.0` that picks `tread = 0` forever even after `flag = 1` is committed to `m.log`, whereas every MIR `IsFair` run terminates (`Fairness.IsFair.to_writes`). Thus `RunsAs.is_allowed` is mathematically false against `Closed-Fair` as currently defined in `0.1.0`. [`BlockerA.antt`](0001-014-counterexamples/src/BlockerA.antt) has such a run, checked in AnTT.
   - **Blocker B (`Locking.never` Syscalls vs. MIR `seq_cst` Trace Ordering)**: In `AArch64User@0.1.0`, `lockless` syscalls (`Locking.never`: `getpid`, `gettid`, `clock_gettime`, `getrandom`, `getcwd`, `prlimit64`, etc.) skip `KernelReq.drain` (`External/Marshal.antt:720` `Locking-drains`, `733-738` `Signature-ask`), and neither `UserStep.svc` (`Step.antt:361-368`) nor `KernelAnswer.{send,receive}` (`Step.antt:872-888`) calls `drainMem`. Consequently, `T1: STLR x = 1; write("A")` || `T2: getpid(); LDAR x` can emit trace `[write("A"), getpid]` and then let `T2`'s `LDAR x` read `tread = 0` (`x = 0`) — an execution **forbidden by MIR** (`skips_nothing_fenced` forces `x = 1` once `T1`'s `seq_cst` store precedes `write("A") < getpid < T2`'s `seq_cst` load). No user-space barrier (`DMB ISH` / `DSB ISH` / `ISB`) on `T2` can prevent this in `UMPromising`. [`BlockerB.antt`](0001-014-counterexamples/src/BlockerB.antt) reaches that state, checked in AnTT. Arm allows this outcome, so it is no bug in `0.1.0`. `0.2.0` rules it out by a stated assumption ([0001-018](0001-018-system-calls-order-memory-assumption.md)).
   - **Bonus upstream gap**: `AArch64.Proofs.Certify.CertifiedEquiv` is proved parametrically in `ViewRespecting isa`, but full `ViewRespecting aarch64Isa` is still open upstream (`antt-aarch64#153`, documented in `AArch64/Theory/Theorems.antt:60-66`).

---

## 1. MIR Memory and Concurrency Semantics (`rattle/logic/semantics/`)

### 1.1 Operations, Orderings, and `Target` Hooks

| Concept | Exact Definition & Primary Source | Notes for AArch64 |
|---|---|---|
| Atomic orderings | `pub data Ordering : Type 0 where acquire_release seq_cst : Ordering` (`rattle/logic/semantics/language/src/Syntax.antt:143-144`; Rust/Rattle mirror `rattle/compiler/mir/src/operator.rt:101-104`) | **No `Relaxed`, no separate `Acquire`-only or `Release`-only.** Every atomic read acquires and every atomic write releases (`Operations.antt:20`). |
| Atomic ops | `AtomicOp`: `atomic_load`, `atomic_store new`, `swap new`, `compare_exchange expected new`, `update change`, `update_if expected change` (`rattle/logic/semantics/denotation/src/Operations.antt:21-28`) | `update_if` preserves pointer provenance on CAS loops (`Denotation.antt:60-67`). |
| Fences | `Request.fence` (`Operations.antt:40`), `Intrinsic.fence` (`Syntax.antt:161`) | Always `seq_cst` (`after_fence`). No acquire-only or release-only fence. |
| `fetch` lowering | `run_fetch` (`rattle/logic/semantics/denotation/src/Denotation.antt:70-85`): `add` and `sub` are always single-step `AtomicOp.update`; all other `BinaryOp`s (`bit_and`, `bit_or`, `bit_xor`, `bit_nand`, `min`, `max`) are single-step iff `target.has_fetch how size ≡ true`, else lowered via `by_tries` (`atomic_load` + `update_if` CAS retry loop). | `x86_64` sets `has_fetch = λ _ _. false` (`Target.antt:45-58`). Baseline AArch64 (`FEAT_LSE`) has single instructions for `add`, `sub` (via `NEG`+`LDADDAL`), `bit_or` (`LDSETAL`), `bit_xor` (`LDEORAL`), `min`/`max` (`LDSMINAL`/`LDUMINAL`/`LDSMAXAL`/`LDUMAXAL`), `bit_and` (via `MVN`+`LDCLRAL`), but NOT `bit_nand`. AArch64 `Target` can set `has_fetch = λ _ _. false` (minimal proof surface, reusing CAS loops) or enable direct LSE ops where supported. |
| Futex ops | `Request.wait pointer expected has_timeout`, `Request.wake address count` (`Operations.antt:41-44`, `World.antt:255-275`) | `wait` checks `skips_nothing_fenced`, reads 4-byte aligned word at `age` under `join (views me) (woken addr)`, acquires nothing (`record_access` without `learn`). `wake` merges `views me` into `woken addr`. |
| Thread spawn | `StepBy.spawns` (`rattle/logic/semantics/machine/src/Machine.antt:138-145`) | Child inherits parent view: `learn (length threads) (world.history.views me) world.history`. |
| System calls | `start_call` / `await_reply` (`World.antt:195-210, 276-282`) | Comment (`World.antt:195-196`): *"A system call makes plain accesses as the calling thread, and synchronizes with nothing."* Appends `requested me it` and `replied me it` directly to `world.trace` in MIR step order. |

### 1.2 View-Based `History`, Data Races, and `seq_cst`

In `rattle/logic/semantics/machine/src/History.antt`:
- `AccessId = ℕ`, `View = AccessId → Bool` (`History.antt:19-23`).
- `History` (`History.antt:62-69`) records:
  - `accesses : List Access` (each access receives `length accesses`),
  - `views : ThreadId → View` (the accesses that happen-before thread `id`'s next access),
  - `messages : Location → List Message` (per-location atomic write list, **latest first**; each `Message` stores `access`, `bytes`, `view`, `is_update : Bool`),
  - `fenced : View` (global view published by `fence` and `seq_cst` writes),
  - `woken : (address : ℕ) → View` (per-address futex wake view).
- **Data-race UB (`History.antt:51-54, 113-122`)**: `conflict a b` holds whenever `collide a.location b.location && (a.writes || b.writes)` unless `a.is_atomic && b.is_atomic && same_location a.location b.location`. `record_access` executes `require (sees_conflicts (history.views me) new 0 history.accesses)`, yielding `undefined` (UB → `halted faulted`) on any unsynchronized conflict. Any plain write also clears `messages` for all colliding locations.
- **Acquire/Release (`World.antt:134-161`, `History.antt:133-145`)**:
  - `perform_atomic` picks `age : ℕ` via `message_at_age (views me) age messages` (may pass over newer messages whose `access` is not in `views me`).
  - If `reads o`, thread `me` acquires `found.view` (`learn me found.view`).
  - If `written ... = some bytes`, `insert_message` inserts the new `Message` directly after `age` (forbidding insertion directly before any `is_update = true` message, preserving RMW atomicity), with `new.view = history.views me` and `new.is_update = reads o`. `world.memory` always stores the `age = 0` (latest) bytes.
- **`seq_cst` and `fence` (`World.antt:163-172, 245-254`, `History.antt:78-85`)**:
  - `atomic seq_cst` assumes `skips_nothing_fenced world pointer size age` (no passed-over message may be in `history.fenced`), calls `before_seq_cst` (`learn me history.fenced` iff `reads o`), runs `perform_atomic`, then calls `after_seq_cst` (`publish (views me)` to `history.fenced` **iff** `is_some (written ...)` — notably, a **failing** `compare_exchange` does NOT publish to `fenced`, and a `seq_cst` load does NOT publish to `fenced`!).
  - `fence` runs `after_fence me history`: both `learn me history.fenced` and `fenced := join (views me) history.fenced`.
- **Litmus behavior verified in `rattle/logic/semantics/machine/tests/src/Litmus.antt:105-201`**:
  - `acquire_release` allows Store Buffering (`store_buffering`, `buffering_by_updates`), `2+2W` (`both_first_writes_win`), and `IRIW` (`readers_disagree`); `seq_cst` forbids all four.
  - Mixed `acquire_release` + `seq_cst` allows `mixing_is_weaker` (weaker than C++20 SC).
  - Futex handshake (`only_seq_cst_always_wakes`): only `seq_cst` prevents lost wakes.
  - **No out-of-thin-air / Load Buffering**: MIR executes one thread's next operation in program order with no speculation or promises, so `LB` is impossible even under `acquire_release`.

### 1.3 Fairness (`rattle/logic/semantics/machine/src/Fairness.antt:73-84`)

```
pub record IsFair : Type 0 where
  pub to_threads : (id : ThreadId) (now : ℕ) → (later : ℕ) × now ≤ later × HasTurn id later
  pub to_writes : (now : ℕ)
      → (settled : ℕ) × ((time : ℕ)
          → settled ≤ time
          → all (λ (write : Message). leb (access_count (run.state now)) write.access)
              (missed_writes (run.step time)) ≡ true)
```

`IsFair.to_writes` is **essential for liveness/termination of spin-loops** (e.g., Rattle's allocator, locks, and `by_tries` retry loops): from some `settled` step onward, no atomic read or `wait` may pass over any write created before `now`.

---

## 2. Single-Function Refinement (`RattleFunction`) and x86-64 Codegen

### 2.1 `RattleFunction.Processor`, `Function`, `Cache`, and `Simulation`

`rattle/compiler/backend/refinement/function/` isolates single-function codegen verification from concurrency (`function/README.md:5-11`):
- **`Processor` (`Processor.antt:56-97`)**: abstracts `Registers`, `program_counter`, `MayRun : Image → Rights → Cpu Registers → Type 0`, `Step : Image → Rights → Cpu Registers → Cpu Registers → Type 0`, `Tables`, `cache : Program → Image → Cache Tables`, `Passes`, `Returns`, `frame_top`, `is_lent`. Crucially, `Cpu Registers` has flat byte memory `bytes : ℕ → ℕ` — no store buffers, logs, or views.
- **`Access` & `Rights` (`Processor.antt:56-64`)**:
  ```
  pub data Access : Type 0 where
    reads writes : Range → Access
    updates : Range → Access  -- a locked read and write, which is also a full fence

  pub data Rights : Type 0 where
    plain : (readable writable : (address : ℕ) → Bool) → Rights
    atomic : Access → Rights  -- exactly this access
  ```
- **Single-instruction atomic contract (`Simulation.antt:239-253`, `Operations.antt:134-152`)**:
  - `by_atomic` synchronizes (`Synchronizes`), runs MIR's `perform_atomic` on flat memory, executes **one** `processor.Step` under `atomic access`, and synchronizes again.
  - `atomic_access` (`Operations.antt:135-138`): `atomic_load` → `reads`; `acquire_release` `atomic_store` (with `is_locked = false`) → `writes`; all other atomics (`seq_cst` store, `swap`, `compare_exchange`, `update`, `update_if`) → `updates`.
  - **x86-specific `is_fence` (`Operations.antt:151-152`)**:
    ```
    is_fence : {address : ℕ} {next : Unit {0} → Computation} {callers : List Caller}
        → is_private setting memory address ≡ true
        → IsAtomic memory (at_builtin (on_world fence) next callers) (updates (range address 1))
    ```
    This bakes in x86's trick of lowering `fence` to `lock add byte ptr [rsp+offset], 0` on a private stack byte (`intrinsic.rt:232-235`). On AArch64, `DMB ISH` touches **zero memory bytes**, so `Access` must gain a memory-less constructor (e.g., `fences : Access`) or `is_fence` must be parameterized/extended.
  - **Hardcoded `x86_64` sites in `RattleFunction`**:
    - `Agreement.antt:11,97`: `x86_64.page_size` and `address + x86_64.page_size < 2 ^ 47` (AArch64 Linux has `TASK_SIZE = 2^48` with a 48-bit VA, and loads position-independent programs above `2^47`, so `< 2^47` can't stay. [ADR-0001-006](../adr/0001-006-backend-module-layout-and-sharing-seam.md) makes it a function of `Target.arch`).
    - `Operations.antt:25,108-109,207-213`: `perform_local` passes `x86_64` to `perform_memory`; `perform_atomic` passes `little_endian`.
    - `Proofs/Blocks.antt:10,252-259` and `Proofs/Moves.antt:24,211`: hardcode `x86_64`.
- **Witness-table cache (`Cache.antt:1-42`, `Simulation.antt:45-53, 195-210`)**: `by_cache` allows `reads` or `updates` on 8-byte aligned words of `image.cache_words` / `image.table_space` (outside MIR memory). On AArch64, `LDAR` (`reads`) and `CASAL`/`SWPAL` (`updates`) satisfy `is_cache_word` directly.

### 2.2 What MIR Atomics Compile to on x86-64 vs. AArch64 (ARMv8.2-A + `FEAT_LSE`)

In `rattle/compiler/backend/codegen/baseline/src/intrinsic.rt:213-236, 304-354`:

| MIR Intrinsic | x86-64 Baseline (`intrinsic.rt`) | `RattleFunction.Access` (x86) | Natural ARMv8.2-A + `FEAT_LSE` Lowering | AArch64 `UMPromising` Effect (`AArch64.Machine.Memory`) |
|---|---|---|---|---|
| `AtomicLoad(AcqRel \| SeqCst, ty)` | `MOV` (`Load`) | `reads word` | `LDAR{B,H,}` | `stepLoad ... acquire false`: `vpre ≥ max(av, vdmb, visb, vacq, vrel)`; `vacq := max(vacq, vpost)` |
| `AtomicStore(AcqRel, ty)` | `MOV` (`Store`) | `writes word` | `STLR{B,H,}` | `stepStore ... release`: `vpre ≥ max(dv, vcap', vdmb, vdmbst, visb, vacq, vrd, vwr)`; `vrel := max(vrel, twrite)` |
| `AtomicStore(SeqCst, ty)` | `XCHG` (`LockedOp::Swap`) | `updates word` | `STLR{B,H,}` *(or `SWPAL` into non-`XZR` scratch reg)* | `STLR` already orders with all `LDAR`/`*AL` (RCsc); see §5.2 for `Locking.never` syscall interaction |
| `Swap(AcqRel \| SeqCst, ty)` | `XCHG` (`LockedOp::Swap`) | `updates word` | `SWPAL{B,H,}` (**`Rt ≠ XZR`**) | `stepRmwUpdate ... acqRel false`: `exclusive`, `vacq := max(vacqMid, twrite)`, `vrel := max(vrel, twrite)` |
| `CompareExchange(AcqRel \| SeqCst, ty)` | `LOCK CMPXCHG` | `updates word` | `CASAL{B,H,}` | Succeeding: `stepRmwUpdate ... acqRel`; failing: `stepRmwReadOnly ... acqRel` (exact match to MIR!) |
| `Fetch(Add, _, ty)` | `LOCK XADD` | `updates word` | `LDADDAL{B,H,}` (**`Rt ≠ XZR`**) | `stepRmwUpdate ... acqRel true` (`readDataDep = true`) |
| `Fetch(Sub, _, ty)` | `IMUL -1; LOCK XADD` | `updates word` | `NEG; LDADDAL{B,H,}` (**`Rt ≠ XZR`**) | Same as `Add` |
| `Fetch(And\|Or\|Xor\|Nand\|Min\|Max, _, ty)` | `retry_loop` (`Load` + `LOCK CMPXCHG`) | `reads` + `updates` | `CASAL` retry loop *(or `LDSETAL`/`LDEORAL`/`LDCLRAL`/`LD{S,U}{MIN,MAX}AL` if `has_fetch` enabled)* | Same as `CASAL` (or direct `stepRmwUpdate ... acqRel true`) |
| `Fence` | `MOV Rax, 0; LOCK ADD byte [TABLES], Rax` | `updates (range addr 1)` | `DMB ISH` | `stepBarrier (dmb ish full)`: `noPromisesUntil (max vrd vwr) prom`; `vdmb := max(vdmb, max(vrd, vwr))` |

> **Critical AArch64 ISA trap (`AArch64/Insn/Atomic.antt:314`; Arm `ISA_A64_xml` `2026-06` `ldadd.xml` & `swp.xml` `let acquire : boolean = A == '1' && Rt != '11111';`)**: In `execAtomicMem`, `let effAcq = acq && not (nat_eqb rt.code.val 31)`. Encoding `STADDL`/`SWPL` (i.e., `LDADDAL`/`SWPAL` with `Rt = XZR/WZR`) **architecturally suppresses Acquire**, downgrading `MemOrder.acqRel` to `MemOrder.release`! Whenever Rattle requires Acquire/SC ordering on `swap`, `fetch_*`, or `seq_cst` store via `SWPAL`, the destination register `Rt` **must not be `XZR/WZR`**.

---

## 3. Multi-Thread Refinement (`RattleThreads`) and `refinement/{x86,linux}` TSO Bridge

### 3.1 How `RattleThreads` Connects x86-TSO Store Buffers to MIR Views

`rattle/compiler/backend/refinement/threads/` defines an intermediate multi-threaded process machine (`RattleThreads.Machine.Process`) over `RattleThreads.Buffers.Buffered` and proves `ThreadsAreCorrect` (`Theorem.antt:45-53`):

1. **x86-TSO Memory Model (`Buffers.antt:37-88`)**:
   - `Buffered = { ram : ℕ → ℕ; buffers : ThreadId → List Store }` (oldest first; `Store = { patch : Patch; is_unordered : Bool }`).
   - `seen_by memory id = through (memory.buffers id) memory.ram`: each thread reads global `ram` overlaid by its own FIFO store buffer.
   - `Action = loads Patch | stores Store | locks (old new : Patch)`.
   - `CanAct memory id action`: requires `finds : Holds (seen_by memory id) (read_by action)` and **`is_drained : IsLocked action → memory.buffers id ≡ []`**.
   - `Replays log start`: checks that an instruction's multi-step `Log` matches sequential execution on a flat `start : ℕ → ℕ`.
2. **Process Transitions (`Machine.antt:199-479`)**:
   - `UserStep`: `begins` → zero or more `acts` (only for `IsPlain` rights) → `retires` (checking `MayRetire` against sequential `processor.Step`) / `enters` / `resumes` / `leaves`.
   - `KernelStep`: `unmaps` (`removes_pages`, `keeps_pages`), `discards` (`starts_discard`), `starts_thread` (`grants_thread`), `sets_up` (`has_set_up`), `waits` (`sleeps`), and aligned `wakes` (`wakes_some`) **all require `now.memory.buffers id ≡ []`**.
   - `ProcessStep.flushes`: pops oldest `Store` from `buffers id` into `ram` with label `landing id` (plus `flushes_early` for `is_unordered = true` string stores).
3. **Prophecy-Based Landing Invariant (`Proofs/Foresight.antt`, `Proofs/Landing/{Invariant,Laws,Atomic,Views,Performing}.antt`, `Proofs/Sharing/Atomics.antt`)**:
   - **Prophecy (`Foresight.Tags`, `Endless/Dues.antt`)**: In x86-TSO, a release store executes *early* (enqueued in `buffers id` at `retires`) and becomes visible to other threads *late* (popped to `ram` at `flushes`). `Endless/Dues.antt` extracts from `FairRun.to_stores` the exact future step index `due : ℕ` when each buffered store will land (`Tag { due; stamp }`).
   - **Invariant (`Landing/Invariant.antt`)**: `Scene` maintains `known.landed` (accesses already in `ram`), `known.released due` (views released when store `due` lands), `Listed` (still-buffered release stores currently in `history.messages`), and `Settled` (the latest settled message matching `ram`).
   - **`acquire_release` store (`Landing/Atomic.antt:408-497`)**: inserts the new `Message` into `history.messages` sorted by prophecy `due` (passing over foreign buffered stores with larger `due`).
   - **`atomic_load` (`Landing/Atomic.antt:567-578`)**: reads `seen_by real id`, matching either the thread's own newest `Listed` store or `Settled` by choosing `age = length own_cut.front` (passing over only foreign still-buffered stores).
   - **`locks` (`seq_cst` store, RMW, `fence`) (`Landing/Atomic.antt:349-400`, `Landing/Laws.antt:397-413`)**: relies crucially on **`can.is_drained tt` (`real.buffers id ≡ []`)** so that all of thread `id`'s prior stores have already reached `ram`, letting `views id` be merged into `known.landed` and `history.fenced` immediately.
   - **Fairness (`Runs.antt:229-239`, `Endless/Dues.antt`)**: `FairRun.to_stores` guarantees every buffered store eventually lands (`all_land`), which yields finite `due` times and proves MIR's `IsFair.to_writes` (any skipped message is `IsRecent`, i.e., still buffered, so eventually none created before `now` remains buffered).
4. **Hardcoded x86-64 couplings in `RattleThreads`**:
   - `IsLinked.is_x86 : build.source.program.declarations.target ≡ x86_64` (`Theorem.antt:36`, `Proofs/Steps/Invariant.antt:73`).
   - `x86_64` / `little_endian` hardcoded across `SharingLaws.antt`, `Landing/{Atomic,Laws,Ledger,Performing,Ghost}.antt`, `Solo/Systems.antt`, `Sharing/Buffers.antt`.
   - `4096` page size and `2 ^ 47` VA cap hardcoded in `Build.antt:81-98`, `Kernel.antt:149-150`, `Machine.antt:255-310`, `Runs.antt:134-142`, `SharingLaws.antt:184-187`.

### 3.2 How `refinement/x86` and `refinement/linux` Connect `X86User` to `RattleThreads`

- **`refinement/x86/specs/Instruction.antt`**: wraps `X86.Cycle.instructionCycle` in single-thread `MayRun` / `Step` over flat `Contents`, enforcing `IsAtomic` (under `atomic` rights, at most one memory `Req`, immediately followed by `Prog.ret`).
- **`refinement/x86/lemmas/User/{Matches,Memory,Step,Kernel}.antt`**:
  - `MemoryMatches` (`Matches.antt:99-126`) maintains a 1-to-1 invariant between `X86.Machine.Memory` (`real.contents`, `real.buffer (Agent.processor slot)`, `real.prefetched`) and `RattleThreads.Buffers.Buffered` (`middle.ram`, `middle.buffers id`) via `BufferMatches`.
  - `update_matches` (`Memory.antt:459-479`) uses `X86.Proofs.Bytes.{drained_empty, seenBy_drained}` to turn `Serve.rmw` into `middle.buffers id ≡ []` and `view real ≡ real.contents`.
  - `fetch_matches` (`Memory.antt:492-527`) uses `X86.Proofs.Bytes.fetch_fresh` + `Unqueued` to show code fetches read constant `code_bytes`.
  - `copies_out` (`Kernel.antt:445-471`) maps `X86User`'s `KernelStep.copyOut` (`enqueueAll`) to `Buffers` of `Store` pieces in `RattleThreads`.
- **`refinement/linux/lemmas/Follows/Fairness.antt`**: lifts `X86User.Machine.Properties.Closed-Fair`:
  - `fair.runs` → `FairRun.to_threads`,
  - `fair.drains` (which in `X86User` asserts `Memory-ordered` drains store buffers) → `FairRun.to_stores` (`Fairness.antt:586-615`).

---

## 4. `@zeroae/antt-aarch64@0.1.0` (`AArch64` & `AArch64User`) Audit

### 4.1 `AArch64` Operational Memory and Exported Theorems

| File | Key Definitions / Theorems | Status in `@zeroae/antt-aarch64@0.1.0` |
|---|---|---|
| `AArch64/Machine/Memory.antt` | `Memory π` (`initial`, 1-indexed `log : List (Msg π)`, `local : Table (Agent π) ThreadView`, PoU/I-cache tables), 13-field `ThreadView` (`coh`, `vrd`, `vwr`, `vdmb`, `vdmbst`, `vdmbRd`, `visb`, `vacq`, `vrel`, `vcap`, `fwdb`, `xclb`, `prom`), `WriteMode = immediate \| fulfillAt View`, `stepLoad`, `stepStore`, `stepPromise`, `stepStoreExcl{Ok,Fail}`, `stepRmw{ReadOnly,Update}`, `stepBarrier`, `stepBranch`, `stepCacheOp`, `stepFetch{Fresh,Prefetched,Stale}`, `stepPrefetch`, `Serve`, `Internal`, `armMemory` | Exported, 0 axioms, 0 holes. |
| `AArch64/Machine/Request.antt` | `Req` (`any`, `choice`, `translate`, `fetch`, `load`, `store`, `storeExcl`, `clearExcl`, `rmw`, `barrier`, `branch`, `cacheOp`, `platform`), `MemOrder = plain \| acquire \| release \| acqRel`, `Barrier = dmb \| dsb \| isb` | Exported. Intentionally omits `Req.persist`. |
| `AArch64/Machine/Prog.antt` | `Prog A = done A \| exit Exit \| step r k` | Exported (`Type 0`). |
| `AArch64/Machine/Step.antt` | `AArch64Machine n`, `Step` (includes `promise` with constructive `Certify isa cfg i p m cert` reaching `prom ≡ []`), `CertAction`, `runCert` | Exported. |
| `AArch64/Proofs/Bytes.antt` | `applyLog`, `latestAt`, `latestContentsAt`, `latestTimeAt`, `seenBy`, `seenBy_eq_applyLog`, `stepLoad_read_agree_seenBy`, `fetch_fresh`, `fetch_fresh_unmodified`, **`SingleThreadSequential`** (lines 3596-3608), `MemoryLe`, `Steps-memory_le`, `FwdbOwned_always`, `PromOwned_always`, `preReleaseView`, `ReleaseWriteStep`, `AcquireReadStep`, `ReadStep`, **`AcquireReleaseSync`** (lines 7618-7679) | Exported and proved! Note: `SingleThreadSequential` requires single-thread empty-promise execution; `AcquireReleaseSync` works on arbitrary multi-core `Reachable (armMemory p)` states (including with promises!). |
| `AArch64/Theory/Theorems.antt` & `Proofs/{Early,ArmPromising,Certify,PromiseFirst,Armv8Mca,Machine}.antt` | 11 headline theorems: `RunsAreArmPromising`, `MemoryIsArmPromising`, `CertifiedEquiv`, `PromiseFirstEquiv`, `ArmPromisingIsArmv8Mca`, `ProfileMonotone`, `SubsetMonotone`, `InterpreterExact`, `EncodeDecodes`, `EncodeComplete`, `EncodeExtendsDecodes` | All 11 proved in `Proved.antt`, **with caveats**: (1) `CertifiedEquiv` is parametric in `ViewRespecting isa`, and full `ViewRespecting aarch64Isa` is still open upstream (`antt-aarch64#153`, `Theorems.antt:60-66`); (2) `PromiseFirstEquiv` and `ArmPromisingIsArmv8Mca` apply only to **finite** `AllPromEmpty` traces (and `Armv8Mca` only over disjoint whole `Cells`, with no syscalls/kernel); (3) `AArch64.Proofs.Machine.Fair` (`Machine.antt:2333-2342`) only requires thread steps + promise fulfillment, NOT write-visibility progress. |

### 4.2 `AArch64User` Machine, Kernel, Fairness, and Exported Proofs

| File | Key Definitions / Theorems | Status & Semantics in `@zeroae/antt-aarch64@0.1.0` |
|---|---|---|
| `AArch64User/Machine/UserMachine.antt` | `Thread` (`absent`, `ready u v`, `running saved delayed rest`, `inKernel pins views rest`), `UserMachine` over `Memory ℕ`, `memContents`, `promEmpty`, `memAvoids`, `drained` (`promEmpty && not isRunning`), `threadReadMin`, `memViewAt`, `ViewConsistent`, `memUnseen` | Exported. Per-register `RegViews` are preserved across `ready` and `inKernel`. |
| `AArch64User/Machine/Step.antt` | `UserAnswer`, `UserStep` (`svc`/`fault`/`delayedFault`/`interrupt`/`signal` all enforce `prom ≡ []` and `Memory-clearExcl`), `UserCertify`, `SeqCertify`, `drainMem` (advances all 10 view fields + `dcCvau` to `length m.log`, clears `xclb`), `flushCodeMem`, `clearExclThreads`, `applyCopyOut` (appends immediate `Msg`s to `log`), `NoDanglingPromises`, `KernelAnswer` (`drain`, `drainOther`, `flushCode`, `resetViews`, `spawn` calls `drainMem`+`clearPrefetched` for child), `KernelStep` (`copyOut`, `endThread`, `endAll`), `Step` (`user`, `kernel`, `act`, `contest`, `reread`, **`promise`**, `prefetch`, `forget`, `stutter`) | Exported. **`Step.promise` is unconditionally allowed** (guarded by `Permits write`, `UserCertify`, and `SeqCertify`). `UserStep.svc` does **NOT** call `drainMem`! |
| `AArch64User/Machine/Modelled.antt` | `Req-ViewsBounded`, `Req-Modelled`, `CommitsInModel`, `ThreadView-ViewsBounded`, `Memory-ViewsBounded`, `UserMachine-Ready = SeqCertify × Memory-ViewsBounded`, `UserMachine-Modelled`, `Closed-Modelled` | Exported. Note `UserMachine-Ready` is preserved by every `Step` (`Lent.Step_preserves_Ready`). |
| `AArch64User/Machine/Properties.antt` | `Closed-Fair` (`runs`, `drains`, `moves`, `delivers`), `Reachable`, `Run`, `Run-Fair`, `Defined`, `Partial`, `Total`, `Closed-Simulates` | Exported. **`Closed-Fair.drains` ONLY asserts `(i : ℕ) → Often (λ u. (get (state u).mem.local (Agent-thread i)).prom ≡ [])`** — no write-visibility clause! |
| `AArch64User/Machine/Subset.antt` & `Proofs/Subset.antt` | `CertBase`, `UserCertPrefix`, `SeqCertPrefix`, `CertWithin`, `subsetSuffices` | Exported. Note `SubsetSuffices` requires `CertWithin` (certification prefixes stay inside `small` instruction subset). |
| `AArch64User/Linux/{Futex,Fork,Mm/*,External/Marshal}.antt` | `Futex.enqueueIfEqual` calls `drain >> load32`; `Futex.wakeWaiters` calls `drain >> unqueueAt`; `Fork.spawnThread` calls `drain >> spawn`; `Mm/Remapping.{drainSpace,drainSpaceFor}` calls `drain` + `drainOther` on all siblings; `External/Marshal.sendAndReceive` calls `drain` **only** when `Locking-drains words c.locks = true` (`Locking.never` skips `drain`!). | Exported. `getpid`, `gettid`, `clock_gettime`, `getrandom`, `getcwd`, `prlimit64`, etc. are `lockless` (`Locking.never`). |
| `AArch64User/Proofs/{Plain,Fair,Lent,Reach,Threads,Load,Interp,ValidHost,Subset,Tidy}.antt` | 6 headline theorems (`ValidHostExists`, `FairRunExists`, `AnswerExists`, `UserInterpreterExact`, `StartExists`, `SubsetSuffices`) + rich operational lemmas in `Lent.antt` (`Step_preserves_Ready`, `Step_preserves_SeqCertify`, `Step_preserves_ViewsBounded`, `UserAnswer-exact`, `UserAnswer-rmwReadOnlyExact`, `UserAnswer-rmwUpdateExact`, `fills_at`, `fills_memContents_uncontested`, `memContents_applyCopyOut`, `memUnseen_of_two_values`, `seqCertifyOfUserCertify`, `seqCertify_Memory_init`) and `Plain.antt` (`UserMode-cycle`, `aarch64Isa_commitsInModel`, `aarch64Isa_preservesUserMode`). | Exported and proved! Missing: no `AArch64User`-level promise-elimination theorem, no `AArch64User`-level view-to-MIR bridge, no `ViewRespecting aarch64Isa`. |

---

## 5. Exact Semantic Mismatches and Gap Matrix

### 5.1 Blocker A: Missing Write-Visibility Liveness in `AArch64User.Machine.Properties.Closed-Fair`

- **Exact mismatch**:
  - Rattle MIR's `IsFair.to_writes` (`rattle/logic/semantics/machine/src/Fairness.antt:79-84`) guarantees that for any step `now`, there is a future `settled` after which no atomic load or `wait` passes over any write created before `now`.
  - In `X86User`, `Closed-Fair.drains` forces every thread's FIFO store buffer to drain into global `ram` (`Memory-ordered`), after which every load on every other thread MUST read at least that write from `ram` (`linux/lemmas/Follows/Fairness.antt:586-615`).
  - In `AArch64User@0.1.0`, `Closed-Fair.drains` (`AArch64User/Machine/Properties.antt:48`) only forces each thread's `prom` list to be empty infinitely often. Because `stepLoad` (`AArch64/Machine/Memory.antt:359-375`) allows any `tread` with `max vpre (cohMax tv.coh loc) ≤ tread ≤ length m.log`, a thread spinning on `while LDAR(flag) == 0 {}` can pick `tread = 0` **forever** after `flag = 1` is committed at `t = 1` — with `prom = []` at every step, satisfying all four fields of `Closed-Fair` (`runs`, `drains`, `moves`, `delivers`).
- **Impact**: `RunsAs.is_allowed` (carrying MIR termination/deadlock-freedom down to every `Run-Fair` run of the AArch64 executable) is **unprovable (false)** for any program containing a spin-wait or CAS retry loop under `@zeroae/antt-aarch64@0.1.0`'s unmodified `Closed-Fair`.
- **Resolution path**: Add a write-visibility fairness condition to `AArch64User.Machine.Properties.Closed-Fair` (upstream `@zeroae/antt-aarch64` release, e.g. `0.2.0`) — or add it as a side-condition in AArch64 `RunsAs.is_allowed` (Decision `#11`). For example, a `coherence` / `visible` field requiring that for every thread `i`, every physical address `a`, and every time `t`, eventually either `i` is blocked/absent or every fulfilled write to `a` up to `length (state t).mem.log` is ≤ `threadReadMin (state u).mem i a` (or every load/RMW of `a` by `i` after `u` reads at `tread ≥ length (state t).mem.log`). Because `AArch64User.Proofs.Fair.fairRunExists` already chooses `tread = length m.log` (the tip), `FairRunExists` remains constructively provable with zero extra axioms.

### 5.2 Blocker B: `Locking.never` Syscalls Break MIR `seq_cst` Trace Ordering in `AArch64User@0.1.0`

> The hardware side of this is in [0001-017](0001-017-system-call-ordering-on-arm.md): Arm allows the outcome below, so `AArch64User@0.1.0` isn't wrong to. `getpid` and `gettid` also answer through `KernelAnswer.notify`, and not `send`. The fix that was chosen isn't the drain described below. `0.2.0` synchronizes the thread's views at `send`, `receive` and `notify`, and the caller's at `spawn` and `fork`, cleans no cache, and states this as an assumption ([0001-018](0001-018-system-calls-order-memory-assumption.md)).

- **Exact counterexample**:
  - Consider a verified, data-race-free 2-thread Rattle program:
    - Thread 0: `x.store(SeqCst, 1); system_call("write", fd, "A")`
    - Thread 1: `system_call("getpid"); if x.load(SeqCst) == 0 { system_call("write", fd, "ZERO"); }`
  - **In Rattle MIR (`World.antt:163-172, 245-251`)**: Any run emitting trace `[write("A"), getpid, write("ZERO")]` must execute `T0`'s `x.store(SeqCst, 1)` (publishing `a1` into `history.fenced`) before `write("A")`, before `getpid`, before `T1`'s `x.load(SeqCst)`. Then `skips_nothing_fenced` forbids `T1` from passing over `a1`, so `T1` **must** read `1`; `"ZERO"` is **impossible**.
  - **In `X86User`**: `x.store(SeqCst, 1)` compiles to `LOCK XCHG`, writing `1` directly to global `real.contents`, so `T1`'s `MOV` after `getpid` **must** read `1`; `"ZERO"` is **impossible**.
  - **In `AArch64User@0.1.0`**:
    1. `T0` executes `STLR x = 1` → appends `x = 1` at `t = 1` in `m.log`.
    2. `T0` executes `SVC write("A")` → `Locking.always` calls `drain` (advancing `T0`'s `ThreadView` only!), emits `write("A")`.
    3. `T1` executes `SVC getpid` → `Locking.never` (`External/Rows.antt`, `External/Marshal.antt:720` `Locking-drains`, `733-738` `Signature-ask`) skips `drain`, and neither `UserStep.svc` (`Step.antt:361-368`) nor `KernelAnswer.{send,receive}` (`Step.antt:872-888`) calls `drainMem`! `T1`'s `ThreadView` remains all zeros (`coh(x) = vacq = vrel = vdmb = 0`). Emits `getpid`.
    4. `T1` executes `LDAR x` → `stepLoad` legally chooses `tread = 0` (`0 ≤ 1`, `vpre = 0`, `coh(x) = 0`), returning **`0`**!
    5. `T1` emits `write("ZERO")`.
  - **Crucial fact**: Emitting `DMB ISH`, `DSB ISH`, or `ISB` in Rattle's AArch64 runtime syscall stub does **NOT** fix this in `UMPromising`: `stepBarrier` sets `vdmb := max(vdmb, max(vrd, vwr))` = `0`, which does not advance `T1`'s view to `length m.log`!
- **Resolution options (for Decisions `#9` and `#11`)**:
  1. **Upstream `@zeroae/antt-aarch64` change (chosen)**: In `AArch64User.Machine.Step.KernelAnswer.{send,receive,notify}`, where the events enter the trace, raise the calling thread's views to the end of the log by a new `syncMem`, and clean no cache. Doing it on `UserStep.svc` entry wouldn't be enough, since a thread already `inKernel` before `T0`'s `STLR; write("A")` would keep its old `ThreadView`. This is an assumption, which neither the Arm ARM nor Linux v6.18 promises ([0001-018](0001-018-system-calls-order-memory-assumption.md)). This note first proposed `drainMem` at `send` and `receive`, and gave multi-copy atomicity as the reason, which it isn't ([0001-017](0001-017-system-call-ordering-on-arm.md) §1). Note: vDSO `clock_gettime` does NOT execute `SVC`/`ERET`; either the AArch64 baseline runtime calls `SVC clock_gettime` directly (simplest for baseline, skipping vDSO altogether!) or `clock_gettime` requires explicit treatment (matching x86 `DETAILS.md:55,125`).
  2. **Rattle-side alternative (costly)**: Route every `seq_cst` op and every `Locking.never` syscall through an LSE RMW on a global dummy word (turns `seq_cst` into a global lock — unacceptable performance, and still requires changing `RattleFunction`).
  3. **MIR-side alternative (changes trusted base)**: Relax MIR's `World.trace` vs. `history.fenced` coupling for `Locking.never` syscalls — undesirable because it alters MIR's trusted language semantics for x86-64 too.

### 5.3 Gap Matrix Across All Layers

| Area | Rattle x86-64 Current State | `@zeroae/antt-aarch64@0.1.0` State | Gap / Action Needed |
|---|---|---|---|
| **MIR `Ordering`** | `acquire_release`, `seq_cst`, `fence` (no `Relaxed`) | `MemOrder`: `plain`, `acquire`, `release`, `acqRel`; `Barrier`: `dmb`/`dsb`/`isb` | **Aligned!** `LDAR`, `STLR`, `*AL` (`Rt ≠ XZR`), `DMB ISH` cover MIR completely. |
| **Single-function `Access`** | `reads`, `writes`, `updates` (fence abuses `updates` on 1 private stack byte) | `DMB ISH` emits `Req.barrier (dmb ish full)` (0 memory bytes) | Add `Access.fences` (or generalize `IsAtomic.is_fence`) in `RattleFunction`. |
| **Target constants in `RattleFunction`/`RattleThreads`** | `x86_64`, `little_endian`, `4096`, `2^47` hardcoded in ~20 files | `pageBytes = 4096`, `taskSize = 2^48` (`Limits.antt`), little-endian | Parameterize `RattleFunction` by `Target` (and VA bound). |
| **Multi-thread memory model** | `RattleThreads.Buffers.Buffered` (x86-TSO FIFO store buffers + `flushes` + `Foresight.Tags`) | `AArch64.Machine.Memory` (`UMPromising`: `initial`, 1-indexed `log`, 13-field `ThreadView`, `RegViews`, `Step.promise`) | **Structural mismatch**: `RattleThreads` cannot be reused verbatim; needs AArch64 concurrency layer (see §7). |
| **Promises & certification** | None in `X86User` | `Step.promise` unconditionally enabled; `UserCertify` + `SeqCertify` + `UserMachine-Ready`; `CertifiedEquiv` parametric in `ViewRespecting` (`aarch64Isa` open as `#153`) | Must handle `Step.promise` soundly for both finite `Reachable` states (`is_explained`) and infinite `Run-Fair` runs (`is_allowed`). |
| **Write-visibility fairness** | `X86User` `Closed-Fair.drains` empties buffers → `FairRun.to_stores` → MIR `IsFair.to_writes` | `AArch64User` `Closed-Fair.drains` only empties `prom`; `stepLoad` can read `tread = 0` forever | **Blocker A**: needs write-visibility fairness clause in `AArch64User` `Closed-Fair` (or `RunsAs.is_allowed`). |
| **Syscall `drain` on `Locking.never`** | x86 `LOCK XCHG` writes to global `ram`, so `T2` sees it even after `Locking.never` syscall | `Locking.never` skips `drain`; `UserStep.svc` skips `drainMem`; `T2` `LDAR` can read `tread = 0` after `T1: STLR; write("A")` + `T2: getpid` | **Blocker B**: `0.2.0` assumes openly that a system call orders memory, and synchronizes views at `send`, `receive` and `notify` ([0001-018](0001-018-system-calls-order-memory-assumption.md)). Baseline skips vDSO `clock_gettime`. |
| **Kernel `copyOut`** | `X86User` `enqueueAll` (buffered stores) → `RattleThreads.Buffers` | `AArch64User` `applyCopyOut` appends immediate `Msg`s to `log` (`Step.antt:184-196`) | **Cleaner on AArch64** (`Lent.memContents_applyCopyOut`, `fills_at` already exported). |
| **Kernel `futex`, `clone`, `mmap`/`munmap`/`mremap`/`madvise`** | Drain store buffers (`KernelReq.drain` / `drainOther`) | Call `drain` / `drainSpace` / `drainSpaceFor` (`drainMem` advances all views to `length m.log`, enforces `prom ≡ []`, clears `xclb`) | **Well-aligned!** Note `KernelReq.drainOther` + `NoDanglingPromises` + `clearExclThreads` already enforce clean views & empty promises across `munmap`/`mremap`/`madvise`. |
| **Instruction fetch & `SubsetSuffices`** | `X86.Proofs.Bytes.fetch_fresh` + `X86User.Theorems.SubsetSuffices` | `AArch64.Proofs.Bytes.fetch_fresh` / `fetch_fresh_unmodified` + `AArch64User.Theorems.SubsetSuffices` (needs `CertWithin`) | Exported; `CertWithin` obligation must be discharged for AArch64 baseline's `InstrSet` subset (all instructions reachable in `UserCertify`/`SeqCertify` stay in the subset — immediate once `IsCompiledFrom` proves `keeps_to_subset` on all user states!). |
| **Single-thread & Rel-Acq lemmas** | `X86.Proofs.Bytes` (`drained_empty`, `seenBy_drained`, `fetch_fresh`) | `AArch64.Proofs.Bytes` (`SingleThreadSequential`, `AcquireReleaseSync`, `seenBy_eq_applyLog`, `stepLoad_read_agree_seenBy`, `FwdbOwned_always`, `PromOwned_always`, `fetch_fresh`) + `AArch64User.Proofs.Lent` (`Step_preserves_Ready`, `UserAnswer-exact`, `UserAnswer-rmw*Exact`, `memUnseen_of_two_values`) | **Strong foundation already in `0.1.0`**; missing multi-thread promise-elimination / view-reordering bridge to MIR `History`. |

---

## 6. Soundness Analysis: Can a Promise-Free or Acquire-Release Intermediate Machine Work for Full `UMPromising`?

**Short answer**:
- **NO** if "promise-free" means restricting the target theorem `IsCompiledFrom` to promise-free runs of `AArch64User` — `Step.promise` is unconditionally part of `AArch64User.Machine.Step`, so omitting it would violate soundness against the trusted `AArch64User` Target Model.
- **YES** if a **verified reduction theorem** maps every full `AArch64User` run (including `Step.promise`!) of a data-race-free `LDAR`/`STLR`/`*AL`/`DMB ISH` executable to an observationally equivalent run of a simpler intermediate machine — **provided** the reduction also accounts for **stale-timestamp `LDAR` reads (`tread < length m.log`)**.

### Why Promises Fire Even Without `Relaxed`, and Why They Still Don't Create OOTA

1. **Promises CAN fire on compiled Rattle code**: Even though every Rattle atomic uses `LDAR`/`STLR`/`*AL` and MIR `IsSafe` rules out plain data races, `Step.promise` can promise a future plain store (e.g. `data = 42`) and/or a future `STLR flag = 1` *before* thread `T1` executes them. In fact, `T1` can promise `data = 42` (`t = 1`), promise `flag = 1` (`t = 2`), and `T2` can execute `LDAR flag` (`tread = 2`), `LDR data` (`tread = 1`), and emit a **syscall** before `T1` retires `STR data` or `STLR flag`!
2. **Why OOTA / Load Buffering is STILL impossible on compiled Rattle code**:
   - In `stepLoad` (`AArch64/Machine/Memory.antt:356-369`), `LDAR` sets `vacq := max tv.vacq vpost`.
   - In `stepStore` (`Memory.antt:385-388`) and `stepRmwUpdate` (`Memory.antt:549-555`), **both plain `STR` and `STLR`/`*AL`** include `tv.vacq` in `vpre`, and require `vpre < twrite`.
   - For `STLR`/`*AL`, `vpre` also includes `max tv.vrd tv.vwr` (all prior plain reads and writes).
   - For any plain `LDR` racing with another thread's write: forbidden by MIR `IsSafe` (by `AcquireReleaseSync`, every prior write to a non-atomic location happens before an `STLR → LDAR` edge, so `t₀ ≤ preReleaseView < tread`).
   - Therefore, in any certified `AArch64User` run of a verified Rattle program, the **combined happens-before + timestamp graph** (program order within each thread + `m.log` write order + `rf`/`fr` + syscall trace order, once Blocker B is fixed) is **acyclic**!
3. **Why finite vs. infinite runs differ for promise elimination**:
   - **Finite reachable states (`is_explained`)**: Every reachable state satisfies `UserMachine-Ready` (`SeqCertify × Memory-ViewsBounded`, preserved by `Lent.Step_preserves_Ready`). Running `SeqCertify` to completion yields a **finite promise-empty (`AllPromEmpty`) trace** extending `s` (adding only user-mode internal/silent steps and NO syscalls!). On a promise-empty finite trace, every promise has a matching fulfillment step! (Note: `AArch64.Proofs.PromiseFirst` commutes promises *earlier* to the front of a finite trace; for MIR simulation we want the **opposite direction** — commuting fulfilled promises *later* to their fulfillment point, or executing the promising thread's MIR ahead to its fulfillment point!)
   - **Infinite fair runs (`is_allowed`)**: There may be NO single global time where all threads simultaneously have `prom ≡ []`. However, `Closed-Fair.drains` guarantees that for every thread `i` and every time `t`, there is a future time `u ≥ t` with `(local i).prom ≡ []` — meaning **every individual promise made by thread `i` is fulfilled in finitely many steps**, giving a well-defined finite fulfillment horizon (prophecy) for each promised write, directly analogous to `Endless/Dues.antt` for x86 store buffers!
4. **Why even a promise-free `UMPromising` machine STILL needs view-lag handling**:
   - Even with `Step.promise` eliminated (`WriteMode.immediate` only), `stepLoad` still lets `LDAR x` choose `tread < length m.log` (skipping newer writes to `x` not in `coh`/`vacq`/`vrel`/`vdmb`).
   - For `acquire_release`, skipping newer messages matches MIR `message_at_age` directly (`age > 0`).
   - For `seq_cst` (`STLR` / `LDAR` / `*AL` / `DMB ISH`), MIR `skips_nothing_fenced` forbids skipping any write already in `history.fenced` — so either:
     - the middle machine linearizes `STLR`/`LDAR`/`*AL`/`DMB ISH` in **timestamp (`m.log`) order** (reordering `T2`'s stale `LDAR` ahead of `T1`'s `STLR`, which is acyclic once Blocker B is resolved), **or**
     - a **prophecy-based `UMPromising` middle machine** holds a `STLR` write in a "not-yet-fenced" state until no future `seq_cst` read in the run reads at `tread < twrite` (exact dual of `RattleThreads`'s `Foresight.Tags` + `known.landed`!).

---

## 7. Concrete Architectural Options for Decision `#9` (and Inputs to `#10` & `#11`)

### Option 1: Native `UMPromising` Middle Machine (`RattleThreadsAArch64`) with Prophecy-Driven Reordering / Frontier (Recommended)

- **Architecture**:
  - Keep `RattleFunction` shared between x86-64 and AArch64 (generalizing `Target` and adding `Access.fences` for `DMB ISH`).
  - Keep `RattleThreads` untouched for x86-64 (zero regression risk on existing ~60-file x86 proofs).
  - Build a sibling `refinement/threads_aarch64` (sharing target-agnostic parts of `Build`, `Kernel`, `Stubs`, `Start`, `Behavior` per Decision `#10`) whose memory state is a **virtual-address `UMPromising` log + per-thread view** (`initial : ℕ → ℕ`, `log : List Msg`, `views : ThreadId → ThreadView`, `prom : ThreadId → List View`), matching `AArch64User`'s `Memory ℕ` 1-to-1 via `MemoryMatches` (just as `refinement/x86` matches `X86.Machine.Memory` 1-to-1 to `RattleThreads.Buffers.Buffered`).
  - **How the simulation bridges `UMPromising` to MIR `History`**:
    - **Key insight (Epoch / Timestamp-Order Linearization via Prophecy)**: On a fair run (with Blocker A & B fixed), every write gets a unique `m.log` timestamp `t ∈ ℕ` and every promise is fulfilled at a finite future step (`Closed-Fair.drains`). Every atomic/fence/kernel-drain event executes at a timestamp `t` (with `LDAR`/`*AL` reading at `tread`, `STLR`/`*AL` writing at `twrite`, `DMB ISH` at `vdmb'`, `drain` at `length m.log`), and **all `STLR`/`LDAR`/`*AL`/`DMB ISH`/`drain` timestamps are RCsc-ordered**!
    - Instead of simulating `AArch64User` in lockstep step order (which breaks on both `Step.promise` and stale `tread < length m.log` reads), the middle machine's proof extracts a **causal / timestamp-linearized MIR schedule** (reordering each promised write to its fulfillment / causal position and each stale `LDAR` before the `STLR` it read before — bounded finitely for every prefix by `Closed-Fair.drains` + write-visibility fairness, and for finite reachable states by `SeqCertify`!).
    - Plain non-racing accesses are justified directly by `AArch64.Proofs.Bytes.AcquireReleaseSync` + `SingleThreadSequential`.
- **Pros**:
  - **100% sound** for full `AArch64User` `UMPromising` (including `Step.promise`, mixed-size accesses, `LDAR`/`STLR`/`*AL`, `DMB ISH`, `copyOut`, `drain`/`drainOther`).
  - Does **not** depend on upstream `ViewRespecting aarch64Isa` (`antt-aarch64#153`) because it never erases `UserCertify`/`SeqCertify` (in fact it *consumes* `SeqCertify` on finite states!).
  - Clean 1-to-1 `MemoryMatches` between `AArch64User.Machine.UserMachine` and the middle machine; zero disruption to x86-64 `RattleThreads`.
- **Cons**:
  - Substantial proof engineering (~30–50 AnTT modules for the AArch64 middle machine + causal/timestamp linearization), though simpler than general C11/Promising because **MIR has no `Relaxed` atomics and no plain data races**.
  - Still requires resolving **Blocker A** (write-visibility fairness) and **Blocker B** (the order of system calls) in `@zeroae/antt-aarch64` (or in AArch64 `RunsAs`).

### Option 2: Two-Stage Refinement via Upstream `AArch64User` DRF-RCsc / Sequentialization Reduction Theorem

- **Architecture**:
  - Prove a general, reusable theorem upstream in `@zeroae/antt-aarch64`: for any `AArch64User` program whose executions are **DRF-RCsc** (no plain/write races outside `LDAR`/`STLR`/`*AL`/`DMB ISH`/`drain` happens-before), every finite `SeqCertify`-equipped execution and every fair infinite run (under strengthened `Closed-Fair` fixing Blockers A & B) is **trace-equivalent** to a **sequentially consistent (or TSO/store-buffer-free atomic-interleaving)** execution of `AArch64User` (where `Step.promise` never fires and every load reads `tread = length m.log`!).
  - Then Rattle's AArch64 middle machine reduces to a **trivial sequentially consistent (buffer-free, promise-free) `Process` machine** — which is a strict special case of `RattleThreads` with `buffers id ≡ []` (or a tiny ~5-file SC instantiation of `SharingLaws`!)!
- **Pros**:
  - **Dramatically simplifies Rattle's side**: once DRF-RCsc ⇒ SC is proved at the `AArch64User` level, Rattle's AArch64 `Threads` + `Linux` bridge becomes *simpler* than x86-64's (no store buffers, no `Foresight.Tags`, no `Endless/Dues.antt`, `age = 0` everywhere in MIR!).
  - Reusable by every future `@zeroae/antt-aarch64` client (not just Rattle).
- **Cons**:
  - **Circularity subtlety**: DRF-RCsc is a *semantic* property of the executable (that no plain data race occurs in any SC execution — the classic "DRF-SC" theorem: *"if all SC executions are race-free, then all `UMPromising` executions are SC"*). Proving DRF-RCsc directly on `AArch64User` requires stating "race-freedom" in terms of `AArch64User`'s physical addresses, pins, `mmap`/`munmap` frame reuse, and syscalls — and proving it for **infinite fair runs** (not just finite executions like `ArmPromisingIsArmv8Mca`).
  - Heavy upstream proof effort in `@zeroae/antt-aarch64` before Rattle's end-to-end proof can close.

### Option 3: Extend `RattleThreads` to Parameterize Over a Generic Memory Architecture (`Buffered` vs. `UMPromising`)

- **Architecture**:
  - Refactor existing `rattle/compiler/backend/refinement/threads/` so `Machine`, `Runs`, `SharingLaws`, and `Theorem` are parametric in a `MemoryModel` interface instantiated by `Buffered` (x86-TSO) and `UMPromising` (AArch64).
- **Pros**:
  - Shares `Kernel`, `Stubs`, `Start`, `Build`, `Solo/*`, and `Steps/*` scaffolding between x86-64 and AArch64.
- **Cons**:
  - **High coupling risk to x86-64**: `RattleThreads.Machine`, `Runs.IsSound`, `Runs.FairRun.to_stores`, `Foresight.Tags`, `SharingLaws` (`is_buffered`, `buffers id ≡ []`, `on_landing`, `on_leak`), and `Proofs/Steps/{Flushing,Invariant,User}` are deeply entangled with `Buffered`. Abstracting `RattleThreads.Machine` risks breaking and re-proving tens of thousands of lines of working x86-64 proofs for little gain on the memory core (whereas sharing target-agnostic `Build`/`Kernel`/`Stubs`/`Start` pieces while keeping `Buffered` vs. `UMPromising` separate — Option 1 — captures ~80% of the reuse with 0% x86 regression risk).

### Summary Comparison for `#9`, `#10`, `#11`

| Criterion | Option 1 (Sibling `UMPromising` Middle Machine) | Option 2 (Upstream DRF-RCsc ⇒ SC Reduction) | Option 3 (Parameterized `RattleThreads`) |
|---|---|---|---|
| Sound for full `AArch64User` (`Step.promise` + stale reads)? | Yes (with Blockers A & B fixed) | Yes (with Blockers A & B fixed) | Yes (with Blockers A & B fixed) |
| Zero regression risk to x86-64 proofs? | **Yes** | **Yes** | **No** (refactors ~60 x86 files) |
| Handles infinite fair runs cleanly? | Yes (via `Closed-Fair.drains` + write-visibility) | Harder (infinite DRF-SC with frame reuse & syscalls) | Yes |
| Depends on `ViewRespecting aarch64Isa` (`#153`)? | **No** | **No** (if proved on certified `AArch64User`) | **No** |
| Upstream `@zeroae/antt-aarch64` changes required | Small & focused (Blocker A fairness + Blocker B synchronized views) | Large (Blockers A & B + full `AArch64User` DRF-SC theorem) | Small & focused (Blockers A & B) |

### Concrete Recommendations Feeding Into `#9`, `#10`, `#11`

1. **For `#9` (Concurrency refinement architecture)**: Adopt **Option 1** (or Option 2 *only if* we specifically invest in an upstream `AArch64User` DRF-RCsc ⇒ SC theorem first), and **immediately file/scope an upstream `@zeroae/antt-aarch64` `0.2.0` release** addressing **Blocker A** (write-visibility fairness in `Closed-Fair`, preserving constructive `FairRunExists`) and **Blocker B** (synchronized views at every request, reply and notice, as a stated assumption, see [0001-018](0001-018-system-calls-order-memory-assumption.md); skip vDSO `clock_gettime` in AArch64 baseline).
2. **For `#10` (Module layout & sharing seam)**: Keep `RattleFunction` shared across x86-64 and AArch64 by adding `Access.fences` (for `DMB ISH`) and parameterizing `Target` / VA cap; do **not** parameterize x86's `RattleThreads.Buffers`/`Landing` proof — factor out target-agnostic `Behavior`/`Kernel`/`Stubs`/`Start` definitions only where clean, and place AArch64's `UMPromising` middle machine in a sibling crate.
3. **For `#11` (Trusted AArch64 theorem spec)**:
   - Decide whether AArch64 `Target.has_fetch` starts as `λ _ _. false` (reusing `CASAL` retry loops for non-add/sub `fetch_*` to minimize baseline proof surface) or enables direct LSE `LD{SET,EOR,CLR,SMAX,SMIN,UMAX,UMIN}AL`.
   - Ensure AArch64 `IsCompiledFrom` / `RunsAs` uses the strengthened write-visibility `Closed-Fair` (Blocker A) and specifies `CertWithin` for `SubsetSuffices` (since `AArch64User.Theorems.SubsetSuffices` requires `CertWithin`).
   - Document in AArch64's `DETAILS.md` whether baseline calls `SVC clock_gettime` directly (avoiding vDSO `Locking.never` load-overtaking) and enforce non-`XZR` `Rt` on all LSE atomics needing Acquire/SC semantics.
