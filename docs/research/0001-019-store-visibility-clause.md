# Research: The clause that makes finished stores visible in a fair run (Blocker A)

- **Ticket**: [Write the clause that makes finished stores visible in a fair run (Blocker A)](https://github.com/zeroae/rattle/issues/19)
- **Parent Map**: [Map: Verified AArch64 (aarch64-linux) backend for Rattle](https://github.com/zeroae/rattle/issues/1)
- **Builds on**: [0001-004](0001-004-concurrency-refinement-vs-umpromising.md) §5.1, [0001-014](0001-014-antt-aarch64-compliance-audit.md) §2 and §3, [0001-017](0001-017-system-call-ordering-on-arm.md)
- **Prototype**: branch [`prototype/rattle-19-store-visibility`](https://github.com/zeroae/antt-aarch64/tree/prototype/rattle-19-store-visibility) of `zeroae/antt-aarch64`, at `c1f9870`, from `main` at `d65f820`. Paths below without a repository are in it.
- **Sources**: Arm ARM DDI 0487 N.a, read in the PDF. Page numbers are its own.
- **Status**: Proposed. The clause is a trusted definition, so its final wording is for the owner, who hasn't settled it yet. Nothing has been filed upstream.

## Answer

**`Closed-Fair` gets a fifth clause, `completes`: from some time on, a thread that loads a byte gets the newest store to it that had finished by time `t`, or a later one.**

1. **Upstream can prove it.** `FairRunExists`, `SubsetSuffices` and everything else in `aarch64`, `aarch64-user` and `aarch64-demo` check with the clause, with no axiom, hole, warning or `--step-limit` (§2).
2. **It does its job.** The run of Blocker A isn't fair any more (§3).
3. **It isn't too strong.** It rules out no finite behaviour. The endless runs that Arm allows and we tried stay fair (§3).
4. **Rattle can use it.** It gives Rattle's own `to_writes` in the same shape, and the bound that an infinite run needs to be put in SC order (§4).
5. **It fits with Blocker B's patch**, after a change to one upstream proof (§5).

## 1. The clause

In `aarch64-user/AArch64User/Machine/Properties.antt`:

```
-- The bytes that a thread's next step loads: those of a load, or of an atomic instruction. What the
-- kernel reads for a call, and what is fetched as code, are not among them.
unfoldable pub Thread-loads : {I : Interface} {κ : Type 0} → Thread I κ → Loc
Thread-loads (running _ _ (step (reqLoad loc _ _ _ _) _)) = loc
Thread-loads (running _ _ (step (reqRmw loc _ _ _ _ _ _) _)) = loc
Thread-loads _ = []
```

and in `Closed-Fair`:

```
  -- From some time on, a thread that loads a byte gets the newest store to it that was finished by
  -- time `t`, or a later one (Arm ARM DDI 0487 B2.10.1, B2.4.2). It did so if that store's time is
  -- at most the thread's `coh` after the load.
  pub completes : (t : ℕ)
      → (u : ℕ) × ((n i : ℕ) (a : PAddr)
          → u ≤ n
          → (label n).activity ≡ Activity.progress i
          → Memᴰ a (Thread-loads (Threads-get (state n).threads i))
          → (readByteLatestFulfilled (state t).mem a).1
            ≤ get (get (state (suc n)).mem.local (Agent-thread i)).coh a)
```

**How it reads.** `state t` is any state of the run. `readByteLatestFulfilled` is upstream's own function for the newest store to `a` that isn't an open promise, and `.1` is that store's time in the log. Step `n` is a load of `a` by thread `i`. After it, `coh a` is at least that time.

**Why `coh` after the step.** A step's label doesn't say which store a load got. `coh` does, and exactly: a load gets a given store or a later one if and only if that store's time is at most `coh` afterwards. This is proved, for loads (`load_exact`) and for atomics (`rmw_exact`, for the stores of other threads).

**What it asks nothing of:**

- a thread that is blocked or has ended, or whose next step isn't a load
- a load that faults or is interrupted, since only an answered load is a `progress` step there
- a store that is still an open promise. `drains` finishes those, and then the clause applies.
- what the kernel reads for a system call, and instruction fetch

**Why Arm promises it.**

- B2.10.1 (p. B2-331): "An Explicit Memory Write Effect to a memory location with the Normal attribute completes in finite time."
- B2.4.2 (p. B2-298) says what complete means: "Any Memory Read Effect to the same Location by an observer within the shareability domain will be such that either Reads-from-memory E1 or Reads-from-memory a Memory Write Effect that is Coherence-after E1."

So each store is missed by the loads before some moment, and only finitely many loads come before a moment. Finitely many stores have finished by time `t`. So finitely many loads miss any of them, and `u` comes after the last. This counts loads and not when they ran, so it doesn't depend on how the model interleaves the threads. That is also why one `u` may serve all threads and bytes.

**B2.3 and `aarch64.cat` say nothing about it.** They judge one execution by the order of its effects (B2.3.9). A load that gets an old store only adds an edge from that load to the newer store, and endlessly many of them break no rule. herd looks at finite executions only. B2.4 is headed "Additional ordering requirements outside of the scope of the formal concurrency model".

The same idea is known as *memory fairness*: Lahav, Namakonov, Oberhauser, Podkopaev and Vafeiadis, [*Making Weak Memory Models Fair*](https://arxiv.org/abs/2012.01067) (OOPSLA 2021), ask that each event has finitely many before it in an extended coherence order. We have read only its abstract. It is background and not a source for the clause.

## 2. What is proved, and what is only argued

**Proved in AnTT**, with no axiom or hole:

| Theorem | Where | It says |
|---|---|---|
| `FairRunExists` | `Proofs/Fair.antt` | Its statement is as before, and the runs now meet `completes` |
| `fair_extends` | same | Every finite run goes on to a fair one, with the same steps |
| `SubsetSuffices` | `Proofs/Subset.antt` | Its statement is as before |
| `notFair` | `prototype/rattle-19/src/BlockerA.antt` | The run of Blocker A isn't fair. `fair_before` has the four old clauses for it. |
| `fair`, `notFloor` | `Never.antt` | §3 |
| `fair`, `gets` | `While.antt` | §3 |
| `blocked_owes` | `Clause.antt` | A blocked or ended thread's next step loads nothing |
| `load_exact`, `rmw_exact` | same | `coh` after the step tells what was loaded |
| `settled`, `misses` | same | §4 |
| `linear`, `linearByRank`, `bound_needed` | `Order.antt` | §4 |

**Only argued:**

- That hardware keeps the clause, from the two sections above. No proof can show it.
- `rmw_exact` for a thread's own stores. They are at most its `coh`, so an atomic can't miss one.
- `settled` takes as given that devices never make promises. The model has no step in which one does.
- Step 1 of ADR-0001-005 itself (§4). Nobody has built that proof.

## 3. Not too weak, and not too strong

**The run of Blocker A** is the one of [`BlockerA.antt`](0001-014-counterexamples/src/BlockerA.antt): thread 0 stores 1 with `STLR`, and thread 1 loads 0 for ever with `LDAR; CBZ`. It has all four old clauses, and not the new one.

**Runs that Arm allows:**

| Run | Stays fair? |
|---|---|
| Any finite run, with any old values in it | Yes. Proved (`fair_extends`). |
| A thread loads the old value three times after the store has finished, and then the new one | Yes. Proved for a concrete program (`While.antt`). |
| A thread loads the old value, never loads the address again, and runs on for ever | Yes. Proved for a concrete program (`Never.antt`). |
| A thread is blocked, or has ended | The clause asks nothing of it. Proved for every state (`blocked_owes`). We built no separate run, but in both programs threads 2 and up don't exist, and the model treats a thread that has ended in the same way. |

What goes are endless runs in which endlessly many loads miss one finished store.

## 4. Can Rattle use it?

`RunsAs.is_allowed` takes a `Run-Fair` run and has to give a fair MIR run. ADR-0001-005 does this in two steps. In step 2 every load is up to date, so MIR's `to_writes` holds trivially there. **The clause's work is all in step 1**, which puts the steps of the run in a sequentially consistent order.

In an infinite run that order must still be a run: step 0, step 1, and so on, with each step at a finite place. A load that misses a store has to come before the store. If endlessly many loads miss it, the store never gets its turn.

**Proved:**

- **`bound_needed`, `no_order`**: no such order exists unless, for each step, there is a bound on the steps that have to come before it. So some clause of this kind is needed.
- **`misses`, `settled`**: the clause gives that bound. `settled` covers every store that is in the log at time `t`, finished or not, for all threads and bytes at once. That is the shape of MIR's own `IsFair.to_writes` ("From some time on, no write that has been made by now is passed over").
- **`linear`, `linearByRank`**: given the bound, the order exists. `linear` needs finitely many threads and no cycle. `linearByRank` needs only that whatever has to come first has a smaller rank, or the same rank and an earlier step. The time in the log is the natural rank, and it puts no limit on the number of threads.

**Argued, and left to the spec that builds step 1:**

- that the order of atomics, `fence`s and system calls follows the time in the log. 0001-004 §7 (option 1) argues this, and it needs Blocker B.
- that a store promised early and finished late is bounded by `drains`
- that running the steps in the new order is a run of the `Process` machine
- the finite part of DRF

None of these needs more from fairness, as far as we can see.

**The bound has to be a number.** AnTT's proofs are constructive. A clause that says only "a thread that goes on loading the byte sees the store at some point" is as good in classical logic, for any one thread. It gives no `u`, so Rattle couldn't build the order from it.

## 5. Together with Blocker B

We applied [`0001-018-sync-views.patch`](0001-018-sync-views.patch) on top of the prototype. That patch doesn't have all of Blocker B: on 2027-01-01 the owner decided that `KernelAnswer.spawn`, `fork` and `forkOutside` synchronize the calling thread too, with the premise `prom ≡ []`. antt-aarch64#264 is building that part, and its branch wasn't pushed when we checked. So the results below are for the patch **without** it.

- **The text merges cleanly, but the proofs don't check straight away.** In `Proofs/Visible.antt`, which is new, `extends_kernelAnswer` takes the kernel's steps apart, and three of those gain a premise. It needs five changed lines. They are in `prototype/rattle-19/with-blocker-b.patch`. The clause itself doesn't change.
- **With those lines, all of `./check.sh` passes** on the two together: 5,626, 4,259 and 858 declarations, and 14 negative controls.
- **The runs of §3 hold there too**, after one move of their schedule is changed. So does [`Control.antt`](0001-014-counterexamples/control/Control.antt), the control for Blocker B.

- **Argued, not checked: the part for `spawn` and `fork` changes nothing in the clause.** It raises the calling thread's views and adds a premise. It writes no store, and the clause speaks only of stores and of what a load gets. We expect `extends_kernelAnswer` to need a new pattern for each of the three, as it did for `notify`, `send` and `receive`.

Whichever change lands second has to carry those lines, and has to run `./check.sh` on the two together. [antt-aarch64#264](https://github.com/zeroae/antt-aarch64/issues/264) is being built now, so that will probably be this one.

## 6. Other wordings

| | Wording | What it lets through or rules out | Verdict |
|---|---|---|---|
| **A** | **As in §1** | Rules out only runs in which endlessly many loads miss one finished store | **Recommended** |
| B | Each thread's *views* pass each finished store sooner or later, unless the thread is blocked (the first sketch in 0001-004) | **Rules out a run that Arm allows**: a thread that runs on and never loads the address again. `notFloor` proves it. | No |
| C | Sooner or later each load reads at a time at or after the end of the log at `t` (the second sketch in 0001-004) | Rules out loads that got the right store: that time is a choice inside a step, and appears in no state or label. It would have to be added to the machine. | No |
| D | A thread that loads a byte again and again sees each finished store at some point | The same runs as E, by classical logic | No. It gives no bound, so Rattle can't use it (§4). |
| E | As A, with a bound for each thread and byte of its own | The same as A while the number of threads is limited. In a run with endlessly many threads, its text also lets each new thread miss the same old store once. | Possible, and it claims a little less. But in such a run endlessly many loads have to come before one store, and then no SC order exists (§4). |
| F | As A, for all stores in the log, open promises too | The same as A, because of `drains` | No. It reads as if Arm promised something of a store that hasn't been made yet. |
| G | As A, and also for what the kernel reads for a system call, such as a futex word | Rules out a little more: a kernel that misses a finished store for ever | No. It needs the kernel's address translation inside a trusted definition, and Rattle doesn't need it. |

**G is the one real choice of scope.** Linux reads the user's memory with Arm's own load and atomic instructions, so the rule holds for them too, and A claims less than is true. The model drains a thread's views before most of these reads. A can be widened later, and no proof that uses it would break.

## 7. Gates

On the prototype, natively on arm64:

| Gate | Result |
|---|---|
| `./check.sh`, which uses no cache | Passes. 5,626 declarations in `aarch64`, 4,251 in `aarch64-user` and 856 in `aarch64-demo`, none rejected, no axiom or warning. All 14 negative controls are refused. |
| `tools/diff-harness/run.py --ci` | Passes, 0 mismatches in 80 encoding classes |
| `tools/a64-spec/audit.py --offline --all` | Passes, 82 classes and 3,480 probes, 0 unexpected |
| `tools/a64-spec` unit tests, `gen_tables.py --check` | Pass, 34 tests |
| `tools/check-uapi/run.sh` | Passes, 0 mismatches |
| `tools/demo-compile/smoke-test.sh` | Passes, 11 ELF tests |
| `npm run test:npm` | **Fails** in Mode 2, in the same place as on unchanged `main`: [antt-aarch64#263](https://github.com/zeroae/antt-aarch64/issues/263) |
| `prototype/rattle-19/run.sh`, and with `--with-blocker-b` | Pass, 214 declarations, no cache |

`audit.py` failed once, when `ANTT_BIN` named the Claude plugin's wrapper script: part of one shard's output was missing. With the checker that CI uses it passes.

## 8. Draft of the upstream issue

Not filed. It rests on the wording that the owner chooses. `isa-bug.yml` fits best, since the gap is one of the memory model. It asks for a component, an Arm reference, the place and divergence in the model, and a reproduction.

**Title**: `fix(aarch64-user)!: a fair run may miss a finished store for ever`

> **Authoritative Arm reference**
>
> Arm ARM DDI 0487 N.a:
>
> - B2.10.1 (p. B2-331): "An Explicit Memory Write Effect to a memory location with the Normal attribute completes in finite time."
> - B2.4.2 (p. B2-298), on when a Memory Write Effect E1 is complete for a shareability domain: "Any Memory Read Effect to the same Location by an observer within the shareability domain will be such that either Reads-from-memory E1 or Reads-from-memory a Memory Write Effect that is Coherence-after E1."
>
> `CONTRIBUTING.md` asks for B2.3 with `aarch64.cat` on the memory model. Neither says anything here: they judge the order of effects in one execution, where a load of an old value is allowed however often it happens, and herd looks only at finite executions. B2.4 is headed "Additional ordering requirements outside of the scope of the formal concurrency model". The rule is about the processor, so there is no Linux source to give.
>
> **Model location and divergence**
>
> `Closed-Fair` in `aarch64-user/AArch64User/Machine/Properties.antt`. Its clause `drains` has every promise fulfilled. No clause has a fulfilled store seen.
>
> - **Today**: thread 0 runs `STLR x = 1`. Thread 1 runs `LDAR x` until it isn't 0. There is a `Run-Fair` run in which the store is finished in state 55 and thread 1 loads 0 for ever. So `Total` holds of no program that waits for another thread in this way.
> - **Required**: a load after some time gets that store, or a later one.
>
> **Reproduction**
>
> AnTT accepts that run on 0.1.0 and on `d65f820`, from a `Start` of a 15-instruction program. *(Link `docs/research/0001-014-counterexamples` at its commit. `run.sh CHECKOUT` checks it, and `fair`, `stuck` and `notTotal` in `BlockerA.antt` are the theorems.)*
>
> **Proposed change**
>
> Add `Thread-loads`, the bytes that a thread's next step loads, and a clause `completes` to `Closed-Fair`. *(Paste the two definitions of §1.)*
>
> - It is stated with the thread's `coh` after the load, since a label doesn't say which store was loaded. `coh` tells it exactly. This is proved.
> - It asks nothing of a thread that is blocked, has ended or doesn't load, and nothing of an open promise.
> - It doesn't cover instruction fetch, or what the kernel reads for a system call.
> - Every finite run still goes on to a fair one.
>
> The prototype *(link `prototype/rattle-19-store-visibility`)* passes `./check.sh` with no axiom or warning, and the native `arm64` gates. `npm run test:npm` fails in Mode 2 with and without it (#263). `FairRunExists` and `SubsetSuffices` keep their statements. It adds `Proofs/Visible.antt`, and changes `Machine/Properties`, `Proofs/{Fair,Subset,Lib}` and the generated `Proofs/Unfold`.
>
> **Breaking**: `Closed-Fair` gains a field, so a proof that builds a fair run has to supply it. A proof that uses one gets more. It goes in 0.2.0 with #264. Whichever lands second has to adapt `extends_kernelAnswer` in `Proofs/Visible.antt`: `syncMem` in its `unfolding` line, and a new pattern for each kernel answer that gains a premise *(link `with-blocker-b.patch`, which has them for `notify`, `send` and `receive`)*.
>
> **Not part of this**: `Fair` in the bare-metal `AArch64.Proofs.Machine` has the same gap.
