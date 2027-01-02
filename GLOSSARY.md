# Rattle

A Rust-like, dependently-typed systems language whose contracts and verified compilation proofs are written in AnTT and carried down to formal processor and Linux user-space models.

## Language

**Build Target**:
A canonical architecture-and-operating-system pair (`x86_64-linux` or `aarch64-linux`) that a crate declares compatibility with and that the compiler lowers and verifies against.
_Avoid_: linux-arm64, target triple, platform arch

**Target Model**:
The formal AnTT specification of a processor and Linux user-space process (`X86`/`X86User` or `AArch64`/`AArch64User`) against which a backend states and proves `IsCompiledFrom` and `MeetsClaim`.
_Avoid_: ISA spec, simulator, emulator

**Baseline Codegen**:
The one-pass, stack-frame Rattle code generator that shares generic code, scalarizes SIMD, and acts as the fallback for optimizing tiers while proving `IsCompiledFrom` on its own.
_Avoid_: O0 backend, unoptimized backend

**Bootstrap Backend**:
The small, AnTT-written verified backend executed by AnTT during Stage 1 of self-hosting and during standalone proof rechecking (`bootstrap/recheck`).
_Avoid_: stage0 compiler, reference backend

**Baseline Fixed Point**:
Native self-hosting reproducibility where Stage 2 and Stage 3 `--baseline` builds of the Rattle compiler match byte-for-byte without requiring optimizing codegen tiers.
_Avoid_: stage 5, O3 bootstrap
