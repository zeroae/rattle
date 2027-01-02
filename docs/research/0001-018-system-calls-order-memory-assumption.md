# Research: The assumption that a system call orders memory (Blocker B)

- **Ticket**: [Choose what orders system calls against atomics on AArch64 (Blocker B)](https://github.com/zeroae/rattle/issues/18)
- **Parent Map**: [Map: Verified AArch64 (aarch64-linux) backend for Rattle](https://github.com/zeroae/rattle/issues/1)
- **Builds on**: [0001-017](0001-017-system-call-ordering-on-arm.md), whose §5 lists the options
- **Recorded in**: [ADR-0001-005](../adr/0001-005-aarch64-umpromising-drf-sc-refinement.md) (Blocker B), [ADR-0001-007](../adr/0001-007-aarch64-trusted-theorem-specification.md) (assumptions of the theorem)
- **Sources**:
  - `zeroae/antt-aarch64` `main` at `d65f820`, read only. Line numbers below are of that commit. "The model" is its `AArch64User`.
  - Linux v6.18, commit `7d0a66e4bb90`.
  - herdtools7, `herd7` 7.59 with its default `aarch64.cat`. The tests are in [`0001-017-litmus/`](0001-017-litmus/).
- **Status**: Decided by the owner on 2026-12-31: options B and D. On 2027-01-01 the owner added the caller of `clone` and `fork`, which this note had missed (§2). Filed as [antt-aarch64#264](https://github.com/zeroae/antt-aarch64/issues/264), which has the current text. [0001-014](0001-014-antt-aarch64-compliance-audit.md) has since checked the change and corrected the draft in §6.

## Answer

**`@zeroae/antt-aarch64@0.2.0` synchronizes a thread's views at every request, reply and notice of a system call, and says openly that this is an assumption.** It cleans no cache. Neither the Arm ARM nor Linux v6.18 promises the order, and for some calls a program could see it broken.

1. **Six rules change**: `KernelAnswer.send`, `receive` and `notify`, and for the caller also `spawn`, `fork` and `forkOutside` (§2). They use a new `syncMem`, which is `drainMem` without the cache. No `UserStep` rule changes (§1).
2. **Every `notify` synchronizes**, whether or not Rattle's trace shows it (§2).
3. **0.2.0 leaves the cache claim of the other rows alone.** It is a separate bug, with sources of its own (§2).
4. **More calls are unordered than 0001-017 lists.** It looked only at rows without a lock, and mostly at the way into the kernel. `newfstatat` and `statx` by path are unordered on the way back, and `std` uses both (§3).
5. **Rattle warns in its documentation**, and puts no barrier in its wrappers (§5).

## 1. The change to the model

This section and the patch cover `send`, `receive` and `notify`. §2 has the other three rules, which were added later. All six are on upstream's `main` since antt-aarch64#281.

`drainMem` (`Machine/Step.antt:125`) moves the thread's views and also raises `dcCvau`, as if every data cache had been cleaned. The new function does the first part only:

```
-- Synchronize thread `i`'s `ThreadView` with the end of the log and clear its `xclb`. No cache is
-- cleaned, and a pending `DC CVAU` stays pending.
unfoldable pub syncMem : Memory ℕ → ℕ → Memory ℕ
syncMem m i =
    let ag = Agent-thread i in
    record m {
      local = set ⦃d = Agent-discrete ⦃d = ℕ_discrete⦄⦄ m.local ag
          (syncThreadView (get m.local ag) (length m.log));
    }
```

It leaves `dcPending` alone as well. `drainMem` may clear it only because it raises `dcCvau` for every address, and clearing it alone would lose a `DC CVAU` that waits for its `DSB`. Instruction fetch reads `dcCvau` and `icIvau`, and not the views, so `syncMem` makes no code fresh.

`notify` (878), `send` (880) and `receive` (888) then each

- take `clean : (get s.mem.local (Agent-thread i)).prom ≡ []`, as `drain` does,
- continue from `syncMem s.mem i`. For `send` and `receive` that is inside `clearExclThreads … cleared`, also in their `noDangling` premise.

`clean` should rule nothing out. `UserStep.svc` (361) already asks for no open promise, and a thread in the kernel can't make one. The proofs that a fair run exists and that the interpreter is exact still go through with it.

### Files

We made the change in a scratch copy, to find out what it touches. [`0001-018-sync-views.patch`](0001-018-sync-views.patch) is that change. It applies to `d65f820` with `git apply`.

| Package | File | Change |
|---|---|---|
| `aarch64-user` | `Machine/Step` | `syncMem` and the three rules |
| | `Exec/Interp` | the same three answers, which stop on an open promise as `drain` does |
| | `Proofs/{Interp,Lent,Fair,Subset,Smoke}` | the cases of the three rules |
| | `Proofs/Unfold` | generated again by `tools/gen-unfold.py` |
| `aarch64-demo` | `ProofInfra/{Sees,Plan,Syscall}` | a lemma that `syncMem` preserves what the demo sees, and its uses |

That is about 360 added and 140 removed lines. No statement in `Theorems` or `Properties` changes, and `Proofs/Proved` needs no edit.

**Checked on the copy**, by [0001-014](0001-014-antt-aarch64-compliance-audit.md):

| Check | Result |
|---|---|
| `./check.sh`, which uses no cache | Passes. 5,626 declarations in `aarch64`, 4,208 in `aarch64-user` and 858 in `aarch64-demo`, none rejected, no axiom or warning. All 14 negative controls are refused. |
| `diff-harness/run.py --ci`, `a64-spec/audit.py --offline --all`, `check-uapi/run.sh`, `demo-compile/smoke-test.sh`, on native arm64 | All pass |
| `npm run test:npm` | Fails in Mode 2, and fails in the same way without the patch. It is upstream's [#255](https://github.com/zeroae/antt-aarch64/issues/255), which comes from `@zeroae/antt@0.0.261231`. |
| The run of §6 | Without the patch, AnTT accepts it ([`BlockerB.antt`](0001-014-counterexamples/src/BlockerB.antt)). With it, thread 1's `LDAR` may read the new value and not the old one ([`Control.antt`](0001-014-counterexamples/control/Control.antt)). |

**Not done**: we haven't proved in AnTT that the change closes step 1 of ADR-0001-005.

## 2. Details that were open

**Starting a thread or a process.** This note first counted `spawn` and `fork` as covered, since they run `drainMem`. That was wrong: they run it for the new thread `j` only, and the event in the trace belongs to the caller `i`. `forkOutside` runs none. The thread that built antt-aarch64#264 found a run that is still there with the three rules of §1:

1. Thread 0 calls `clone` and has done its only drain. Its notice isn't in the trace yet.
2. Thread 1 runs `STLR x = 1`, and then a whole `write`.
3. Thread 0's `started` notice enters the trace, and `clone` returns.
4. Thread 0's `LDAR x` can still give 0.

It takes a `clone` with neither `CLONE_PARENT_SETTID` nor `CLONE_CHILD_SETTID`, since with either the kernel's code drains again before it returns (`spawnParentSettid` and `spawnChildSettid` in `Linux/Fork.antt`). Rattle's runtime calls it with flags `0x50f00`, which have neither. So the owner decided that these three rules apply `syncMem` to the caller too, with the same premise `prom ≡ []`. What they do for the new thread stays. Upstream now proves it: `ldar_after_clone` and `answer_synchronizes` in `Proofs/SyscallOrder.antt` ([antt-aarch64#281](https://github.com/zeroae/antt-aarch64/pull/281), merged on 2027-01-02).

**Rules that stay as they are.** `noReply` and `reread` carry no event. `exec` already runs `drainMem` for its caller. `getModifyNotify` (719), which is new since 0.1.0, appends a notice as well. It is used only as a process ends (`endProcess` in `Linux/Exit.antt`), after a drain and by a thread that never runs user code again.

**A `notify` that answers no call.** `KernelAnswer` is defined for any kernel interface, so `I.Notice` is abstract there. Telling Linux's `answered` from its `vdsoInterrupted` would take a new field in `Interface`, or a second request. That is more to trust, for an assumption about notices that no program can tell apart. So all of them synchronize, and the text says so.

**The cache claim in the other rows.** Rows that aren't `Locking.never` run `drainMem` before their request, with the same false claim about the caches. We recommend not to change this in 0.2.0:

- Rattle's proof doesn't need it, since its files have no writable code (`HasNoWritableCode`).
- `flushCode`, `spawn`, `fork` and `exec` share `drainMem`, and each needs its own look.
- Unlike the rest of this note, it is an ordinary bug with sources: a clean to the Point of Unification is needed when `CTR_EL0.IDC` is 0 (DDI 0487 N.a, p. D24-8814), and these calls run no `DC CVAU`. It can be filed on its own at any time.

## 3. The calls that Linux v6.18 doesn't order

A call has two sides, and either can fail:

- **Missed**: the call doesn't see what another thread did, though that thread then failed to see this thread's earlier `STLR`. The kernel read without an acquire, a lock or a full atomic before it.
- **Overtaken**: a later `LDAR` gives an older value than the call's answer implies. `ERET` orders the two if the kernel branched on what it read or used it as an address (B2.3, p. B2-285), or ran an acquire, a lock or a full atomic after it. Copying the value to a register or a buffer isn't enough.

| Call | Missed? | Overtaken? | Shown by |
|---|---|---|---|
| `newfstatat`, `statx`, by path | no, the path walk acquires first (`fs/namei.c:2559`) | **yes**, for the link count and the owner | herd and source |
| `times` | **yes** | **yes** | herd and source |
| `prctl(PR_GET_DUMPABLE)` | **yes** | **yes** | herd and source |
| `sched_getscheduler`, `sched_getparam`, `sched_getattr` | **yes** | **yes** | same shape as the last, by reading |
| `getpriority` | **yes** | depends on whether the compiler emits a branch | by reading |
| `getppid`, `getpgid`, `getsid`, `capget` of another thread | **yes** | no, the value read is a pointer that is then followed | herd for the shape, and source |
| The CPU clock of a sleeping thread | **yes** | not traced | by reading |

**The first row is new.** `generic_fillattr` (`fs/stat.c:82`) copies these with plain loads, and `path_put` drops its references with `try_cmpxchg64_relaxed` (`lib/lockref.c:19`). On a file system with fine-grained times, `fill_mg_cmtime` runs a full atomic, but only if nobody has read the time since it last changed. The mode is ordered, since `vfs_getattr_nosec` branches on it, and so is the size, which `i_size_read` loads with an acquire. 0001-017 left these calls out because their rows take a lock. But 0.1.0 synchronizes no row at its reply, so the assumption adds a claim about how *every* call returns. `std` reads a path's metadata this way.

**Calls through a descriptor are ordered on both sides** in a process with threads: `file_ref_get` and `file_ref_put` (`include/linux/file_ref.h:108`, `157`) are full atomics.

**The list isn't complete.** It has what we found among the calls that Rattle can name. We haven't settled `statfs`, `file_getattr`, `getrusage` and the CPU clock of a running thread, and we didn't go through the return path of every call.

**Plain accesses are worse off.** A plain `STR` before a call isn't ordered even by the kernel's acquire (`CLK+str-svc618`), and Arm allows `SB+svc-erets` with calls that share nothing. The paper that 0001-017 cites saw that on four kinds of core. No race-free program can see either, so Rattle's can't. Other users of the model might.

### New tests

Run them with `HERD7=/path/to/herd7 docs/research/0001-017-litmus/run.sh`. All 22 tests there finished.

| Test | Shape | Result |
|---|---|---|
| `MP+stlr-svclock+svcstat-ldar` | `STLR x; linkat` ‖ `newfstatat; LDAR x`, reading the link count | allowed |
| `MP+stlr-svclock+svcstat.ctrl-ldar` | the same with the mode, on which Linux branches | forbidden |
| `MP+stlr-svclock+svcfstat-ldar` | the link count through a descriptor | forbidden |
| `MP+stlr-svclock+svcstat-dmb-ldar` | the link count, with `DMB ISH` after the call | forbidden |
| `MP+stlr-svcset+svcget-ldar` | `STLR x; PR_SET_DUMPABLE` ‖ `PR_GET_DUMPABLE; LDAR x` | allowed |
| `MP+stlr-svcset+svcget.ctrl-ldar` | the same for a getter that branches on what it read | forbidden |
| `CLK+stlr-dmb-jiffies` | `times`, with `DMB ISH` before the first thread's call only | allowed |
| `CLK+stlr-dmb-jiffies-dmb` | `times`, with `DMB ISH` before the first call and after the second | forbidden |

They have the limits that 0001-017 §1 gives. In particular, the kernel's part is what we copied from its source.

## 4. The assumption's text

### For upstream

At `syncMem` in `aarch64-user/AArch64User/Machine/Step.antt`, after the two lines in §1:

```
-- `KernelAnswer.send`, `receive` and `notify` apply this. It is an assumption, and no rule of the Arm
-- ARM: see "System calls order memory" in docs/adr/0001-008.
```

In `docs/adr/0001-008-aarch64-user-linux-abi-and-theorems.md`, under Consequences:

> - **System calls order memory (an assumption):** `KernelAnswer.send`, `receive` and `notify` apply `syncMem`, which raises the calling thread's views to the end of the log and leaves the caches alone. So the model assumes, of each request, reply and notice of a system call:
>   - what the thread stored before the call has reached memory by then, and
>   - no later load of the thread gives a value older than what memory held then.
>
>   The Arm ARM promises neither. `SVC` and `ERET` are Context Synchronization Events, which order a later access only after a `DSB` or some earlier reads (DDI 0487 N.a, B2.3, p. B2-285), and `aarch64.cat` allows `SB+svc-erets`. Linux v6.18 has no barrier on the common path in or out (`arch/arm64/kernel/entry-common.c`, `syscall.c`), and what a call runs itself varies. The model claims nothing of a process in which Linux or the processor visibly misses or overtakes an effect of a system call. That can happen
>   - with acquire and release accesses, at `newfstatat` and `statx` by path, `times`, `prctl(PR_GET_DUMPABLE)`, `getppid`, `getpgid`, `getsid`, `getpriority`, `sched_getscheduler`, `sched_getparam`, `sched_getattr`, `capget` of another thread and the CPU clock of a sleeping thread. These are the known ones, and there may be others.
>   - with plain accesses, at any call.
>
>   A program avoids it with a `DMB ISH` before and after the call. All notices synchronize, also those that answer no call, such as `vdsoInterrupted`, since the machine can't tell them apart. We assume this because the trace puts all calls in one order. Without it, a thread could make a call later in the trace than another thread's and still miss what that thread stored before its own, which no machine with one memory does. `x86-user` assumes the like (U13 of its `CLAIM.md`).

### For Rattle

In `rattle/compiler/backend/refinement/DETAILS.md`, in the AArch64 part of the list of what is assumed about Linux and the machine:

> - A system call orders memory. What a thread stored before the call has reached memory at the call's request, and no load after its request or reply gives a value older than what memory held then. Arm doesn't promise this, since `SVC` and `ERET` are no barriers, and Linux doesn't either, so it is an assumption, like U13 for x86-64. Nothing is claimed of a run in which Linux or the processor visibly misses or overtakes an effect of a system call. The system's clocks do keep the order when read by `SVC`, and so do calls that take the same lock. Those known not to:
>   - `times`, `prctl` with `PR_GET_DUMPABLE`, `sched_getscheduler`, `sched_getparam`, `sched_getattr` and `getpriority` may miss what another thread changed, though that thread then missed an atomic store from before the call. An atomic load after the call may also give an older value than the answer implies.
>   - `getppid`, `getpgid`, `getsid`, `capget` of another thread and the CPU clock of a sleeping thread may do the first.
>   - `newfstatat` and `statx` with a path, and so `std::fs`'s metadata of a path, may do the second.
>
>   There may be others. Only a program with more than one thread can see this, and one that needs the order can put a `fence(SeqCst)` before and after the call.

And where it describes `linux/lemmas/AnyWorld.antt`, beside the sentence on U13:

> On AArch64, a world with state answers these calls in the order of the trace. So the claim about it covers only runs whose calls can be listed in an order that fits both its state and what the threads load. A run where `getpgid` misses a `setpgid` that had already returned, or where `times` is overtaken by a load, may have no such order.

**What it means under `outside`.** That world has no state and lets a call give almost any reply. So a stale answer alone contradicts nothing, and we know of no wrong conclusion about a Rattle program that the assumption leads to. We argued this and didn't prove it. It also stops holding as soon as something else fixes the order of the calls, such as a world with state or a claim that the trace follows real time.

## 5. What Rattle does about these calls

**Recommended: a warning in the documentation**, and no barrier in the wrappers.

| Choice | For | Against |
|---|---|---|
| Nothing | No work | A user can't know that a `SeqCst` program may see this |
| **A warning** | True as far as we know. Names the remedy, which costs only the programs that need it | A user has to read it |
| Barriers in our wrappers (option J) | A program needn't know | See below |

Against barriers in the wrappers:

- **No claim of ours would use them.** The proof goes through on the assumption either way, and no contract in `std` ties one of these answers to memory.
- **They wouldn't let us drop the assumption.** `getpid` still needs it, since no barrier in the model makes a thread see a store that it has no other link to.
- **It takes two for each call.** One before the call handles only what the call misses. `times` needs one after it as well (`CLK+stlr-dmb-jiffies`).
- **The list is open.** Wrappers with a barrier for the known calls would suggest that the rest are safe.

If Rattle ever gets a world with state for one of these calls, that is the time to look at this again.

The warning goes in two places: the text above in `DETAILS.md`, and one sentence in the module documentation of `library/std/src/os/linux.rt`:

> On AArch64, `times`, `getpgid`, `newfstatat` and some other calls take no part in the order of `SeqCst` operations. If that matters, put a `fence(SeqCst)` before and after the call.

## 6. Draft of the upstream issue

Filed on 2027-01-01 as [antt-aarch64#264](https://github.com/zeroae/antt-aarch64/issues/264). What follows is the draft as it was, without `spawn`, `fork` and `forkOutside`. Upstream has blank issues turned off, and its three templates are all for bugs, so this one has to be opened with `gh issue create`, without the `bug` label. `CONTRIBUTING.md` asks for a primary source for a behavioural issue. The sources here show that the behaviour is *not* promised, and the issue says so first.

**Title**: `feat(aarch64-user): assume openly that a system call orders memory`

> **This is a deliberate assumption, and not a bug report.** Nothing in Arm or Linux v6.18 rules out the run below, so the model is right to have it. No primary source says that a system call orders memory, and the ones below say that it doesn't. We ask for the assumption because a proof that puts all system calls in one order needs it.
>
> The model already assumes a part of this. Rows that aren't `Locking.never` drain before their request, and `UserStep.svc` asks for no open promise, which rules out `MP+svc-eret+addr`.
>
> ### What the model allows today
>
> `KernelAnswer.send`, `receive` and `notify` (`aarch64-user/AArch64User/Machine/Step.antt`) append an event to the trace and leave the thread's `ThreadView` as it is. Rows with `Locking.never` don't drain before it either. So this can happen, with `x` 0 at the start:
>
> - Thread 0: `STLR x = 1`, then `write`.
> - Thread 1: `getpid`, then `LDAR x`, which gives 0.
> - Trace: `write`, then `getpid`.
>
> We checked this in AnTT, on 0.1.0 and on `d65f820`: a run from `Start`, of a 19-instruction program, reaches that state. *(Link `docs/research/0001-014-counterexamples` at its commit. `run.sh CHECKOUT` checks it.)* There, `write` has drained thread 0, and it is `getpid`'s `notify` that leaves thread 1's views as they were.
>
> A language whose semantics runs system calls and sequentially consistent accesses in one order has no such run. x86-64 doesn't either: there, a sequentially consistent store has reached memory before the call starts. No barrier in thread 1 helps in the model, since its views have nothing to raise them.
>
> ### What the sources say
>
> - **Arm ARM, DDI 0487 N.a**: `SVC` and `ERET` are Context Synchronization Events. B2.3 (p. B2-285) orders accesses after such an event only behind a `DSB`, or behind some earlier reads: one with a control, address or pick dependency, or one of a translation table or tag.
> - **herdtools7, `aarch64.cat`**: allows `SB+svc-erets`, `MP+svc-eret+addr` and `MP+dmb+svc-eret`. Simner et al., [*Relaxed exception semantics for Arm-A*](https://arxiv.org/abs/2412.15140), saw the first on Cortex-A53, A72, A73 and A76.
> - **Linux v6.18**: `el0_svc` (`arch/arm64/kernel/entry-common.c`) and `arch/arm64/kernel/syscall.c` have no barrier in the ordinary case. Some calls order memory themselves, such as `clock_gettime` through `read_seqcount_begin`. Others don't, such as `times` (`kernel/sys.c:1064`), `prctl(PR_GET_DUMPABLE)` (`kernel/sys.c:2551`), and `newfstatat` by path on its way back (`fs/stat.c:82`, `lib/lockref.c:19`).
>
> ### Proposed change
>
> 1. Add `syncMem`, which is `drainMem` without `dcCvau` and `dcPending`: it raises the thread's views to the end of the log, clears its `xclb`, and cleans no cache.
> 2. Apply it in `KernelAnswer.send`, `receive` and `notify`, with the premise `prom ≡ []` that `drain` has. `notify` has to be there, since `getpid` and `gettid` answer through it. `getModifyNotify` appends a notice too and stays as it is: only a process that is ending uses it, after a drain.
> 3. Say that this is an assumption, in a comment at `syncMem` and a paragraph in `docs/adr/0001-008`. *(Paste the two texts of §4.)*
>
> A prototype on `d65f820` *(link `0001-018-sync-views.patch`)* passes `./check.sh` with no axiom or warning, and the four native `arm64` gates. `npm run test:npm` fails in Mode 2 with and without it (#255). With the prototype, thread 1's `LDAR` in the run above can't give 0. The prototype changes `Machine/Step`, `Exec/Interp`, `Proofs/{Interp,Lent,Fair,Subset,Smoke}`, the generated `Proofs/Unfold`, and the demo's `ProofInfra/{Sees,Plan,Syscall}`. No headline theorem changes its statement. `KernelAnswer.send`, `receive` and `notify` gain a premise, so a proof that takes those steps apart has to change.
>
> ### What it costs
>
> The model stops covering some real runs. With acquire and release accesses these are runs in which a call misses another thread's effect, or a later load overtakes the call. The paragraph lists the calls that we know of. There may be others. With plain accesses they include `SB+svc-erets` for any call.
>
> ### Not part of this
>
> `drainMem` itself claims that every data cache is clean to the Point of Unification, also for ordinary rows that run no `DC CVAU`. That is a bug with sources (`CTR_EL0.IDC`, p. D24-8814), and gets an issue of its own.
