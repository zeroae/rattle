# Add aarch64-linux as a verified baseline target alongside x86_64-linux

Status: Proposed

Rattle will add `aarch64-linux` as a first-class **Build Target** coexisting with `x86_64-linux` in one multi-target compiler, targeting the verified **Baseline Codegen** tier first against `@zeroae/antt-aarch64` (starting at `0.1.0`, allowing upstream releases when backend proofs need them). Focusing the initial effort on `baseline` proves the entire multi-target language seam, Armv8-MCA concurrency refinement, runtime, ELF linker, and full standard library (`core`..`std`) end-to-end without multiplying initial proof scope across register-allocating (`quick`) and optimizing (`O3`) tiers.

## Considered Options

- **Baseline + `quick` (dev) or full x86-64 parity (`baseline` + `quick` + `optimizing` O3)**: Multiplies backend and refinement proof surface by 5–10x before the multi-target and Armv8-MCA seams are proven end-to-end; deferred to follow-up efforts.
- **AArch64-only fork replacing `x86_64-linux` in place**: Avoids multi-target abstraction cost, but breaks existing `x86_64-linux` verification and diverges permanently from upstream Rattle.
- **Target identifier `"linux-arm64"`**: Inconsistent with the existing `"x86_64-linux"` (`<arch>-<os>`) convention already used in `BuildTarget` and `#![targets(...)]`.
- **Strictly read-only `@zeroae/antt-aarch64@0.1.0` pin**: Prevents upstream improvements if backend proofs reveal genuine lemma or ABI seam gaps; allowing coordinated upstream releases keeps proofs clean while still treating `@zeroae/antt-aarch64@0.1.0` as the starting point.
