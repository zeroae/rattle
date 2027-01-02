# Research: In-Tree AnTT Compatibility with `@zeroae/antt-aarch64@0.1.0`

- **Ticket**: [zeroae/rattle#3](https://github.com/zeroae/rattle/issues/3)
- **Parent Map**: [zeroae/rattle#1](https://github.com/zeroae/rattle/issues/1)
- **Feeds into**: [#7](https://github.com/zeroae/rattle/issues/7) (fetching, pinning, and mounting `@zeroae/antt-aarch64`), [#8](https://github.com/zeroae/rattle/issues/8) (multi-target `logic/linux` and `RattleCallTable`), and [#13](https://github.com/zeroae/rattle/issues/13) (native AArch64 bootstrap)
- **Status**: Complete

## Executive Summary

1. **Zero AnTT drift — `@zeroae/antt-aarch64@0.1.0` checks cleanly against in-tree `antt/` with zero changes to bundled `antt/`.** `@zeroae/antt@0.0.261222` (the `peerDependency` of `@zeroae/antt-aarch64@0.1.0`) is built unmodified from `anthropics/rattle` commit `3237c1496bb7566637d2bacf51c67d8c984d4e56` (`antt/`), which is the exact commit in this repository. Dereferenced `antt/lib/` is byte-identical. Full folder checks of `@zeroae/antt-aarch64@0.1.0` directly against in-tree `antt/lib` and `antt/lib/native` admit all **237 modules / 9,813 declarations** (`AArch64`: 117 modules, 5,626 declarations; `AArch64User`: 120 modules, 4,187 declarations) with 0 errors, 0 warnings, 0 holes, and 0 axioms.
2. **In-tree `antt/` is AArch64-clean, but `rattle/bootstrap/` has four x86-64-only blockers for `aarch64-unknown-linux-musl`.** `antt` and `antt-core` check cleanly on native AArch64 (`nightly-2026-08-15`), and `rattle/MODULE.bazel` already pins `rules_rust` SHA-256s for `aarch64-unknown-linux-gnu`. However, Stage 0 `build_antt` and Stage 2+ `build_image` fail to compile on AArch64 because `rattle/bootstrap/image/memory.rs` unconditionally uses `std::arch::x86_64` SSE2 intrinsics and `rep movsb`/`rep stosb` inline assembly (included by both `for-antt/lib.rs` and `main.rs`), and `bootstrap/for-musl.sh`, `bootstrap/steps.sh`, and `bootstrap/notices.sh` hardcode `x86_64-unknown-linux-musl`.
3. **External Target Model wiring maps cleanly onto `@zeroae/antt-aarch64@0.1.0`'s npm layout.** Rattle's `antt_library`, `lay_out.sh`, `check_antt.sh`, and `logic.bzl` require a `src/` directory and plain alphanumeric/`_` module names. `@zeroae/antt-aarch64@0.1.0` ships `aarch64/AArch64/` and `aarch64-user/AArch64User/` (all 237 paths pass `_is_plain`), which maps 1:1 onto the rename-to-`src/` and `project.json` pattern `x86_model.bzl` already uses. Extracting an AArch64 call-table library yields a **16-file** transitive closure, with two minor symbol differences vs. `X86User` (`Signature-find` lives in `Marshal.antt` rather than `Rows.antt`; `Sysno` exports `eqb` rather than `eqSysno`).

---

## 1. In-Tree `antt/` vs. `@zeroae/antt-aarch64@0.1.0` Compatibility

### 1.1 Exact Commit and Stdlib Identity

- `@zeroae/antt-aarch64@0.1.0` (`antt-aarch64/package.json:25-27` and `dist/npm/package.json:25-27`) specifies:
  ```json
  "peerDependencies": { "@zeroae/antt": ">=0.0.261222" }
  ```
- `@zeroae/antt@0.0.261222` (`zeroae/antt` tag `v0.0.261222`, `upstream.json:1-9`, and published `UPSTREAM.json`) pins:
  - `repository`: `https://github.com/anthropics/rattle`
  - `commit`: `3237c1496bb7566637d2bacf51c67d8c984d4e56`
  - `folder`: `antt`
- `zeroae/antt/scripts/build.sh:29` builds `cargo build --release --locked -p antt` with no patches, and `zeroae/antt/scripts/assemble.mjs:46-81` copies `antt/lib` verbatim while dereferencing symlinks into `antt/third_party/`.
- In `zeroae/rattle`, `main` is `3237c1496bb7566637d2bacf51c67d8c984d4e56` and `origin/wayfinder/1` has zero diffs under `antt/`.
- `diff -rq` (following symlinks) between installed `@zeroae/antt@0.0.261222/lib/` and in-tree `antt/lib/` returned **0 differing files**.

### 1.2 Imports, Native Extensions, and Axioms

Scanning all 237 `.antt` files in `@zeroae/antt-aarch64@0.1.0` (`dist/npm/aarch64/` and `dist/npm/aarch64-user/`):

- **External module imports (15 total)**:
  - Primitive: `Prim`, `Prim.Native.Nat`
  - Standard library (`antt/lib/src`): `std.Bool`, `std.HLevel`, `std.List`, `std.Logic`, `std.Option`, `std.Path`
  - Native library (`antt/lib/native/src`): `native.Bits`, `native.Bool`, `native.Bridge`, `native.Decide`, `native.Int`, `native.List`, `native.Nat`
  - Every module is present in in-tree `antt/lib/src/` and `antt/lib/native/src/`.
- **Native extensions**: Both `aarch64/antt-project.json:8` and `aarch64-user/antt-project.json:9` enable only `["nat"]`, a strict subset of Rattle's `["nat", "char", "string"]` (e.g., `rattle/compiler/backend/refinement/model/source/x86/antt-project.json:5`).
- **Axioms**: Zero `axiom` declarations exist across all 237 files, and `antt-aarch64/check.sh:104-107` fails on any warning or axiom. This satisfies `rattle/bazel/check_antt.sh:31-38` (which rejects any unapproved `"axioms"` key or backslash in `antt-project.json`).
- **License headers**: Zero files in `dist/npm/` begin with `-- Copyright ` (licensing lives in package-root `LICENSE` and `NOTICE`), so `model.bzl`'s `_without_license` stripper is a clean no-op.

### 1.3 Empirical Verification

Using the `antt` binary built from `3237c1496bb7566637d2bacf51c67d8c984d4e56` (`@zeroae/antt-linux-arm64@0.0.261222`) against a temporary copy of `dist/npm/{aarch64,aarch64-user}` whose `antt-project.json` mounted `std` → `<repo>/antt/lib` and `native` → `<repo>/antt/lib/native`:

| Library | Modules | Declarations Admitted | Rejected / Holes / Warnings / Axioms | Wall Time (`-j 12`) |
|---|---:|---:|---:|---:|
| `AArch64` | 117 | 5,626 | 0 / 0 / 0 / 0 | 17.40 s |
| `AArch64User` | 120 | 4,187 | 0 / 0 / 0 / 0 | 7.35 s |
| **Total** | **237** | **9,813** | **0 / 0 / 0 / 0** | **24.75 s** |

**Implication**: Bundled `antt/` needs **no modifications** to type-check `@zeroae/antt-aarch64@0.1.0`, avoiding the owner-only bundled-`antt/` gate.

---

## 2. `aarch64-unknown-linux-musl` Build Audit (`antt/` and `rattle/bootstrap/`)

### 2.1 In-Tree `antt/` and Bazel Rust Toolchain (Ready)

- **Toolchain pin**: `antt/rust-toolchain.toml:6-9` pins `nightly-2026-08-15` (`rustc 1.99.0-nightly (d453bdd8f 2026-08-14)`).
- **Bazel `rules_rust`**: `rattle/MODULE.bazel:31-42` already pins SHA-256 checksums for all six `2026-08-15/*-nightly-aarch64-unknown-linux-gnu.tar.gz` components (`cargo`, `clippy`, `llvm-tools`, `rust-std`, `rustc`, `rustfmt`).
- **Compiler & linker flags**:
  - `rattle/bazel/rust.bzl:6-11`: `-Cllvm-args=-opt-disable=ipsccp,argpromotion` and `-Cllvm-args=-opt-bisect-verbose=false` are target-independent LLVM IR pass options.
  - `rattle/MODULE.bazel:23-29` and `rattle/bazel/antt.BUILD.bazel:13-20`: `-Clink-arg=-fuse-ld=bfd` and `-Clink-arg=-Wl,--build-id=sha1` are supported by AArch64 GNU `ld.bfd`.
  - `rust-lld` is bundled in `nightly-2026-08-15` at `<sysroot>/lib/rustlib/aarch64-unknown-linux-gnu/bin/rust-lld`, matching how `bootstrap/for-musl.sh:11` links musl binaries without a host musl C compiler.
- **Portability of `antt/` crates & kernels**:
  - Only one architecture-gated site exists in all of `antt/crates/` and `antt/kernels/`: `antt/kernels/judge/src/raw.rs:547-552` guards `_mm_prefetch` with `#[cfg(target_arch = "x86_64")]` (clean no-op on AArch64).
  - All `libc::` calls across `antt-values/src/raw.rs`, `antt-appendvec/src/reserve.rs`, `antt-process-sys/src/lib.rs`, and `kernels/judge/src/raw.rs` use standard Linux constants and syscalls (`mmap`, `munmap`, `mprotect`, `madvise`, `MAP_FIXED_NOREPLACE`, `MADV_DONTNEED`, `MADV_POPULATE_WRITE`, `PR_SET_THP_DISABLE`, `getrlimit`, `sysconf(_SC_PAGESIZE)`, `signal`, `kill`, `tcgetpgrp`).
  - **Empirical check on this AArch64 Linux host**:
    - `cargo check --locked --package antt --offline`: **EXIT 0** (55.02 s).
    - `cargo check --locked --package antt-core --offline`: **EXIT 0** (5.39 s).

### 2.2 Four Concrete AArch64 Blockers in `rattle/bootstrap/`

While `antt/` itself is portable, Rattle's musl bootstrap scripts and runtime image are currently x86-64-hardcoded:

1. **`rattle/bootstrap/image/memory.rs` (symlink to `rattle/third_party/llvm-libc/bootstrap/image/memory.rs`) — FAILS TO COMPILE on AArch64**:
   - Unconditionally imports `std::arch::x86_64::{__m128i, _mm_cmpeq_epi8, _mm_movemask_epi8, _mm_set1_epi8}` (`memory.rs:21-24`).
   - Emits x86-64 inline assembly `rep movsb` (`memory.rs:103-110`, registers `rcx`/`rdi`/`rsi`) and `rep stosb` (`memory.rs:176-182`, registers `rcx`/`rdi`/`al`).
   - Because `rattle/bootstrap/image/for-antt/lib.rs:9` compiles `#[path = "../memory.rs"] mod memory;` when `build_antt` (`bootstrap/steps.sh:53-59`) patches `mimalloc` to avoid building C `libmimalloc-sys`, **both Stage 0 (`build_antt`) and Stage 2+ (`build_image`) plus Bazel's `//bootstrap/image:memory_test` fail on AArch64**.
   - Empirically confirmed: running `cargo check --package antt` with `--config patch.crates-io.mimalloc.path='.../bootstrap/image/for-antt'` fails with 10 compile errors, all inside `memory.rs`.
   - **Good news on `rattle/bootstrap/image/allocator.rs`**: `allocator.rs` is already AArch64-Linux-portable. Its Linux ABI constants (`READ_WRITE = 3`, `PRIVATE_ANONYMOUS = 0x22`, `DONT_NEED = 4` at lines `118-120`) have identical numeric values on Linux AArch64, and `SMALLEST_SPAN = 1 << 16` (64 KiB, line `22`) is valid on both 4 KiB and 64 KiB page kernels.
   - **Fix required (for `#13`)**: Add a `#[cfg(target_arch = "aarch64")]` (or portable scalar / NEON `std::arch::aarch64`) implementation in `memory.rs`, validated by `//bootstrap/image:memory_test`.
2. **`rattle/bootstrap/for-musl.sh:8`** hardcodes `--target x86_64-unknown-linux-musl`.
3. **`rattle/bootstrap/steps.sh:15` and `rattle/bootstrap/notices.sh:21`** hardcode `musl=x86_64-unknown-linux-musl`. (Also `bootstrap/assemble.sh:97` and `bootstrap/recheck/recheck.sh:121` hardcode `RattleLanguage.Target.x86_64`.)
4. **Host `rustup` target prerequisite**: On this AArch64 host, `aarch64-unknown-linux-musl` is installed on `stable`, but `rustup target list --toolchain nightly-2026-08-15 --installed` lists only `aarch64-unknown-linux-gnu`. Bootstrapping on AArch64 requires `rustup target add --toolchain nightly-2026-08-15 aarch64-unknown-linux-musl`.

---

## 3. External AnTT Library Wiring Today & Mapping `@zeroae/antt-aarch64@0.1.0`

### 3.1 How External Target Models Are Wired Today

| Mechanism | Source Files | Behavior Today (`x86-model`) |
|---|---|---|
| **Source discovery & lock verification** | `rattle/logic/linux/table/model.bzl:6-71` | `_find()` reads `$X86_MODEL` or falls back to sibling `../x86-model` (beside `rattle/`). `copy_model()` copies files listed in a `sha256sum` lockfile, strips optional leading `-- Copyright ... -- SPDX-License-Identifier:` headers, verifies with `sha256sum --check --quiet --strict`, and (if `is_whole = True`) fails if any extra untracked file exists under those library folders. |
| **Full Target Model repo rule** | `rattle/compiler/backend/refinement/model/source/x86_model.bzl:1-34`, `rattle/MODULE.bazel:62-64` | Reads `model.lock` (576 files across `x86/antt/X86/...` and `x86-user/antt/X86User/...`). Renames `locked/<name>/antt/<project["name"]>` → `<name>/src`, reads checked-in `source/<name>/antt-project.json`, strips `"src"`, writes `<name>/project.json` (so editors ignore it), and generates `<name>/BUILD.bazel` calling `antt_library(..., project = "project.json")`. |
| **Bazel AnTT library checking** | `rattle/bazel/antt.bzl:18-112`, `lay_out.sh:1-18`, `check_antt.sh:1-54` | `antt_library` globs `src/**/*.antt`. `lay_out.sh` copies each dependency's `project.json` → `$to/antt-project.json` and `src/` → `$to/src` into a clean temp tree so relative `"mounts"` resolve across repositories. `check_antt.sh` enforces allowed folder chars, rejects backslashes and unapproved `"axioms"`, and runs `antt check -j <jobs> <folder>/src`. |
| **Call-table extraction** | `rattle/logic/linux/table/call_table.bzl:1-46`, `model.lock:1-20`, `MODULE.bazel:58-60` | Extracts a 20-file subset of `x86-model`, rewrites `X86.`/`X86User.` module prefixes to `RattleCallTable.`, synthesizes missing `Lib.antt` index files, and exposes `@call_table//:table` aliased at `//logic/linux/table:table`. |
| **`stated_logic` & `hash_logic`** | `rattle/bazel/BUILD.bazel:57-93`, `bazel/logic.bzl:25-65`, `bazel/hash_library.sh:1-25`, `bootstrap/steps.sh:97-130` | `logic.bzl:_root` requires every library's files to live under `.../src/` with `_is_plain` (`[A-Za-z0-9_]+`) path segments. Both Bazel (`//bazel:compiler_hashes`) and `bootstrap/steps.sh` (`hash_logic`, which duplicates `call_table.bzl` in `write_call_table`) hash every library in `stated_logic` into `compiler/proving/logic-hashes`, checked at runtime by `compiler/proving/known-logic/src/lib.rt:55`. **Bazel and bash must stay byte-identical.** |
| **Bootstrap mounts & notices** | `rattle/bootstrap/mounts/generate.sh:22-38,80-85,137-148`, `bootstrap/proof/antt-project.json:33-34`, `bootstrap/notices.sh:86` | `generate.sh` writes `build/x86-model/{x86,x86-user}` and `build/call-table/src`, discovers `antt-project.json` files under `logic compiler antt/lib antt/port`, and regex-matches imports against `\b(Rattle[A-Za-z0-9]+|X86|X86User|std|native|text|reals|mathlib|seplogic)\.[A-Z]` (`generate.sh:140`). `notices.sh:86` copies `../x86-model` license notices. |

### 3.2 Mapping `@zeroae/antt-aarch64@0.1.0` onto Rattle's Layout

`@zeroae/antt-aarch64@0.1.0` is published on npm at:
- **Tarball URL**: `https://registry.npmjs.org/@zeroae/antt-aarch64/-/antt-aarch64-0.1.0.tgz` (243 files, 7.74 MB unpacked, git tag `v0.1.0` at commit `c99723f`)
- **npm SRI integrity**: `sha512-5VOLXO5V6YKBXY9sTpQQlFmwwm2NvNOicsKQEhVqF7odoKiMFo7oWorCbQws8uwVFSCMT2OJOd1JwavC/RuOKg==`
- **Package layout** (`dist/npm/` / tarball `package/`):
  - `package.json`: declares `"antt": { "format": 1, "libraries": { "AArch64": "aarch64", "AArch64User": "aarch64-user" } }`
  - `aarch64/antt-project.json`: `"name": "AArch64"`, `"src": "AArch64"`, `"mounts": { "std": "../../antt/lib", "native": "../../antt/lib/native" }`, `"native-extensions": ["nat"]`
  - `aarch64/AArch64/**/*.antt`: 117 files (all paths pass `logic.bzl:_is_plain`)
  - `aarch64-user/antt-project.json`: `"name": "AArch64User"`, `"src": "AArch64User"`, `"mounts": { "AArch64": "../aarch64", "std": "../../antt/lib", "native": "../../antt/lib/native" }`, `"native-extensions": ["nat"]`
  - `aarch64-user/AArch64User/**/*.antt`: 120 files (all paths pass `logic.bzl:_is_plain`)
  - `LICENSE`, `NOTICE` (carries Arm `ISA_A64_xml` provenance), `README.md`

**How this maps onto Rattle's rules with zero changes to `antt.bzl`, `lay_out.sh`, `check_antt.sh`, or `logic.bzl`**:
1. **Directory rename**: Inside the Bazel repository rule (`aarch64_model.bzl`), rename `aarch64/AArch64` → `aarch64/src` and `aarch64-user/AArch64User` → `aarch64-user/src` (dropping the extra `/antt/` path level that `x86-model` has).
2. **Project files**: Keep Rattle-owned `aarch64/antt-project.json` and `aarch64-user/antt-project.json` in `rattle/compiler/backend/refinement/model/source/` (or a parallel `aarch64/` source package) with `"src"` pointing at `build/aarch64-model/{aarch64,aarch64-user}` and `"mounts"` pointing at `antt/lib` and `antt/lib/native` (for plain `antt`/editor use). In the Bazel repo rule, pop `"src"` and write `project.json`, matching `x86_model.bzl:20-25`.
3. **Bootstrap mounts & notices**:
   - Extend `bootstrap/mounts/generate.sh` to materialize `build/aarch64-model/{aarch64,aarch64-user}` and add `AArch64|AArch64User` to the library-discovery regex on `generate.sh:140`.
   - Extend `bootstrap/notices.sh` to copy `LICENSE` and `NOTICE` from the `@zeroae/antt-aarch64` source.

### 3.3 AArch64 Call-Table Closure & Symbol Differences (Feeds `#7` and `#8`)

Tracing imports from the 10 `AArch64User` modules corresponding to `logic/linux/table/model.lock` (`Abi/{Commands,ElfNumbers,Errno,Flags,Sysno,Wait}`, `Linux/External/{Checks,Rows,Signature}`, `Machine/Interface`) yields a self-contained **16-file** closure (4 fewer than `x86-model`'s 20 files because `AArch64` has no Lean-ported `Init`/`Std` shims):

- `aarch64/AArch64/Base/{Address,Bits,List,Table}.antt` (4)
- `aarch64/AArch64/State/Translation.antt` (1)
- `aarch64-user/AArch64User/Abi/{Commands,ElfNumbers,Errno,Flags,Sysno,Wait}.antt` (6)
- `aarch64-user/AArch64User/Linux/External/{Checks,Rows,Signature}.antt` (3)
- `aarch64-user/AArch64User/Machine/{AddressSpace,Interface}.antt` (2)

`AArch64User/Linux/External/Signature.antt:1-3` and `Rows.antt:7-15` were explicitly designed for `RattleCallTable` structural parity (including `AArch64.Base.Bits.ofNat : (n : ℕ) → ℕ → Bits n` matching `SystemCalls.antt:290`). Two small symbol differences exist vs. `X86User`:

1. **`Signature-find` location**: `rattle/logic/linux/calls/src/SystemCalls.antt:11` imports `Signature-find` from `RattleCallTable.Linux.External.Rows`. In `@zeroae/antt-aarch64@0.1.0`, `Rows.antt:1043,1050` exports `Signature-external` / `rows` and `Signature.antt:390` exports `accepts`, whereas `Signature-find` is defined in `AArch64User/Linux/External/Marshal.antt:100-101` (which transitively imports `UserMachine` and most of `AArch64User.Linux.*`). Defining `Signature-find call words = find? (λ c. accepts c call words) rows` inside `logic/linux/` — or re-exporting `Signature-find` from `Rows.antt` in an upstream `@zeroae/antt-aarch64` point release — keeps the call-table closure at 16 files instead of pulling in `Marshal.antt`.
2. **`Sysno` equality**: `rattle/logic/linux/host/tests/src/EveryCall.antt:3-4` imports `eqSysno` from `RattleCallTable.Abi.Sysno` and `◌==◌` from `RattleCallTable.Init`, whereas `AArch64User.Abi.Sysno:636` exports `eqb : Sysno → Sysno → Bool` (and has no `Init` module).

---

## 4. Concrete Options and Implications for `#7`

Because in-tree `antt/` checks `@zeroae/antt-aarch64@0.1.0` cleanly with zero changes, `#7` reduces to choosing the fetch/pin/mount strategy across Bazel and `bootstrap.sh`:

| Option | Fetch & Pin Mechanism | Pros | Cons / Caveats |
|---|---|---|---|
| **A. Pinned npm tarball download in Bazel + optional `$AARCH64_MODEL` / `../antt-aarch64` override** | Bazel `repository_rule` uses `rctx.download_and_extract` on the pinned npm tarball URL (`sha256` verified, matching `antt_src.bzl`'s crates.io pattern) unless `$AARCH64_MODEL` or `../antt-aarch64` is present. `bootstrap.sh` uses `$AARCH64_MODEL` / `../antt-aarch64` (or caches the tarball) and checks per-file `model.lock`. | Zero manual setup for Bazel users and CI; seamless local override when developing upstream `@zeroae/antt-aarch64` point releases; strong tarball + per-file integrity. | Bazel and `bootstrap.sh` have slightly different default fetch paths unless `bootstrap.sh` also fetches or requires a sibling dir. |
| **B. Strict mirror of `x86-model` (`$AARCH64_MODEL` or sibling `../antt-aarch64` + per-file `model.lock`)** | Same `copy_model` helper as `logic/linux/table/model.bzl`; accepts either a git checkout (`aarch64/AArch64/...`) or an unpacked npm tarball (`package/aarch64/AArch64/...`). | Minimal diff from existing `x86_model.bzl` and `bootstrap/steps.sh`; completely offline once sibling dir exists; uniform across Bazel and `bootstrap.sh`. | Requires every developer and CI job to clone or unpack `antt-aarch64` beside `rattle/` before running Bazel or `bootstrap.sh`. |
| **C. Vendor `@zeroae/antt-aarch64` in-repo (or git submodule)** | Checked into `rattle/` directly. | Zero external fetch or setup. | Adds 237 files (~7.7 MB) to `rattle/` and creates churn on upstream `0.1.x` releases; diverges from `x86-model`'s separation. |

**Recommendation to carry into `#7`**: **Option A** (pinned npm tarball fetch in Bazel with `$AARCH64_MODEL` / `../antt-aarch64` local override and shared per-file `model.lock` verification) — or **Option B** if the owner prefers strict symmetry with `x86-model` and zero network fetches in repo rules. In either case:
- Keep `aarch64/AArch64` → `aarch64/src` and `aarch64-user/AArch64User` → `aarch64-user/src` normalization inside the repo rule and `bootstrap/mounts/generate.sh` so `antt.bzl`, `lay_out.sh`, `check_antt.sh`, and `logic.bzl` remain untouched.
- Keep Bazel's call-table extraction (`call_table.bzl` or a target-parameterized counterpart) and `bootstrap/steps.sh`'s `write_call_table` + `hash_logic` strictly synchronized so `compiler/proving/logic-hashes` matches between Bazel and native bootstrap.
- Track the four `rattle/bootstrap/` AArch64 musl fixes (`memory.rs`, `for-musl.sh`, `steps.sh`, `notices.sh`) under `#13`.
