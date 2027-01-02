# Research: What the x86-64 and AArch64 backends share, by site, crate and module

- **Ticket**: [Decide backend module layout and code-sharing seam between x86-64 and AArch64](https://github.com/zeroae/rattle/issues/10)
- **Parent Map**: [Map: Verified AArch64 (aarch64-linux) backend for Rattle](https://github.com/zeroae/rattle/issues/1)
- **Feeds into**: [ADR-0001-006](../adr/0001-006-backend-module-layout-and-sharing-seam.md), which has the decisions and their reasons
- **Source**: this repository at `67c730803`. Paths are under `rattle/`, and "the backend" is `compiler/backend/`.
- **Outside sources**: Linux v6.18, for where it loads programs (section 1)
- **Status**: Read from the source. No AnTT, no build and no Bazel was run for this note, so what a proof or a build would do is marked as untested.

## 1. The address bound

x86-64's user addresses end at `2 ^ 47`, and AArch64's at `2 ^ 48`. With 4 KiB pages, Linux v6.18 on arm64 gives a process `2 ^ 48` bytes of addresses (`DEFAULT_MAP_WINDOW_64`, `arch/arm64/include/asm/processor.h:55`, and `memory.h:56-64`), and loads position-independent executables above `2 ^ 47`. There are two kinds:

- **With no interpreter, as Rattle's are** (`is_static`, `link/specs/Loading.antt:31`). Linux maps the file as `mmap` would (`fs/binfmt_elf.c:1146-1175`), so at the highest room below `mmap_base`. That lies below `2 ^ 48` by the stack's limit, at least 128 MiB, and a random offset of less than `2 ^ 45` (`mm/util.c:434-462`). It is below `2 ^ 47` only if the stack's limit is many TiB, or is unlimited, in which case Linux starts at a quarter of the space (`mm/util.c:472-473`).
- **With an interpreter.** Linux adds a random offset to `ELF_ET_DYN_BASE` (`fs/binfmt_elf.c:1138-1145`), which is two thirds of the space (`arch/arm64/include/asm/elf.h:133`). The model has it as `0xAAAAAAAAA000` (`aarch64-user/AArch64User/Abi/Limits.antt:20`). For a file of the first kind, only the `brk` area goes there (`fs/binfmt_elf.c:1326`).

On an arm64 host with Linux 6.17, three runs of a static PIE and three of an ordinary one all had their code above `2 ^ 47`.

`2 ^ 48` is also the most that the witness tables can take. `abi/tables/model/src/Format.antt` keeps a depth above it (`depth_unit = 2 ^ 48`).

### 1.1 These 48 lines take `address_end`

Each is in a crate that both backends use. Paths are under `compiler/backend/`.

| Crate | Lines |
|---|---|
| `abi/tables/model/src` (9) | `Executable.antt:104,106,110`; `Encoding.antt:309,313,345`; `Reads.antt:111`; `Queries.antt:70`; `Proofs/Numbers.antt:34` |
| `abi/tables/runtime/src` (22) | `Meaning.antt:36`; under `Proofs/`: `Tables.antt:157,179,277`; `Words.antt:47`; `Heads.antt:191,195`; `Links.antt:37,42,152`; `Shapes/Headers.antt:186`; `Shapes/Rows.antt:127,173`; `Steps/Recipes.antt:99,297,499`; `Steps/Forcing.antt:95`; `Steps/Applying.antt:90,103`; `Sharing.antt:54`; `Blocks.antt:215,229` |
| `abi/tables/cache/src` (1) | `Proofs.antt:60` |
| `abi/tables/linking` (2) | `specs/Loaded.antt:199`; `lemmas/Theorem.antt:430` |
| `link/specs` (2) | `Placement.antt:56`; `Internal/Elf.antt:138` |
| `refinement/function/src` (5) | `Agreement.antt:97`; `Proofs/Frame.antt:202`; `Proofs/Moves.antt:157,195,206` |
| `refinement/threads/src`, in the parts that move to `threads_common` (7) | `Build.antt:89,96,101`; `Loaded.antt:50`; `Stubs.antt:323,333,371` |

`Queries.antt:70` and `Applying.antt:90,103` bound counts, which they derive from addresses.

Some of these files also name `x86_64` itself, as `refinement/function/src/Agreement.antt:97` and `abi/tables/linking/specs/Loaded.antt:172` do for the page size. Those take the target's.

### 1.2 These lines are in shared crates, and stay as they are

| Site | Why |
|---|---|
| `link/lemmas/Mapping.antt:53` | It comes from `X86User`, so it moves to the adapter `link/x86`. AArch64's adapter has its own. |
| `link/proofs/Invariants/Elf/Sections.antt:17` | It bounds an offset in a file. |
| `refinement/behavior/src/Budget.antt:39` | `bytes_for` is trusted, and [ADR-0001-007](../adr/0001-007-aarch64-trusted-theorem-specification.md) keeps it. |
| `runtime/src/launch.rt:24` | `MAX_STACK_BYTES` goes to `runtime/config`, by target ([ADR-0001-008](../adr/0001-008-aarch64-abi-lowering-runtime-linker.md)). |
| `compiler/limits/src/lib.rt:59` | `MAX_IMAGE_BYTES` is a sixth of a `2 ^ 47` space. On AArch64 it is only lower than it has to be. |

### 1.3 x86-only sites, which stay literal

- `codegen/specs/Closed.antt:67`, and its lemma `codegen/specs/Lemmas/Closed/Statics.antt:78`. The first is trusted (see [section 2](#2-what-trusted-statements-cite)).
- `abi/tables/{lemmas,assembly}`
- `runtime/{specs,theory}`, `runtime/src/pages.rt:19` and `runtime/src/lib.rt:130,143,207`
- The rest of `refinement/threads`, and `refinement/{linux,x86,model}`
- `codegen/{baseline,quick,optimizing,common}` and `x86/*`

`driver`, `cli`, `proving`, `bodies`, `object`, `abi/layout`, `abi/ffi/foreign`, `abi/tables/recipes`, `link/versions` and `link/prune` have none.

### 1.4 `RattleFunction` is low enough to hold `address_end`

In the compiler, `refinement/function` depends only on `refinement/{behavior,instances}`. `abi/tables/model` and `abi/tables/runtime` don't depend on it yet, and each gains that without a cycle. `abi/tables/cache` and `refinement/threads` have it already. `link` and `abi/tables/linking` get it from their logic bundle.

`address_end` should reduce to `2 ^ 47` for x86-64, so that those proofs keep their text. This is untested, since `Target.arch` isn't in the source yet.

## 2. What trusted statements cite

The trusted definitions are those in the reading order of `refinement/DETAILS.md`.

**`program_of`** (`codegen/specs/Program.antt`) is fixed to `x86_64` and `linux_calls`.
- `IsBuiltFrom` and `IsBuiltWithRoutines` cite it. `IsCompiledFrom`, `MeetsClaim` and `IsHost` take a `Program`, and don't.
- `link` from `RattleGuarantees.Crates` already takes the target, the limits and the calls. So `program_for target calls limits = link target limits calls` should equal x86's by `refl`. This is untested.
- `Prunes`, `PrunesFrom` and their neighbours in `passes/prune` cite it too, and aren't trusted.

**The address bound.** Of the modules that the trusted statements import, only `codegen/specs/Closed.antt:67` and `refinement/behavior/src/Budget.antt:39` have it, and neither changes. No crate that will be shared uses `Closed.antt`.
- But AArch64's `IsBuiltFrom` needs an `IsClosed` whose statics lie below `2 ^ 48`, so it gets its own. `Closed.antt` has 98 lines. It uses `function_constants` and `in_constants` from the x86 crate's `codegen/baseline/refinement/specs/Internal/Uses.antt`, which has 42.

**`Named` and `Crate`** are trusted, and `driver` and `prover` need them. `Named` is a struct in `codegen/src/unit.rt`, and `Crate` a record in `codegen/specs/Crate.antt`. They move to `codegen_core` word for word, which changes import lines in `Program.antt`, `Assembled.antt` and `codegen/common/assembly/specs/Assembly.antt`.

**The verdict's steps.** `verdict` and `conditional_verdict` in `cli/rattle/src/proofs.rt` read the crates' theorems, have AnTT check them, and hand the result to what writes the executable. `docs/THREAT_MODEL_DETAILS.md:214` lists that as trusted. Both move to `cli/commands`, and each `rattle` implements the writing.

## 3. Crates by target

A compiler crate lists the targets whose `rattle`, or whose tests, it is built into ([ADR-0001-004](../adr/0001-004-multi-target-linux-std-model.md)). Of the 244 with a `#![targets(...)]` line, 89 list both, and 155 stay x86-only.

| Where | Both | x86-only |
|---|---|---|
| Outside the backend (85) | 75 | 10: the six programs of [section 3.1](#31-programs-that-become-pairs), `cli/verified`, `limits/optimizing`, `base/shallow` and `base/shallow/tests` |
| `backend/x86`, `codegen/{quick,optimizing}` and `passes/quick-specialize` (90) | 0 | 90 |
| The rest of the backend (69) | 14 | 55 |

The 14 are:
- `object`, `bodies`
- `link`, `link/tests`, `link/prune`, `link/prune/tests`, `link/versions`
- `abi/layout`, `abi/layout/tests`, `abi/ffi/foreign`
- `abi/tables/recipes`, `abi/tables/tests/errors`
- `passes/prune/pass`, `passes/prune/pass/tests`

`abi/tables/linking` has no line, and supports both once the crates that it depends on do.

### 3.1 Programs that become pairs

| x86-64, unchanged | AArch64 |
|---|---|
| `cli/rattle` | `cli/rattle_aarch64` |
| `cli/bootstrap` | `cli/bootstrap_aarch64` |
| `cli/listing` | `cli/listing_aarch64` |
| `driver/tests:driver_tests` | `driver_tests_aarch64` |
| `driver/tests/random_edits` | `random_edits_aarch64` |
| `driver/tests/reruns` | `reruns_aarch64` |

`cli/verified` and `cli/verified_aarch64` are already a pair.

### 3.2 What frees each shared crate from x86-only ones

| Crate | Reaches today | What frees it |
|---|---|---|
| `driver` | `codegen` | `codegen_core`, and a trait at three places: `back.rt:159-178` (compiling), `back/series.rt:59-67` and `scratch.rt:23,68` |
| `cli` | `driver`, `codegen`, `runtime`, `adapters`, `hosted` | `codegen_core`, `runtime_config`, `hosted_core`, and a trait for about ten functions, called in `steps.rt`, `arguments.rt:535` and `disk.rt:97` |
| `proving/prover`, `proving/statements/tests/check` | `codegen`, `abi/tables` | `codegen_core`, and `abi/tables/recipes` once that is free |
| `bodies`, `link/versions` | `codegen` | `codegen_core` |
| `passes/prune/pass` | `codegen`, `pruned` | `codegen_core` and `pruned_core`. `specs/Shown.antt:62,110` and `lemmas/Writing.antt:288` ask for `target ≡ x86_64`, and `lemmas/Showing.antt:344` reads x86's largest type size, so those are generalized. |
| `abi/tables/linking` | `x86/assembler`, only for `specs/Loaded.antt` | `Loaded.antt` moves to `object` |
| `abi/tables/recipes` | `x86/assembler`, for `Loaded.antt` and `split_text` | Both move to `object`, and `abi/tables/linking` is shared |

`DependencyLacksTarget` refuses a crate that lists both targets and depends on a single-target one. With these, none does.

### 3.3 New crates

`bootstrap/steps.sh` names a crate by the last part of its label, so that has to be unique. None of these is taken today.

| Label | What it is |
|---|---|
| `backend/codegen/core:codegen_core` | The front end's view of a backend. The label `codegen/core` alone would clash with `library/core`. |
| `backend/passes/prune/core:pruned_core` | The neutral definitions from `pruned` |
| `backend/runtime/config:runtime_config` | `RuntimeConfig`, and `MAX_STACK_BYTES` by target |
| `backend/link/x86:link_x86`, `backend/link/aarch64:link_aarch64` | The loading adapters |
| `cli/commands` | What the two `rattle` programs share |
| `cli/backend/x86:cli_x86`, `cli/backend/aarch64:cli_aarch64` | Each target's implementation of the trait in `cli` |
| `driver/tests/checks:driver_checks` | The test bodies of the three pairs in `driver/tests` |

### 3.4 MIR passes

| Crate | Placed | Why |
|---|---|---|
| `passes/prune/{pass,theory}` | Shared | A baseline build runs only `Prune` (`BASELINE_PASSES` in `build/src/config.rt:11`). |
| `passes/common/theory` | Shared | `prune/theory` uses it. Two modules are about x86-64: `Proofs/BlockIds/Linux.antt` names its call table, and a hypothesis in `Proofs/Constants.antt:119` names its target. Only x86-only passes use them, and neither loads a Target Model. |
| `passes/prune/executable` | x86-only, beside `pruned_aarch64` | Its theorem is about `IsBuiltFrom`. |
| `passes/{atomics,statics,recursion,optimize,quick-specialize}`, `passes/common/{evidence,executable,resume,routines}` | x86-only | Only `quick` and O3 builds run them. |

`passes/prune` needs `RattleMirOptimizer` and `RattlePruning`, which `base_front_logic` lacks. So it takes a second neutral bundle, `base_pass_logic`, that adds those two.

## 4. `codegen_core`

| From x86's `codegen` | Why it is needed |
|---|---|
| `Unit`, `Named`, `Part`, `without_body` | `driver`, `prover`, `bodies`, `link/versions`, `cli` |
| `Header`, `Signature`, `Passing` | `driver`. The largest result in registers is 56 bytes on x86-64 and 64 on AArch64. |
| `Declarations`, `Definitions`, `Neighbors`, `Context`, `Refusal`, `Seen` | `driver`, `cli`, `cli/commands` |
| `Crate`, and the neutral specs of the above | `prover`, `passes/prune/pass` |
| Copies of `as_type` to `code_of`, and `program_for` | `prover` and `passes/prune`. x86's originals are trusted, and stay. |

## 5. `cli/rattle`'s modules

Of its 6,351 lines, about 5,300 don't depend on the backend.

| Goes to `cli/commands` | Lines |
|---|---|
| `proofs`, `proofs/beside` | 880 |
| `sources`, `inputs`, `assembly`, `ids`, `testing`, `axioms`, `foreign`, `interpret` | 1,247 |
| `build/{crates,executable,incremental,jobs,kept,round,schedule,sources,stamp}` | 2,608 |
| Parts of `main` (starting up, choosing the step), `build` (all but the `quick` and O3 arms), `bodies` (all that reads and writes them) and `proved` (`write_mir`) | about 570 |

| Stays | In |
|---|---|
| `proved`, `hosted`, `config` | Both programs. Each has its own. |
| `notes`, `expand`, `build/{fresh,specialized,whole}`, the `quick` and O3 arms of `build`, and `object` in `bodies` | x86-64's alone |

`specs/Allows.antt` and the proofs divide in the same way. `profile.txt` names functions by path. A stale profile costs only a little speed (`tools/profile/README.md`).

### 5.1 The traits

| Trait in | What it has | Implemented by |
|---|---|---|
| `codegen_core` | Compiling a batch, its series of pieces, its scratch memory | `codegen`, `codegen_aarch64` |
| `cli` | Linking a program, with or without an image, and keeping one linked between builds. Adapters, imports, the runtime's default sizes, the default level, and the options that the target refuses. | `cli_x86`, `cli_aarch64` |
| `cli/commands` | Writing a verdict's executable, with or without an image. The steps and levels above baseline. What `--incremental` keeps for each crate (`Specialized`, about ten methods, an empty type on AArch64). The system calls' names, for the interpreter. | `cli/rattle`, `cli/rattle_aarch64` |

`ProvedBackend` in `codegen/src/code/optimize.rt:16` is an earlier trait of this kind, with contracts.

### 5.2 A baseline build never reaches `build/objects`

- `build_listed` in `cli/rattle/src/build.rt` links the objects that `driver` made, if the generator is `Baseline`. Only its `Quick` arm calls `objects`.
- With `--incremental`, `round::run` calls `fresh::objects` if a crate couldn't be specialized. `Kept` has a `Specialized` only for `Generator::Quick` (`build/kept.rt:105`), so a baseline build has nothing to specialize.
- `main` sends `object --baseline` to `cli`, and not to `bodies::object`.
- A verdict goes through `proved` to `backend::build`.

## 6. Building a program for the wrong host

Suppose an AArch64 user runs `bazel build //compiler/cli/rattle`. **Nothing in the source as planned stops that early:**

- The wrong-target error for `--target` doesn't come up. Bazel passes the platform's own target, which is the host's.
- `rattle`'s own refusal is ``this crate doesn't support `aarch64-linux` `` (`cli/src/messages/compile.rt:112`). It comes from `lay_out` in `driver/src/outputs.rt:412`, which only the steps that make bodies or an object reach. The interface and the contracts of an x86-only crate have no such check.
- Each step is a Bazel action of its own, and `.bazelrc` sets `--keep_going`. So Bazel would go on to compile and prove all the shared crates, which takes hours, and fail at the end.

**With `target_compatible_with`, Bazel refuses before it runs any action.** Its manual says that [naming an incompatible target fails the build](https://bazel.build/extending/platforms#skipping-incompatible-targets), with `Target //compiler/cli/rattle:rattle is incompatible and cannot be built, but was explicitly requested.`

- `rattle_binary` hands the attribute to `rattle.crate`. The program depends on that, and incompatibility is transitive.
- On x86-64 the mark changes nothing.
- The message is Bazel's, so it doesn't name the crate to build instead.
- This is from the rules' source and Bazel's manual. [A toy workspace](0001-016-aarch64-test-matrix.md#8-what-bazel-does-with-a-mark) has since shown the refusal, with the chain of dependencies that leads to the mark. It hasn't been run on Rattle.

## 7. Building and installing on each host

| | x86-64 | AArch64 |
|---|---|---|
| The command's crate | `//compiler/cli/rattle` | `//compiler/cli/rattle_aarch64` |
| Stage 1's crate | `//compiler/cli/bootstrap` | `//compiler/cli/bootstrap_aarch64` |
| What a user runs | `build/rattle` | `build/rattle` |
| What Bazel's rules run | `//bazel:rattle`, by default `//:bootstrapped`, which copies `build/rattle` | The same |

What names one of these crates, and so has to choose by host:

- `bootstrap/steps.sh:78,135,185,187,193,195,225`, and the stages in `bootstrap.sh`, by `uname -m`
- `compiler/cli/BUILD.bazel:57`, the source hash. Its `select` needs both CPUs as keys, since a line that begins with `"//conditions:default"` looks like a dependency to `steps.sh`.
- `compiler/BUILD.bazel:851,852`, in `verdicts`, by a `select()`. The lists at `:371,373` and `:765,767` name both hosts' crates instead: `proved` is a `test_suite`, which can't `select()` its tests, and `lemmas_test` only reads source files.
- `compiler/cli/tests/recursion/BUILD.bazel:16`, `bootstrap/recheck/listing.sh:17` and `tests/programs/separate/study.sh:17-18`

The linker finds `main` by the crate's name (`cli/src/steps.rt:215`). So a stage's folder has `rattle_aarch64`, which is installed as `build/rattle`. `bootstrap/image/main.rs:15` expects `rattle.imports`, so `rattle_aarch64.imports` is copied under that name.

## 8. What `rattle_aarch64`'s verdict needs

`prove_crate` takes a proof from every dependency. x86's `cli/rattle` depends on 207 other crates, 151 of them in the backend. `rattle_aarch64` depends on:

- **53 outside the backend.** They are the 57 that x86's has, without `cli/rattle`, `limits/optimizing`, `base/shallow` and `base/slices`, which only `quick` and O3 builds use.
- **`cli/commands`.**
- **The shared backend crates:** `object`, `bodies`, `link`, `link/{prune,versions}`, `abi/layout`, `abi/ffi/foreign`, `abi/tables/{linking,recipes}`, `passes/prune/pass`, `codegen_core`, `pruned_core`, `runtime_config` and `hosted_core`.
- **The AArch64 siblings:** `aarch64_{assembler,assembler_theory,processor,backend,refinement}`, `codegen_aarch64`, `runtime_aarch64`, `runtime_theory_aarch64`, `tables_aarch64`, `table_listings_aarch64`, `adapters_aarch64`, `hosted_aarch64`, `pruned_aarch64`, `backend_aarch64`, `linux_aarch64`, `link_aarch64` and `cli_aarch64`.

It depends on no x86, `quick` or O3 crate, and its logic loads one Target Model.

`rattle`'s verdict on x86-64 is about MIR alone, and takes about 140 axioms on AnTT's functions (`docs/THREAT_MODEL_DETAILS.md:52`). AArch64's is of the same kind.

## 9. `refinement/threads_common`

| Module of `RattleThreads` | Moves |
|---|---|
| `Kernel`, `Build`, `Loaded`, `Needs`, `Stubs` | Whole |
| `Start` | All but `IsNew` and `IsStart`, which are about x86-64's store buffers |
| `Machine` | `Host`, `HasReturn`, and the helpers that read bytes, such as `long_at` |
| `Buffers` | `Holds` |
| `Runs`, `Theorem`, `Proofs`, and the rest of `Machine` and `Buffers` | Nothing |

- `HasReturn` and `Kernel`'s `LentStack` serve only the vDSO's call. AArch64 makes none, so its `lent` is always `none`.
- `RattleThreads` re-exports what moved. AnTT has `pub from M use f` for that (`antt/docs/primer-language.md:646`), and it is untested on these modules. If it fails, x86-64's importers name `RattleThreadsCommon` in their import lines.
