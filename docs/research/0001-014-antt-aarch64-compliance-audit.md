# Research: `@zeroae/antt-aarch64` Compliance Audit (`CONTRIBUTING.md`, `AGENTS.md`, `GLOSSARY.md`, `docs/adr/`)

- **Ticket**: [Verify all @zeroae/antt-aarch64 touchpoints satisfy upstream CONTRIBUTING.md and AGENTS.md](https://github.com/zeroae/rattle/issues/14)
- **Parent Map**: [Map: Verified AArch64 (aarch64-linux) backend for Rattle](https://github.com/zeroae/rattle/issues/1)
- **Upstream Baseline Audited Against**: `/home/sodre/ghq/github.com/zeroae/antt-aarch64` (`main` @ `09861b7`, tag `v0.1.0` commit `c99723f75903c167edf03c6a69808be06c738b00` / annotated tag object `9c87bced81bfe2dcf98b655924a6f8aefd9cb584`): `CONTRIBUTING.md`, `AGENTS.md`, `GLOSSARY.md`, `docs/adr/0001-001`..`0001-012`, `.github/ISSUE_TEMPLATE/*.yml`, `aarch64/AArch64/`, `aarch64-user/AArch64User/`, `aarch64-demo/AArch64Demo/`, `tools/check-uapi/check_uapi.c`, and cached Arm `ISA_A64_xml_A_profile-2026-06`
- **Wayfinder/1 Artifacts Audited**: `GLOSSARY.md`, `docs/adr/0001-001`..`0001-009`, `docs/research/0001-{003,004,005,006,015}`, Map #1, and `zeroae/antt-aarch64` issue tracker
- **Native Hardware Verified On**: `Linux 6.17.0-1014-nvidia aarch64` (native arm64 Linux headers + live syscall checks)
- **Status**: Complete — **PASS** (all identified factual, citation, placement, and terminology gaps corrected in `wayfinder/1`; zero remaining compliance blockers)

---

## Executive Summary

Auditing every `@zeroae/antt-aarch64` touchpoint across `wayfinder/1` against `zeroae/antt-aarch64`'s `CONTRIBUTING.md`, `AGENTS.md`, `GLOSSARY.md`, and `docs/adr/0001-001`..`0001-012` confirms that **all architectural decisions (`ADR-0001-001`..`0001-009`), the owner-approved `@zeroae/antt-aarch64@0.2.0` scope (Tier 0 Blockers A & B + Tier 1 Helpers H-1..H-6), and the npm tarball pin/mount strategy stay strictly inside `@zeroae/antt-aarch64`'s EL0 ARMv8.2-A + `FEAT_LSE` + IEEE-754 FP/AdvSIMD / Linux 6.18 arm64 (`TCR_EL1.TBI0 = 0`, 4 KiB pages) zero-axiom baseline.**

The audit caught and fixed **four concrete compliance/accuracy gaps** before map closure:

1. **Critical factual error caught & fixed — `getrlimit` (`#163`) and `setrlimit` (`#164`) ARE active Linux 6.18 arm64 syscalls, NOT `-ENOSYS`:** `docs/research/0001-005`, `docs/adr/0001-007`, and `docs/research/0001-015` erroneously stated from memory that real Linux 6.18 arm64 returns `-ENOSYS` for slot 163 because "`CONFIG_ARCH_WANT_SET_GET_RLIMIT` is unset", and proposed an optional upstream removal ticket against `zeroae/antt-aarch64`. Primary sources (`arch/arm64/include/uapi/asm/unistd.h` defining `#define __ARCH_WANT_SET_GET_RLIMIT`, verified at `/usr/include/aarch64-linux-gnu/asm/unistd.h:20`; `include/uapi/asm-generic/unistd.h:435-441`; Linux 6.18 `arch/arm64/tools/syscall_64.tbl` `163 common getrlimit sys_getrlimit` & `164 common setrlimit sys_setrlimit`; upstream `tools/check-uapi/check_uapi.c:1334-1335`) and a live native arm64 Linux test (`syscall(163, RLIMIT_STACK, &buf)` → `rc = 0, errno = 0`) prove `@zeroae/antt-aarch64@0.1.0` is **accurate**. **Do NOT file any `getrlimit #163` removal issue upstream.** `ADR-0001-007`'s owner-approved TCB decision to call `prlimit64(0, RLIMIT_STACK, NULL, _)` remains valid and untouched; its rationale and `0001-005`/`0001-015` have been corrected.
2. **Soundness placement precision for Blocker B (`SVC` / `KernelReq.{send,receive}` `drainMem`)** (replaced by [0001-018](0001-018-system-calls-order-memory-assumption.md): `syncMem`, at `KernelAnswer.notify` too, as an assumption): Calling `drainMem` solely on `UserStep.svc` entry (`AArch64User/Machine/Step.antt:361-368`) is **insufficient** to close Blocker B: a thread `T1` that entered `SVC getpid` before `T0` committed `STLR x = 1; SVC write("A")` and then emitted `KernelReq.send getpid` after `write("A")` would retain its pre-`SVC` `ThreadView` and still read stale `tread = 0` on a post-syscall `LDAR x`. `drainMem` MUST execute at **`KernelAnswer.send` (`Step.antt:872-879`) and `KernelAnswer.receive` (`Step.antt:880-888`)** (where `World` trace events linearize, or on return to EL0 after `send`/`receive`). Also fixed Linux v6.18 source paths (`arch/arm64/kernel/entry-common.c` owns `el0t_64_sync_handler`/`el0_svc`, not `entry.S`), replaced revision-drifted Arm ARM section numbers (`D1.3.2`/`D1.13`), and noted upstream parked issue `zeroae/antt-aarch64#229` on `Step.antt`.
3. **Primary-source & `.antt` line-number precision fixes:** Replaced revision-drifted Arm ARM `C6.2.82` (DDI 0487 K.a+ is `C6.2.150`) with stable `ISA_A64_xml` (`2026-06`) filenames (`dmb.xml`, `ldar.xml`, `stlr.xml`, `ldadd.xml`, `swp.xml`, `cas.xml`, `msr_reg.xml`, `svc.xml`, `brk.xml`, `udf_perm_undef.xml`) + Arm ARM `B2.3` + `herdtools7` `aarch64.cat`; fixed 6 drifted `.antt` line citations across `0001-004`, `0001-005`, and `0001-015` (`Properties.antt:43-58` / `drains` L48, `Step.antt:361-368` & `872-888`, `Marshal.antt:720` & `Signature-ask` L733-738, `Atomic.antt:314`, `Rows.antt:718-728`, `AArch64Demo/ProofInfra/Step.antt:99-117`); clarified `v0.1.0` commit SHA `c99723f` vs. annotated tag object `9c87bced`; and noted `PairMode.pairNonTemp` exclusion on `fpLdStPair` in `ADR-0001-007`.
4. **Terminology compliance (`GLOSSARY.md`):** Zero violations of `zeroae/antt-aarch64/GLOSSARY.md`'s `_Avoid_` terms across all ADRs, notes, `GLOSSARY.md`, and Map #1; fixed the single `rattle/GLOSSARY.md` `_Avoid_` hit (`simulator` → `model` at `0001-015:44`). Verified zero unsourced upstream issues have been filed in `zeroae/antt-aarch64` during this map.

---

## 1. Inventory of Audited Touchpoints

| Artifact (`wayfinder/1`) | `@zeroae/antt-aarch64` Touchpoints Audited | Verdict |
|---|---|---|
| `GLOSSARY.md` | **Target Model** definition (`AArch64`/`AArch64User`), no conflicts with `zeroae/antt-aarch64/GLOSSARY.md` | **PASS** |
| `docs/adr/0001-001` | `@zeroae/antt-aarch64` starting at `0.1.0`, coordinated upstream releases, ARMv8.2-A baseline scope | **PASS** |
| `docs/adr/0001-002` | Native Stage 0–3 **Baseline Fixed Point** & `bootstrap/recheck` against `AArch64User` | **PASS** |
| `docs/adr/0001-003` | npm tarball SHA-256 pin, 16-file call-table closure, `LICENSE`/`NOTICE` (Arm `ISA_A64_xml` provenance), in-tree `antt/` compatibility | **PASS** |
| `docs/adr/0001-004` | `RattleCallTableAArch64` (272 vetted calls), `O_DIRECT=0x10000` / `openat2=0x28_c000`, struct sizes `128`/`16`/`88`, `pselect6` `repeat 6 0` | **PASS** |
| `docs/adr/0001-005` | Tier 0 Blockers A & B (`Closed-Fair`, and what is now `syncMem` at `KernelAnswer.{send,receive,notify}`), Tier 1 helpers, non-`XZR` `Rt` on LSE `*AL`, `DMB ISH`, non-blocking `#153` | **PASS (fixed)** — clarified `KernelAnswer.{send,receive}` placement & verification gates |
| `docs/adr/0001-006` | Isolated `aarch64_*_logic` bundles, `link/aarch64` (`AArch64User.Abi.Elf`), `refinement/model/aarch64/*`, `refinement/promising/` | **PASS** |
| `docs/adr/0001-007` | Trusted `IsCompiledFrom`/`MeetsClaim`/`IsHost` (`Host.Valid`, `va52`), `prlimit64` stack sizing, `taskSize = 2^48`, `IsInSubset`, `CertWithin` + `SubsetSuffices`, `UserMachine-Ready`, `IsOrdinary`, `SVC #0`/`UDF #0`/`BRK #0` | **PASS (fixed)** — fixed `getrlimit #163` rationale (struck false `-ENOSYS` / upstream removal note); noted `fpLdStPair` `pairNonTemp` |
| `docs/adr/0001-008` | AArch64 internal ABI, LSE atomics, 15 runtime syscall numbers, `CONFIG_CLONE_BACKWARDS`, `EM_AARCH64`/`R_AARCH64_RELATIVE`, no `PT_GNU_PROPERTY` (`Elf.unguarded`), `BRK #0` padding | **PASS** |
| `docs/adr/0001-009` | Stage 1 `A64.antt` inside `IsInSubset`, LSE atomics, `bootstrap/recheck`, `R_AARCH64_{ADR_GOT_PAGE,LD64_GOT_LO12_NC,ABS64}`, `bootstrap/image/memory.rs` Armv8-A NEON | **PASS** |
| `docs/research/0001-003` | `antt/` parity (`@zeroae/antt@0.0.261222`), 237 modules / 9,813 decls, 16-file call-table closure, `Signature-find`/`Sysno.eqb` | **PASS** |
| `docs/research/0001-004` | `AArch64`/`AArch64User` `UMPromising` audit, Blockers A & B, LSE `Rt ≠ XZR`, `#153` | **PASS (fixed)** — fixed `.antt` line numbers, added `ISA_A64_xml` `2026-06` `ldadd.xml`/`swp.xml`, clarified `KernelAnswer.{send,receive}` |
| `docs/research/0001-005` | 320 vs 284 `Sysno` diff, `Abi/*.antt` & `Rows.antt` diff, `pselect6`, `getrlimit` | **PASS (fixed)** — fixed `getrlimit #163` claim, `Rows.antt:718-728`, `v0.1.0` commit vs tag SHA |
| `docs/research/0001-006` | `EM_AARCH64`, `R_AARCH64_*`, Stage 1 A64 subset, `bootstrap/mounts` `AArch64\|AArch64User` | **PASS** |
| `docs/research/0001-015` | `AArch64.Proofs.*` / `AArch64User.Proofs.*` audit, Tier 0 Blockers A & B, Tier 1 Helpers H-1..H-6, `getrlimit #163`, verification checklist | **PASS (fixed)** — fixed `getrlimit #163`, Linux v6.18 / Arm ARM / `ISA_A64_xml` citations, line numbers, and `simulator` term |
| Map #1 | Destination, Notes (`@zeroae/antt-aarch64` upstream guidelines), Decisions so far, Out of scope | **PASS** |
| `zeroae/antt-aarch64` issue tracker | Checked `gh issue list -R zeroae/antt-aarch64 --state all`: zero unsourced issues filed from this map; verified `#153` (open, parked), `#163` (unrelated `Armv8Mca rmwWf`), `#229` (open, parked on `Step.antt` loose output) | **PASS** |

---

## 2. Primary-Source Compliance Dossier for `@zeroae/antt-aarch64@0.2.0`

All 8 owner-approved upstream items (2 Tier 0 soundness blockers from `ADR-0001-005` + 6 Tier 1 Rattle-independent helpers from `#15`) satisfy `zeroae/antt-aarch64`'s `CONTRIBUTING.md`, `.github/ISSUE_TEMPLATE/*.yml`, `AGENTS.md`, `GLOSSARY.md`, and `docs/adr/0001-001`..`0001-012`.

### 2.1 Tier 0 — Mandatory Soundness Blockers (`ADR-0001-005`)

#### Blocker A — Write-Visibility Fairness in `AArch64User.Machine.Properties.Closed-Fair`
- **Issue template (`CONTRIBUTING.md`):** `isa-bug.yml` / `linux-abi-bug.yml` (Memory Model + `AArch64User`).
- **Mandatory primary sources (verified):**
  - **Arm ARM (DDI 0487 N.a) `B2.10.1`, with `B2.4.2`:** "An Explicit Memory Write Effect to a memory location with the Normal attribute completes in finite time", and a write is complete when any read of the location in the domain gets it or a later one. *Corrected by [0001-017](0001-017-system-call-ordering-on-arm.md#blocker-as-sources): this note first cited `B2.3`, which doesn't say so.*
  - **`herdtools7` (`aarch64.cat`):** gives a total coherence order `co` for each location. *Corrected by 0001-017: it has no liveness rule, and this note first credited it with one.*
  - **Concrete AnTT counterexample / model site:** `aarch64-user/AArch64User/Machine/Properties.antt:43-58` defines `Closed-Fair` with only `runs` (L45-47), `drains` (`prom ≡ []`, L48), `moves` (L49-53), and `delivers` (L54-58). Because `aarch64/AArch64/Machine/Memory.antt:359-375` (`stepLoad`) permits any `tread` with `max vpre (cohMax tv.coh loc) ≤ tread ≤ length m.log`, a thread executing `while LDAR(flag) == 0 {}` has a valid `Closed-Fair` infinite run with `prom ≡ []` at every step that chooses `tread = 0` forever even after `STLR flag = 1` is committed at `t = 1`.
- **Architectural baseline & invariant check:** Strictly inside EL0 ARMv8.2-A + `FEAT_LSE` / Linux 6.18 `AArch64User`. `AArch64User.Proofs.Fair.fairRunExists` (`Fair.antt:2541`) constructs runs choosing `tread = length m.log` (the tip), so adding write-visibility fairness preserves constructive zero-axiom `FairRunExists` and `SubsetSuffices` (`Subset.antt:3040`) with `"native-extensions": ["nat"]` only.

#### Blocker B — `drainMem` on `SVC` Syscall Trace Linearization (`KernelAnswer.send` & `KernelAnswer.receive`)

> **Superseded in part by [0001-017](0001-017-system-call-ordering-on-arm.md).** The counterexample in the model stands, but the ground given here for the fix doesn't. A Context Synchronization Event is no memory barrier, and Arm allows a load to miss an earlier store across a system call. The fix is also incomplete, since the model answers `getpid` through `KernelAnswer.notify`. The owner has since chosen to synchronize the thread's views at `send`, `receive` and `notify`, without the cache clean, and to file it as a deliberate assumption. [0001-018](0001-018-system-calls-order-memory-assumption.md) has the change and the draft of the issue, which replace the plan below.

- **Issue template (`CONTRIBUTING.md`):** `linux-abi-bug.yml` (`AArch64User` Linux 6.18 + Arm ARM).
- **Mandatory primary sources (verified):**
  - **Linux v6.18 source:**
    - `arch/arm64/kernel/entry.S`: `el0t_64_sync` (EL0 64-bit synchronous exception vector saving `pt_regs` and branching to `el0t_64_sync_handler`) and `ret_to_user` (`eret` returning to EL0).
    - `arch/arm64/kernel/entry-common.c`: `el0t_64_sync_handler` (dispatches `ESR_ELx_EC_SVC64` to `el0_svc`) and `el0_svc` (`arm64_syscall_enter_from_user_mode` → `do_el0_svc` → `arm64_syscall_exit_to_user_mode`).
    - `arch/arm64/kernel/syscall.c`: `do_el0_svc` / `el0_svc_common` / `invoke_syscall`.
  - **Arm ARM (DDI 0487) + `ISA_A64_xml` (`2026-06`):**
    - `ISA_A64_xml` (`2026-06`) `svc.xml` (`A64.control.exception.SVC_EX_exception`): `AArch64_CheckForSVCTrap(imm); AArch64_CallSupervisor(imm);` — takes a synchronous exception to EL1 (`ESR_EL1.EC = 0x15`).
    - Arm ARM DDI 0487 Context Synchronization Event rules & `B2.3`: under ARMv8.2-A (the `@zeroae/antt-aarch64` baseline, prior to ARMv8.5-A `FEAT_ExS`, and with Linux's default `SCTLR_EL1.{EIS,EOS} = 1` when `FEAT_ExS` is implemented), both exception entry (`SVC`) and exception return (`ERET`) are Context Synchronization Events (~~flushing the pipeline so no EL0 load after `ERET` can execute speculatively before the syscall returns~~ — wrong, see 0001-017 §1: loads and stores may move across both).
  - **Concrete AnTT counterexample / model site:**
    - `aarch64-user/AArch64User/Machine/Step.antt:361-368` (`UserStep.svc`): requires `(get s.mem.local (Agent-thread i)).prom ≡ []` and calls `Memory-clearExcl`, without calling `drainMem`.
    - `aarch64-user/AArch64User/Machine/Step.antt:872-888` (`KernelAnswer.send` & `KernelAnswer.receive`): emit `some (request i q)` / `some (reply i q a)` on the global `World` trace and call `clearExclThreads` without calling `drainMem`.
    - `aarch64-user/AArch64User/Linux/External/Marshal.antt:720` (`Locking-drains _ Locking.never = false`) and `733-738` (`Signature-ask` dispatches `Locking.never` directly to `sendAndReceive`, bypassing `drainThenSend`).
    - Counterexample: `T0: STLR x = 1; SVC write("A")` || `T1: SVC getpid(); LDAR x` can emit trace `[write("A"), getpid]` and then let `T1`'s `LDAR x` choose `tread = 0` (`x = 0`), because `T1`'s `ThreadView` remained all zeros. No user-space `DMB ISH`/`DSB ISH`/`ISB` on `T1` advances `vdmb` above `0`.
- **Critical placement requirement (surfaced by this audit):** `drainMem s.mem i` MUST run at **`KernelAnswer.send` (`Step.antt:872-879`) and `KernelAnswer.receive` (`Step.antt:880-888`)** (requiring `clean : (get s.mem.local (Agent-thread i)).prom ≡ []`, which already holds for every `inKernel` thread and is already in scope at `Fair.antt:2023`, `Interp.antt:1080`, `Subset.antt:2609`), **not** solely at `UserStep.svc`. If `drainMem` ran only on `UserStep.svc`, a thread `T1` that entered `SVC getpid` at `t = 0` before `T0` ran `STLR x = 1; SVC write("A")` and then issued `KernelAnswer.send getpid` at `t = 1` would still keep `ThreadView = 0` upon return.
- **Upstream coordination note:** Open parked issue `zeroae/antt-aarch64#229` (`KernelStep.copyOut` loose output vs. unseen landed store) also touches `Step.antt` but concerns `copyOut` / `Pins.raced` rather than `KernelAnswer.{send,receive}` `ThreadView` sync; keep the Blocker B PR focused cleanly on `KernelAnswer.{send,receive}` (5 proof files: `Fair.antt`, `Interp.antt`, `Lent.antt`, `Smoke.antt`, `Subset.antt`) without disturbing `copyOut`/`#229`.

### 2.2 Tier 1 — Owner-Approved Rattle-Independent Helpers (`#15`)

| ID | Proposal & Target Module | Verified Model / Code Site (`v0.1.0` / `09861b7`) | Primary-Source Citation (`CONTRIBUTING.md`) | Baseline & Invariants |
|---|---|---|---|---|
| **H-1** | Export `drainAll`, `drainAllAux`, `userStepCert_to_userStep` + `drainAll_noKernel` in `AArch64User.Proofs.Fair` | `AArch64User/Proofs/Fair.antt:600-701` (already proved with 0 axioms, just non-`pub`) | **Proofs/Tooling:** `from AArch64User.Proofs.Fair use drainAll` fails with `Scope` error (`not exported`). | Pure proof visibility export; 0 axioms, `"nat"` only. |
| **H-2** | Promote `WriteSafe` (`aarch64Isa_writeSafe`, `cycleWithin_writeSafe`, `UserCertify_prom_valid`) from `AArch64Demo.ProofInfra.WriteSafe` to `AArch64User.Proofs.WriteSafe` (re-imported by `AArch64Demo`) | `aarch64-demo/AArch64Demo/ProofInfra/WriteSafe.antt` (3,549 LOC, 0 axioms; sole `AArch64Demo` import at L103: `Footprint.inLoc_of_mem`, replaceable via `AArch64User.Proofs.Basics` / `AArch64.Proofs.Bytes`) | **Proofs/Tooling + Arm ARM:** `package.json:21-27` omits `aarch64-demo/` from `@zeroae/antt-aarch64`; grounded in Arm ARM DDI 0487 Stage 1 access-permission rules (`D8` VMSA permission faults) modeled by `AArch64User/Machine/AddressSpace.antt` (`Permits sp trWrite`) & `Step.antt:1025`. | Zero axioms; no duplication (`AArch64Demo` imports `AArch64User.Proofs.WriteSafe`); staged cleanly by `build-npm.mjs`. |
| **H-3** | Promote `UserConfig-Valid_extends_baseline` to `AArch64User.Proofs.Plain` (or `ValidHost`) | `aarch64-demo/AArch64Demo/ProofInfra/Step.antt:99-117` (19 LOC, 0 axioms) | **Proofs/Tooling:** Unreachable from `@zeroae/antt-aarch64` (`package.json` omits `aarch64-demo/`); needed to instantiate `AArch64.Proofs.Encode.EncodeExtendsDecodes` (`Encode.antt:474`) for any `Host.Valid` (`Host.antt:64`). | Zero axioms; `"nat"` only. |
| **H-4** | Add generic `CertWithin_of_WX` (and `CertWithin_mono`) in `AArch64User.Proofs.Subset` | `AArch64User/Proofs/Subset.antt:550` exports only `CertWithin_refl`; `Proved.antt:14898-14904` proves bespoke `wxClosed0_certWithin`. Exhaustive grep confirms `Exit.stuck (unmInstruction _)` occurs only at `AArch64/Isa.antt:86,90` and `AArch64/Insn/System.antt:99,361,494` (plus 4 `stuck (sysReg _)` sites at `System.antt:126,237,239,241`, all excluded from strict baseline subsets). | **Proofs/Tooling:** Strict-subset `SubsetSuffices` consumers (`Subset.antt:3040`) cannot discharge `CertWithin` via `CertWithin_refl` (`small = large`); concrete gap verified at `Subset.antt:550`. | Constructive `Type 0`; zero axioms; uses H-2 (`WriteSafe`). |
| **H-5** | Add `execInstr_preserves{Fpcr,TpidrEl0}` and `cycleWithin_preserves{Fpcr,TpidrEl0}` (for subsets excluding `msrReg`) in `AArch64User.Proofs.Plain` | Exhaustive grep across `AArch64/` confirms `writeFpcr` (`Sem.antt:232-233`) and `writeTpidrEl0` (`Sem.antt:248-249`) are called ONLY in `AArch64/Insn/System.antt:374,382` (`execMsrReg`); mirrors `Plain.execInstr_preservesSys` (`Plain.antt:1565`). | **A64 ISA:** `ISA_A64_xml` (`2026-06`) `msr_reg.xml` (`AArch64_SysRegWrite`) + Arm ARM DDI 0487 `FPCR` (`C5.2.7`, `op0=3, op1=3, CRn=4, CRm=4, op2=0`) and `TPIDR_EL0` (`C5.2.23`, `op0=3, op1=3, CRn=13, CRm=0, op2=2`), writable at EL0 solely via `MSR (register)`. | Zero axioms; pure proof helper over existing `execInstr`. |
| **H-6** | Add `DMB ISH`, RCsc (`STLR`→`LDAR`/`*AL`), `drainMem`/`syncMem`, and non-lent `UserAnswer`-to-`armMemory` sync helpers (`stepBarrier_dmb_ish_post`, `RcscSync`, `drainMem_syncs_views` and its like for `syncMem`, `UserAnswer_to_armMemory`) in `AArch64.Proofs.Bytes` & `AArch64User.Proofs.Lent` | `AArch64/Machine/Memory.antt:362-363` (`cond (isAcquire ord) tv.vrel zeroView`), `Memory.antt:696-704` (`stepBarrier` `dmb _ full`), `AArch64/Proofs/Bytes.antt:7618` (`AcquireReleaseSync`), `AArch64User/Machine/Step.antt:125-134` (`drainMem`), `AArch64User/Proofs/Lent.antt:322-342` (`UserAnswer-*Exact`). | **Memory Model + A64 ISA:** Arm ARM DDI 0487 `B2.3` (`B2.3.3` Release-Acquire/RCsc ordering, `B2.3.5` Data Memory Barrier) + `ISA_A64_xml` (`2026-06`) `dmb.xml` (`CRm[1:0] = 11` → `MBReqTypes_All`), `ldar.xml`, `stlr.xml`, `ldadd.xml` (`acquire = A == '1' && Rt != '11111'`), `swp.xml` (`acquire = A == '1' && Rt != '11111'`), `cas.xml` + `herdtools7` `aarch64.cat` (`dmb.full`, `[L]; po; [A]` in `ob`). | Zero axioms; extends `Bytes.antt` and `Lent.antt` without altering model semantics. |

### 2.3 Correction on `#11`'s Optional `getrlimit #163` Cleanup — **DO NOT FILE UPSTREAM**

- **Claim audited:** `0001-005` (§2.3 & §4.5), `ADR-0001-007` (Considered Options), and `0001-015` (§3.3) asserted that real Linux 6.18 arm64 returns `-ENOSYS` for `getrlimit` (`#163`) because "`CONFIG_ARCH_WANT_SET_GET_RLIMIT` is unset", suggesting an optional upstream removal ticket in `zeroae/antt-aarch64`.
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
- **Resolution:** `@zeroae/antt-aarch64@0.1.0` is **100% accurate** on slots 163 and 164; no upstream ticket should be filed. `ADR-0001-007`'s owner-approved TCB decision to use `prlimit64(0, RLIMIT_STACK, NULL, _)` remains sound and unchanged (modern unified syscall modelled in both `X86User` and `AArch64User`), with its rationale corrected in `ADR-0001-007`, `0001-005`, and `0001-015`.

---

## 3. Architectural Baseline, ISA/ABI, and Invariant Verification

Every specification claim across `ADR-0001-001`..`0001-009` and `docs/research/0001-{003,004,005,006,015}` was verified against `@zeroae/antt-aarch64`, `ISA_A64_xml` (`2026-06`), and native `aarch64` Linux headers:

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

---

## 4. Terminology Audit (`zeroae/antt-aarch64/GLOSSARY.md` & `rattle/GLOSSARY.md`)

An automated regex scan across `GLOSSARY.md`, `docs/adr/0001-001`..`0001-009`, `docs/research/0001-{003,004,005,006,015}`, and Map #1 checked every `_Avoid_` term in both glossaries:

- **`zeroae/antt-aarch64/GLOSSARY.md` `_Avoid_` list (44 terms across 22 concepts):** **0 violations.** (The lone lexical match `dialect` at `0001-005:238` refers to Rattle's `.rs` Rust dialect, not `Decode Config`.)
- **`rattle/GLOSSARY.md` `_Avoid_` list (11 terms across 5 concepts):** **1 minor violation fixed** (`0001-015:44`: `parser simulator` → `parser model`). All other lexical hits are explicit references to rejected options (`ADR-0001-001`), the literal npm package name (`@zeroae/antt-linux-arm64@0.0.261222` in `0001-003`), or upstream `zeroae/antt-aarch64`'s CI platform label (`linux-arm64` in Map #1 Notes).

---

## 5. Mandatory Verification Plan for `@zeroae/antt-aarch64@0.2.0`

Per `zeroae/antt-aarch64`'s `CONTRIBUTING.md`, `AGENTS.md`, and `docs/adr/0001-012`, every upstream PR delivering Tier 0 (Blockers A & B) and Tier 1 (Helpers H-1..H-6) MUST execute and pass:

1. **Invariants:** Zero axioms (`"native-extensions": ["nat"]` only), zero warnings, zero holes, zero `--step-limit` overrides, zero tracked `.xml` files, `GLOSSARY.md` vocabulary, and re-exports + consumer checks in `AArch64User/Proofs/{Lib,Proved,Consumer}.antt`.
2. **Unfold bundle regeneration & drift check:**
   ```sh
   python3 tools/gen-unfold.py
   python3 tools/gen-unfold.py --check
   ```
3. **Cross-platform pure-AnTT & npm packaging gates:**
   ```sh
   ./check.sh          # --no-cache across all 5 stages including negative-control/
   npm run test:npm    # read-only 0555 Mode 1 & Mode 2 consumer verification
   ```
4. **Native `arm64` gates (required because Blockers A & B touch `AArch64User` machine/Linux semantics and H-2/H-3 refactor `AArch64Demo`):**
   ```sh
   python3 tools/diff-harness/run.py --ci
   python3 tools/a64-spec/audit.py --offline --all
   ./tools/check-uapi/run.sh
   ./tools/demo-compile/smoke-test.sh
   ```

---

## 6. Corrections Applied in This Audit

- **`docs/adr/0001-005-aarch64-umpromising-drf-sc-refinement.md`:** Clarified Blocker B `drainMem` placement at `KernelAnswer.{send,receive}` (the global trace linearization point, not solely `UserStep.svc`), recorded the owner-approved 6 Tier 1 helpers from `#15`, and linked the mandatory upstream verification plan (`gen-unfold.py`, `./check.sh`, `npm run test:npm`, native `arm64` gates).
- **`docs/adr/0001-007-aarch64-trusted-theorem-specification.md`:** Corrected Considered Options bullet 5 (`getrlimit #163` is active on Linux 6.18 arm64 via `__ARCH_WANT_SET_GET_RLIMIT` / `syscall_64.tbl`, matching `@zeroae/antt-aarch64@0.1.0`; struck the false `-ENOSYS` and upstream removal claims while preserving the owner-approved `prlimit64` decision) and noted `PairMode.pairNonTemp` exclusion on `fpLdStPair`.
- **`docs/research/0001-004-concurrency-refinement-vs-umpromising.md`:** Corrected `.antt` line citations (`Properties.antt:48`, `Step.antt:361-368` & `872-888`, `Marshal.antt:720` & `Signature-ask` L733-738, `Atomic.antt:314`), added `ISA_A64_xml` (`2026-06`) `ldadd.xml`/`swp.xml` citations, and clarified Blocker B `KernelAnswer.{send,receive}` placement.
- **`docs/research/0001-005-multi-target-linux-std-coupling.md`:** Corrected `getrlimit #163` in §2.3 & §4.5, fixed `Rows.antt` `pselect6` lines (`718-728`), and clarified `v0.1.0` commit SHA `c99723f` vs. annotated tag object `9c87bced`.
- **`docs/research/0001-015-refinement-model-aarch64-bridge-lemmas.md`:** Replaced the false `getrlimit #163` `-ENOSYS` / upstream removal note in §3.3, corrected Blocker A/B & H-3/H-5/H-6 primary-source citations (Linux v6.18 `entry.S`/`entry-common.c`/`syscall.c`, `ISA_A64_xml` `2026-06` filenames, Arm ARM DDI 0487 `B2.3`, `.antt` line numbers), and replaced `_Avoid_` term `simulator` with `model` at L44.
