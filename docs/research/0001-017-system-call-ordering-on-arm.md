# Research: What a system call orders on Arm (Blocker B)

- **Ticket**: [Establish whether Arm lets a thread miss an earlier store after a system call (Blocker B)](https://github.com/zeroae/rattle/issues/17)
- **Parent Map**: [Map: Verified AArch64 (aarch64-linux) backend for Rattle](https://github.com/zeroae/rattle/issues/1)
- **Bears on**: [ADR-0001-005](../adr/0001-005-aarch64-umpromising-drf-sc-refinement.md), notes [0001-004](0001-004-concurrency-refinement-vs-umpromising.md) §5.2, [0001-014](0001-014-antt-aarch64-compliance-audit.md), [0001-015](0001-015-refinement-model-aarch64-bridge-lemmas.md) B-A and B-B
- **Sources**:
  - Arm ARM, DDI 0487 **N.a** (2026). Sections and pages below are of that issue.
  - herdtools7, tag `ArmARM-N.a-concurrency` (`d23efd27bbd1`), `herd/libdir/aarch64.cat` and `aarch64hwreqs.cat`. The tests ran in `herd7` 7.59, whose own copies of these two files are the same.
  - Linux v6.18, commit `7d0a66e4bb90`. Paths below are in that tree.
  - Simner et al., [*Relaxed exception semantics for Arm-A (extended version)*](https://arxiv.org/abs/2412.15140), called "the paper" below. Its hardware counts are its authors', not ours.
  - `zeroae/antt-aarch64` at `09861b7` (v0.1.0), read only. "The model" below is its `AArch64User`.
- **Tests**: [`0001-017-litmus/`](0001-017-litmus/), with `run.sh` for `herd7` and `hw.c` for real cores
- **Status**: Facts settled. The owner chose B with D (§5) on 2026-12-31, and [0001-018](0001-018-system-calls-order-memory-assumption.md) has the details. Nothing has been filed upstream.

## Answer

**Yes, Arm lets it.** A thread that has just made a system call may still read a value older than a store that another thread made before its own earlier call. `SVC` and `ERET` are Context Synchronization Events, but such an event is no memory barrier. ADR-0001-005 and note 0001-014 gave that as the ground for Blocker B when this note was written, and it doesn't support it.

What follows for the planned fix, `drainMem` at `KernelAnswer.send` and `KernelAnswer.receive`:

1. **It is stronger than the hardware.** It forbids outcomes that Arm allows, and that the paper's authors saw on real cores for plain accesses.
2. **It is also incomplete.** The model answers `getpid`, `gettid` and `rt_sigprocmask` through `KernelAnswer.notify`, not `send` or `receive`, and Rattle's trace shows all three. So the fix misses the ADR's own example, `getpid`.
3. **It claims a cache clean that nothing performs.** `drainMem` also moves `dcCvau`, as if `getpid` had cleaned every data cache to the Point of Unification.
4. **For `clock_gettime` by `SVC` the order does hold on v6.18**, if the store is a release or a `*AL` atomic. The kernel's clock code provides it, not the exception. The vDSO doesn't.
5. **The order can be seen, and isn't ensured, for a few getters** that read another thread's setting without a lock, such as `prctl(PR_GET_DUMPABLE)`, `getpgid` and `times`.

The proof still needs some rule here. Without one, the trace can order two calls against the values that the threads read, and MIR has no such run (0001-004 §5.2). §5 lists the ways out.

## 1. What `SVC` and `ERET` order

**A Context Synchronization Event** (Glossary, p. 17573) makes earlier changes to context, such as system registers, take effect for later instructions. The entry says nothing of when the thread's own stores reach other observers, or of when later loads see other threads' stores. Exception entry and return are such events unless `FEAT_ExS` is there and `SCTLR_EL1.EIS` or `EOS` is 0.

**The formal model agrees.** By "Instruction-fetch-barrier-ordered-before" (B2.3, p. B2-285), such an event orders what follows it only after one of these:

- an earlier *read*, with a control, address or pick dependency before the event,
- a page-table or tag read that an earlier access makes for itself,
- a `DSB` before the event.

`aarch64hwreqs.cat:76-90` has the same list. A store before the `SVC` is in none of them, though the walk for its address is, so `STLR; SVC; LDR` has no order from the exception. `STLR; …; LDAR` is ordered, but by the rule for release and acquire (B2-288), with or without an `SVC`.

**The paper** says it outright (§3.2.1): "Exception boundaries do not act as memory barriers, so loads and stores may be executed out-of-order over an exception entry or an exception exit or the composition of both". Its counts (seen / runs):

| Test | Cortex-A53 | Cortex-A72 | Cortex-A76 | Cortex-A73 |
|---|---|---|---|---|
| `MP+svc-eret+addr` | 52 / 1M | 0 / 19M | 2 / 11M | 13K / 17M |
| `SB+svc-erets` | 22K / 1M | 7.8K / 18M | 38 / 11M | 9.9K / 16M |
| `MP+dmb+svc-eret` | 0 | 0 | 0 | 0 |

The last is allowed, but they never saw it. That is the shape for a thread that calls and then loads, so for *loads* moving ahead of a call we have the architecture's permission and no sighting.

### Litmus tests

```sh
HERD7=/path/to/herd7 docs/research/0001-017-litmus/run.sh   # herd7 7.59, its default aarch64.cat
```

`herd7` was installed without root, by `opam install herdtools7` under a user-space opam. Every test finished. "Allowed" is herd's `Sometimes`, and "forbidden" its `Never`. In each, the outcome asked about is the bad one.

| Test | Shape | Result |
|---|---|---|
| `SB+svc-erets` | `STR x; SVC; LDR y` ‖ `STR y; SVC; LDR x` | allowed |
| `MP+svc-eret+addr` | `STR x; SVC; STR y`, seen out of order | allowed |
| `MP+dmb+svc-eret` | `LDR y; SVC; LDR x`, done out of order | allowed |
| `CLK+arch` | clock, with only `SVC; ISB; read clock; ERET` | allowed |
| `CLK+stlr-svc618` | `STLR`, clock by `SVC` as v6.18 reads it | **forbidden** |
| `CLK+str-svc618` | the same with a plain `STR` | allowed |
| `CLK+stlr-vdso618` | `STLR`, clock by the vDSO | allowed |
| `CLK+swpal-vdso618` | `SWPAL`, clock by the vDSO | forbidden |
| `CLK+stlr-jiffies` | `STLR`, then `times` | allowed |
| `SB+stlr-svcget+svcset-ldar` | `STLR x; get k` ‖ `set k; LDAR x`, `k` read without a lock | allowed |
| `SB+stlr-svcget.acq+svcset-ldar` | the same, with `k` read by `LDAR` | forbidden |
| `SB+stlr-svclock+svclock-ldar` | the same, with both under one spinlock | forbidden |
| `SB+stlr-dmb-svcget+svcset-ldar` | lockless, `DMB ISH` before the call | forbidden |
| `SB+swpal-svcget+svcset-ldar` | lockless, `SWPAL` for the store | forbidden |

What they can't model:

- **The system call.** herd takes the exception and runs a short handler. The handler has only the accesses that we copied from the kernel's source, not the rest of its path.
- **The trace.** herd has no notion of the order of two calls that share no memory, such as two `getpid`s. No litmus test can say which came first.
- **The clock.** `c` is a memory location that a third thread advances. A real counter read is no Memory Effect, may be early and out of order (D12.2.2, p. D12-8130), and gives real time. `CNTVCTSS_EL0` isn't modelled either.
- **Lock waiting.** The spinlock test tries once, and drops runs that fail to get the lock.
- **Liveness.** herd looks only at finite runs.

### On our own hardware

`hw.c` runs the shapes on this machine: a DGX Spark (Cortex-X925 and A725) with Linux 6.17, not 6.18. With 1,000,000 rounds of each shape on each of three core pairs:

| Shape | T1 had the later time and missed `x` |
|---|---|
| no call on either side (control) | 78,729 / 20,941 / 35,143 |
| `STLR` + vDSO clock | 63,274 / 0 / 53,525 |
| `SWPAL` + vDSO clock | 0 / 0 / 0 |
| every shape with a real `SVC` | 0 / 0 / 0 |

The vDSO row confirms that a real thread can miss a store from before an earlier clock reading, by over 500 ns. **The `SVC` row is no evidence of order.** On these cores a call waits for pending stores: its median time rises from 128 to 256 ns when four stores miss the cache, as with a `DSB`. We didn't find what causes that, so another kernel or core may differ. The evidence that calls can be overtaken is the paper's.

## 2. What Linux v6.18 adds

**Entry and exit run no barrier in the ordinary case.** `el0_svc` (`arch/arm64/kernel/entry-common.c:740`) and `kernel/syscall.c` have none, and `kernel_entry` has at most an `ISB`. These options and errata add one:

| Where | Barrier | When |
|---|---|---|
| `entry.S:350` | `dsb sy` | pseudo-NMIs, on a GIC that needs it |
| `entry.S:453` | `tlbi; dsb nsh` | the `SPECULATIVE_UNPRIV_LOAD` erratum (A510, A520) |
| `entry.S:159`, `asm/mte.h:268` | `dsb ish`, `dsb nsh` | asynchronous MTE checks, and KASAN with hardware tags |
| `entry.S:636` | `dsb nsh` | the Falkor erratum |
| `asm/assembler.h` (`sb`) | `dsb nsh; isb` | the Spectre-BHB loop, on a core without `FEAT_SB` |
| `kernel/context_tracking.c:91` | a fully ordered atomic | `nohz_full` CPUs |

No model of "Linux on Arm" may count on them. The `sb` after `eret` never runs architecturally.

**What the `Locking.never` calls run themselves** depends on the call, as §3 shows. Upstream's comment on `Locking` (`External/Signature.antt:174`) says whether a call "runs a barrier/lock before it acts, which makes earlier stores of the caller reach memory". So `never` is right for these rows, and the model's 0.1.0 behaviour is the faithful one.

## 3. Where the difference can be seen

### The clock example

T0 runs `STLR x=1; clock_gettime` and T1 runs `clock_gettime; LDAR x`. Can T1 get the later time and still read `x=0`?

- **By the architecture alone, yes** (`CLK+arch`).
- **By `SVC` on v6.18, no.** `ktime_get_ts64` (`kernel/time/timekeeping.c:955`) starts with `read_seqcount_begin`, which is an `LDAR` (`include/linux/seqlock.h:211`). T0's `STLR` comes before that `LDAR`, by the release-acquire rule. A branch and the `ISB` before the counter then order the reading after it. On T1, a fake dependency and `DMB ISHLD` order the reading before the `LDAR x`.
- **By the vDSO, yes.** It reads the sequence count with a plain load and `DMB ISHLD` (`include/vdso/helpers.h`), and nothing orders an `STLR` before a plain load.
- **After a plain `STR`, yes**, even by `SVC`. A race-free program can't look at `x` this way.

So ADR-0001-005 is right to call `clock_gettime` by `SVC` and skip the vDSO, though it doesn't give this reason.

### The other calls

An order between threads can be seen only if one call reads what another thread changes. A call then acts as an ordered point if the kernel takes a lock, or uses an acquire, before it reads. The model has 166 `lockless` rows for 90 calls (`External/Rows.antt`).

> **This list is incomplete.** It covers only `lockless` rows, and mostly the order between a caller's earlier store and what the call reads. [0001-018](0001-018-system-calls-order-memory-assumption.md) §3 adds the other side, a load that overtakes a call's answer. `newfstatat` and `statx` by path allow that, though their rows take a lock.

Read from the source of the calls that Rattle can name:

| Group | Calls | Order seen? | Ensured on v6.18? |
|---|---|---|---|
| Own or constant data | `getpid`, `gettid`, `getrandom`, `getcpu`, `clock_getres`, user and group ids, a thread's own `prctl` settings | no | doesn't matter |
| Clocks behind the sequence count | `clock_gettime`, `gettimeofday`, `sysinfo` by `SVC` | yes | **yes**, by `LDAR` |
| Same lock on both sides | `uname`/`sethostname`, `prlimit64`, `sched_getaffinity`, `sched_rr_get_interval`, `flock`, `semctl`, `splice`/`tee`, `ioprio_get`, `clock_settime` | yes | **yes**, by the lock |
| Sequence count, but not a clock | `getcwd` (`fs/d_path.c:382`) | yes | **yes**, by `LDAR` |
| Full atomic | `umask` (`xchg`) | yes | **yes** |
| Lockless getters | `prctl(PR_GET_DUMPABLE)` (`sys.c:2551`), `getppid` (`1016`), `getpgid` (`1187`), `getsid` (`1229`), `getpriority`, `sched_getscheduler`, `sched_getparam`, `sched_getattr`, `capget` of another thread | yes | **no** |
| Clocks with no order | `times` (`sys.c:1064`, plain `jiffies`), the CPU clock of a sleeping thread | yes | **no** |

A `getrusage` total comes from another sequence lock, and a running thread's own CPU clock takes the run queue's lock. We didn't trace those two, or the calls that Rattle can't name, far enough to put them in the table.

## 4. What else `drainMem` claims

`drainMem` (`Machine/Step.antt:124-134`) does three things: it raises all of the thread's views to the end of the log, clears `dcPending`, and raises the **global** `dcCvau` to the end of the log for every address.

- **The cache claim is false.** We found no `DC CVAU` on the path of these calls. Whether a clean is needed at all is up to the chip: with `CTR_EL0.IDC` = 0 it is (p. D24-8814). With the drain, a JIT that makes any system call could skip its `DC CVAU` and still be correct in the model. Rattle's files have no writable code (`HasNoWritableCode`), so Rattle's own theorem wouldn't notice. Other users of the model would.
- **Raising the views to the end of the log is more than the proof needs.** The calling thread then sees *every* store, even a plain one that nobody released.
- **0.1.0 already claims part of this.** Rows that aren't `never` run the same `drainMem`, with the same cache claim. `UserStep.svc` also asks that the thread have no open promise, which rules out `MP+svc-eret+addr`, an outcome that the paper saw. We read that from the rule and didn't check it in AnTT. A race-free program can't see it.

## Trying to refute both sides

**"The drain is too strong."** Two arguments against, each partly right:

- *Rattle's theorem lets a call return anything.* Its world, `outside`, puts no tie between two replies. So when a getter returns an old value, some other order of the same calls explains the run. This holds as long as nothing fixes the order in the trace. It fails for a world with state (`linux/lemmas/AnyWorld.antt`), and for a claim that trace positions follow real time, as x86-64's does (`x86-model/x86-user/docs/CLAIM.md`, rule 1). Upstream has no such document for AArch64, so today nothing says what its trace promises about a real run.
- *The kernel orders it anyway.* True for the clock by `SVC` and for calls that share a lock. False for the last two groups in §3.

So it is too strong, though less often than the architecture alone suggests.

**"The drain is harmless."** Refuted, on three counts: the lockless getters and `times`, where a program can see an outcome that the model would rule out; the cache clean; and plain accesses, which concern users of the model other than Rattle. For a Rattle program under `outside`, we found no wrong conclusion that it leads to.

## The planned fix misses `getpid`

In `Linux/Syscalls.antt:144-145` the model answers `getpid` and `gettid` itself, by `KernelReq.notify (Notice.answered …)`. The step for it, `KernelAnswer.notify` (`Machine/Step.antt:870`), leaves memory as it is, and so do `sched_yield` and `rt_sigprocmask`. Rattle's `add_event` (`rattle/compiler/backend/refinement/linux/specs/Observe.antt`) turns the notices of `getpid`, `gettid` and `rt_sigprocmask` into a request and a reply in the trace.

So with a drain only at `send` and `receive`, the example in 0001-004 §5.2 and 0001-014 still goes through: `STLR x=1; write` ‖ `getpid; LDAR x`, with `x=0`. Any fix that synchronizes at trace events has to cover `notify` too. We found this by reading. [`BlockerB.antt`](0001-014-counterexamples/src/BlockerB.antt) has since shown in AnTT that the model has this run, with `getpid` answered by `notify`.

## 5. Ways to close the proof

MIR runs calls and `SeqCst` accesses one at a time, in one order that the trace shows. Step 1 of ADR-0001-005 therefore needs a rule that ties the order of calls to the order of atomic accesses. "TCB" is what a reader has to trust: the model, the theorem's statement, and MIR. The second column is our reading of the plan. None of these had been tried in AnTT when this was written. B has since been ([0001-018](0001-018-system-calls-order-memory-assumption.md) §1).

| | Option | Closes the proof? | Cost | Effect on the TCB |
|---|---|---|---|---|
| A | **As planned**: `drainMem` at `send` and `receive` | No, it misses `notify` | 5 upstream proof files (`Fair`, `Interp`, `Lent`, `Smoke`, `Subset`) | Adds the order claim and a false cache claim, with no source for either |
| B | **Synchronize views only**, at `send`, `receive` and `notify`, leaving `dcCvau` alone | Yes | As A, plus one step | Adds the order claim. False for the last two groups in §3 |
| C | **B through a ghost location**: each call reads and writes one more location as an `*AL` atomic would, so it passes on only what its thread released | Yes. It is one more ordered access in the reduction | More than B: new state in the machine, so more of upstream changes | Narrower than B: no claim about plain stores. Same gap for those two groups |
| D | **State the assumption**, with B or C: "a load after a call doesn't miss what was released before an earlier call returned", naming the calls for which v6.18 doesn't ensure it | With B or C | A paragraph in `DETAILS.md`, and one upstream | Same as B or C, but said openly. x86-64 does this: U13 |
| E | **Make it a premise of Rattle's theorem**, with the model as it is | Yes | No upstream change. A new premise in `RunsAs`, for reachable states and for whole runs | The model stays faithful. The theorem says less, and AArch64's differs from x86-64's |
| F | **Compare traces up to reordering**: calls of different threads may swap if neither can see the other | Yes for the first group in §3. The others need B–E as well | Large: a relation on traces, a proof that such calls commute, and new links to every spec that reads a trace | No false claim, but a weaker theorem. A spec could no longer say that one thread's `getpid` came before another's `write` |
| G | **Weaken MIR**: a `SeqCst` load may miss a store from before a call | Yes | Large: MIR's semantics, the proof rules, and `std`'s proofs, for both targets | Changes trusted semantics, and x86-64 loses a guarantee that it really has, unless the rule depends on the target |
| H | **A rule only for clocks**, sourced from v6.18's `LDAR` | No. `getpid` and the rest stay open | Small | True as stated, for `SVC` and not the vDSO |
| I | **Sync only the rows whose kernel path orders them** (groups 2–5 in §3) | Only if the rest are covered by E or F, or dropped from AArch64's table | One column in the upstream table, with a kernel source for each row | The most faithful of the upstream changes |
| J | **Barriers in our code**: `SWPAL` or `STLR; DMB ISH` for a `SeqCst` store | Not alone. In the model no barrier makes a thread see another's store that it has no other link to | Slower stores | None. It makes D's assumption true of the lockless getters and of the vDSO clock (herd: forbidden), but not of `getpid`, whose order no memory shows |

**What x86-64 does.** Its model has no drain at these calls. It doesn't need one: a `SeqCst` store there is an `XCHG`, which has reached memory before the call starts, and a load takes its value at one step from a single memory. That second half is itself an assumption, and is written down. U13 in `CLAIM.md` ends the claim if "Linux or a device visibly misses or overtakes an effect of a world call", and `DETAILS.md` adds that if the world's "clock has state, the model also assumes that no load visibly overtakes a reading (U13)". `DETAILS.md:86` says that reading a clock "isn't a fence, so a later load may run first". So for x86-64 Rattle already rests on D for loads, when the world's clock has state. AArch64 would need it for every call, and for stores too.

**An upstream rule limits A, B and C.** `antt-aarch64`'s `CONTRIBUTING.md` wants a primary source for a behavioural issue: the Arm ARM with herdtools7 for memory, and Linux v6.18 for calls. No source that we found says that a call by itself orders memory, and the paper says that it doesn't. So such a change would have to be filed as a deliberate assumption, not as a bug in the model.

**Recommendation, which the owner took: B with D.** It is the smallest change that closes the proof as ADR-0001-005 plans it, it drops the false cache claim, and the assumption is of a kind that x86-64 already makes. Its price is a model that rules out an outcome Arm allows for a few getters. If that is too much, E keeps the model honest at the price of a premise in Rattle's own theorem.

## Blocker A's sources

When this note was written, 0001-014 rested Blocker A on `aarch64.cat` ("liveness counterpart to finite `co` predecessors") and on "Arm ARM `B2.3`".

- **`aarch64.cat` has no such rule.** Neither it nor `aarch64hwreqs.cat` speaks of liveness, fairness or finite time, and herd looks only at finite runs. It gives a coherence order, and nothing about when a store is seen.
- **The Arm ARM does have it, elsewhere.** B2.10.1 (p. B2-331): "An Explicit Memory Write Effect to a memory location with the Normal attribute completes in finite time." By B2.4.2 (p. B2-298), a write is complete when any read of the location, by any observer in the domain, gets that write or a later one.

Together the two say that a spinning thread stops missing a finished store, which is what Blocker A asks for. **Blocker A stands, on B2.10.1 with B2.4.2.** They sit outside the formal model (B2.4 is titled "Additional ordering requirements outside of the scope of the formal concurrency model"), so upstream's rule of citing `B2.3` with `aarch64.cat` can't be met to the letter.
