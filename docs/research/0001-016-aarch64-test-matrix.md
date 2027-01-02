# Research: Which tests, examples and tools run on AArch64

- **Ticket**: [Decide AArch64 CI/toolchain/test matrix and baseline self-hosting resource budgets](https://github.com/zeroae/rattle/issues/16)
- **Parent Map**: [Map: Verified AArch64 (aarch64-linux) backend for Rattle](https://github.com/zeroae/rattle/issues/1)
- **Feeds into**: [ADR-0001-010](../adr/0001-010-aarch64-ci-test-matrix-and-budgets.md), which has the decisions and their reasons
- **Source**: this repository at `27c96224b`. Paths are under `rattle/`.
- **Outside sources**: Linux v6.18 and glibc 2.39 and 2.42, for the facts about arm64 in [section 2.1](#21-sources-for-the-facts-about-arm64)
- **Status**: The counts come from `bazel query` on Bazel 9.3.1 and from a search of the source. Section 8 was run in a toy workspace. No Rattle target was built, and no test here has run on AArch64.

## 1. Counts

`bazel test //...` runs the 4,092 tests that aren't tagged `manual`. On AArch64:

| | Tests |
|---|---|
| Skipped, x86-only (section 3) | 490 |
| Skipped, as `NAME.baseline_test` repeats `NAME_test` where baseline is the only level | 1,053 |
| Run, some of them adapted (section 2) | 2,549 |

The AArch64 siblings' own tests come on top. On x86-64 all 4,092 run, as they do today.

How they were found: a search for `#![targets(...)]` lines, `asm fn`, raw system calls, x86 registers, flags and address sizes, compiler options that AArch64 refuses, and expected output that names the target. The query graph then gave every test above an x86-only crate, with the layout of [ADR-0001-006](../adr/0001-006-backend-module-layout-and-sharing-seam.md).

## 2. Adapted

On x86-64 each of these keeps the steps and the values that it has today.

| What | What it has of x86 | Change |
|---|---|---|
| `tests/random`, `tests/deep`, `tests/generate`, `tests/alignment/realign` | `#![targets("x86_64-linux")]`, and `logic = "//compiler:front_logic"`, which has x86-64's threads (`RattleThreads`) | List both targets; use `base_front_logic` |
| `tools/format`, `tools/format/cli`, `tools/format/tests` | The same | The same |
| `compiler/proving/proof-terms/tests/examples/scalars/listed_target` | `src/main.rt:6` pins x86-64 | List both targets |
| `tests/deep/deep.sh` | `bodies` and `export` (`:25,26`), an object from bodies (`:36`), an O3 build (`:37`) | Run those steps only on x86-64 |
| `tools/stack-depth`, with the six tests of `tests/{shapes,vectors}` | A pin; `backend_logic`; `codegen::{Named, Unit}`. `src/frames.rt:24` decodes x86-64's prologue, and `:16,19` allow 112 bytes for a call and 48 for a parameter. | List both targets; use `base_front_logic` and `codegen_core`; add AArch64's prologue and its own allowances |
| `compiler/cli/tests/recursion:rattle_test`, `:format_test` | The first names `//compiler/cli/rattle`. Both use `tools/stack-depth`. | Choose `rattle` or `rattle_aarch64` with a `select()`. `library.txt` names only shared crates, so it should serve both. |
| `library/std/tests/system/refused_flags` | `src/main.rt:12` has x86-64's `O_DIRECT`, `0o40000`, which is `O_DIRECTORY` on arm64. There it is `0o200000`. | Choose by `std::env::consts::ARCH` |
| `library/std/tests/remapping` | `src/main.rt:18` asks for just under `1 << 47` bytes. AArch64 has 48-bit addresses, so there it is refused only if Linux limits overcommitment. | On AArch64, just under `1 << 48` |
| `tests/library/process:variables` | `variables.stdout:4` has `x86_64` | An expected file for each target |
| `tests/language/errors:target_test` | `target.stderr:1` names `x86_64-linux` | The same |
| `tests/programs/reopen` | `proofs/Race.antt:23,210-212,222,234,236` name `x86_64` | Take `ThisTarget`'s |
| `tests/programs:variants_test` | `variants.sh:1015` edits an `asm fn`. `linux/variants.sh:6` edits raw x86-64 calls. | On AArch64 leave out `asm_identity`, and edit the AArch64 siblings of the raw calls |
| `tests/prover/{collisions,cutoff,linking,recorded,swapped}.sh`, `tests/prover/axioms/refusals.sh` | They pass `--fuel 0`, most with `--no-fallback`. AArch64 refuses the first, and a baseline build the second (`compiler/cli/src/arguments.rt:477`). | One variable in `tests/prover/steps.sh`, which all six read. `linking.sh` also leaves out its two `asm fn` cases (`:171-198`, `:229-232`). |
| `tests/prover/files/layers.sh:93`, `tests/language/macros/asked_modules/edited.sh:36,41` | The same options | The same, in each script, as neither reads `steps.sh` |
| `tests/config/builds.sh:29` | Builds at baseline, dev and O3 | Baseline only |
| `tests/config/limits.sh` | Dev and O3 builds and verdicts, and objects from bodies (`:70-103`) | Leave those steps out |
| `tests/programs/reports`, `tests/dialect/messages` | Each runs one program at dev, O3 and baseline | Baseline only. Without a change, Bazel would skip the whole test. |
| `tests/unproved/stale.sh` | Loops over levels (`:146,147,174,201`) | Only the baseline ones |
| `tests/unproved/tables.sh` | An O3 object (`:25`), to test how the linker reads long tables | A baseline object |
| `tests/unproved/{incremental,sessions}.sh` | A dev object below the program, even with `--baseline` (`:22`, `:23`) | A baseline object |
| `tests/unproved/refusals.sh` | `-O3 --profile` (`:95`) | Leave that case out |
| `tests/unproved/damaged.sh` (manual) | Damages dev objects (`:22,100`) | Baseline objects |
| `tests/ffi/callbacks/callers.c` | Keeps values in `rbx` and `r12`–`r15` (`:18-28`). Asks for a 32,768-byte thread stack (`:38`) and ignores the answer. Arm64's glibc refuses fewer than 131,072. | On AArch64 keep values in `x19`–`x28` and `d8`–`d15`. Ask for the larger of 32,768 and `PTHREAD_STACK_MIN`, and check the answer. |
| `tests/ffi/large`, `tests/ffi/large_values` (manual) | `-mcmodel=medium`, which aarch64 gcc refuses | `select()` it away. The small model linked and ran a C program with a 3 GB static. |
| `tests/ffi/wide_results/wide.c` | Tests both sides of 56 bytes, the most that x86-64 returns in registers | Add 64 and 65 bytes for AArch64's limit |
| `tools/float-constants` | `o3 = True`, only for speed | Baseline on AArch64, by a `select()` |
| `program_test` in `tests/defs.bzl` | Makes `.o3`, `.o3_crates` and `.baseline` twins | Mark all three x86-only |

### 2.1 Sources for the facts about arm64

Linux is v6.18. glibc is 2.39 and 2.42, which agree.

| Fact | Source |
|---|---|
| `O_DIRECT` is `0o200000`, and `0o40000` is `O_DIRECTORY` | `arch/arm64/include/uapi/asm/fcntl.h:25`, `:23`. The generic header has the two the other way round (`include/uapi/asm-generic/fcntl.h:47`, `:53`). |
| A process gets 48-bit addresses | `DEFAULT_MAP_WINDOW_64` is `1 << VA_BITS_MIN` (`arch/arm64/include/asm/processor.h:55`). With 4 KiB pages `VA_BITS_MIN` is 48, on a kernel built for 48 bits and on one for 52 (`arch/arm64/include/asm/memory.h:56-64`). A 52-bit kernel goes higher only for an `mmap` whose hint is above 48 bits (`processor.h:97`; `Documentation/arch/arm64/memory.rst:77-87`). A kernel can also be built for 39 bits (`arch/arm64/Kconfig:1401`), which the Target Model leaves out. |
| glibc refuses a thread stack of less than 131,072 bytes | `PTHREAD_STACK_MIN` is 131,072 in `sysdeps/unix/sysv/linux/aarch64/bits/pthread_stack_min.h:22`, and 16,384 for most targets (`sysdeps/unix/sysv/linux/bits/pthread_stack_min.h:20`). `pthread_attr_setstacksize` returns `EINVAL` below it (`nptl/pthread_attr_setstacksize.c:36`, and `check_stacksize_attr` in `sysdeps/nptl/pthreadP.h`). On an arm64 host with glibc 2.39, 32,768 gave `EINVAL` and 131,072 was accepted. |

## 3. x86-only

Automatic tests, skipped on AArch64:

| What | Tests | Why |
|---|---|---|
| `compiler/backend/{x86/assembler,runtime,profile}/tests`, `abi/ffi/hosted/tests`, `abi/tables/assembly` | 6 | x86-64 code. `aarch64/assembler`, `runtime/aarch64`, `abi/ffi/aarch64/hosted` and `abi/tables/aarch64/assembly` bring their own tests. |
| `compiler/backend/codegen/**` | 155 | x86-64 code |
| `compiler/backend/build/**` | 18 | It links quick and O3 code, and x86-64's |
| `compiler/backend/passes/{atomics,common/routines,optimize,quick-specialize,recursion,statics}` | 66 | Passes that only quick and O3 builds run |
| `compiler/backend/refinement/{model/{arithmetic,decoding,execution,floats,instructions,process,words},threads}` | 8 | About x86-64's processor |
| `compiler/backend/tests:{steps_test,declared_test}`, `tests/{frames,caps,conversions,openings,pause,switches}` | 8 | Dev builds, or tests of the x86-64 and O3 generators |
| O3 twins in `compiler/backend/abi/tables/tests/{deep_part,wide_fields}` and `compiler/backend/tests/{dyn_methods,exposed}` | 6 | O3. The programs' other tests run. |
| O3 twins elsewhere: each `program_test` with `optimize_too = True` | 163 | O3 |
| `tests/rules:{proved,unproved}_o3_test`, `tests/ffi/library:o3_test`, `tests/unproved/arguments` | 4 | O3 |
| `tests/programs/assembly/**` (8 crates), `tests/programs/{levels/assembly,allowing/machine_code,asm_identity}` | 35 | `asm fn` |
| `tests/prover:assembly_test` | 1 | Its script proves an `asm fn` |
| `tests/programs/linux/{exists,others,unclaimed}` | 6 | Raw x86-64 calls. [ADR-0001-004](../adr/0001-004-multi-target-linux-std-model.md) adds siblings. |
| `tools/tracer/**` | 5 | Instruments x86-64 code |
| `tools/frames/hooks/tests` | 1 | Reads the frames of O3 builds |
| `examples/ray_tracer/{claim,demo}` | 3 | AVX `asm fn` |
| `examples/exprc/{cli,logic}` | 2 | A compiler that writes x86-64 executables, proved on `X86` and `X86User` |
| `compiler/base/shallow/tests`, `compiler/driver/tests` | 2 | The first is for quick and O3 alone. The second is one of a pair. |
| `tests/unproved:levels_test` | 1 | Links dev objects below O3 ones |

These have no automatic test. `bazel test //...` also builds the targets that aren't `manual`, so their crates need marks too:

| What | Why |
|---|---|
| `examples/zlib/{blocks,deflate}`, and all of `examples/zlib` above them | `asm fn` |
| `third_party/adler2/checksum` | `asm fn` |
| `examples/ray_tracer/{avx2,avx512}/machine` | `asm fn` |
| `library/std/tests/system/replies` | Raw x86-64 calls |
| `tools/frames/{records,cli,tests}`, `tools/profile` | O3 builds alone |
| `tests/config:large_{code,data}_optimized_test`, `tests/unproved:swapped_test`, the `avx512` tests that need the processor (all manual) | O3, dev exports, AVX-512 |

**16 crates have an `asm fn`**: four in `examples/{zlib,ray_tracer}`, 11 in `tests/programs`, and `third_party/adler2/checksum`. All 16 have to list `x86_64-linux`, and so do the four crates of raw calls and those of `examples/exprc`. None of them has a `#![targets(...)]` line today.

### 3.1 AnTT-only tests that could run on AArch64, and don't

These eleven load no Target Model, so AnTT could check them on any host. On AArch64 they guard nothing, since the code that uses them is never built there. Paths are under `compiler/backend/`:

- `abi/tables/assembly:assembly_test`, whose sibling is `abi/tables/aarch64/assembly`
- `passes/atomics/theory:theory_test` and `passes/atomics/theory/tests:tests_test`
- `passes/common/routines:routines_test`
- `passes/optimize/plans:plans_test`
- `passes/quick-specialize/theory:theory_test` and `passes/quick-specialize/theory/tests:tests_test`
- `passes/recursion/theory:theory_test` and `passes/recursion/tests:tests_test`
- `passes/statics/theory:theory_test` and `passes/statics/theory/tests:tests_test`

## 4. Portable, though they mention x86-64

| What | Why it runs unchanged |
|---|---|
| `tests/errors/foreign/{assembly,assembly_spec}`, `tests/errors/modules/same_id_as_part`, `tests/errors/dialect/rs_contracts` | `asm fn` only as text for the front end |
| `logic/**/tests`, `tests/prover/scalars/width/refusals.sh` | `x86_64` is a value in AnTT there |
| `tests/library/locals/computed.rs` | The compiler computes the NaN whose sign it prints, and not the processor |
| `compiler/backend/tests/{exposed,dyn_methods}`, `compiler/backend/abi/tables/tests/**` | Plain programs. Only their O3 twins are x86-only. |
| `compiler/backend/{object,bodies,link/**,abi/layout/**,abi/ffi/foreign}`, `abi/tables/{model,runtime,cache,recipes,linking}`, `passes/prune/{pass,theory}/**`, `passes/common/theory/**`, `refinement/{behavior,function,instances}/**` | Shared crates (ADR-0001-006) |
| `examples/ray_tracer/tests/**` | Three tests that reach no `asm fn`. They stay unmarked. If one turns out to need porting, it gets a mark, since the map leaves that example out. |
| `//compiler:lemmas_test` | Reads source files alone |

**Unknown until they run:** `tests/config/{whole_stack,own_sizes,small_thread,in_main,in_thread,deeper}.rt` use most of a stack of a fixed size, and how much depends on the size of the generated frames. If one fails, its depth or size becomes a value for each target.

## 5. New tests

| Test | What it guards |
|---|---|
| `tests/config`: one function of more than 1 MiB of code, with a forward conditional branch and a loop's back edge across it, on both targets | The two-instruction conditional branch of [ADR-0001-008](../adr/0001-008-aarch64-abi-lowering-runtime-linker.md). A bare `B.cond` reaches 1 MiB, and no test today has a function that large. The nested macros of `tests/config/large_code.rt:33` can make one. |
| `aarch64/assembler`'s unit tests at `(1 << 27) - 4` bytes | That a branch just within reach is encoded, and one just beyond it is refused |
| `d8`–`d15` in `tests/ffi/callbacks/callers.c` (section 2) | That C's registers survive a call into Rattle. No theorem says so. |
| Each AArch64 sibling's own tests | What the first five rows of section 3 guard on x86-64 |

## 6. Where the marks go

A mark is `target_compatible_with`. What depends on a marked target is skipped too, so few are needed:

- **The logic bundles** `front_logic`, `backend_logic` and `logic` in `compiler/BUILD.bazel`, and their `aarch64_*` siblings. `rattle_logic` has to pass the mark on to both targets that it makes. That covers nearly all x86-only compiler crates, and the test bundles above them.
- **`o3 = True`** in `bazel/rules.bzl`, and the three kinds of twin in `tests/defs.bzl`. `tests/unproved` makes three `.baseline` tests of its own.
- **By hand**: the 16 crates with an `asm fn`; the four of raw calls; `examples/exprc`; `tools/tracer`; `tools/frames`; the eleven of section 3.1; the eight of `refinement`; `compiler/backend/tests:{steps_test,declared_test}`; `tests/prover:assembly_test`; `tests/unproved:{levels,swapped}_test`.
- **The pairs of programs**, as ADR-0001-006 says.

## 7. The compiler's suites

| Suite in `compiler/BUILD.bazel` | Members today | Shared | x86-only |
|---|---|---|---|
| `:proved` (`test_suite`) | 307 | 93 | 214 |
| `:runs` (`test_suite`) | 67 | 25 | 42 |
| `:verdicts` (`filegroup`) | 20 | 12 | 8 |

- `:verdicts`' 12 shared programs are `whole_file.proved`, the two `run_cases.proved`, `lower_floor.proved`, `names.proved`, `check.proved`, `realign.proved`, `deep.proved`, `generate.proved`, `random_program.proved`, `rattle_format.proved` and `stack_depth.proved`.
- Of its eight others, six get AArch64 siblings: `rattle`, `bootstrap`, `verified`, `random_edits.proved`, `reruns.proved` and `runtime_example.proved`. `specializing_tests.proved` and `recursion_tests.proved` have none.

## 8. What Bazel does with a mark

Run with Bazel 9.3.1 on an AArch64 host, in a toy workspace of about ten targets. Its layout had a shared crate, an x86-only one, and tests and suites above both.

| Tried | Result |
|---|---|
| `select()` in `test_suite.tests` | `//sel:proved: attribute "tests" is not configurable` |
| An `alias` that selects between two suites | `No test targets were found, yet testing was requested`, status 4 |
| One suite with tests of both targets, and marks on the lowest crates | The other target's tests are `SKIPPED`, the rest run, status 0. `//...` does the same. |
| A mark on a target that a crate reaches only through other targets | The crate's test is skipped too |
| Naming an incompatible target | Refused before any action, with the chain of dependencies that leads to the mark |
| A `filegroup` with an incompatible member, when named | Refused in the same way |
| `select()` in `filegroup.srcs` | Works |

**A skip can be listed without running a test.** This prints each skipped test, with `--output=starlark --starlark:file=skipped.cquery`:

```python
# bazel cquery 'tests(//...)'
def format(target):
    return str(target.label) if "IncompatiblePlatformProvider" in providers(target) else ""
```

In the toy it listed just the x86-only tests on AArch64, and just the AArch64 one for an x86-64 `--platforms`. It hasn't been run on Rattle, where it needs the analysis that `bazel test //...` does anyway.
