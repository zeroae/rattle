# Gate each target on its own host, with one set of tests

Status: Proposed

`rattle` builds and proves only for the host that it runs on ([ADR-0001-004](0001-004-multi-target-linux-std-model.md)), so each target needs a gate on its own hardware. Both hosts run the same commands over the same suites. What belongs to one target is marked, and Bazel skips it on the other. A skip passes silently, so each host compares what it skipped with a list in the repository. A release needs both hosts to pass.

AArch64 has only **Baseline Codegen**. A test is adapted to that, and is x86-only just when its subject is x86-64, `quick` or O3.

[The test matrix](../research/0001-016-aarch64-test-matrix.md) places every test, example and tool that depends on x86-64. Runner sizes, time targets and tuning values are on [the ticket](https://github.com/zeroae/rattle/issues/16), since most of them wait for a first run.

## Considered Options

- **Suites that choose their members by CPU**: Bazel refuses a `select()` in `test_suite.tests`, and an `alias` that selects between two suites finds no tests. Both were run on Bazel 9.3.1.
- **A suite of its own for AArch64, such as `//compiler:proved_aarch64`**: it works, but the command in `rattle/README.md` would differ by host, and each shared crate would be listed twice.
- **Marks, with no list of what they skip**: a shared crate that came to depend on an x86-only one would stop being tested on AArch64, and the gate would still pass.
- **Prove both targets' crates on both hosts**: 214 of the 307 members of `//compiler:proved` are x86-only. AArch64 would check them again with no program there that uses them, and x86-64's gate would still be needed to run its programs.
- **Build `-O3` and dev as baseline on AArch64 without saying so, or ask each target for `baseline = True`**: the first runs up to four identical copies of a `program_test`, and misleads whoever asks for `-O3`. The second breaks a bare `rattle build`, and adds a line to hundreds of portable `BUILD.bazel` files.
- **Skip whole scripts that mix levels, such as `variants.sh`, `linking.sh`, `limits.sh` and `ffi/callbacks`**: less work at first, but it drops the refused programs, the checks of C's registers and the depth limits on AArch64.
- **Keep one flat `build/checked/`**: the two targets' proof results would collide in one checkout.
- **Other `RuntimeConfig` defaults on AArch64**: its frames differ, but nothing shows that the stacks are too small, and a program would then have other limits on each target.

## Consequences

- **The gate**, on each host:
  - `./bootstrap.sh` from source, to a **Baseline Fixed Point** on AArch64 and as today on x86-64.
  - `bazel test --define checked=off //...`: the library is proved for that target, and the test programs run on its processor.
  - `bazel test //compiler:proved //compiler:verdicts`: the compiler's own proofs.
  - `bootstrap/recheck` on `cat`, and on `verified` or `verified_aarch64`. A release sets `KERNEL=both`.
- **What AArch64's verdicts show** ([ADR-0001-006](0001-006-backend-module-layout-and-sharing-seam.md)):
  - `rattle_aarch64_verdict_test`: the command's MIR has no undefined behaviour, if its axioms on AnTT's functions hold. It says nothing about its own bytes.
  - `bootstrap_aarch64_verdict_test` and `verified_aarch64_verdict_test`: full verdicts, down to the bytes.
  - `//compiler:proved` has these three, every shared crate and every AArch64 sibling. The first needs a proof from each crate below it.
- **Marks**:
  - A mark is `target_compatible_with`, and what depends on a marked target is skipped as well. Marking the logic bundles that belong to one target covers nearly all single-target compiler crates. The matrix lists the rest.
  - `//compiler:verdicts` is a `filegroup`, which fails if a member is incompatible. So it uses a `select()`, and names each host's programs. That also means that it fails if `rattle_aarch64` comes to need an x86-only crate.
- **Two checks on skips**:
  - Before the tests, the gate's script lists the tests that Bazel will skip, with `bazel cquery`, and compares them with the list for that host in the repository. It fails on a skip that isn't listed, and on a listed test that isn't skipped. A line can name a test, a package and all below it, or a kind of twin such as `*.o3_test`, so a new test in a known place needs no edit. This can't be a Bazel test, since a test can't run Bazel. It has run only in a toy workspace.
  - A test beside `lemmas_test.sh` fails if a crate that lists both targets uses a single-target logic bundle. It gives the cause by name, and on either host, so the mistake is found on x86-64 too.
- **Nothing changes on x86-64**:
  - Its marks are all met there. Its list names only tests of crates that list `aarch64-linux` alone, so no test that runs there today is skipped there.
  - An adapted test keeps the steps and values that it has there. The CLI and the Bazel rules keep their behaviour and defaults.
- **Only baseline on AArch64**:
  - `rattle` builds at baseline by default there, and refuses `-O3`, `--whole-program`, `--profile` and `--fuel` with an error. `cli_aarch64` defines both, and `--target` is only a check.
  - A Bazel target with `o3 = True` is marked x86-only. One that uses O3 only for speed says so with a `select()`, as `tools/float-constants` does.
  - `rattle_library` makes only baseline objects there. `program_test` runs `NAME_test` and `NAME_interpreter_test`, and skips the `.baseline` twin, which would be the same program, and the O3 ones.
- **x86-only examples**: `examples/exprc` lists `x86_64-linux`, as it writes x86-64 executables and is proved on x86-64's **Target Model**. Porting it would take an A64 backend of its own.
- **Two tests have to stay**, since nothing else guards what they do:
  - The check of `d8`–`d15` in `tests/ffi/callbacks/callers.c`, which is still to be written. No theorem says that C's registers survive a call into Rattle ([ADR-0001-008](0001-008-aarch64-abi-lowering-runtime-linker.md)).
  - One function of more than 1 MiB of code in `tests/config`, with a forward conditional branch and a loop's back edge across it. A bare `B.cond` would reach only 1 MiB, and ADR-0001-008's branch rule exists for this case. The test runs on both targets, and fails if the function shrinks below 1 MiB. It is automatic if it builds in about a minute at baseline on both hosts. If not, it is `manual`, and the nightly gate names it.
- **No limit before a measurement**: `rattle_aarch64`, `bootstrap_aarch64` and `verified_aarch64` have no `proof_megabytes` until each has proved once. That run uses `--jobs=1`, so that nothing competes with it for memory, and a wrapper behind the flag `//bazel:rattle` records each step's peak. The attribute is then four fifths of the peak, as for x86-64's figures (`bazel/proofs.bzl:61`).
- **Proof results by target**: `bazel/checked.bzl`, `//:checked` and `bootstrap/pack-checked.sh` use `build/checked/<target>/` and `build/checked-<target>.tar.gz`. On x86-64 a flat `build/checked/` still works.
- **One set of `RuntimeConfig` defaults** and of limits in `compiler/limits`, for both targets.
