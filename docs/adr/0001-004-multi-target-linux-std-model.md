# Tag Target by arch and specialize std via HasArch and library cfg

Status: Proposed

`x86_64-linux` and `aarch64-linux` share one language, library and `stated_logic`. `RattleLanguage.Target` gains `arch : Arch` (`x86_64 | aarch64`), so the two targets are definitionally distinct and specs can dispatch on `⦃this_target : ThisTarget⦄`. `HostFacts` gains fact 7, `HasArch arch`, for crates whose code differs by architecture, and `library/{core,std}` pick that code with `#[cfg(target_arch = "...")]`. Each `rattle` builds and proves only for the **Build Target** that it runs on.

**Open, waiting for the owner: which targets a crate with no `#![targets(...)]` line supports.** Today it is `x86_64-linux` alone, and `Edition::default_targets` promises that "a new compiler never makes an old crate claim another target". The choices are:

- Every target that all its dependencies support. No x86 build breaks, and the promise is reworded.
- Both targets, by edition 2026. This breaks the promise, and stops the x86 build of any crate with no line that depends on an x86-only one, as at least 52 of this repository's do.
- `x86_64-linux` alone, as now. Each portable crate then lists both, which also lets its goals assume a 64-bit `usize`.
- Both, by a new edition that portable crates opt into.

## Considered Options

- **Split `stated_logic` per target, with `Target` untouched**: the two targets would be definitionally equal, so `HasTarget` couldn't tell hosts apart, and there would be two `compiler_hashes` graphs to keep.
- **State `std` for the build's target instead of using `HasArch`**: `std`'s contracts would no longer hold for every `ThisTarget`, which the crates above it rely on.
- **Keep only the 272 system calls that both targets have**: breaks `std::os::linux` on x86-64, and struct sizes and `O_*` flags would still differ.
- **Allow `cfg(target_arch)` in every `.rt` crate, or swap `std`'s files with Bazel's `select`**: the first lets a user's contracts differ silently by target, and `bootstrap/` would have to repeat the second.
- **One `RattleLinuxHost` for both targets**: every build would check the other target's proofs of about 300 calls.
- **No `--target` at all**: a Bazel build for the wrong platform would quietly make an executable for the host.

## Consequences

- **Proving for both targets**: a portable crate's contracts and proofs are written once and checked on each host. Goals are stated for any `ThisTarget`, and the MIR is the same unless it uses something that `cfg(target_arch)` chose. No build output passes between hosts. The type check of the MIR (`TypedCrate`), the statics' first values and the verdict are stated for the host's target alone. A verdict links each crate's theorem and type check with that target's `RattleLinuxHost`.
- **`HasArch`** (`host.target.arch ≡ arch`):
  - Every function of a crate asks for it if the crate's `cfg` reads `target_arch`, or if the crate lists exactly one target, as fact 2 (`Has64BitPointers`) works today.
  - So `core` has it, for `c_char`, as `std` does. That costs each of `core`'s functions a premise that none needs, since `c_char` is only an alias. `core`'s theorem then holds for one architecture, as it already does only for 64 bits.
  - Crates above `core` are unaffected. A caller sees a function's contract, and not what its proof asks of the host. The verdict checks that against the host, so it rejects a `std` that was compiled for the other target.
  - `IsX86` (`logic/swapping`) stays, for x86 `asm fn`s alone.
- **`stated_logic` and `linux_logic`**:
  - `stated_logic` holds `RattleCallTable` (x86-64, 301 calls) and `RattleCallTableAArch64` ([ADR-0001-003](0001-003-fetch-pin-mount-antt-aarch64.md), 272 calls). `RattleLinuxSignatures.signature_of`, `system_call_uses` and `CallNames` dispatch on `ThisTarget`.
  - `linux_logic` shares its 64-bit little-endian lemmas (`//logic/linux/host/common`), and takes `RattleLinuxHost` or `RattleLinuxHostAArch64` by platform.
- **The prover** takes its target, call table and host from one place, `prover/src/target.rt`. That replaces the x86 literals there (`:36`) and in `verdict.rt` (`:369`, `:371`), `verdict/staged.rt` (`:107`, `:144`, `:188`, `:208`, `:220`, `:234`, `:482`, `:483`), `verdict/assuming.rt` (`:334`, `:395`, for programs with foreign code) and `specs/Verdict.antt` (`:33`, `:45`, `:47`). `limits/specs/Agrees.antt` states the largest size and alignment for both targets.
- **The library**:
  - `conditions.rt` evaluates `target_arch` as the host's, in any `.rs` file, and in a `.rt` file only of `--library-crates`.
  - `c_char` is `i8` on x86-64 and `u8` on AArch64. So a clause about a `c_char`'s value sees a `ℤ` on one and a `ℕ` on the other, and a portable crate states it of the bytes instead, as `CStr` does.
  - `std` gates `struct stat`, the `O_*` flags, `env::consts::ARCH` and its generated `os/linux.rt`. Its contracts still hold for any `ThisTarget`. Its 10 calls of x86-only system calls move to `*at` and `ppoll` on both targets, and `STATX_PREFIX_BYTES` (144) no longer follows `STATUS_BYTES`.
  - The generated `Wrappers.antt` keeps the 272 shared calls, and `WrappersX86.antt` has the other 29, behind one `ArchWrappers.antt`. Each generator writes both targets' files.
- **`--target`** is a check, which every step accepts. It defaults to `BuildTarget::host()`, the target that `rattle` itself was compiled for, read from `std::env::consts::ARCH`. That also replaces `TARGET` in `driver/src/outputs.rt`. Any other target is refused before a file is read:
  - ``error: this `rattle` builds only for `x86_64-linux`, which it runs on; to build for `aarch64-linux`, run `rattle` there``
  - ``error: unknown target `NAME` ``
- **Bazel** passes `--target` from the target platform (`@platforms//cpu:*`), and by it selects `linux_logic` and `build/checked/<target>/`. `--processor` becomes an enum of the target's processors. No x86-64 invocation changes.
- **`#![targets(...)]`**:
  - `BuildTarget` gains `AArch64Linux` (`"aarch64-linux"`, encoded as `1u8`).
  - A compiler crate lists exactly the targets whose `rattle`, or whose tests, it is built into. Of the 244 with a line, 81 outside `compiler/backend` list both. `cli/verified`, `limits/optimizing`, and `base/shallow` with its tests stay x86-only, as do the 90 of the `x86`, `quick` and `optimizing` backends. The other 69 follow [ADR-0001-006](0001-006-backend-module-layout-and-sharing-seam.md). [The audit](../research/0001-005-multi-target-linux-std-coupling.md#compiler-crates-by-target) has the derivation, and the crates that would list both but depend on an x86-only one today.
  - `DependencyLacksTarget` checks every target that a crate lists, on any host, so a crate that lists both can't depend on a single-target one today. This ADR doesn't change that check.
  - x86-only crates elsewhere (`examples/zlib`, `examples/ray_tracer`, those with an `asm fn`) list `x86_64-linux`.
- **Tests**: the four general tests that call `dup2` move to `dup3`. The four of raw x86 system calls (`tests/programs/linux/{exists,others,unclaimed}`, `library/std/tests/system/replies`) list `x86_64-linux`, beside new ones for AArch64.
