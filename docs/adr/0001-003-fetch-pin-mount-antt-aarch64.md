# Fetch and pin @zeroae/antt-aarch64 as an npm tarball

Status: Proposed

Unlike `x86-model/`, which is vendored at the monorepo root with per-file `model.lock` checksums, Rattle will fetch and pin `@zeroae/antt-aarch64` (starting at `0.1.0`) from its published npm tarball via a single checked-in pin manifest (version, tarball URL, and tarball SHA-256), with an explicit `$AARCH64_MODEL` environment override for local upstream work. Bazel will fetch and verify the tarball via `rctx.download_and_extract` (matching `rattle/bazel/antt_src.bzl`), while `rattle/bootstrap/` (`generate.sh`, `steps.sh`, `notices.sh`) will fetch and cache the same tarball under `rattle/build/` using `curl`, `tar`, and `sha256sum` with no Node/npm dependency. The **Target Model** will be mounted as `@aarch64_model` (`AArch64` and `AArch64User`) alongside `x86`/`x86-user` in `rattle/compiler/backend/refinement/model/source/` through a target-parameterized `rattle/logic/linux/table/model.bzl` helper, normalizing `aarch64/AArch64` and `aarch64-user/AArch64User` to `src/` so `antt.bzl`, `lay_out.sh`, `check_antt.sh`, and `logic.bzl` stay untouched.

## Considered Options

- **Vendor `@zeroae/antt-aarch64` into top-level `aarch64-model/` beside `x86-model/`**: Keeps builds fully offline and strictly symmetric with `x86-model/`, but checks 237 generated `.antt` files (~7.7 MB) into git and creates vendor-commit churn on every upstream `@zeroae/antt-aarch64` point release.
- **Require a manual external sibling checkout (`$AARCH64_MODEL` or `../antt-aarch64`) with no download**: Minimal code diff, but breaks out-of-the-box `bazel build` and `./bootstrap.sh` for developers and CI.
- **Maintain per-file SHA-256 `model.lock` files alongside the tarball SHA-256**: Duplicates integrity checks already covered by the tarball SHA-256 and forces regenerating a 237-line lockfile on every upstream bump or local `$AARCH64_MODEL` edit.
- **Duplicate `model.bzl` and raw model mounts in a separate AArch64 directory**: Splits raw Target Model acquisition across two places that must stay in step with `bootstrap/steps.sh` before backend module layout is decided.
- **Cut `@zeroae/antt-aarch64@0.1.1` (or pull `Marshal.antt` into the call table) for `Signature-find` and `Sysno.eqb`**: Either requires an immediate upstream release solely to mount `0.1.0`, or pulls `UserMachine` into `stated_logic` and `compiler/proving/logic-hashes`.

## Consequences

- **Integrity & override semantics**: Tarball SHA-256 cryptographically pins all 243 files of the release (including `LICENSE` and `NOTICE`), while a single checked-in 16-file call-table path list drives both Bazel and `bootstrap/steps.sh` (`write_call_table` + `hash_logic`) so `compiler/proving/logic-hashes` stays byte-identical. `$AARCH64_MODEL` is never auto-detected from a sibling folder; when set explicitly, it accepts an unpacked npm package (`package/` or root) or git checkout (`dist/npm/` or root) without per-file lock friction.
- **Minimal call-table closure**: `@zeroae/antt-aarch64@0.1.0` stays unmodified at 16 call-table files; `rattle/logic/linux/` defines the 1-line `Signature-find` helper over `accepts` and `rows` and uses `Sysno.eqb`. Exact unified vs. per-target `RattleCallTable` naming is left to the multi-target `logic/linux` decision.
- **Bootstrap mounts & notices**: `bootstrap/mounts/generate.sh` materializes `build/aarch64-model/{aarch64,aarch64-user}` and adds `AArch64|AArch64User` to its library-discovery regex; `bootstrap/notices.sh` copies `LICENSE` and `NOTICE` (carrying Arm `ISA_A64_xml` provenance) into `build/notices/aarch64-model`.
- **Bundled `antt/` compatibility**: In-tree `antt/` matches `@zeroae/antt@0.0.261222` byte-for-byte and checks all 237 modules of `@zeroae/antt-aarch64@0.1.0` cleanly with zero changes. Future `@zeroae/antt-aarch64` bumps must pass Bazel's `antt_library` check against in-tree `antt/`; any incompatible `@zeroae/antt` bump remains owner-gated.
