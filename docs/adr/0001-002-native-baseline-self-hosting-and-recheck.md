# Self-host natively on aarch64-linux to a baseline fixed point with recheck

Status: Proposed

On `aarch64-linux`, Rattle will bootstrap and self-host natively from source without cross-compilation from `x86_64-linux`, ending at a reproducible **Baseline Fixed Point** (Stage 0 Cargo AnTT on `aarch64-unknown-linux-musl` → Stage 1 AnTT **Bootstrap Backend** → Stage 2 `rattle --baseline` → Stage 3 `rattle --baseline` matching Stage 2 byte-for-byte) alongside standalone `bootstrap/recheck`. Stopping at Stage 2/3 parity reflects the deliberate deferral of `quick` and `O3` tiers (see [ADR-0001-001](0001-001-baseline-first-multi-target-aarch64.md)) while preserving Rattle's from-source, independent-recheck trust story on AArch64.

## Considered Options

- **Cross-compilation from `x86_64-linux` only**: Leaves AArch64 Linux machines unable to build, verify, and self-host Rattle natively without an x86-64 host.
- **Defer AnTT Stage 1 `Bootstrap Backend` on AArch64**: Would require an external or prebuilt Stage 1 compiler binary to bootstrap on AArch64 and would break standalone `bootstrap/recheck`.
- **Run Stages 3–5 (dev + O3) on AArch64 immediately**: Requires verified AArch64 `quick` and `optimizing` codegens, which are deferred to follow-up efforts.
