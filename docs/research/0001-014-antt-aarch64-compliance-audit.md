# Research: `@zeroae/antt-aarch64` Compliance Audit (`CONTRIBUTING.md`, `AGENTS.md`, `GLOSSARY.md`, `docs/adr/`)

- **Ticket**: [Verify all @zeroae/antt-aarch64 touchpoints satisfy upstream CONTRIBUTING.md and AGENTS.md](https://github.com/zeroae/rattle/issues/14)
- **Parent Map**: [Map: Verified AArch64 (aarch64-linux) backend for Rattle](https://github.com/zeroae/rattle/issues/1)
- **Audited**: every ADR (0001-001 to 0001-010) and research note of `wayfinder/1` at `6944de96a`, `GLOSSARY.md` and the map. The first pass stopped at `a833ff4a4`, before the map was finished. This one reads all that changed since, and checks the first pass's own claims again.
- **Against**:
  - `zeroae/antt-aarch64` at `v0.1.0` (`c99723f`) and at `main` (`d65f820`), which is called "upstream" below. Only scratch copies were used, and nothing was filed or pushed there.
  - Arm ARM, DDI 0487 N.a. herdtools7 at its tag `ArmARM-N.a-concurrency`. Linux v6.18. glibc 2.39 and 2.42.
- **Status**: Complete. What we found is fixed in place, and no decision changes.

## Answer

1. **Both blockers now have a counterexample in AnTT**, accepted on `v0.1.0` and on `main` (§2). Each starts from `Start`, on a real ELF file. Before this, both were prose.
2. **Blocker A is an ordinary gap with a source**, though not the source that upstream's rule names. **Blocker B is an assumption that no source supports**, and its draft says so (§3).
3. **Blocker B's change can be filed now.** So can three of the six helpers. Blocker A can't be, since its new clause isn't written. Three helpers have no statement yet (§5).
4. **`main` fixes nothing that 0.2.0 is for.** It adds a breaking change that Rattle has to follow (§4).
5. **No text of ours relies on `drainMem`'s false cache claim** (§6).

## 1. What was audited

| Text | What it says about upstream | Result |
|---|---|---|
| ADR-0001-001, 002, 003; note 0001-003 | Starting at 0.1.0, the pin, the 16-file call table, rechecking on `AArch64User` | Unchanged since the first pass. The 16 files are the same on `main`. |
| ADR-0001-004; note 0001-005 | 272 calls, flags, struct sizes | Right |
| ADR-0001-005; notes 0001-004, 0001-015 | The 0.2.0 scope | **Fixed**: old text on the drain, and links to the counterexamples |
| ADR-0001-006; note 0001-010 | No crate loads both models. Addresses go up to `2 ^ 48`. | **Fixed**: the reason for the bound cited only the model, and the wrong constant for Rattle's files (§6) |
| ADR-0001-007 | The theorem, over 0.2.0's `Run-Fair` and its assumption | **Fixed**: the same source |
| ADR-0001-008, 009; note 0001-006 | Instructions, relocations, system calls | Right |
| ADR-0001-010; note 0001-016 | Names no version of upstream. Three facts about arm64. | **Fixed**: the three facts had no source |
| Note 0001-017 | What `SVC` and `ERET` order | Right. We read its Arm ARM pages, `aarch64.cat` and a sample of its Linux lines again. |
| Note 0001-018 | The change, the assumption, the draft issue | **Fixed**: five gaps in the draft (§3) |
| `GLOSSARY.md`, and both glossaries' lists of words to avoid | | No violation. The remaining hits are paths, names of types, and "Rust dialect". |

## 2. The counterexamples

They are in [`0001-014-counterexamples/`](0001-014-counterexamples/). To run them:

```sh
ANTT=/path/to/antt docs/research/0001-014-counterexamples/run.sh CHECKOUT            # both blockers
ANTT=/path/to/antt docs/research/0001-014-counterexamples/run.sh --control CHECKOUT  # CHECKOUT at d65f820
ANTT=/path/to/antt docs/research/0001-014-counterexamples/run.sh --helpers CHECKOUT  # H-1 to H-3
```

Each takes seconds and uses no cache. On `v0.1.0` and on `main`, 132 declarations are accepted and none rejected, with no axiom or hole.

**How they work.** `Setup.antt` builds an ELF file and the process that `execve` leaves, and drives upstream's own interpreter, `next`. `Sound.antt` turns what the interpreter does into steps of the machine, through upstream's proof `next_sound`. The world gives a new thread a number, and answers 1 to every other call.

### Blocker A: [`BlockerA.antt`](0001-014-counterexamples/src/BlockerA.antt)

Thread 0 runs `STLR x = 1` and then loops. Thread 1 runs `LDAR x` until it isn't 0, and would then end the process.

| Theorem | It says |
|---|---|
| `starts` | The run begins at a `Start` of this program |
| `fair` | The run is fair, by `Run-Fair` |
| `landed` | From state 55 on, the log holds thread 0's finished store |
| `stuck` | In every state the process still runs, and thread 1 is still in its loop |
| `notTotal` | So `Total` holds of this program for no postcondition |

The run is 55 steps and then a loop of 16, which comes back to the same state.

### Blocker B: [`BlockerB.antt`](0001-014-counterexamples/src/BlockerB.antt)

Thread 0 runs `STLR x = 1`, then `write`. Thread 1 runs `getpid`, then `LDAR x`.

| Theorem | It says |
|---|---|
| `starts`, `reached` | The state after 108 steps is `Reachable` from a `Start` |
| `events` | Its trace has `write`'s request and reply, and then `getpid` |
| `storedFirst` | The store was in the log before `write`'s request |
| `loaded` | Thread 1 has run its `LDAR`, which gave 0 |

**The control.** [`Control.antt`](0001-014-counterexamples/control/Control.antt) takes the same run up to the `LDAR`, on a copy with [`0001-018-sync-views.patch`](0001-018-sync-views.patch). There the load may give 1 and may not give 0. Without the patch it may give 0, and the same file is rejected.

**What they don't show.** They are about the model, and not about a program that Rattle compiled. That MIR has no such runs is still argued in [0001-004](0001-004-concurrency-refinement-vs-umpromising.md) §5, and not proved.

## 3. The citation rule

`CONTRIBUTING.md` wants a primary source for every "specification or behavioural issue":

| Area | Source |
|---|---|
| Memory model | Arm ARM `B2.3`, with `aarch64.cat`, `sail-arm` or `archsem` |
| `AArch64User` | Linux v6.18 source, and the Arm ARM where hardware meets the kernel |
| Proofs, demo, tooling | A concrete AnTT counterexample, or a command that fails |

### Blocker A fits the rule's purpose, and not its letter

- **The source.** DDI 0487 N.a, B2.10.1 (p. B2-331): "An Explicit Memory Write Effect to a memory location with the Normal attribute completes in finite time." By B2.4.2 (p. B2-298), once a write is complete, any read of the location by an observer in the domain gets that write or a later one. A1.1 (p. A1-41) says the like of all instructions: their "architecturally defined effects" also "complete in finite time".
- **What the rule asks for and can't get.** `B2.3` and `aarch64.cat` are the formal model, and neither says anything about finite time. B2.4 is headed as outside it.
- **What to write in the issue**: the two sections, the sentence on why `B2.3` has nothing, and the counterexample. `isa-bug.yml` takes an Arm ARM section alone.
- The clause goes into `AArch64User`, whose row also asks for Linux source. There is none to give, since the rule is about the processor.

### Blocker B can't meet the rule, and says so

No source promises that a system call orders memory, and the sources that we found say that it doesn't. So it can't be a bug report. All three issue templates are for bugs and blank issues are turned off, so it has to be opened with `gh issue create`. Whether upstream takes an assumption of this kind is for its owner. The rule neither foresees one nor forbids it.

**The draft in [0001-018](0001-018-system-calls-order-memory-assumption.md) §6 was honest in the main and left things out.** We corrected it:

| Gap | Now |
|---|---|
| "The model is faithful today" says too much. `UserStep.svc` already rules out an outcome that Arm allows, and ordinary rows already drain before their request. | Says so |
| No reproduction | Names the counterexample, and that the patch rules it out |
| "Passes `antt check`" left open which gates had been run | Lists them, with the one that fails and why |
| `getModifyNotify` also appends a notice and doesn't synchronize | Says so, and why that is enough |
| "What it costs" spoke as if the list of calls were complete | Says that there may be others |

It also now says that the three rules gain a premise. That breaks proofs which take those steps apart, Rattle's future ones included.

**The patch** does what 0001-018 §1 says and applies to `d65f820`. On that copy:

| Check | Result |
|---|---|
| `./check.sh` | Passes, with all 14 negative controls |
| `diff-harness/run.py --ci`, `a64-spec/audit.py --offline --all`, `check-uapi/run.sh`, `demo-compile/smoke-test.sh`, on arm64 | All pass |
| `npm run test:npm` | Fails, and fails in the same way on `main`: upstream's [#255](https://github.com/zeroae/antt-aarch64/issues/255) |

## 4. From 0.1.0 to `main`

There are two commits. npm's latest version is still 0.1.0.

- **`09861b7`**: documents only. It added `CONTRIBUTING.md`, `AGENTS.md` and the issue templates, so the citation rule is newer than 0.1.0.
- **`d65f820`** ([#254](https://github.com/zeroae/antt-aarch64/pull/254)), a breaking change to how a process ends:
  - `KernelReq` has a new case, `getModifyNotify`.
  - `endProcess` claims the exit and tells the world of it in one step.
  - An `execve` that fails past its point of no return raises `SIGSEGV` only after the other threads are gone.

**For 0.2.0**: it touches neither `Closed-Fair`, nor `KernelAnswer.send`, `receive` or `notify`, nor `drainMem`, nor any of the six helpers. Both counterexamples hold on `main` as on 0.1.0.

**For Rattle**: no decision changes. The call table's 16 files are the same. Rattle's proofs by cases on `KernelReq` get one more case, which `exit_group` uses. In `Machine/Step.antt`, everything after line 718 sits 8 lines lower than in 0.1.0.

**In the way of any release**: `npm run test:npm` fails with the current `@zeroae/antt` ([#255](https://github.com/zeroae/antt-aarch64/issues/255), [#261](https://github.com/zeroae/antt-aarch64/issues/261)). `main` also has open follow-ups to `d65f820` (#256 to #259, and #262), which are about exit and `execve`.

## 5. What the owner needs to decide how 0.2.0 is released

### The changes, and how ready each is

| Change | Evidence for the issue | What is missing | Ready to file? |
|---|---|---|---|
| **Blocker B**: `syncMem` at `send`, `receive`, `notify` | Counterexample and control. A patch that passes the gates. A draft. | Nothing. It is an assumption, which upstream may refuse. | **Yes** |
| **Blocker A**: write visibility in `Closed-Fair` | Counterexample, and the Arm ARM | **The clause.** A step's label doesn't say which message a load read, so the clause has to be stated over the states. Nobody has written it, or tried whether `FairRunExists` and `SubsetSuffices` still go through. | As a bug report, yes. As a change, **no** |
| **H-1**: export `Fair.drainAll` and its helpers | `run.sh --helpers`: private | Nothing. Proved at `Fair.antt:594-701`. | **Yes** |
| **H-2**: move `WriteSafe` into `AArch64User.Proofs` | `run.sh --helpers`: not in the package | Nothing. 3,549 lines, proved, with one import from the demo (`inLoc_of_mem`, L103) to replace. | **Yes** |
| **H-3**: move `UserConfig-Valid_extends_baseline` | `run.sh --helpers`: not in the package | Nothing. 19 lines, proved (`ProofInfra/Step.antt:99-117`). | **Yes** |
| **H-4**: a general `CertWithin_of_WX` | Only `CertWithin_refl` is exported (`Subset.antt:550`) | The statement and the proof. It builds on H-2. | No |
| **H-5**: `fpcr` and `tpidr_el0` stay as they are without `msrReg` | `writeFpcr` and `writeTpidrEl0` are called only in `Insn/System.antt:374,382` | The statement and the proof, modelled on `execInstr_preservesSys` (`Plain.antt:1565`) | No |
| **H-6**: lemmas for `DMB ISH`, RCsc, `drainMem`, `syncMem` and `UserAnswer` | The model's own definitions | The statements and the proofs. The one on `syncMem` needs Blocker B's change first. | No |

- **Nothing in H-1 to H-6 blocks Rattle.** If one is refused or late, Rattle can carry it in its own tree. H-2 would be a copy of 3,549 lines. Only the two blockers change what the model says.
- **For Blocker A, the finished proof shouldn't be hard to keep.** Upstream's builder of fair runs already serves every load with the newest message (`stepLoad_tip`, `Fair.antt:860`, `1388`). We read that and didn't try it.
- **The "sources" for H-1 to H-6 are reproductions**, since they are proofs. H-4 to H-6 are requests for new lemmas, and a failing import would show only that the name doesn't exist.

### What Rattle can do before the release

- Pin and mount 0.1.0, and everything that only needs the call table: `logic/linux`, `library/std`, the two targets in the language (ADR-0001-003, 004).
- The whole compiler side: assembler, lowering, runtime, linker, foreign functions, bootstrap stages (ADR-0001-006, 008, 009), and the test matrix (ADR-0001-010).
- The proofs that don't touch the two blockers: `refinement/model/aarch64`, single functions in `RattleFunction`, and step 2 of ADR-0001-005.
- Step 1 of ADR-0001-005, on Rattle's own middle machine, if that machine is written with both changes in it from the start.
- To prove against a patched checkout, `$AARCH64_MODEL` takes one (ADR-0001-003). So work on the last step can start from `0001-018-sync-views.patch` as well.

### What has to wait for it

- **`RunsAs.is_explained`** needs Blocker B's change: the counterexample is a state that can be reached in finitely many steps.
- **`RunsAs.is_allowed`** needs both, and so does any claim that a program ends.
- So `IsCompiledFrom` and `MeetsClaim` can't be proved against 0.1.0, nor can the verdicts that rest on them: `bootstrap_aarch64`, `verified_aarch64` and `bootstrap/recheck`. `rattle_aarch64_verdict_test` can, since it says nothing about the program's bytes.

### The questions that are left to the owner

1. **Who files and writes the changes upstream?**
2. **Does Blocker A get a prototype first**, as Blocker B did? We recommend it, since the clause is a trusted definition and its text is the open part.
3. **Do H-4 to H-6 have to be in 0.2.0?** The owner decided on all six. None of these three has a statement yet, and none blocks Rattle, so they would hold the release up for little. We recommend A, B and H-1 to H-3 for 0.2.0, and the rest in a later release.
4. **What if upstream refuses one of the blockers?** For B the fallback is a premise of Rattle's own theorem (option E of [0001-017](0001-017-system-call-ordering-on-arm.md) §5). The same would do for A. Both make AArch64's theorem say less than x86-64's.

## 6. Other findings

- **`getrlimit` stays upstream.** [The theorem's ticket](https://github.com/zeroae/rattle/issues/11) offered to remove it there, and now has a comment that says not to. §7 has the evidence.
- **Where Linux loads a program.** ADR-0001-007 and note 0001-010 rested the `2 ^ 48` bound on `ELF_ET_DYN_BASE`. That places a program that names an interpreter, and Rattle's name none. Linux puts those near the top of the space, so the bound is right, for another reason. Note 0001-010 §1 has the v6.18 lines.
- **The three facts in the test matrix** hold. Note 0001-016 §2.1 has the sources.
- **The false cache claim** in `drainMem` (0001-017 §4): every mention in our texts describes it or warns of it. Rattle's proof needs no cache maintenance, since its files have no writable code (`HasNoWritableCode`). `fetch_fresh` is cited for that case alone. `syncMem` cleans nothing.
- **Corrected from our own earlier text**: a count of 14,293 declarations in 0001-018 that we couldn't reproduce, and two functions of `entry-common.c` that this report cited by names that v6.18 doesn't have.

## 7. `getrlimit` and `setrlimit` are active on arm64

Three texts once said that Linux 6.18 answers `-ENOSYS` to call 163 on arm64, and proposed to remove it upstream. It doesn't, and upstream is right to have it. **Don't file that.** ADR-0001-007 still uses `prlimit64`, for its own reasons.

- **Primary-source verification:**
  1. **Linux arm64 UAPI (`arch/arm64/include/uapi/asm/unistd.h`, verified locally at `/usr/include/aarch64-linux-gnu/asm/unistd.h:18-25`):**
     ```c
     #define __ARCH_WANT_RENAMEAT
     #define __ARCH_WANT_NEW_STAT
     #define __ARCH_WANT_SET_GET_RLIMIT
     #define __ARCH_WANT_TIME32_SYSCALLS
     #define __ARCH_WANT_SYS_CLONE3
     #define __ARCH_WANT_MEMFD_SECRET

     #include <asm-generic/unistd.h>
     ```
  2. **Generic UAPI (`/usr/include/asm-generic/unistd.h:435-441`):** under `#ifdef __ARCH_WANT_SET_GET_RLIMIT`, defines `#define __NR_getrlimit 163` (`__SC_COMP(__NR_getrlimit, sys_getrlimit, compat_sys_getrlimit)`) and `#define __NR_setrlimit 164`.
  3. **Linux 6.18 `arch/arm64/tools/syscall_64.tbl`:** maps `163 common getrlimit sys_getrlimit` and `164 common setrlimit sys_setrlimit`.
  4. **Upstream `zeroae/antt-aarch64` (`tools/check-uapi/check_uapi.c:1334-1335` & `docs/adr/0001-008`):** explicitly keeps and UAPI-verifies `getrlimit = 163` and `setrlimit = 164` against native arm64 Linux headers.
  5. **Live native arm64 Linux confirmation (`Linux 6.17.0-1014-nvidia aarch64`):**
     - `syscall(163, RLIMIT_STACK, &buf)` → `rc=0, errno=0 (OK), buf=[8388608, 18446744073709551615]`
     - `syscall(164, RLIMIT_STACK, &buf)` → `rc=0, errno=0 (OK), buf=[8388608, 18446744073709551615]`
     - `syscall(261, 0, RLIMIT_STACK, NULL, &buf)` → `rc=0, errno=0 (OK), buf=[8388608, 18446744073709551615]`

## 8. The facts that the first pass checked

Still valid, unless §1 says otherwise. They were checked at `a833ff4a4`.

| Domain | Claims Audited | Primary Source Checked | Result |
|---|---|---|---|
| **ISA Baseline** | EL0 ARMv8.2-A + `FEAT_LSE` + scalar `f32`/`f64` (no `FEAT_FP16`, no SVE/PAC/BTI/MTE); `ADR-0001-009` `bootstrap/image/memory.rs` host Armv8-A NEON (outside EL0 verified codegen and still within `FEAT_AdvSIMD`) | `antt-aarch64/docs/adr/0001-003`, `0001-010`, `AArch64User/Linux/Host.antt:64-73` | **PASS** |
| **A64 AST & `IsInSubset` (`ADR-0001-007`)** | `dpImm`, `dpReg` (excl. `crc32`), `branch`, `loadStore` (excl. `lsUnpriv`, `pairNonTemp`), `lse` (`ldar`, `stlr`, `cas`, `casp`, `atomicMem`; excl. `ldxr`/`stxr`/`ldxp`/`stxp`), scalar `f32`/`f64` `fpLdSt*` & `ScalarFp` (excl. `FpType.fpH`, `simdStruct*`/`vecArith`/`vecLane`/`scalarSimd`, and `fpLdStPair` `pairNonTemp`), `system` (`hint (0 # 7)`, `barrier opDmb (0b1011 # 4)`, `svc (0 # 16)`, `brk (0 # 16)`, `udf (0 # 16)`; excl. `privileged`, `mrs`, `msrReg`, `sys`, `sysl`, `clrex`) | `aarch64/AArch64/Syntax/Instr.antt:1-340` | **PASS** (added `fpLdStPair` `pairNonTemp` precision note in `ADR-0001-007`) |
| **Canonical A64 Words & LSE Acquire Rule** | `SVC #0` (`0xD400_0001`), `BRK #0` (`0xD420_0000`, LE `[0x00, 0x00, 0x20, 0xD4]`), `UDF #0` (`0x0000_0000`), `DMB ISH` (`CRm = 0b1011`), `NOP` (`HINT #0`), `LDADDAL`/`SWPAL` `Rt = 31` (`XZR`) suppresses Acquire | `ISA_A64_xml` (`2026-06`) `svc.xml`, `brk.xml`, `udf_perm_undef.xml`, `dmb.xml`, `hint.xml`, `nop.xml`, `ldadd.xml` (`acquire = A == '1' && Rt != '11111'`), `swp.xml`, `AArch64/Insn/Atomic.antt:314` | **PASS** |
| **Linux 6.18 Syscall Numbers (`ADR-0001-008`)** | All 15 runtime syscalls (`sysinfo=179`, `prlimit64=261`, `rt_sigprocmask=135`, `rt_sigaction=134`, `exit_group=94`, `clock_gettime=113`, `mmap=222`, `munmap=215`, `mremap=216`, `madvise=233`, `clone=220`, `exit=93`, `futex=98`, `sched_yield=124`, `pwritev2=287`) + `CONFIG_CLONE_BACKWARDS` (`x3=tls, x4=ctid`) | `AArch64User/Abi/Sysno.antt`, `AArch64User/Linux/Syscalls.antt:127-132`, `/usr/include/asm-generic/unistd.h` | **PASS** |
| **Linux 6.18 `O_*` Flags & Struct Sizes (`ADR-0001-004`, `0001-005`)** | `O_DIRECTORY=0x4000`, `O_NOFOLLOW=0x8000`, `O_DIRECT=0x10000`, `O_LARGEFILE=0x20000`, `openat2` mask `0x28_c000`, `SETFL_MASK=0x50C00`, `EP_MAX_EVENTS=0x7FFFFFF`, `struct stat=128B`, `struct epoll_event=16B` (`data@8`), `struct semid64_ds=88B`, `pselect6` synthetic probe rows | `/usr/include/aarch64-linux-gnu/asm/fcntl.h:23-26`, `AArch64User/Abi/Commands.antt`, `AArch64User/Linux/External/Rows.antt:718-728`, `tools/check-uapi/check_uapi.c:1731-1740,2335-2341` | **PASS** (fixed `Rows.antt` line citation `641-643` → `718-728` in `0001-005`) |
| **ELF64 & BTI (`ADR-0001-008`, `0001-009`)** | `EM_AARCH64=183`, `R_AARCH64_RELATIVE=1027`, `R_AARCH64_ADR_GOT_PAGE=311`, `R_AARCH64_LD64_GOT_LO12_NC=312`, `R_AARCH64_ABS64=257`, no `PT_GNU_PROPERTY` (`AArch64User.Abi.Elf.unguarded ≡ true`), reject foreign `GNU_PROPERTY_AARCH64_FEATURE_1_BTI` | `/usr/include/elf.h`, `AArch64User/Abi/ElfNumbers.antt`, `AArch64User/Abi/Elf.antt:254-289`, `antt-aarch64/docs/adr/0001-008` | **PASS** |
| **VA Space & `va52` (`ADR-0001-007`, `0001-008`)** | `taskSize = 2^48`, `userPages = 2^36`, `TCR_EL1.TBI0 = 0`, `Pages.State-isHigh` allows unconstrained `host.va52`, `Settings.stackRoom` (~42.7 TiB) | `AArch64User/Abi/Limits.antt`, `AArch64User/Linux/Mm/Pages.antt:89-94`, `AArch64User/Linux/Settings.antt:40-41` | **PASS** |
| **Trusted Base, Axioms & Arm XML Non-Redistribution (`ADR-0001-003`, `0001-005`)** | Zero axioms, `"native-extensions": ["nat"]` only, zero warnings/holes/`--step-limit`, zero tracked `.xml` files, `LICENSE` + `NOTICE` (Arm `ISA_A64_xml` provenance) copied by `bootstrap/notices.sh` | `antt-aarch64/CONTRIBUTING.md`, `AGENTS.md`, `docs/adr/0001-005`, `0001-012`, `0001-003` empirical check (237 modules / 9,813 decls) | **PASS** |

## 9. Gates for a change upstream

Every pull request has to keep zero axioms, warnings, holes, `--step-limit` overrides and tracked `.xml` files, use `GLOSSARY.md`'s terms, and pass:

```sh
python3 tools/gen-unfold.py --check
./check.sh
npm run test:npm                                    # fails until #255 is fixed
# on arm64, if it changes the machine, Linux or the demo:
python3 tools/diff-harness/run.py --ci
python3 tools/a64-spec/audit.py --offline --all     # needs Arm's archive, from tools/a64-spec/fetch.py
./tools/check-uapi/run.sh
./tools/demo-compile/smoke-test.sh
```
