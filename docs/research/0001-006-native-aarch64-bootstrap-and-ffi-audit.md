# Audit: `bootstrap/backend`, `bootstrap/image`, `abi/ffi`, and CLI x86-64 Coupling for Native AArch64 Self-Hosting

- **Ticket**: [zeroae/rattle#6](https://github.com/zeroae/rattle/issues/6)
- **Feeds into**: [zeroae/rattle#13](https://github.com/zeroae/rattle/issues/13) (Decide native AArch64 bootstrap, `bootstrap/recheck`, and AAPCS64 FFI strategy)
- **Map**: [zeroae/rattle#1](https://github.com/zeroae/rattle/issues/1)
- **Context ADRs**: [ADR-0001-001](../adr/0001-001-baseline-first-multi-target-aarch64.md), [ADR-0001-002](../adr/0001-002-native-baseline-self-hosting-and-recheck.md)

## Executive Summary

Native AArch64 Linux self-hosting to a **Baseline Fixed Point** (Stage 0 Cargo AnTT on `aarch64-unknown-linux-musl` → Stage 1 AnTT Bootstrap Backend → Stage 2 `rattle --baseline` → Stage 3 `rattle --baseline` byte-for-byte parity) plus standalone `bootstrap/recheck` is structurally well-isolated from x86-64, because Rattle already separates MIR lowering into an abstract word language (`bootstrap/backend/src/Words.antt`), links foreign code by appending segments rather than relocating foreign ELF binaries (`hosted::Image::join`), and keeps `compiler/antt-facade` (9,899 LOC Rust) and `abi/ffi/foreign` (1,028 LOC Rattle) completely ISA-independent.

The exact x86-64 coupling breaks down into six bounded surfaces:

1. **Bootstrap & Recheck Scripts (`rattle/bootstrap.sh`, `bootstrap/*.sh`, `bootstrap/mounts/`, `bootstrap/recheck/`)**: Hardcoded `musl=x86_64-unknown-linux-musl`, `../x86-model`, `RattleLanguage.Target.x86_64`, `X86|X86User` mount regexes, Stages 3–5 `optimize`/`-O3` loop, and `compiler/backend/abi/tables/assembly/src/Print.antt` (which emits x86-64 `assembler::Instruction` literals during Stage 0 `generate_sources()`).
2. **AnTT Bootstrap Backend (`rattle/bootstrap/backend/src/`, 37 files / 4,684 LOC)**: **~66% (~3,100 LOC)** is ISA-independent MIR → `Words`/`Command` lowering and ELF layout/directory logic (only importing 4-variant `Width` plus 3 single-line target constants: `target = x86_64`, `EM_X86_64 = 62`, `R_X86_64_RELATIVE = 8`). Only **~1,284 LOC across 9 files** (`X64.antt`, `Code.antt`, `Commands.antt`, `Streams.antt`, `Statements/{Calls,Atomics,Floats}.antt`, `Runtime.antt`, `Runtime/Drafts.antt`, plus ~10 lines in `Control.antt` and red-zone assumptions in `Frames.antt`) is genuinely x86-64-specific.
3. **Bootstrap Backend Proof (`rattle/bootstrap/proof/src/`, 156 files / 40,446 LOC)**: **~55% (~22,000+ LOC)** proves MIR → `Words`/`Command`, value encoding, data, and linker pieces (coupled only through `Width`, `Target`, `Convention`, and `R_X86_64_RELATIVE`/`EM_X86_64`). **~12,500–15,000 LOC (~30–37%)** is ISA-specific (`Machine/X64/*`, `Machine/Commands/*`, `Machine/{Encoder,Placed,Processor}`, `Control/{Atomics,Floats,Entering,Arguments,Routines,Calls,Passing,Returning}`, `Runtime*`, and `Theorem/*`), with `Control/Atomics` requiring Armv8-MCA reasoning in place of x86-64 TSO.
4. **Static Foreign Image (`rattle/bootstrap/image/`, `compiler/antt-facade/`, `compiler/antt/`)**: `allocator.rs` (397 LOC), `main.rs`, `for-antt/`, and `compiler/antt-facade/src/` (9,899 LOC) are **100% portable**. Only **`bootstrap/image/memory.rs` (253 LOC)** is x86-64-coupled (SSE2 intrinsics `__m128i`/`_mm_set1_epi8`/`_mm_cmpeq_epi8`/`_mm_movemask_epi8` and inline `rep movsb`/`rep stosb`). `compiler/antt/src/facade.rt` declares **125 `extern "Rust"` imports** with **0 floats, 0 128-bit ints, 0 callbacks**, max **11 C-level args** (≤3 stack args on AAPCS64), and return types `<= 16` bytes (`()`, scalars, `Box<T>`, `Slice<T>`).
5. **FFI & Hosted Linking (`compiler/backend/abi/ffi/` & `compiler/backend/link/`)**: `foreign/` (1,028 LOC) is ISA-independent. `adapters/` (`classes.rt` 158, `plan.rt` 243, `code.rt` 424) implements System V AMD64 and must be extended/paired with AAPCS64 (8 GPRs `x0..x7`, `x8` indirect result, no red zone, 16B `sp` alignment, `x29`/`x30` link save, HFA for general C FFI). `hosted::Image::join` does **not** relocate foreign ELF binaries—only `hosted/src/table.rt` (312 LOC) emits relocations in `rattle.imports` (`R_X86_64_GOTPCREL` → `R_AARCH64_ADR_GOT_PAGE` + `R_AARCH64_LD64_GOT_LO12_NC`, `R_X86_64_64` → `R_AARCH64_ABS64`, with mandatory 4-byte instruction alignment), while `hosted/src/{elf,enter,routines}.rt` (1,147 LOC) and `link/src/{elf/format,contents,relink/image}.rt` hardcode `EM_X86_64`, `R_X86_64_RELATIVE`, `0xcc` padding, and `0xe9` relink jumps.
6. **Stage 0 Reference & CLI Crates (`rattle/reference/`, `rattle/compiler/cli/`)**: `reference/` has only **4 `x86_64` sites** plus `reference/mounts/generate.sh:11` (`instruction.rt`). All CLI crates (`cli`, `bootstrap`, `rattle`, `verified`, `listing`, `header`) have `#![targets("x86_64-linux")]`, and `cli/src/arguments.rt` hardcodes x86-64 `--processor` names (`x86-64-v3` / AVX-512). Notably, `cli/verified/src/back.rt` already skips `hints` and `o3_worker` for `Generator::Baseline`.

---

## 1. Bootstrap & Recheck Scripts Audit (`rattle/bootstrap*`)

### Exact x86-64 Coupling Inventory

| File | LOC | Exact x86-64 Dependencies |
|---|---:|---|
| `rattle/bootstrap.sh` | 62 | Lines 50–59 run Stage 3 (`optimize` dev) and Stages 4–5 (`optimize -O3 --profile compiler/cli/rattle/profile.txt`) then `diff build/stage4 build/stage5`. On AArch64 Baseline Fixed Point (ADR-0001-002), Stage 3 must run `compile_with_prover` (`--baseline`) using `build/stage2/rattle_aarch64` + `link --image $image`, then `diff build/stage2 build/stage3`. |
| `rattle/bootstrap/steps.sh` | 240 | • Line 15: `musl=x86_64-unknown-linux-musl` (needs host-arch selection `aarch64-unknown-linux-musl`).<br>• Lines 67–71 (`generate_sources`): evaluates `compiler/backend/abi/tables/assembly/src/Print.antt` (131 LOC), which prints x86-64 `assembler::Instruction` literals (`Rsp, R11, Rax...`, `Mov`, `Alu`, `Imul`, `Div`, `Cmov`, `Locked(CompareSwap, ...)`, `Emit(Ret)`) into `build/compiler/backend/abi/tables/listings/src/lib.rt` (with `compiler/backend/abi/tables/listings/line.rt`, 45 LOC, `#![targets("x86_64-linux")]`).<br>• Lines 84–113 (`model_header`, `model_body`, `write_call_table`): reads `${X86_MODEL:-../x86-model}` and `logic/linux/table/model.lock`, rewriting `X86(User)?` → `RattleCallTable`.<br>• Line 168: `source_step` already passes `--baseline` for `object`. |
| `rattle/bootstrap/for-musl.sh` | 11 | Line 8 hardcodes `--target x86_64-unknown-linux-musl` when Cargo compiles host build scripts; line 11 passes `-Clinker=rust-lld` (works identically on `aarch64-unknown-linux-musl`). |
| `rattle/bootstrap/notices.sh` | 98 | Line 21 hardcodes `musl=x86_64-unknown-linux-musl`; line 86 copies `../x86-model`. |
| `rattle/bootstrap/assemble.sh` | 122 | • Lines 97–99: generates `src/Target.antt` with hardcoded `from RattleLanguage.Target use x86_64` and `Whole.declarations.target ≡ x86_64`.<br>• Lines 50, 67, 79: assumes 4096-byte pages (`pages(size)`) and 24-byte `Elf64_Rela` pointer entries (`24 * w[5]`; same size on AArch64; note 64 KiB page AArch64 kernels would require larger segment alignment if targeted).<br>• Lines 118–119: little-endian 64-bit word decoding via `basenc --base16 --decode` (ISA-independent for little-endian AArch64). |
| `rattle/bootstrap/modules.sh` | 46 | **ISA-independent** (AnTT driver wrapper + memory-scaling `each` scheduler). |
| `rattle/bootstrap/Compiled.antt` | 21 | Imports `Rattle.linux.specs.Executable.IsCompiledFrom`, `RattleMini.Program`, and `RattleMiniProof.Theorem.pieces_are_compiled`; coupled only transitively via `RattleMini`/`RattleMiniProof`. |
| `rattle/bootstrap/mounts/generate.sh` | 168 | • Lines 22–37: `write_model build/x86-model.new` from `compiler/backend/refinement/model/source/model.lock` + `write_call_table`.<br>• Line 141: external library regex only recognizes `X86|X86User` (must also recognize `@zeroae/antt-aarch64` library names, e.g. `AArch64`).<br>• Lines 155–165: rewrites `Rattle.assembler.specs.Assembler` → `RattleListing.Listing` on `runtime/specs/{Inputs,Launch,Routines,Vdso}.antt` to materialize runtime routines as AnTT `Fragment` data (the same mechanism works cleanly for an AArch64 assembler/runtime spec). |
| `rattle/bootstrap/mounts/sources` & `modules` | 50 | `sources` (41 LOC) mounts x86 crates: `assembler`, `assembler_theory`, `machine`, `parts`, `x64`, `x64_performs`, `x64_refinement`, `x64_support`, `x64_theory`, `x86_processor`. `modules` (9 LOC) imports `assembler.Lemmas`, `x64_refinement.Lemmas.Values`, etc. `stand-ins/x64/types.antt` (4 LOC) re-exports x86 register types. `listing/Listing.antt` (27 LOC) imports `Rattle.assembler.specs.Instructions.{Instruction, RelativeOp}`. |
| `rattle/bootstrap/recheck/recheck.sh` | 173 | Line 139 hardcodes `target='("RattleSpecs.ThisTarget.targeting" "RattleLanguage.Target.x86_64")'`. Everything else (`antt-core`, `quote.awk`, `cut.mir` little-endian `od -tx4/-tx8`, `assemble.sh` handoff) is ISA-independent. |
| `rattle/bootstrap/recheck/Result.antt` | 39 | Lines 12, 26, 31, 34 hardcode `from RattleLanguage.Target use x86_64` in `Wanted` and `result`. |
| `rattle/bootstrap/recheck/claim.sh` | 56 | Line 21 regex hardcodes `X86|X86User` when scanning mounts for `Claim`. |
| `rattle/bootstrap/recheck/claims/verified.{antt,crates}` | 39 | `verified.antt:11,21` hardcodes `x86_64`; `verified.crates:3,6` lists `x64_refinement` and `x86_processor`. (`cat.{antt,crates,same}` is target-independent.) |
| `rattle/bootstrap/recheck/{listing.sh,mir.sh,without-antt.sh,quote.awk,types/*}` | 400+ | **ISA-independent** (`zero` x86/target references). |

---

## 2. AnTT Bootstrap Backend & Proof Scope (`bootstrap/backend/` & `bootstrap/proof/`)

### 2.1 `rattle/bootstrap/backend/src/` — Exact LOC Breakdown (37 files, 4,684 LOC)

As documented in `rattle/bootstrap/BACKEND.md`, the Stage 1 backend lowers MIR into an abstract 64-bit word/command IR (`Words.antt`), so most of the backend never sees an x86-64 instruction:

| Category | Files | LOC | Share | Notes / Coupling |
|---|---:|---:|---:|---|
| **ISA-independent MIR → `Words` / Data / Directory** (`Chunks`, `Data`, `Item`, `Layouts`, `Numbers`, `Settled`, `Simple`, `Source`, `Symbols`, `Statements`, `Statements/Scalars`, `Statements/Vectors`, `Arithmetic/Terms`, `Linker/Directory`, `Linker/Quick`, `Linker`, `Program`, `Survey`) | 18 | 2,163 | 46.2% | Zero ISA instructions. `Program.antt:35` sets `uses_avx512 = false` in `usual_config`; `Linker.antt`/`Linker/Quick.antt` depend only on `Code` packing and `Linker/Header.antt`. |
| **ISA-independent except `Width` import** (`Words`, `Arithmetic`, `Objects`, `Operands`) | 4 | 704 | 15.0% | Only import `Width` (`Bits8/16/32/64`) from `Rattle.assembler.specs.Instructions`! Moving `Width` to a shared module (e.g. `RattleMachine` or `RattleMini.Width`) makes all 4 files 100% ISA-independent. |
| **Shared with 1-line target constants** (`Index`, `Linker/Header`, `Linker/Slots`, `Frames`, `Lib`) | 5 | 340 | 7.3% | • `Index.antt:37`: `target = x86_64`<br>• `Linker/Header.antt:24`: `e_machine = 62` (`EM_X86_64` → `183` `EM_AARCH64`)<br>• `Linker/Slots.antt:109`: `R_X86_64_RELATIVE = 8` → `1027` (`0x403`, `R_AARCH64_RELATIVE`)<br>• `Frames.antt:13,31`: `first_home = 64` (assumes 6 arg regs in `spare_depth 0..5`) and `temporary_bytes = 256` **below `rsp`** (x86 red-zone assumption — must move inside the frame on AArch64!). |
| **Mostly shared control-flow glue** (`Control.antt`) | 1 | 313 | 6.7% | Only ~10 lines coupled to x86-64: `padded` from `x64_refinement`, `8 * (needed.1 - 6)` (6 arg regs vs AArch64 internal arg-reg count), `LockedOp.Swap` for `atomic_store`/`swap`, `jump_size` (5 vs 4). |
| **Genuinely x86-64 ISA-specific** (`X64`, `Code`, `Commands`, `Streams`, `Statements/Calls`, `Statements/Atomics`, `Statements/Floats`, `Runtime`, `Runtime/Drafts`) | 9 | 1,164 | 24.9% | Note: ~110 LOC of `Code.antt` (309 LOC) is the ISA-independent `Code` byte-tree + `++` 200-byte coalescer; ~200 LOC is x86-64 ModRM/REX fast encoding (`quickly`). |
| **Total** | **37** | **4,684** | **100%** | **~3,100 LOC (~66%) reusable directly; ~1,284 LOC (~27%) to mirror/rewrite for A64.** |

#### Exact A64 Instruction Subset Needed by Stage 1 (`A64.antt` + peers)

Inspecting `X64.antt` (323), `Code.antt` (309), `Commands.antt` (154), `Streams.antt` (58), `Statements/Calls.antt` (196), `Statements/Atomics.antt` (65), `Statements/Floats.antt` (75), and `Runtime.antt` (132):

- **Fixed 32-bit encoding (`Code.antt`)**: Every A64 instruction is 4 bytes, so `jump_size = 4`, `jump_if_size = 8` (`B.<inverse> +8; B target`, since a bare `B.cond` reaches only ±1 MiB; [ADR-0001-008](../adr/0001-008-aarch64-abi-lowering-runtime-linker.md)), and `quickly` collapses from 200 LOC of ModRM/SIB/disp8/disp32 logic to a handful of bit-packers (32-bit `ℕ` words).
- **Working registers & frame (`Frames.antt`, `X64.antt`, `Statements/Calls.antt`)**:
  - `X64.antt` uses 8 working GPRs (`rax, rcx, rdx, rsi, rdi, r8, r9, r10`), `rbp` (frame pointer), `rsp` (stack pointer), `r14` (thread pointer), `r15` (stack limit), `r11` (result address / scratch). AArch64 has 31 GPRs (`x0..x30`) — ample room to map `fp = x29`, `lr = x30`, `sp`, dedicated thread-pointer / stack-limit callee-saved registers (aligned with `#12`, e.g. `x27`/`x28` or `x19`/`x20`), scratch `x9..x15` / `x16..x17`, and argument registers.
  - **Red-zone elimination**: `Frames.antt:13` places 256 bytes of expression temporaries **below `rsp`** ("No signal handler runs, so nothing else writes there"). On AArch64 Linux, AAPCS64 defines no red zone and kernel stack growth / signal delivery can clobber below `sp`. Allocating `temporary_bytes` **inside** the frame above `sp` (just adding `temporary_bytes` to `plan.size`, keeping `sp` 16-byte aligned) completely eliminates below-`sp` writes and simplifies `Machine/Processor.antt` (`IsAside`)!
  - **PC-relative image base**: `Statements/Calls.antt:147` emits `refer (LoadAddress Rax) 7 ... 0` (`lea rax, [rip - here]`) to store the executable's load base at `[rbp - image_depth]`. On AArch64, `adrp` + `add` (which covers ±4 GiB, matching x86-64's ±2 GiB range!) loads offset `0` in 8 bytes.
- **Word ALU / Bit / 128-bit Div / Byte-Compare (`X64.antt` → `A64.antt`)**:
  - Constants: `movz` + up to 3 `movk` (1–4 insns).
  - ALU: `add`, `adds`, `sub`, `subs`, `adc`, `adcs`, `sbc`, `sbcs` (for 128-bit `long_division`), `and`, `orr`, `eor`, `mul`, `umulh` (`multiply_high`), `udiv` + `msub` (`remainder`).
  - Shifts: `lslv`, `lsrv`, `asrv` (A64 already masks shift count modulo 64, matching `Words.antt`!), `lsl`/`lsr`/`asr` immediate (`ubfm`/`sbfm`).
  - Unary: `uxtb`/`uxth`/`uxtw`, `sxtb`/`sxth`/`sxtw`, `clz` (`leading_zeros`), `rbit` + `clz` (`trailing_zeros`). For `count_ones`: either 4-insn FP/SIMD (`fmov d0, x0; cnt v0.8b, v0.8b; addv b0, v0.8b; umov w0, v0.b[0]`) OR a pure-integer SWAR popcount in `Words` (avoiding SIMD completely!).
  - Comparisons & branches: `cmp`, `cset` (replaces `cmp; setcc; movzx` in 2 insns instead of 3!), `b`, and `b.<inverse> +8; b target` for every conditional branch (no `cbz`/`cbnz`/`tbz`/`tbnz`).
  - Memory (`Commands.antt`, `Streams.antt`): `ldrb`/`ldrh`/`ldr w`/`ldr x`, `strb`/`strh`/`str w`/`str x` (using `ldur`/`stur` for signed 9-bit negative offsets or `sub`+`ldr`/`str` for large frame depths).
- **Atomics (`Statements/Atomics.antt`, 65 LOC)**:
  - `fence_code`: `dmb ish` (replaces `lock add byte [rsp-8], 0`).
  - `load_code`: `ldarb`/`ldarh`/`ldar w`/`ldar x` (unlike x86-64 TSO plain `Load`, Armv8-MCA requires acquire/SeqCst!).
  - `atomic_store` / `swap` / `fetch_add` / `fetch_sub` / `compare_exchange` (8/16/32/64-bit; 16-byte atomics and non-add/sub fetch remain uncompiled stubs per `BACKEND.md`): either Armv8.0 LL/SC loops (`ldaxr[bh]`/`stlxr[bh]` + `cbnz`) OR Armv8.1-A LSE (`stlr`, `swpal`, `ldaddal`, `casal`) depending on the processor floor (ADR-0001-009 chose LSE, so no `cbnz` is emitted). Notice LSE maps 1-to-1 to x86 `Locked` instructions with no retry loop!
- **Floats (`Statements/Floats.antt`, 75 LOC)**:
  - Only scalar IEEE-754 `f32`/`f64` `add`, `sub`, `mul`, `div`, `eq`, `ne`, `gt`, `ge`, `lt`, `le`, and `f32 <-> f64` `rounding_cast` (all other float ops stay in `bootstrap/uncompiled`!).
  - A64 maps these directly: `fmov s/d, w/x`, `fadd`, `fsub`, `fmul`, `fdiv`, `fcvt`, `fcmp` + `cset` (`eq`, `ne`, `gt`, `ge`, `mi` for `<`, `ls` for `<=` — no x86 parity-flag `JP`/`JNP` dance needed because `fcmp` sets `NZCV = 0011` on NaN!).
- **Vectors (`Statements/Vectors.antt`, 118 LOC)**:
  - **Zero SIMD instructions needed!** `Vectors.antt` already lowers `from_array`, `to_array`, `each_lane`, `all_ones_if`, `select`, `to_bitmask` lane-by-lane into scalar `Words` commands.
- **Runtime (`Runtime.antt` 132 LOC + `Runtime/Drafts.antt` 46 LOC)**:
  - `Panic` emits `Brk 0` instead of `Ud2`; `StartCode`/`MapCode`/`UnmapCode`/`RemapCode`/`SpawnCode`/`WaitCode`/`WakeCode`/`ReportCode`/`CallCode` are assembled straight from the AArch64 `runtime/specs/` via the `RattleListing` mount rewrite!

### 2.2 `rattle/bootstrap/proof/src/` — Exact LOC Breakdown (156 files, 40,446 LOC)

| Subtree | Files | LOC | Share | Reuse vs Rewrite for AArch64 |
|---|---:|---:|---:|---|
| `Simple/` | 15 | 5,237 | 12.9% | **Reusable** (parameterize `Width`, `Target`, `Convention`/`Values`). |
| `Arithmetic/` | 12 | 3,476 | 8.6% | **Reusable** (MIR arithmetic → `Words`). |
| `Objects/` | 12 | 3,141 | 7.8% | **Reusable** (parameterize `Width`, `Target`, `Convention`). |
| `Encodings/` | 12 | 3,084 | 7.6% | **Reusable** (64-bit LE value layout). |
| `Link/` | 11 | 2,372 | 5.9% | **95% reusable** (parameterize `EM_AARCH64 = 183`, `R_AARCH64_RELATIVE = 1027`). |
| `Data/` | 9 | 2,326 | 5.8% | **Reusable** (parameterize `Target`/`Runtime` lemmas). |
| `Operands/` | 5 | 1,482 | 3.7% | **Reusable** (parameterize `Width`/`Target`). |
| `Activation/` | 5 | 1,297 | 3.2% | **Reusable** (frame memory invariants; adjust `IsAside` if temporaries move inside frame). |
| `Machine/Meaning`, `Words`, `Scene` | 3 | 719 | 1.8% | **Reusable** (`Words`/`Command` denotational semantics). |
| `Control/` generic (`Statements`, `Storage`, `Running`, `Plans`, `Continuing`, `Position`, `Tests`, `Returned`, `Claims`, `Inside`) | 10 | 2,336 | 5.8% | **Mostly reusable** (control-flow composition over `Words` and abstract calls/atomics/floats). |
| `Scalars`, `Mounted`, `Lib` | 3 | 66 | 0.2% | **Trivial glue**. |
| **Subtotal: Reusable / Parameterizable** | **97** | **25,536** | **63.1%** | Needs clean target-parameterization seam (`Width`, `Target`, `Convention`, `Machine.Meaning`). |
| `Machine/X64/*` | 9 | 2,608 | 6.4% | **Rewrite → `Machine/A64/*`** (`Runs`, `Steps`, `Operands`, `Operators`, `Parts`, `Division`, `Comparison`, `Theorem`). |
| `Machine/Commands/*` | 10 | 1,824 | 4.5% | **Rewrite for A64** (copy/move/fill/spread loops & `in_registers`). |
| `Machine/{Encoder,Placed,Processor}` | 3 | 987 | 2.4% | **Rewrite for A64** (simpler 32-bit fixed-width encoder proof!). |
| `Control/Atomics/*` | 4 | 1,528 | 3.8% | **Rewrite for Armv8-MCA** (biggest semantic delta vs x86 TSO; depends on `#12` concurrency refinement interface). |
| `Control/Entering/*`, `Arguments/*`, `Routines/*`, `Calls`, `Passing`, `Returning` | 17 | 4,818 | 11.9% | **Rewrite for A64** internal calling convention (`x0..x7`/frame/prologue/epilogue). |
| `Control/Floats/*` | 5 | 1,138 | 2.8% | **Rewrite for A64** scalar FP (`fadd/fsub/fmul/fdiv/fcmp/fcvt`, simpler than x86 parity flags). |
| `Runtime.antt`, `Runtime/Drafts.antt` | 2 | 399 | 1.0% | **Rewrite for A64** runtime spec / drafts. |
| `Theorem/*`, `Functions`, `Invariant`, `Host`, `Index` | 7 | 1,578 | 3.9% | **Adapt for A64** (`IsCompiledFrom`, `aarch64` target, Armv8 processor model). |
| **Subtotal: ISA-specific** | **57** | **14,880** | **36.8%** | Mirrors `#12`'s A64 instruction & Armv8-MCA refinement lemmas. |

---

## 3. Static Foreign Image & AnTT Facade (`bootstrap/image/`, `antt-facade/`, `compiler/antt/`)

### 3.1 `rattle/bootstrap/image/`

| File | LOC | Status on AArch64 Linux (`aarch64-unknown-linux-musl`) |
|---|---:|---|
| `Cargo.toml` | 37 | **100% portable**. Links `antt-elab`, `antt-meter`, `antt-native`, `antt-process-sys`, `antt-terms`, `antt-text`, `facade`. |
| `main.rs` | 19 | **100% portable**. Includes `#[path = "antt.shims"] mod shims;` and `#[link(name = "rattle.imports", kind = "static", modifiers = "+verbatim")]`. |
| `for-antt/Cargo.toml` & `for-antt/lib.rs` | 27 | **100% portable**. Patches `mimalloc` in Stage 0 AnTT to use `allocator.rs` + `memory.rs`. |
| `BUILD.bazel` | 29 | **100% portable** (`rust_test` for `memory_test` and `allocator_test`). |
| `allocator.rs` | 397 | **100% portable**. Uses Linux `mmap`/`madvise` with constants `READ_WRITE = 3` (`PROT_READ\|PROT_WRITE`), `PRIVATE_ANONYMOUS = 0x22` (`MAP_PRIVATE\|MAP_ANONYMOUS`), `DONT_NEED = 4` (`MADV_DONTNEED`) — all identical on Linux `aarch64` (`asm-generic/mman-common.h`). Uses `#[repr(align(128))]` (good for AArch64 cache lines). |
| **`memory.rs`** | **253** | **Blocked on x86-64!** Replaces musl's `memcpy`, `memmove`, `memset`, `memcmp`, `bcmp` (trusted because AnTT's kernel calls them):<br>• Lines 21–24: imports `std::arch::x86_64::{__m128i, _mm_cmpeq_epi8, _mm_movemask_epi8, _mm_set1_epi8}`.<br>• Lines 29–30, 61–63, 150–169: uses `__m128i` / `_mm_set1_epi8` for 17–64B copies and fills.<br>• Lines 100–110 (`copy_long`, `len >= 2048`): `asm!("rep movsb", inout("rcx"), inout("rdi"), inout("rsi"))`.<br>• Lines 172–179 (`memset`, `len >= 2048`): `asm!("rep stosb", inout("rcx"), inout("rdi"), in("al"))`.<br>• Lines 185–191 (`differing` in `memcmp`): `_mm_cmpeq_epi8` + `_mm_movemask_epi8`. |

**Options for `bootstrap/image/memory.rs` on AArch64**:
- **Option A (`#[cfg(target_arch = "aarch64")]` NEON in `memory.rs`)**: Keep the exact same trusted algorithm and `memory/tests.rs`: use `std::arch::aarch64::{uint8x16_t, vdupq_n_u8, vceqq_u8, vshrn_n_u16, vreinterpretq_u16_u8, vget_lane_u64}` (standard LLVM-libc / Rust AArch64 `memcmp` 4-bit-per-byte mask trick), and let `copy_up`/`copy_down`/`memset` run the 64-byte `Block` loop for all `len > 128` (AArch64 has no `rep movsb`/`rep stosb`; NEON `ldp`/`stp` quad-word loops are optimal on Armv8).
- **Option B (Portable `u64`/`u128` word loops on non-x86_64)**: Zero SIMD intrinsics (trivial to audit as trusted kernel code), keeping `asm!("", options(nostack, preserves_flags))` to prevent LLVM from turning the loop back into a recursive libcall.
- **Option C (Omit `mod memory;` on AArch64 and use musl's own AArch64 assembly)**: Note `rattle/bootstrap/LICENSE-MUSL:134` shows musl already ships hand-tuned AArch64 `src/string/aarch64/{memcpy,memset}.S`, though musl's `memcmp` is byte-wise, which may slow down Stage 0 AnTT term comparison. **Option A** (or Option B for simplest TCB, benchmarked against Option A) keeps `memcmp` fast and retains `memory_test` coverage.

### 3.2 `compiler/antt-facade/` and `compiler/antt/`

- **`rattle/compiler/antt-facade/src/`** (38 `.rs` files, 9,899 LOC): **Zero** `unsafe`, **zero** `asm!`, **zero** `target_arch`/`x86` code. Compiles unmodified for `aarch64-unknown-linux-musl`.
- **`rattle/compiler/antt/src/`** (16 `.rt` files, 3,663 LOC): Only `#![targets("x86_64-linux")]` on `src/lib.rt:19` (and `tests/src/lib.rt:6`).
- **Exact FFI footprint of `compiler/antt/src/facade.rt`** (the *entire* foreign boundary needed for Stage 2/3 self-hosting):
  - **125** `extern "Rust"` functions (`rattle shims` generates 125 `#[unsafe(no_mangle)] unsafe extern "C" fn rattle_shim_*` wrappers into `build/stage2/antt.shims`).
  - **0** floating-point (`f32`/`f64`) parameters or returns.
  - **0** 128-bit integer (`u128`/`i128`) parameters or returns.
  - **0** `extern "C" fn` callbacks.
  - **Max C-level parameter count**: **11** (counting each `&str`/`&[u8]` slice as 2 C parameters `(*const T, usize)`). On AAPCS64 (`x0..x7` = 8 GPRs), at most **3 integer words** spill to the stack.
  - **Return types**: `()`, `bool`, `u32`, `u64`, `usize`, opaque `Box<T>` (1 word in `x0`), and `#[repr(C)] struct Slice<T>(*const T, usize)` (16 bytes, two integer words returned in `x0, x1` under AAPCS64).

---

## 4. FFI Adapters, Hosted Linking, and ELF Relocations (`abi/ffi/` & `link/`)

### 4.1 `rattle/compiler/backend/abi/ffi/foreign/` (5 `.rt` files, 1,028 LOC)

- **100% ISA-independent** except `#![targets("x86_64-linux")]` (`src/lib.rt:9`).
- `shims.rt` (236 LOC) generates portable Rust `extern "C"` shims (`#[repr(C)] struct Slice<T>(*const T, usize)`). `c.rt`, `rust.rt`, and `crossing.rt` validate types and serialize `Crossing` constants without any arch assumptions.

### 4.2 `rattle/compiler/backend/abi/ffi/adapters/` (5 `.rt` files, 1,157 LOC)

- `lib.rt` (192 LOC) and `pointers.rt` (140 LOC) are target-independent except `#![targets("x86_64-linux")]` (`lib.rt:9`).
- **`classes.rt` (158 LOC), `plan.rt` (243 LOC), `code.rt` (424 LOC)** are 100% coupled to System V AMD64 + x86-64 `assembler`.

#### System V AMD64 vs. AAPCS64 Adapter Delta

| Dimension | System V AMD64 (current `adapters/`) | AAPCS64 (required for `aarch64-linux`) | Needed for Stage 2/3 self-hosting? |
|---|---|---|---|
| Integer arg registers | 6 (`rdi, rsi, rdx, rcx, r8, r9`) | **8** (`x0..x7`) | **Yes** (up to 11 C args in `antt.shims`) |
| Float/SIMD arg registers | 8 (`xmm0..xmm7`) | **8** (`v0..v7` / `d0..d7` / `s0..s7`) | No for `antt`; yes for general C FFI |
| Indirect result pointer | First GPR (`rdi`), also returned in `rax` | Dedicated **`x8`** (not returned in `x0`, does not consume `x0..x7`) | No for `antt` (all returns `<= 16`B); yes for general C FFI |
| Composites `<= 16` B | Classify each 8B eightbyte (`Integer`/`Float`/`Padding`) | **Non-HFA**: 1–2 GPRs (`x0..x7` args, `x0..x1` return); if `align == 16`, **even-register alignment** (`x0, x2, x4, x6`) and 16B stack alignment (`NGRN = (NGRN + 1) & ~1`).<br>**HFA** (1–4 homogeneous `f32`/`f64` fields, up to 32 B): 1–4 consecutive `s`/`d` registers (`v0..v7` args, `v0..v3` return). | **Yes** for 16B `Slice<T>` return in `x0, x1`; HFA & 16B-aligned structs only for general C FFI |
| Composites `> 16` B (non-HFA) | Copied by value onto callee stack | **Passed by reference**: caller allocates copy on stack and passes its pointer in next GPR (`x0..x7`) or stack slot! (Major AAPCS64 simplification vs SysV!) | No for `antt`; yes for general C FFI |
| Variadic float count | `mov eax, 8` (`bound_floats()`) | **None** (no-op on AAPCS64) | **Yes** (remove `bound_floats`) |
| Red zone | `RED_ZONE_BYTES = 128` below `rsp` (`code.rt:33`) | **0 bytes** (no red zone on AAPCS64!) | **Yes** — must open frame before saving incoming arg registers (`x0..x7`, `x8`, `v0..v7`)! |
| Stack alignment & link reg | `call` pushes RIP; `rsp % 16 == 8` at entry | `blr` writes `x30` (`lr`); **`sp % 16 == 0` at every memory access** (hardware SP-alignment fault otherwise) | **Yes** — save `(x29, x30)` in prologue, restore before `ret` |
| Narrow scalar extension | `load()` masks `bool` (`& 1`) and sign/zero-extends `1/2/4` B | Same (`and w, w, #1`; `sxtb/sxth/sxtw` / `uxtb/uxth/uxtw`) | **Yes** (`bool`, `u32` in `antt.shims`) |

### 4.3 `rattle/compiler/backend/abi/ffi/hosted/` (9 `.rt` files, 2,226 LOC) & `rattle link --image`

A key finding of this audit: **`rattle link --image` does NOT parse or relocate a foreign musl/Rust ELF binary!** Instead (`hosted/src/lib.rt:6-10`, `image.rt`, `table.rt`):
1. `rattle imports` emits a tiny `ET_REL` object (`rattle.imports`) containing a single `.rattle.imports` section (plus `.init_array.00000` for libraries).
2. Cargo / `rust-lld` links `rattle.imports` + `antt.shims` + `antt-facade` + `musl` into a fully linked static ELF executable `image`.
3. `rattle link --image image` reads `image`'s ELF header, `PT_LOAD` segments, and `.rattle.imports` entries; generates stubs inside the Rattle program pointing back to `.rattle.imports` by fixed virtual-address distance (`LoadAddress - distance`); links the Rattle program; and `Image::join` appends a merged `PT_PHDR` table + the Rattle `PT_LOAD` segments + merged `.symtab`/`.strtab` after `image`, patching only the 8-byte relative jump distances inside `.rattle.imports`.

| File | LOC | x86-64 Coupling & AArch64 Replacement |
|---|---:|---|
| `boundary.rt`, `image.rt`, `program.rt`, `symbols.rt` | 715 | **ISA-independent** (uses `LIBC = ["exit", "mprotect", "pthread_create", "pthread_detach", "pthread_getspecific", "pthread_key_create", "pthread_self", "pthread_setspecific"]`, all present identically in `aarch64-unknown-linux-musl`). Note `image.rt:163-167` (`aim`) patches the last 8 bytes of `first_code` and export entries with `from_table + target - word`. |
| `elf.rt` | 340 | Line 18 hardcodes `EM_X86_64 = 62` (checked in `Header::read:79`, written in `Header::write:98`). Parameterize with `EM_AARCH64 = 183`. |
| **`table.rt`** | **312** | **x86-64 ELF relocations & trampolines**:<br>• `JUMP = [0xff, 0x25, 0, 0, 0, 0]` (`jmp [rip+disp32]`) with **`R_X86_64_GOTPCREL` (9)** and `DISTANCE_ADDEND = -4`.<br>• Library `.rela.init_array.00000`: **`R_X86_64_64` (1)**.<br>• `first_code(false)`: `lea rbx, [rsi - 8]` + `jump_into_program()`.<br>• **AArch64 replacement**:<br>  1. **Critical alignment rule**: `table.rt` currently packs `IMPORT`/`EXPORT` + NUL-terminated name directly before `JUMP` with **no alignment padding**. On AArch64, every entry's jump sequence MUST be **4-byte aligned** (and `.rattle.imports` section `align = 8`, with 0-padding between the NUL terminator and jump start, and 8-byte alignment before the patched `.quad` distance word!).<br>  2. **Import jump (12 bytes, 3 insns using `x16` = `ip0`)**: `adrp x16, sym@GOT` (**`R_AARCH64_ADR_GOT_PAGE` = 311 / `0x137`**) + `ldr x16, [x16, :got_lo12:sym]` (**`R_AARCH64_LD64_GOT_LO12_NC` = 312 / `0x138`**) + `br x16` (all addends `0`). Works for static PIE, non-PIE, and shared objects without ±128 MiB range limits.<br>  3. **Library constructor relocation**: **`R_AARCH64_ABS64` = 257 (`0x101`)**.<br>  4. **`first_code(false)`**: `sub <handoff_reg>, x1, #8` (in AAPCS64 `main(argc=x0, argv=x1, envp=x2)`, `argv - 8` points to `argc` on the initial Linux stack, matching x86 `lea rbx, [rsi - 8]`), followed by `jump_into_program()`: `adr x16, #16; ldr x17, [x16]; add x16, x16, x17; br x16; word: .quad 0` (16 bytes code + 8 bytes patched distance, exact match for `Image::aim`!). |
| **`routines.rt`** | **349** | **100% x86-64 `assembler`**: `_hosted_main`, `spawn` (`pthread_create` + `mprotect` `GUARD`), `stub` (`adrp`/`add` `Marker::LoadAddress` - `distance` + `br x16`, no `bound_floats`), `open_frame`/`close_frame` (save/restore AArch64 callee-saved `x19..x28, x29, x30` instead of `rbx, rbp, r12..r15`; `d8..d15` need no save, since `aarch64/assembler` can name only `v0..v7`). |
| **`enter.rt`** | **458** | **100% x86-64 `assembler`**: `_enter`, `_adopt_thread`, `_borrowed_size`, `_end_thread`, `create_key`/`push_record`/`pop_record`. Assumes `RED_ZONE_BYTES = 128` (`STACK_ARGUMENTS = FRAME_BYTES + RED_ZONE_BYTES + 8`, `enter.rt:55,179`) — on AArch64 must coordinate frame layout with `adapters/code.rt` without a red zone, and preserve AArch64 return regs (`x0, x1`, `d0..d3`) across `free_spare` in `return_stack`. |

### 4.4 `rattle/compiler/backend/link/` & `object/` (ELF Relocations & Incremental Relink)

| File | LOC | x86-64 Coupling & AArch64 Replacement |
|---|---:|---|
| `link/src/elf/format.rt` | 173 | Line 26: `EM_X86_64 = 62` → `EM_AARCH64 = 183`. Line 92: `R_X86_64_RELATIVE = 8` → **`R_AARCH64_RELATIVE = 1027` (`0x403`)**. |
| `link/src/contents.rt` | 312 | Line 33: `PADDING: u8 = 0xcc` (`int3`, 1-byte trap). On AArch64, code padding must be a 4-byte trap instruction (`brk #0` = `0xd4200000`, bytes `[0x00, 0x00, 0x20, 0xd4]`), requiring 4-byte-aligned code slots (already satisfied by `SLOT_ALIGNMENT = 16`). |
| `link/src/relink/image.rt` | 526 | Line 25: `JUMP_OPCODE: u8 = 0xe9`; line 494: `jump(from, to)` emits `0xe9` + `Field::Near` (`jmp rel32`). On AArch64, emit 4-byte `b imm26` (`0x14000000 \| (((to - from) >> 2) & 0x03ff_ffff)`). All other files in `relink/` (`changes.rt` 459, `imports.rt` 119, `uses.rt` 173, `spare.rt` 67, `write.rt` 84) are **ISA-independent**. |
| `object/src/relocation.rt` | 248 | `Field::{Near, Address, NearOrStub, AddressOrStub, FarLow, FarHigh, WordLow, WordHigh}` + `JUMP = 0xE9` are x86-64 internal object relocations (coordinate with `#12` for AArch64 `Field` variants: `Branch26`, `CondBranch19`, `AdrpAdd`, etc.). |

#### Summary Table: Complete ELF Relocation Set Required for AArch64 Self-Hosting

| Where | x86-64 Relocation | Value | AArch64 Relocation | Value | Purpose |
|---|---|---:|---|---:|---|
| `link/src/elf/format.rt`, `bootstrap/backend/src/Linker/Slots.antt` | `R_X86_64_RELATIVE` | 8 | `R_AARCH64_RELATIVE` | 1027 (`0x403`) | `.rela.dyn` static-PIE pointer table |
| `hosted/src/table.rt` (imports) | `R_X86_64_GOTPCREL` | 9 | `R_AARCH64_ADR_GOT_PAGE` + `R_AARCH64_LD64_GOT_LO12_NC` | 311 (`0x137`), 312 (`0x138`) | `.rela.rattle.imports` GOT jump to `antt.shims` & musl `LIBC` |
| `hosted/src/table.rt` (library ctor) | `R_X86_64_64` | 1 | `R_AARCH64_ABS64` | 257 (`0x101`) | `.rela.init_array.00000` library constructor (only for `rattle_exports` libraries) |
| ELF header (`link`, `hosted`, `bootstrap`) | `EM_X86_64` | 62 | `EM_AARCH64` | 183 (`0xB7`) | `e_machine` in `Elf64_Ehdr` |

---

## 5. Stage 0 Reference Frontend & CLI Crates (`reference/`, `compiler/cli/`)

### 5.1 `rattle/reference/` (Stage 0 AnTT Frontend)

Almost completely ISA-independent! Only **5 sites** reference x86-64:
1. `reference/src/Program/Linking.antt:31`: `target = x86_64;`
2. `reference/src/Encoding/Constants.antt:46, 64`: `on_target x86_64 ty`
3. `reference/src/Program/Definitions.antt:147`: `on_target x86_64 it`
4. `reference/stage0/src/Lib.antt:368`: `target = x86_64;`
5. `reference/mounts/generate.sh:11`: mounts `compiler/backend/x86/assembler/src/instruction.rt` to generate `reference/mounts/assembler_types/src/Lib.antt`.

`reference/src/Names/Attributes.antt:39` recognizes `"targets"` as a valid crate attribute without validating target strings, so `#![targets("x86_64-linux", "aarch64-linux")]` passes Stage 0 unchanged.

### 5.2 `rattle/compiler/cli/{bootstrap,rattle,verified,listing,src}`

| Crate / File | Exact x86-64 Coupling |
|---|---|
| `#![targets("x86_64-linux")]` | Present on `cli/src/lib.rt:12`, `cli/bootstrap/src/main.rt:7`, `cli/rattle/src/main.rt:6`, `cli/verified/src/main.rt:10`, `cli/listing/src/main.rt:12`, `cli/header/src/lib.rt:9`. `cli` and `cli/header` must add `"aarch64-linux"` ([ADR-0001-004](../adr/0001-004-multi-target-linux-std-model.md)). The four programs stay x86-only and get AArch64 siblings ([ADR-0001-006](../adr/0001-006-backend-module-layout-and-sharing-seam.md)). |
| `cli/src/arguments.rt:141, 829-830` | `--processor` accepts only `"x86-64-v3"` and `"x86-64-v4+vbmi2+vnni+vpopcntdq"` (returning a `bool` for `uses_avx512`). Needs `--target`, which defaults to the host's target and refuses any other ([ADR-0001-004](../adr/0001-004-multi-target-linux-std-model.md)), and target-appropriate processor selection. |
| `cli/src/messages.rt:147` | Hardcoded error string `"isn't a valid ELF executable for x86-64"`. |
| `cli/rattle/src/proofs.rt:638`, `sources.rt:246` | Hardcoded AVX-512 verdict guidance strings. |
| `cli/rattle/BUILD.bazel:14-15` | `o3 = True, profile = "profile.txt"` — x86-64 O3 PGO profile. `rattle_aarch64` has its own `BUILD.bazel`, with `baseline = True` and neither of these ([ADR-0001-006](../adr/0001-006-backend-module-layout-and-sharing-seam.md)). |
| `cli/verified/src/back.rt:45-64` | **Baseline-ready!** `read_hints` returns empty for `Generator::Baseline`, and `workers` skips `o3_worker` for `Generator::Baseline`. Only `#![targets(...)]`, `verified/specs/Compiling.antt`, and `bootstrap/recheck/claims/verified.{antt,crates}` need target parameterization. |

---

## 6. Concrete Options & Implications for `#13`

1. **Sharing `bootstrap/backend/` and `bootstrap/proof/` vs. duplicating**:
   - **Recommended**: Keep the ~3,100 LOC MIR → `Words`/Data/Linker-Directory core and ~25,500 LOC `Words`/Data/Objects/Simple/Arithmetic/Link proof shared by factoring `Width` out of `Rattle.assembler` and parameterizing by target (`Target`, `Convention`, `Code`/`Machine`). Add parallel A64 modules (`A64.antt`, `CodeA64.antt`, `CommandsA64.antt`, `StreamsA64.antt`, `Statements/{Calls,Atomics,Floats}A64.antt`, `RuntimeA64.antt`, and `proof/src/Machine/A64/*`, etc.) — OR structure `bootstrap/backend/arch/{x64,a64}/` with a single target-selected mount in `bootstrap/mounts/generate.sh` so shared modules import `RattleMini.Arch.*` with zero runtime overhead during AnTT normalization!
   - **Why mount-selected `Arch` matters for AnTT performance**: Stage 1 evaluates `bootstrap/backend/` inside `antt nf` (currently ~4 GiB/job). Avoiding extra runtime target-dispatch branches in `Words` → `Code` keeps Stage 1 evaluation speed and memory comparable to x86-64.
2. **AArch64 `bootstrap/backend/` red zone & atomics**:
   - Move `temporary_bytes` (256 B) **inside** the stack frame above `sp` on AArch64 (no red zone).
   - Coordinate `#12` and `#13` on **Armv8.1-A LSE vs. Armv8.0 LL/SC**: if `#12` adopts LSE (`swpal`/`ldaddal`/`casal`), `bootstrap/backend/src/Statements/Atomics.antt` and `bootstrap/proof/src/Control/Atomics/*` avoid LL/SC retry loops completely; if Armv8.0 baseline is required, LL/SC loops are still small (~30 LOC in `Atomics.antt`) but add loop-termination / fairness proof obligations under Armv8-MCA.
3. **`bootstrap/steps.sh` `generate_sources()` (`abi/tables/assembly/src/Print.antt`)**:
   - Don't overlook this in `#13`! `compiler/backend/abi/tables/assembly/src/Print.antt` (131 LOC) is evaluated at Stage 0 to emit dynamic-table runtime listings in x86-64 `assembler` syntax. AArch64 needs a matching `PrintA64.antt` (or target-parameterized `Print.antt`) generating A64 table-runtime listings (`line.rt`) before Stage 1 can compile `bootstrap_aarch64`.
4. **Phased AAPCS64 FFI (`abi/ffi/adapters/` + `hosted/`)**:
   - **Stage 2/3 self-hosting minimum**: `antt.shims` (125 fns) + 8 musl `LIBC` calls need **only** AAPCS64 integer args (`x0..x7` + stack), `<= 16`B integer/struct returns (`x0, x1`), narrow integer sign/zero extension + `bool` masking, no-red-zone frame save/restore (`x29`/`x30`), `hosted/table.rt` (`R_AARCH64_ADR_GOT_PAGE` + `R_AARCH64_LD64_GOT_LO12_NC` + 4-byte alignment + `x1 - 8`), and `hosted/{routines,enter}.rt`.
   - **Full C FFI parity**: Adds `v0..v7` float args/returns, HFA (1–4 `f32`/`f64`), 16B-aligned even-register alignment, `x8` indirect returns, `> 16`B by-reference argument copies, and `R_AARCH64_ABS64` library constructors. Implementing the full AAPCS64 `classes.rt`/`plan.rt`/`code.rt` (~850 LOC total, comparable to x86-64's 825 LOC) upfront is clean and avoids revisiting `adapters/` later.
5. **`bootstrap.sh` Baseline Fixed Point flow on AArch64**:
   - Detect host arch (`uname -m`: `x86_64` vs `aarch64`) to set `musl=${arch}-unknown-linux-musl` in `steps.sh`, `for-musl.sh`, and `notices.sh`.
   - On `aarch64`, run Stage 0 (`build_antt` + `generate_sources` + `mounts/generate.sh`) → Stage 1 (`compile_with_antt` producing `build/stage1/bootstrap_aarch64`) → Stage 2 (`compile_with_prover build/stage1/bootstrap_aarch64 build/stage2` + `build_image` + `link --image $image`) → Stage 3 (`compile_with_prover build/stage2/rattle_aarch64 build/stage3` + `link --image $image`) → `diff --recursive --brief build/stage2 build/stage3` → `install build/stage3/rattle_aarch64 build/rattle`.
   - For `bootstrap/recheck`, parameterize `recheck.sh`, `Result.antt`, `assemble.sh`, `claim.sh`, and `claims/verified.{antt,crates}` by `TARGET` (`x86_64` | `aarch64`), verifying `verified` compiled with `--baseline`.
