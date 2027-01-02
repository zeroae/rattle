# Research: x86-64 Coupling in `logic/linux`, `library/std`, and Multi-Target Crate Verification

- **Ticket**: [zeroae/rattle#5](https://github.com/zeroae/rattle/issues/5)
- **Parent Map**: [zeroae/rattle#1](https://github.com/zeroae/rattle/issues/1)
- **Feeds into**: [#8](https://github.com/zeroae/rattle/issues/8) (multi-target model for `logic/linux`, `library/std`, and `#![targets(...)]`), [#10](https://github.com/zeroae/rattle/issues/10) (backend code-sharing seam), and [#11](https://github.com/zeroae/rattle/issues/11) (trusted AArch64 theorem specification)
- **Status**: Complete

## Executive Summary

1. **Rattle's contract and proof layer is already target-polymorphic (`ThisTarget`), while the driver, prover verdict, CLI, Bazel rules, and `logic/linux` are hardcoded to `x86_64-linux`.** Every generated contract and goal takes `⦃this_target : ThisTarget⦄` (`rattle/compiler/proving/statements/src/stating.rt:566-575`). However, `RattleLanguage.Target` only defines `x86_64`, `driver/src/outputs.rt:44` hardcodes `const TARGET: BuildTarget = BuildTarget::X64Linux`, `prover/src/{target,verdict,verdict/staged}.rt` and `prover/specs/Verdict.antt` hardcode `RattleLanguage.Target.x86_64` and `RattleLinuxHost.{Host.linux_host,Proofs.known_linux}`, and neither the CLI (`compiler/cli/src/arguments.rt`) nor Bazel (`bazel/{rules,proofs,BUILD}.bzl`) has a `--target` selector.
2. **`rattle/logic/linux/` has four concrete x86-64 vs. AArch64 ABI divergences against `@zeroae/antt-aarch64@0.1.0` — including a soundness-critical open-flag bit swap.**
   - **36 absent syscalls** (`x86-user` models 320 `Sysno`s vs. `aarch64-user@0.1.0`'s 284): **29** of the 36 are in `Calls.antt`'s `vetted` table and **7** are in `left_out`.
   - **3 struct-size mismatches** across 7 syscalls in `Rows.antt`: `struct stat` (**144 B** x86-64 vs. **128 B** AArch64), `struct epoll_event` (**12 B** packed vs. **16 B** unpacked, plus `EP_MAX_EVENTS` `0xAAAAAAA` vs. `0x7FFFFFF`), and `struct semid64_ds` (**104 B** vs. **88 B**).
   - **Critical `O_*` bit-value swap**: `O_DIRECT` (`0x4000` x86-64 vs. `0x10000` AArch64), `O_DIRECTORY` (`0x10000` vs. `0x4000`), `O_NOFOLLOW` (`0x20000` vs. `0x8000`), and `O_LARGEFILE` (`0x8000` vs. `0x20000`). Both `SystemCalls.antt:64-70,183` and `Signatures.antt:25-30,199` hardcode `0x4000` and `0x2b_0000`, which on AArch64 would **reject `O_DIRECTORY`** while **failing to block `O_DIRECT`** (soundness hole for device DMA page-lending!).
   - **`pselect6` synthetic-probe row-ordering hazard** in `AArch64User/Linux/External/Rows.antt`: because `select` is absent on AArch64, `Rows.antt` moved the synthetic fd-count probe to the first two rows of `pselect6`, meaning `SystemCalls.sample` (which currently defaults `pselect6` to `[]`) would select the wrong row unless updated to `repeat 6 0`.
3. **`library/{os,access,heap,global,alloc}` are 100% architecture-neutral; `library/core` has a single x86-64 ABI assumption (`c_char = i8`).** None of `library/{core,os,access,heap,global,alloc,std}` carries `#![targets(...)]`; all rely on `Edition::Year2026::default_targets()` (`vec![BuildTarget::X64Linux]`). `library/heap`'s 4096-byte page alignment is already justified via `HostFacts.Supports.aligns_pages` (`page_size % 4096 ≡ 0`). Only `library/core/src/ffi.rt:10` (`pub type c_char = i8;`) differs from AArch64 Linux's unsigned `char` (`u8`).
4. **Across the entire `library/std` (outside generated `os/linux.rt` wrappers) and `compiler/`, only 9 of the 29 x86-only syscalls are ever called — at just 10 call sites total in `library/std` and 0 in `compiler/`.** Every one of those 10 sites (`chmod`, `symlink`, `readlink` ×2, `lstat`, `chown`, `lchown`, `mkdir`, `rmdir`, `poll`) has a direct drop-in replacement already vetted in both models (`fchmodat`, `symlinkat`, `readlinkat`, `newfstatat`, `fchownat`, `mkdirat`, `unlinkat`, `ppoll`). Only 7 test files under `tests/` and `library/std/tests/` call legacy `dup2`, `open`, `pipe`, `select`, `readlink`, or `poll`.
5. **Rattle ALREADY implements `#[cfg(...)]`, `#[cfg_attr(...)]`, and `cfg!(...)` in `compiler/syntax/expand/`, but intentionally restricts `.rt` files to `cfg(test)` only.** In `.rs` files (`Extension::Rs`), `conditions.rt:139-153` evaluates full Rust `cfg` predicates but hardcodes `"target_arch" => value == "x86_64"`. In `.rt` files (`Extension::Rt`), `conditions.rt:92` rejects every condition except `test` so that verified crates cannot silently branch their contracts per target.
6. **Subtlety in `RattleLanguage.Target` and `#![targets(...)]`**: `RattleLanguage.Target` is a structural parameter record (`pointer_size`, `endianness`, `int_max_align`, `max_atomic_size`, `has_fetch`, `page_size`, `has_*`) with **no ISA identifier**. With 4 KiB pages and `has_fetch = λ _ _. false`, a naive `Target.aarch64` record would be **definitionally equal to `Target.x86_64` in AnTT**, making `HasTarget (targeting x86_64)` indistinguishable from `HasTarget (targeting aarch64)` unless `Target` carries an arch/ABI discriminant or differs in `has_fetch`/another field. Meanwhile, **244 compiler crates** explicitly write `#![targets("x86_64-linux")]` specifically because `prover/src/target.rt:25-27` sets `plan.knows_word_size = are_listed(source)` when `#![targets(...)]` is present.

---

## 1. Audit of `rattle/logic/linux/` vs. `x86-model/x86-user` and `@zeroae/antt-aarch64@0.1.0`

Primary sources inspected:
- `rattle/logic/linux/{table,calls,signatures,host,inputs,descriptors,generate.sh}`
- `x86-model/x86-user/antt/X86User/{Abi,Linux/External}/*`
- `/home/sodre/ghq/github.com/zeroae/antt-aarch64` at git tag `v0.1.0` (commit `c99723f75903c167edf03c6a69808be06c738b00`, annotated tag object `9c87bced81bfe2dcf98b655924a6f8aefd9cb584`), under `aarch64-user/AArch64User/{Abi,Linux/External,Linux/Rlimit,Linux/Fork,Linux/Signal}/*`

### 1.1 `logic/linux/table/` — Model Lock & Repository Rule

| File | x86-64 Coupling |
|---|---|
| `rattle/logic/linux/table/model.lock:1-20` | SHA-256 locks exactly **20 files** from `x86-model`: 10 under `x86/antt/X86/` (`Base/{Bits,Prelude}`, `Init`, `Init/Basic`, `Std/{BitVec,Fin,Int,List,Nat,Option}`) and 10 under `x86-user/antt/X86User/` (`Abi/{Commands,ElfNumbers,Errno,Flags,Sysno,Wait}`, `Linux/External/{Checks,Rows,Signature}`, `Machine/Interface`). |
| `rattle/logic/linux/table/model.bzl:5-16` | Resolves `$X86_MODEL` or sibling `../x86-model`; verifies `sha256sum --check` against `model.lock`. |
| `rattle/logic/linux/table/call_table.bzl:11-46` | Renames `X86.` and `X86User.` module prefixes into a single AnTT library named `RattleCallTable` (`@call_table//:table`). |
| `rattle/MODULE.bazel:58-64` | Instantiates single repo `call_table(name = "call_table")` and `x86_model(name = "x86_model")`. |
| `rattle/bazel/BUILD.bazel:62-63` | Mounts `//logic/linux/table` as `RattleCallTable` inside `stated_logic`, which is hashed into `compiler_hashes` (compiled into `rattle` itself via `//compiler/proving/logic-hashes`). |

**Structural difference in `@zeroae/antt-aarch64@0.1.0`**:
- `x86-user/antt/X86User/Linux/External/Rows.antt:1095-1096` defines `Signature-find` directly in `Rows.antt`.
- `aarch64-user/AArch64User/Linux/External/Rows.antt:1050-1051` defines `rows = Signature-external` and does **not** define `Signature-find`; instead `Signature-find` lives in `AArch64User/Linux/External/Marshal.antt:96-101` (which imports the rest of `Linux/Mm`, `Linux/Monad`, etc.). Extracting an AArch64 `call_table` therefore either defines a 2-line `Signature-find` shim in `RattleLinux` using `Rows.rows` + `Signature.accepts`, or adds `Signature-find` to upstream `AArch64User/Linux/External/Rows.antt`.

### 1.2 Exact Syscall Table Comparison (`x86-user` 320 vs. `aarch64-user@0.1.0` 284)

`X86User/Abi/Sysno.antt` defines **320** `Sysno` constructors; `AArch64User/Abi/Sysno.antt` (`v0.1.0`) defines **284** `Sysno` constructors — a strict subset (`0` syscalls are AArch64-only; **36** are x86-only). Only **35** modern syscalls (`#424`–`#469`, e.g., `openat2`, `close_range`, `epoll_pwait2`, `faccessat2`, `fchmodat2`, `getxattrat`, `setxattrat`, `statmount`, `listmount`, `landlock_*`, `file_getattr`, `file_setattr`) share identical numeric IDs between x86-64 and AArch64; the other **249** shared syscalls have completely different numbers (e.g., `read` is `0` vs. `63`, `write` is `1` vs. `64`, `openat` is `257` vs. `56`, `exit_group` is `231` vs. `94`).

Cross-referencing the **36** x86-only `Sysno`s against `rattle/logic/linux/calls/src/Calls.antt` (which partitions all 320 x86-64 syscalls into **212 unique `Sysno`s across 301 vetted entries** and **108 unique `Sysno`s in `left_out`**):

| Category | Count | Absent Syscalls (with x86-64 `#`) | Generic AArch64 Replacement (already in both models) |
|---|---|---|---|
| **Vetted in `Calls.antt`, absent on AArch64** | **29** | `open` (`#2`), `stat` (`#4`), `lstat` (`#6`), `poll` (`#7`), `access` (`#21`), `pipe` (`#22`), `select` (`#23`), `dup2` (`#33`), `getdents` (`#78`), `rename` (`#82`), `mkdir` (`#83`), `rmdir` (`#84`), `link` (`#86`), `unlink` (`#87`), `symlink` (`#88`), `readlink` (`#89`), `chmod` (`#90`), `chown` (`#92`), `lchown` (`#94`), `getpgrp` (`#111`), `utime` (`#132`), `mknod` (`#133`), `time` (`#201`), `epoll_create` (`#213`), `epoll_wait` (`#232`), `utimes` (`#235`), `inotify_init` (`#253`), `futimesat` (`#261`), `eventfd` (`#284`) | `openat`, `newfstatat`, `newfstatat(AT_SYMLINK_NOFOLLOW)`, `ppoll`, `faccessat`, `pipe2`, `pselect6`, `dup3` (note `dup2(x,x)` differs from `dup3(x,x)` which returns `EINVAL`), `getdents64`, `renameat`/`renameat2`, `mkdirat`, `unlinkat(AT_REMOVEDIR)`, `linkat`, `unlinkat`, `symlinkat`, `readlinkat`, `fchmodat`, `fchownat`, `fchownat(AT_SYMLINK_NOFOLLOW)`, `getpgid(0)`, `utimensat`, `mknodat`, `clock_gettime`, `epoll_create1`, `epoll_pwait`, `utimensat`, `inotify_init1`, `utimensat`, `eventfd2` |
| **`left_out` in `Calls.antt`, absent on AArch64** | **7** | `pause` (`#34`), `alarm` (`#37`), `fork` (`#57`), `vfork` (`#58`), `creat` (`#85`), `arch_prctl` (`#158`), `signalfd` (`#282`) | Not exposed to user programs (`Calls.antt:519-596`). |

### 1.3 Complete Diff of `Abi/*.antt` Constants (`x86-user` vs. `aarch64-user@0.1.0`)

| File | Constant / Symbol | `x86-user` | `aarch64-user@0.1.0` | Impact on `logic/linux` or `library/std` |
|---|---|---|---|---|
| `Abi/Commands.antt` | `O_DIRECT` | `0x4000` (`0o40000`) | **`0x10000`** (`0o200000`) | **CRITICAL**: Hardcoded as `0x4000` in `SystemCalls.antt:67`, `Signatures.antt:28`, `std/src/fs/options.rt:14`, `std/specs/System/Fs/Control.antt:80`, `std/proofs/System/Fs/Answers.antt:79,87-88`, `std/tests/system/refused_flags/src/main.rt:12`. |
| `Abi/Commands.antt` | `O_DIRECTORY` | (`0x10000`, implicit) | **`0x4000`** (`0o40000`, explicit) | **CRITICAL**: Hardcoded as `0o200000` (`0x10000`) in `std/src/fs/directory.rt:21` and inside `0x2b_0000` in `SystemCalls.antt:183` / `Signatures.antt:199`. |
| `Abi/Commands.antt` | `O_NOFOLLOW` | (`0x20000`, implicit) | **`0x8000`** (`0o100000`, explicit) | **CRITICAL**: Hardcoded as `0o400000` (`0x20000`) in `std/src/fs/tree.rt:18` and inside `0x2b_0000` in `SystemCalls.antt:183` / `Signatures.antt:199`. |
| `Abi/Commands.antt` | `O_LARGEFILE` | (`0x8000`, implicit) | **`0x20000`** (`0o400000`, explicit) | Affects `openat2` `O_PATH` flag mask: `O_PATH \| O_CLOEXEC \| O_DIRECTORY \| O_NOFOLLOW` is `0x2b_0000` on x86-64 vs. **`0x28_c000`** on AArch64. |
| `Abi/Commands.antt` | `SETFL_MASK` | `0x44C00` | **`0x50C00`** | Internal to kernel model (`F_SETFL` is not vetted in `Calls.antt`). |
| `Abi/Commands.antt` | `EP_MAX_EVENTS` | `0xAAAAAAA` (`INT_MAX/12`) | **`0x7FFFFFF`** (`INT_MAX/16`) | Used in `Checks.eventCount` for `epoll_pwait`/`epoll_pwait2`; `Translation.antt` drops `Check`s, so MIR signatures unaffected, but backend refinement sees the AArch64 bound. |
| `Abi/Commands.antt` | `PR_GET_TSC` | present | **absent** | Not vetted in `Calls.antt`. |
| `Abi/Flags.antt` | `ARCH_GET_FS`, `ARCH_SET_FS`, `ARCH_GET_GS`, `ARCH_SET_GS`, `ARCH_GET_XCOMP_*`, `ARCH_REQ_XCOMP_PERM`, `ARCH_SHSTK_STATUS` | present (8 constants) | **absent** | `arch_prctl` is x86-only and in `left_out`. All other 69 `Flags.antt` constants (`CLONE_*`, `MAP_*`, `PROT_*`, `GRND_*`, `FUTEX_*`, etc.) are **identical**. |
| `Abi/Limits.antt` | `ARCH_MMAP_RND_BITS_MAX` / `ELF_ET_DYN_BASE` / `TASK_UNMAPPED_BASE` / `stackJitter` | `32` / `0x555555554000` / `0x2AAAAAAAB000` / `8192` | **`33` / `0xAAAAAAAAA000` / `0x400000000000` / `4096`** | Kernel ELF/mmap layout only; not referenced in `logic/linux` or `library/`. |
| `Abi/Errno.antt` | All 30 errno constants | identical | identical | Zero diffs. |
| `Abi/Signal.antt` | All 26 signal constants | identical | identical | Zero diffs (including `SIGHUP=1`, `SIGINT=2`, `SIGQUIT=3`, `SIGUSR1=10`, `SIGUSR2=12`, `SIGPIPE=13`, `SIGTERM=15`, `SIGWINCH=28`; `may_block = 0x800_4a07` is identical on both arches). |
| `Abi/Wait.antt` | All 4 wait constants | identical | identical | Zero diffs. |

### 1.4 Complete Diff of `Linux/External/{Signature,Checks,Rows}.antt`

For the **284** syscalls present in both models, a full normalized diff of `Rows.antt` reveals **exactly 3 struct-size differences** (affecting **6** vetted AArch64 syscalls) plus **2 subtle model-seam differences**:

1. **`struct stat` size: `144` B (x86-64) vs. `128` B (AArch64)**
   - `X86User/Linux/External/Rows.antt:413,415`: `fstat` and `newfstatat` use `outStruct 144`.
   - `AArch64User/Linux/External/Rows.antt:403,404`: `fstat` and `newfstatat` use **`outStruct 128`**.
2. **`struct epoll_event` size: `12` B packed (x86-64) vs. `16` B unpacked (AArch64)**
   - `X86User/Linux/External/Rows.antt:506,514,518`: `epoll_ctl` uses `inStruct 12`; `epoll_pwait` and `epoll_pwait2` use `outCounted 2 12`.
   - `AArch64User/Linux/External/Rows.antt:480,484,488`: `epoll_ctl` uses **`inStruct 16`**; `epoll_pwait` and `epoll_pwait2` use **`outCounted 2 16`**.
3. **`struct semid64_ds` size: `104` B (x86-64) vs. `88` B (AArch64)**
   - `X86User/Linux/External/Rows.antt:942-945`: `semctl` (`IPC_SET`, `IPC_STAT`, `SEM_STAT`, `SEM_STAT_ANY`) uses `inStruct 104` / `outStruct 104`.
   - `AArch64User/Linux/External/Rows.antt:885-888`: `semctl` uses **`inStruct 88` / `outStruct 88`**. Note `Calls.antt:203` vets `semctl_stat`!
   - All other structs in `Rows.antt` (`statx` 256 B, `statfs` 120 B, `rusage` 144 B, `rlimit` 16 B, `timespec` 16 B, `timeval` 16 B, `itimerspec` 32 B, `sigaction` 32 B, `signalfd_siginfo` 128 B, `msqid64_ds` 120 B, `shmid64_ds` 112 B, `mq_attr` 64 B, `pollfd` 8 B, `termios` 36 B, `winsize` 8 B, `ifreq` 40 B, `timex` 208 B, `utsname` 390 B) have **identical** sizes on x86-64 and AArch64.
4. **Synthetic `pselect6` probe hazard (`AArch64User/Linux/External/Rows.antt:718-728`)**:
   - Because `select` is absent on AArch64, `AArch64User` moved the synthetic descriptor-table count probe rows (`[ maxCount, null, null, null, inStruct 16, const 1 ]` and `[ ..., const 3 ]`) to the **top** of `pselect6`'s rows.
   - In `rattle/logic/linux/calls/src/SystemCalls.antt:263-274`, `sample (_, Sysno.select) = repeat 6 0`, whereas `pselect6` falls through to the wildcard `repeat (command_index it.1) 0 ++ command_of it.0` = `[ 0 ]` (only 1 element!).
   - Because `Signature.accepts` zips `c.params` with `words` (stopping at the shorter list!), passing `[ 0 ]` to `Signature-find Sysno.pselect6` would vacuously satisfy `const 1` at argument index 5 and **match the synthetic probe row instead of the real `pselect6` row**! On AArch64, `sample (_, Sysno.pselect6)` MUST pass `repeat 6 0` (6 zeros) so argument 5 (`0`) rejects `const 1` and `const 3` and selects the real `pselect6` row.
5. **`Result.anyNumber` vs. `Result.wide`**: `AArch64User/Linux/External/Rows.antt` uses `Result.anyNumber` on `lseek`, `fcntl F_GETOWN`, and `prctl PR_GET_TIMERSLACK` (where `X86User` uses `Result.wide`). `rattle/logic/linux/calls/src/Translation.antt:203-214` maps both to `limit_of _ = none`, so MIR semantics is identical; `Calls/Proofs.antt`'s `unfolding call_table` simply needs to unfold the AArch64 `Rows`/`Signature` helper names (`checkRange`, `anyNumber`, etc.).

### 1.5 File-by-File x86-64 Coupling Audit of `rattle/logic/linux/`

| Subdirectory / File | Coupling Level | Exact x86-64 Hardcoding |
|---|---|---|
| `table/{model.lock,model.bzl,call_table.bzl}` | **Fully x86-64** | Locks `x86-model/x86` and `x86-model/x86-user`, builds single `@call_table//:table` (`RattleCallTable`). |
| `calls/src/Calls.antt` | **x86-64** | Imports `RattleCallTable.Abi.{Commands,Sysno}`. Lists 29 x86-only syscalls in `vetted` (`L33..L365`) and 7 in `left_out` (`L519..L596`). |
| `calls/src/SystemCalls.antt` | **x86-64** | `may_open` (`L64-70`) hardcodes x86 `O_DIRECT = 0x4000`; `may_pass` (`L82,L85,L127`) pattern-matches absent `Sysno.{open_,mknod,select}`; `may_start Sysno.openat2` (`L183`) hardcodes x86 `0x2b_0000`; `sample` (`L269`) pattern-matches `Sysno.select` and misses 6-zero sample for `Sysno.pselect6`. |
| `calls/src/Row.antt` & `Rows.antt` | **x86-64** | `Rows.antt` (290 rows, generated by `generate.sh`) hardcodes every x86-64 syscall number, the 29 x86-only rows, and x86 struct sizes (`144`, `12`, `104`). |
| `calls/src/Proofs.antt` | **x86-64** | Hardcodes x86-64 syscall numbers directly in AnTT terms: `open_=2` (`L66`), `openat=257` (`L70`), `mq_open=240` (`L74`), `sendto=44` (`L79`), `readv/writev=19/20`, `preadv/pwritev=295/296`, `preadv2/pwritev2=327/328` (`L90-92`), `recvmsg/sendmsg=47/46` (`L104`), `getxattrat/setxattrat=464/463` (`L112,L115`), `exit_group=231` (`L148`). Also `unfolding call_table` (`L32-47`) lists `X86User`/`X86` helper names (`Bits.field`, `BitVec.*`). |
| `calls/src/Translation.antt` | **Arch-neutral** | Imports `RattleCallTable.Linux.External.Signature` (same constructors in both models). `room_size = 128`, 4-byte `socklen_t`, 8-byte `pollfd`, 4096-byte path limit, `u32`/`u64` operand widths, `0..4095` errno bound — all identical on AArch64. |
| `calls/src/{Attributes,Messages,Vectored}.antt` | **Arch-neutral (64-bit LE)** | `struct msghdr` (56 B), `struct iovec` (16 B), `struct xattr_args` (16 B) have identical layouts on x86-64 and AArch64 Linux. |
| `signatures/src/Signatures.antt` | **x86-64** | Mirror of `SystemCalls.antt` for crates (which cannot import `RattleCallTable`): hardcodes `0x4000` in `may_open` (`L28`), `0x2b_0000` in `starts` for `openat2` (`L199`), and lists x86-only entries (`open`, `mknod`, `select`) in `tests` (`L65,L68,L167`). |
| `signatures/src/Shapes.antt` & `Commands.antt` | **x86-64** | Generated by `generate.sh`: `Shapes.antt` (301 entries) bakes in the 29 x86-only calls AND x86 struct sizes (`fills_struct 144` for `fstat`/`newfstatat`/`stat`/`lstat`, `sends_items (fixed_size 12)` / `fills_items (next_u32 12)` for `epoll_*`, `fills_struct 104` for `semctl_stat`). `Commands.antt` (104 entries) has identical command numbers on both arches! |
| `generate.sh` | **x86-64** | Evaluates `calls/src/Row.antt` and `host/src/Proofs.antt` to overwrite `calls/src/Rows.antt`, `signatures/src/{Shapes,Commands}.antt`, and `compiler/backend/runtime/src/calls.rt` (301 entries with x86 syscall numbers). |
| `host/src/Host.antt` | **x86-64** | `linux_host limits = record { target = x86_64; limits = limits; system_calls = linux_calls }` (`L14`). |
| `host/src/Proofs.antt` | **x86-64** | Hardcodes `x86_64` throughout (`first_operands x86_64`, `operands_of x86_64`, `HasCallAs ... x86_64`, `x86_64_is_valid`, `HasTarget (targeting x86_64)` at `L772`). Same for `host/src/{Lists,Messages,Attributes,Queues}.antt` (all parameterize `IsList`/`IsHeader`/`HasCallAs` with literal `x86_64`, though every proof only needs 64-bit little-endian pointers!). |
| `host/src/Loading.antt` & `Statics.antt` | **Arch-neutral (64-bit)** | Checks `word_bytes D.target ≡ 8` and `2^35 ≤ max_type_size D.target` (`Loading.antt:218`) — holds for any 64-bit target, zero `x86_64` references. |
| `inputs/src/Inputs.antt` | **Arch-neutral (64-bit)** | Defines `input_bytes_id = 2000`, `input_bounds_id = 2001`, `input_pointers_id = 2002` with 8-byte pointer strides (`L72`). Zero `x86_64` references. |
| `descriptors/src/{Table,Streams,Proofs*}.antt` | **Arch-neutral (LE)** | Matches syscalls by string name (`"open"`, `"openat"`, `"pipe"`, `"pipe2"`, `"dup2"`, `"dup3"`, etc.) and decodes 4-byte little-endian fd numbers (`Table.antt:62-63`). Safe even if unused legacy names remain in the string lists. |

---

## 2. Audit of `rattle/library/`, `compiler/`, and `tests/`

### 2.1 Library Crates `core`, `os`, `access`, `heap`, `global`, `alloc` (plus `arena`, `bump`)

Every library crate omits `#![targets(...)]` (`0` occurrences under `rattle/library/`) and therefore inherits `Edition::Year2026::default_targets()` (`vec![BuildTarget::X64Linux]`).

| Crate | Architecture Coupling | Details & Citations |
|---|---|---|
| `library/core` | **1 ABI mismatch (`c_char`)** + 1 `report` syscall | `core/src/ffi.rt:10` defines `pub type c_char = i8;` (signed on x86-64 Linux, **unsigned `u8` on AArch64 Linux**). `core/src/num/bits.rt:179` (`usize::BITS = 64`), `core/src/num/limits.rt:58-63` (`usize::MAX = !0`), `core/src/slice/loading.rt:44` (little-endian), and `third_party/rust/core/src/panicking.rt:7` (`#[system_call = "report"]`) all hold identically on `aarch64-linux`. Zero `x86_64` references in `core/specs/` or `core/proofs/`. |
| `library/os` | **None (100% arch-neutral)** | Uses only MIR intrinsics (`spawn`, `wait`, `wake`, `map_pages`, `unmap_pages`, atomics) via `os/src/intrinsics.rt`. Zero `#[system_call]`, zero `x86_64`. |
| `library/access` | **None (100% arch-neutral)** | Thread-local accessors built on `os::thread_local`. Zero `x86_64`. |
| `library/heap` | **None (100% arch-neutral)** | Uses `operations::map_pages` / `unmap_pages` (`heap/src/mapping.rt:11,17`), `MAX_ALIGN = 4096` (`heap/src/alloc.rt:21`), 64 KiB small / 512 KiB medium pages (`heap/src/size.rt:9-12`). Valid for both 4 KiB and 64 KiB AArch64 pages via `HostFacts.Supports.aligns_pages` (`page_size % 4096 ≡ 0`). |
| `library/global` | **None (100% arch-neutral)** | `extern "Rattle"` allocator interface. Zero `x86_64`. |
| `library/alloc` | **None (100% arch-neutral)** | `Box`, `Vec`, `Pin`, `Slot` over `Allocator`. Zero `x86_64`. |
| `library/arena`, `library/bump` | **None (100% arch-neutral)** | Built on `core::operations` / `Allocator`. |

### 2.2 Complete Call-Site Audit of the 29 Vetted x86-Only Syscalls

Outside `rattle/library/std/src/os/linux.rt` (which is generated by `library/std/generate-linux.sh` from `RattleLinuxSignatures.Shapes` and declares all 301 wrappers, including all 29 x86-only syscalls at lines `5766..6597`), **`rattle/library/std/src/intrinsics.rt` ALREADY uses only generic AArch64-compatible syscalls** (`read`, `write`, `readv`, `writev`, `preadv`, `pwritev`, `preadv2`, `pwritev2`, `openat`, `close`, `fstat`, `fsync`, `fdatasync`, `ftruncate`, `lseek`, `pread64`, `pwrite64`, `renameat2`, `unlinkat`, `mkdirat`, `getdents64`, `newfstatat`, `recvmsg`, `sendmsg` — lines `132-223`).

#### A. Calls inside `rattle/library/std` (excluding `os/linux.rt` itself)

**Only 9 of the 29 x86-only syscalls are ever called, at exactly 10 call sites across 5 files** (note `std/src/fs/{attributes,links,tree}.rt` and `std/src/net/socket.rt` are symlinks to `library/third_party/rust/std/src/...`):

| # | Legacy Syscall | File & Line | Existing Drop-In Generic Replacement (vetted in both models) |
|---|---|---|---|
| 1 | `linux::chmod` | `library/std/src/fs/attributes.rt:118` | `linux::fchmodat(AT_FDCWD, path.as_slice(), permissions.mode, 0)` |
| 2 | `linux::symlink` | `library/std/src/fs/links.rt:42` | `linux::symlinkat(original.as_slice(), AT_FDCWD, link.as_slice())` |
| 3 | `linux::readlink` | `library/std/src/fs/links.rt:50` | `linux::readlinkat(AT_FDCWD, path.as_slice(), &mut usual, USUAL_PATH_BYTES)` |
| 4 | `linux::readlink` | `library/std/src/fs/links.rt:57` | `linux::readlinkat(AT_FDCWD, path.as_slice(), &mut longest, PATH_BYTES)` |
| 5 | `linux::lstat` | `library/std/src/fs/links.rt:71` | `linux::newfstatat(AT_FDCWD, path.as_slice(), &mut status, AT_SYMLINK_NOFOLLOW)` |
| 6 | `linux::chown` | `library/std/src/fs/ownership.rt:19` | `linux::fchownat(AT_FDCWD, path.as_slice(), owner, group, 0)` |
| 7 | `linux::lchown` | `library/std/src/fs/ownership.rt:36` | `linux::fchownat(AT_FDCWD, path.as_slice(), owner, group, AT_SYMLINK_NOFOLLOW)` |
| 8 | `linux::mkdir` | `library/std/src/fs/tree.rt:87` | `linux::mkdirat(AT_FDCWD, string.as_slice(), self.mode)` |
| 9 | `linux::rmdir` | `library/std/src/fs/tree.rt:110` | `linux::unlinkat(AT_FDCWD, path.as_slice(), AT_REMOVEDIR)` |
| 10 | `linux::poll` | `library/std/src/net/socket.rt:206` | `linux::ppoll(&mut entry, 1, Some(&timespec), 0, 8)` (passing `sigmask = 0`, `sigsetsize = 8`, allowed by `may_pass Sysno.ppoll`) |

**Zero** of the other 20 x86-only syscalls (`open`, `stat`, `access`, `getdents`, `rename`, `unlink`, `link`, `mknod`, `utime`, `utimes`, `futimesat`, `pipe`, `dup2`, `eventfd`, `epoll_create`, `inotify_init`, `epoll_wait`, `time`, `getpgrp`, `select`) are called anywhere in `library/std`! (For example, `std/src/io/pipe.rt:24` already uses `linux::pipe2`, `std/src/fs/file/calls.rt:112` already uses `intrinsics::openat`, `std/src/fs/directory.rt:88` already uses `linux::getdents64`, `std/src/fs/links.rt:35` already uses `linux::linkat`, `std/src/fs/tree.rt:176` already uses `linux::unlinkat`, and `std/src/signal.rt:104` already uses `linux::signalfd4`.)

#### B. Calls inside `rattle/compiler/` and `rattle/examples/`

- **`rattle/compiler/`**: **0** calls to any of the 29 x86-only syscalls. (`compiler/driver/tests/programs/samples/host/src/io.rt:6,9` only declares `read` and `write`.)
- **`rattle/examples/`**: **0** calls to any of the 29 x86-only syscalls.

#### C. Calls inside `rattle/tests/` and `rattle/library/std/tests/`

**14 call sites across 8 test files** invoke 6 legacy syscalls (`dup2`, `open`, `pipe`, `select`, `readlink`, `poll`):
- `dup2`: `tests/errors/operations/descriptors.rt:8`, `tests/library/formatting/failed_impl.rt:20`, `tests/library/formatting/failed_print.rt:15,16`, `tests/library/io/failed_writes.rt:37`, `tests/programs/linux/unclaimed/src/main.rt:43` (note: all pass distinct `oldfd != newfd`, so `dup3(old, new, 0)` is semantically identical!).
- `open`: `tests/programs/linux/exists/src/main.rt:12`, `tests/programs/linux/unclaimed/src/main.rt:16` (note `exists` also has a proof referencing `"open"`).
- `pipe`: `tests/programs/linux/others/src/main.rt:21`.
- `select`: `tests/programs/linux/others/src/main.rt:39`.
- `readlink`: `tests/programs/linux/unclaimed/src/main.rt:40`.
- `poll`: `tests/programs/linux/unclaimed/src/main.rt:49`, `library/std/tests/system/replies/src/lib.rt:16`.
- Additionally, `tests/programs/linux/unclaimed/proofs/Table.antt` asserts `map (λ it. it.0) shapes ≡ [...]` (generated by `library/std/generate-linux.sh:521-524`), which enumerates all 301 x86-64 `Shapes` names.

### 2.3 Complete Catalog of Arch-Dependent Layouts, Constants & Specs in `library/std` (and Runtime Context)

| Area | Files & Lines | x86-64 Value / Layout | AArch64 Value / Layout | Proof / Contract Impact |
|---|---|---|---|---|
| **`struct stat`** | `std/src/fs/status.rt:13,51-65,85-100,274,285,294`; `std/src/fs/metadata.rt:53,70`; `std/src/fs/file/calls.rt:67`; `std/src/fs/extended.rt:30`; `std/specs/System/Fs/Status.antt:4,47-55`; `std/proofs/System/Fs/{Status,Describing}.antt:119,138,155,165`; `std/proofs/System/Linux/Wrappers.antt:2656..3100` | **144 B** (`st_dev@0:u64`, `st_ino@8:u64`, `st_nlink@16:u64`, `st_mode@24:u32`, `st_uid@28:u32`, `st_gid@32:u32`, `st_rdev@40:u64`, `st_size@48:i64`, `st_blksize@56:i64`, `st_blocks@64:i64`, `st_atime@72`, `st_mtime@88`, `st_ctime@104`) | **128 B** (`st_dev@0:u64`, `st_ino@8:u64`, **`st_mode@16:u32`**, **`st_nlink@20:u32`**, **`st_uid@24:u32`**, **`st_gid@28:u32`**, **`st_rdev@32:u64`**, `pad@40:u64`, `st_size@48:i64`, **`st_blksize@56:i32`**, `pad@60:i32`, `st_blocks@64:i64`, `st_atime@72`, `st_mtime@88`, `st_ctime@104`) | **HIGH**: `Metadata::of`, `Others::of`, `File::call_status`, `File::call_status_of`, `specs.status.status_of` (`mode = u32_at bytes 24`!), and hand-written proofs `Status.antt` / `Describing.antt` all hardcode `144` and x86 offsets. **Trap in `extended.rt:30`**: `Metadata::of_extended(whole.split_at(STATUS_BYTES).0)` reads `struct statx` up to offset `144` (`stx_dev_minor@140`); changing `STATUS_BYTES` to `128` without decoupling `STATX_PREFIX_BYTES = 144` would panic/fail verification! Note also `std/proofs/System/Fs/Status.antt:50` imports `x86_64` (unused, dead import). |
| **`O_DIRECT`** | `std/src/fs/options.rt:14,139`; `std/specs/System/Fs/Control.antt:80`; `std/proofs/System/Fs/Answers.antt:79,87-88`; `std/tests/system/refused_flags/src/main.rt:12` | `0o40000` (`0x4000`, bit 14) | **`0o200000` (`0x10000`, bit 16)** | **CRITICAL**: `OpenOptions::refusal`, `Control.may_add`, and `Answers.allowed` (`flag 14`) prove `may_open` rejects `O_DIRECT`. Must match `logic/linux`'s `may_open` bit for the target. |
| **`O_DIRECTORY`** | `std/src/fs/directory.rt:21,41`; `std/src/fs/tree.rt:7,158` | `0o200000` (`0x10000`, bit 16) | **`0o40000` (`0x4000`, bit 14)** | **CRITICAL**: `fs::read_dir` and `fs::remove_dir_all` pass `READING + O_DIRECTORY`. Using x86 `0x10000` on AArch64 passes `O_DIRECT` instead of `O_DIRECTORY`! |
| **`O_NOFOLLOW`** | `std/src/fs/tree.rt:18,158` | `0o400000` (`0x20000`, bit 17) | **`0o100000` (`0x8000`, bit 15)** | **CRITICAL**: `fs::remove_dir_all` passes `O_NOFOLLOW` to prevent symlink traversal races. Using x86 `0x20000` on AArch64 passes `O_LARGEFILE` instead! |
| **`env::consts::ARCH`** | `std/src/env.rt:27-37` | `pub const ARCH: &str = "x86_64";` | **`"aarch64"`** | Pure constant (no contract mentions `ARCH`), but any cross-platform code inspecting `std::env::consts::ARCH` expects `"aarch64"` on `aarch64-linux`. |
| **`epoll_event`** | `std/src/os/linux.rt` (generated wrappers for `epoll_ctl_add`/`mod`, `epoll_pwait`, `epoll_pwait2`) | **12 B** (`inStruct 12`, `outCounted 2 12`) | **16 B** (`inStruct 16`, `outCounted 2 16`) | Not used anywhere in `library/std` outside generated `os/linux.rt` wrappers and `Wrappers.antt`. |
| **`semid64_ds`** | `std/src/os/linux.rt` (generated wrapper for `semctl_stat`) | **104 B** (`outStruct 104`) | **88 B** (`outStruct 88`) | Not used anywhere in `library/std` outside generated `os/linux.rt` wrapper and `Wrappers.antt`. |
| **`core::ffi::c_char`** | `library/core/src/ffi.rt:10` (re-exported by `std/src/os/raw.rt:6`) | `i8` | **`u8`** | FFI type alias only; verified Rattle stdlib doesn't depend on signedness of `c_char`. |
| **`getrlimit` vs. `prlimit64`** | `compiler/backend/runtime/src/launch.rt:133`, `linux.rt:33`; `std/src/os/linux.rt` (only exposes `prlimit64`, NOT `getrlimit`) | Runtime calls `SYS_GETRLIMIT` (`#97`) | Linux 6.18 arm64 still wires `getrlimit` (`#163`) and `setrlimit` (`#164`) via `#define __ARCH_WANT_SET_GET_RLIMIT` in `arch/arm64/include/uapi/asm/unistd.h` and `arch/arm64/tools/syscall_64.tbl` (matching `antt-aarch64@0.1.0` and confirmed `rc=0` on native arm64 Linux; see [0001-014](0001-014-antt-aarch64-compliance-audit.md)). AArch64 runtime still prefers **`prlimit64` (`#261`)** (`prlimit64(0, RLIMIT_STACK, NULL, old)`), the modern unified syscall modelled in both `x86-user` and `aarch64-user@0.1.0`. | Runtime/backend concern (feeds `#10`/`#11`); `library/std` already only exposes `prlimit64`. |
| **`clone`** | `compiler/backend/runtime/src/thread.rt:239-247` (not in `std`) | x86-64: `(flags, stack, ptid, ctid, tls)` | AArch64 (`CONFIG_CLONE_BACKWARDS`): `(flags, stack, ptid, tls, ctid)` — `tls` and `ctid` swapped (`AArch64User/Linux/Fork.antt:2-5`) | Runtime/backend only; Rattle runtime uses neither `CLONE_SETTLS` nor `CLONE_*_SETTID`, passing child entry/arg/region in callee-saved registers. |
| **`sigaction`** | `compiler/backend/runtime/src/lib.rt:232-238`, `thread.rt:169-177` (not in `std`) | 32 B (`[1, 0, ..., 0]` for `SIG_IGN`) | **Identical 32 B layout** (`AArch64User/Linux/Signal/Calls.antt:98` reads 32 B; `sa_handler@0`, `sa_flags@8`, `sa_restorer@16`, `sa_mask@24`). | Zero layout divergence. |

---

## 3. Audit of Multi-Target Support in `logic/semantics`, `compiler/`, and `bazel/`

### 3.1 `RattleLanguage.Target`, `ThisTarget`, and `HasTarget`

- **`rattle/logic/semantics/language/src/Target.antt:28-56`**:
  `record Target` contains only architectural capability/layout parameters (`pointer_size`, `pointer_align`, `int_max_align`, `are_powers`, `endianness`, `max_atomic_size`, `has_fetch`, `page_size`, `has_system_calls`, `has_mapping`, `has_threads`, `has_thread_locals`). It defines only one value:
  ```
  x86_64 = record { pointer_size = bits64; pointer_align = 8; int_max_align = 16;
    are_powers = (3, 4, refl, refl); endianness = little_endian; max_atomic_size = 8;
    has_fetch = λ _ _. false; page_size = 4096; has_system_calls = true;
    has_mapping = true; has_threads = true; has_thread_locals = true; }
  ```
  **Critical subtlety for `#8`**: On `aarch64-linux` (4 KiB pages, AAPCS64 16-byte `i128` alignment, 8-byte pointers, little-endian), every single field of `Target` can take the **exact same value** as `x86_64` (unless `has_fetch` reflects ARMv8.1 LSE atomic `and`/`or`/`xor`/`min`/`max`, or `Target` gains an explicit ISA/ABI field, or `max_atomic_size` is 16 for `CASP` — note MIR's `atomic` operations currently cover up to 8 bytes). If `Target.aarch64` were definitionally identical to `Target.x86_64`, AnTT could not distinguish `HasTarget (targeting x86_64)` from `HasTarget (targeting aarch64)`!
- **`rattle/logic/specs/src/ThisTarget.antt:1-20` & `rattle/logic/statements/src/ThisTarget.antt:1-28`**:
  `ThisTarget` wraps `target : Target`; `usize_bits` is `bits_in this.target.pointer_size` (`32` or `64`). Every contract and goal module generated by `compiler/proving/statements/src/stating.rt:566-575` takes `⦃this_target : ThisTarget⦄` as an instance parameter.
- **`rattle/logic/descriptions/src/Linking/HostFacts.antt:19-68`**:
  Crates request host capabilities by numeric fact ID:
  - `0`: `Supports` (`4 ≤ int_max_align`, `page_size % 4096 ≡ 0`)
  - `1`: `SupportsAtomicPointers`
  - `2`: `Has64BitPointers` (`pointer_size ≡ bits64`) — emitted per-function by `proof-terms/src/scalars.rt:333` when a function has 64-bit constants/atomics OR when `plan.knows_word_size` is true.
  - `3`: `HasTarget (stated : ThisTarget)` (`host.target ≡ stated.target`) — emitted for every function; satisfied at verdict link time by `known_linux`'s `id = 3` fact (`logic/linux/host/src/Proofs.antt:772`).
  - `4..6`: `SupportsMapping`, `SupportsThreads`, `SupportsSystemCalls`
  - `256 + hash_name name 0`: `HasSystemCall name signature` — **the exact `CallSignature` (including `144` vs. `128` for `fstat`/`newfstatat`, `0x4000` vs. `0x10000` for `openat`, etc.) is matched by definitional equality against `known_linux`'s `call_fact` list at verdict link time!**

### 3.2 `BuildTarget`, `#![targets(...)]`, and `are_listed`

- **`rattle/compiler/resolve/src/collect/options.rt`**:
  - `BuildTarget` (`L167-184`, `L415-432`) is a 1-variant enum `{ X64Linux }`, encoded as `0u8` (with AnTT spec `resolve/specs/Formats/CollectOptionsBuildTarget.antt:11`: `one_of [ return BuildTarget.X64Linux ]`).
  - `Edition::Year2026::default_targets` (`L50-54`) returns `vec![BuildTarget::X64Linux]` with the comment: *"The edition fixes these, so a new compiler never makes an old crate claim another target."*
  - `targets()` (`L335-353`) validates that every dependency's `Interface::targets()` is a **superset** of the crate's own `targets`, returning `Error::DependencyLacksTarget(*target)` otherwise.
  - `written_targets()` (`L395-413`) parses `#![targets("...", ...)]`, deduplicates, and sorts.
- **Repository-wide `#![targets(...)]` inventory (269 total occurrences)**:
  - `rattle/library/`: **0** files (all rely on `Edition::Year2026::default_targets()`).
  - `rattle/compiler/`: **244** crates write `#![targets("x86_64-linux")]` (one, `cli/sparse`, through a link into `third_party/rust/`). [Below](#compiler-crates-by-target) is which of them AArch64 needs.
  - `rattle/tests/`: **5** files (`4` with `"x86_64-linux"`, `1` negative test with `#![targets()]`).
  - `rattle/examples/`: **0** files.
- **How `#![targets(...)]` propagates into proofs (`rattle/compiler/proving/prover/src/target.rt:25-27` & `theorem/planning.rt:43`)**:
  ```rust
  /// Every target that a crate can list so far has 64 bits, and the link checks that.
  pub fn are_listed(source: &Crate<'_>) -> bool {
      matches!(source.file(0), Some(root) if crate_attribute(root.parsed().file(), "targets").is_some())
  }
  ```
  `plan.knows_word_size = are_listed(source)`. That is WHY 244 compiler crates write `#![targets("x86_64-linux")]`: it lets their proofs assume `usize_bits = 64` (via `Has64BitPointers`, fact `2`). Because `aarch64-linux` is also 64-bit, `are_listed` remains sound for `#![targets("x86_64-linux", "aarch64-linux")]` (and would only need a 64-bit check if a 32-bit target were ever added).

#### Compiler crates by target

[ADR-0001-004](../adr/0001-004-multi-target-linux-std-model.md) has a compiler crate list exactly the targets whose `rattle`, or whose tests, it is built into. From the `deps` in each `BUILD.bazel`, at `eb3b18ccb`:

- **Outside `compiler/backend` (85 crates)**: 75 list both targets. Ten stay x86-only. Seven are programs that get an AArch64 sibling: `cli/{verified,rattle,bootstrap,listing}`, `driver/tests` and `driver/tests/{random_edits,reruns}`. The other three are `limits/optimizing`, `base/shallow` and `base/shallow/tests`, which only the O3 backend uses.
- **`backend/x86`, `codegen/quick`, `passes/quick-specialize` and `codegen/optimizing` (90 crates)**: all stay x86-only.
- **The rest of `compiler/backend` (69 crates)**: 14 list both targets, and 55 stay x86-only.

That makes 89 with both and 155 x86-only, in the layout of [ADR-0001-006](../adr/0001-006-backend-module-layout-and-sharing-seam.md).

`DependencyLacksTarget` checks each target that a crate lists, on any host, so a crate that lists both can't depend on a single-target one. These reach an x86-only crate today. The layout frees the shared ones by moving what they need to `codegen/core`, and leaves the programs x86-only ([how, crate by crate](0001-010-backend-sharing-inventory.md#3-crates-by-target)):

| Crate | First x86-only crate that it reaches |
|---|---|
| `driver` | `backend/x86/assembler`, directly |
| `cli/rattle` | `backend/codegen/optimizing/{worker,passes/expand}`, directly |
| `driver/tests`, `driver/tests/{random_edits,reruns}`, and `driver/tests/{programs,collisions}`, which have no line and so get their dependencies' targets | `backend/x86/assembler`, through `driver` and `backend/codegen` |
| `cli`, `cli/bootstrap`, `cli/listing` | `backend/x86/assembler`, through `driver`, `backend/codegen`, `backend/runtime` and `backend/abi/ffi/{adapters,hosted}` |
| `proving/prover`, `proving/statements/tests/check` | `backend/x86/assembler`, through `backend/abi/tables` and `backend/codegen` |

So do some in the backend. The layout shares all of them but `passes/{atomics,statics}/pass`:

| Crate | First x86-only crate that it reaches |
|---|---|
| `backend/abi/tables/recipes` | `backend/x86/assembler`, directly |
| `backend/link/prune/tests` | `backend/x86/assembler`, through `backend/abi/tables/recipes` |
| `backend/bodies`, `backend/link/versions`, `backend/passes/{atomics,prune,statics}/pass` and their tests | `backend/x86/assembler`, through `backend/codegen` |

None reaches `limits/optimizing`, except through the O3 backend.

A crate with no line gets the targets that all its dependencies support. In `compiler/backend`, 63 crates with no line get `x86_64-linux` alone, 52 of them because they depend directly on an x86-only crate above. Five more do today: three there, and `driver/tests/{programs,collisions}`. All of `library/` gets both.

### 3.3 Conditional Compilation (`#[cfg]`, `#[cfg_attr]`, `cfg!`) — Exact Current State

Rattle **already implements** `#[cfg(...)]`, `#[cfg_attr(...)]`, and `cfg!(...)` in `rattle/compiler/syntax/expand/`:
- `expand/src/erase.rt:6-8` & `erase/attribute.rt:137-138`: erases false `#[cfg(...)]` items and expands `#[cfg_attr(...)]` before resolution.
- `expand/src/built_in.rt:79`: expands `cfg!(...)` via the same `Conditions::holds`.
- **`expand/src/conditions.rt:78-96` & `resolve/src/collect/options.rt:104-110`**:
  - For `.rs` files (`Extension::Rs`, Rust dialect, cannot have contracts): `allows_any = true`. `has_value` (`conditions.rt:139-153`) evaluates `feature`, `panic = "abort"`, `target_abi = ""`, `target_env = ""`, **`target_arch = "x86_64"` (hardcoded!)**, `target_endian = "little"`, `target_family = "unix"`, `target_has_atomic` (`8|16|32|64|ptr`), `target_os = "linux"`, `target_pointer_width = "64"`, `target_vendor = "unknown"`.
  - For `.rt` files (`Extension::Rt`, can have contracts/proofs): `allows_any = false`. `conditions.rt:92` **rejects every `cfg` condition except bare `test`** (`Err(Error::OtherCondition)`).
- **Consequence for `#8`**: Today, `.rt` files (including all of `library/std` and `library/core`) **cannot** write `#[cfg(target_arch = "aarch64")]` unless `conditions.rt` is extended — AND if target-dependent `#[cfg]` were enabled in `.rt` files, a crate's MIR, contracts, and `.rti`/`.contracts` artifacts would become **per-target** rather than target-independent!

### 3.4 `driver/`, `prover/`, `cli/`, and `bazel/` Hardcoding

| Layer | File & Lines | Current Hardcoding |
|---|---|---|
| **Driver** | `compiler/driver/src/outputs.rt:44,412-417` | `const TARGET: BuildTarget = BuildTarget::X64Linux;`; `lay_out()` rejects any crate whose `targets()` does not contain `TARGET` (`Error::UnsupportedTarget`). |
| **Prover** | `compiler/proving/prover/src/target.rt:31-39` | `for_the_build` wraps terms in `LetInstance (RattleGlue.Linking.targeting RattleLanguage.Target.x86_64)`. |
| **Prover** | `compiler/proving/prover/src/verdict.rt:295,369-374` | `statement` hardcodes `RattleLanguage.Target.x86_64` and `RattleLinux.SystemCalls.linux_calls`. |
| **Prover** | `compiler/proving/prover/src/verdict/staged.rt:107,144,188,208,220,234,482,483` | `target()` returns `RattleLanguage.Target.x86_64`; `on_linux` and `correct_assuming` hardcode `RattleLinuxHost.Host.linux_host` and `RattleLinuxHost.Proofs.known_linux`, and `with_loader` hardcodes `RattleLinuxHost.Loading.known_linux_loader`; `loads` hardcodes `RattleLinux.SystemCalls.linux_calls`, and `is_verified` unfolds `RattleLinux.Proofs.call_table`. |
| **Prover** | `compiler/proving/prover/src/verdict/assuming.rt:334,395` | For programs with foreign code: `define_axioms` hardcodes `RattleLinuxHost.Host.linux_host`, and `statement` hardcodes `RattleLinux.SystemCalls.linux_calls`. |
| **Limits** | `compiler/limits/specs/Agrees.antt:7-11` | States the largest type size and alignment for `RattleLanguage.Target.x86_64` alone. |
| **Prover specs** | `compiler/proving/prover/specs/Verdict.antt:31-58,64-70` | Compiler's own verified spec hardcodes `RattleLanguage.Target.x86_64`, `RattleLinux.SystemCalls.linux_calls`, and `RattleAssembly.Encoding.assemble` with `has_avx512 : Bool`. |
| **Verified CLI** | `compiler/cli/verified/proofs/Guarantee.antt:20,48` | Imports `RattleLinux.SystemCalls.linux_calls`. |
| **CLI** | `compiler/cli/src/arguments.rt:141,441-450,616,827-833` | **No `--target` flag at all.** Only `--processor` (`"x86-64-v3"` or `"x86-64-v4+vbmi2+vnni+vpopcntdq"`), parsed into `uses_avx512: bool`! `descriptions/src/assembly.rt:87` likewise parses `asm fn` processor strings into `has_avx512: bool`. |
| **Bazel** | `bazel/BUILD.bazel:56-127`, `bazel/proofs.bzl:136-140,261-263`, `bazel/rules.bzl:165-179,235-260`, `bazel/checked.bzl:16-20` | Single `stated_logic` (`RattleCallTable`, `RattleLinux`, `RattleLinuxSignatures`), single `linux_logic` (`RattleLinuxHost`), single `checked_logic`/`checked_linux_logic`. `PROOF_ATTRIBUTES.processor` only allows `["", "x86-64-v3", "x86-64-v4+vbmi2+vnni+vpopcntdq"]`. `rattle_library` and `rattle_binary` have **no target attribute** and always pass single `//bazel:checked_logic` / `//bazel:checked_linux_logic` and `--define checked=take` cache without target partitioning. |

---

## 4. Concrete Design Options for `#8` (and Handoff Notes for `#10` & `#11`)

### 4.1 `RattleLanguage.Target` & `ThisTarget`

- **Option T1 — Add an explicit target/ABI field to `RattleLanguage.Target` (e.g., `pub arch : Arch` with `x86_64 | aarch64`, or `pub linux_abi : LinuxAbi`)**:
  - Guarantees `Target.x86_64` and `Target.aarch64` are **definitionally distinct**, so `HasTarget (targeting x86_64)` cannot accidentally discharge a `HasTarget (targeting aarch64)` obligation.
  - Even better: lets target-polymorphic specs in `RattleLinuxSignatures` and `library/std/specs` dispatch cleanly on `this_target.target` (e.g., `stat_bytes this_target`, `o_direct_bit this_target`, `status_of this_target bytes`)!
  - Preserves 100% compatibility for existing `x86_64` proofs that only read existing fields of `Target`.
- **Option T2 — Keep `Target` purely architectural (no arch tag; distinguish via `has_fetch` or leave equal) and differentiate hosts only via `Host.system_calls`**:
  - Simpler diff to `logic/semantics/language/src/Target.antt`, and leaves `core..alloc` proofs completely untouched.
  - **Drawback**: If `Target.aarch64` equals `Target.x86_64`, contracts cannot observe which Linux ABI (`144` B vs `128` B `struct stat`, `0x4000` vs `0x10000` `O_DIRECT`) is active via `ThisTarget`, forcing per-target compilation/proving of `library/std` anyway (and weakening `HasTarget` as a host check).

### 4.2 `logic/linux/` (`RattleCallTable`, `RattleLinux`, `RattleLinuxSignatures`, `RattleLinuxHost`)

Because `x86-user` and `aarch64-user` have **disjoint `Sysno` inductive types, different syscall numbers (249/284 differ), 29 absent vetted syscalls, 3 differing struct sizes, and swapped `O_*` flags**, a single flat `RattleCallTable` cannot hold both unmodified. Two clean options:

- **Option L1 — Per-target call tables (`RattleCallTableX86` / `RattleCallTableAArch64`), per-target `RattleLinux{X86,AArch64}` & `RattleLinuxHost{X86,AArch64}`, with shared target-parameterized `RattleLinuxSignatures` (Recommended)**:
  - Keep `logic/linux/inputs` and `logic/linux/descriptors` shared (already arch-neutral).
  - Keep `x86-model` locked into `logic/linux/table/` (or `table/x86/`) and add `@zeroae/antt-aarch64` locked into `logic/linux/table/aarch64/` (matching `#7`).
  - Factor shared translation logic (`Translation.antt`, `Attributes.antt`, `Messages.antt`, `Vectored.antt`, `host/src/{Loading,Statics}.antt`, plus target-polymorphic `host/src/{Proofs,Lists,Messages,Attributes,Queues}.antt` parameterized over `target : Target` with `pointer_size = bits64` & `endianness = little_endian`) so proofs are not duplicated.
  - Fix the two AArch64-specific `SystemCalls.antt` issues immediately in the AArch64 call table: `O_DIRECT = 0x10000` / `openat2` mask `0x28_c000`, and `sample (_, Sysno.pselect6) = repeat 6 0`.
  - **Pro**: Zero disturbance to existing `x86_64-linux` verified builds and exact bit-for-bit fidelity to both `x86-user` and `aarch64-user@0.1.0` models.
- **Option L2 — Parameterize `RattleLinuxSignatures` over a portable-only subset (dropping the 29 x86-only syscalls from both targets)**:
  - **Con**: Breaking change for existing `x86_64-linux` programs and tests (`tests/programs/linux/{exists,others,unclaimed}`, `tests/errors/operations/descriptors.rt`, `std::os::linux::{open,stat,lstat,dup2,poll,select,...}`), which triggers `#8`'s owner-only breaking-change gate, and STILL does not eliminate the `struct stat` (`144` vs `128`), `epoll_event` (`12` vs `16`), `semid64_ds` (`104` vs `88`), and `O_DIRECT`/`O_DIRECTORY`/`O_NOFOLLOW` differences!

### 4.3 `library/std` Legacy Syscalls & Arch-Dependent Code/Specs

1. **Migrate `library/std`'s 10 internal legacy call sites to generic syscalls (unconditional win under every option)**:
   - Replacing `chmod` → `fchmodat`, `symlink` → `symlinkat`, `readlink` (×2) → `readlinkat`, `lstat` → `newfstatat`, `chown`/`lchown` → `fchownat`, `mkdir` → `mkdirat`, `rmdir` → `unlinkat`, and `poll` → `ppoll` works identically on **both** Linux x86-64 and Linux AArch64 (all 8 replacements are already vetted in `Calls.antt` and have generated wrappers in `std/src/os/linux.rt`), requires **zero** `#[cfg]`, and preserves 100% of `std`'s public Rust API!
   - Also fix `extended.rt:30` to slice `144` (`STATX_PREFIX_BYTES`) instead of `STATUS_BYTES` before touching `struct stat`.
2. **Handling `struct stat` (144 B vs 128 B), `O_DIRECT`/`O_DIRECTORY`/`O_NOFOLLOW`, `env::consts::ARCH`, `core::ffi::c_char`, and `os::linux` wrappers**:
   - **Option S1 — Per-target compilation & verification of `library/std` (and `library/core` if `c_char` differs), via restricted target `#[cfg(target_arch = "...")]` or target-selected source files (Bazel `select`)**:
     - Allow `#[cfg(target_arch = "...")]` (or a small Bazel `select` on `src/os/arch.rt` / `specs/System/Arch.antt`) strictly for `--library-crates` (or when `--target` is set).
     - `std` compiles and proves on each host for its own Build Target, each importing its target's `RattleLinuxSignatures` (`x86_64` keeps all 301 wrappers + 144 B `stat` + `O_DIRECT=0x4000`; `aarch64` gets 272 wrappers + 128 B `stat` + `O_DIRECT=0x10000` + `ARCH="aarch64"`).
     - **Pro**: Keeps 100% backwards compatibility on `x86_64-linux`, zero runtime overhead, and clean, minimal proofs per target (`Answers.antt` proves `flag 14` on x86-64 and `flag 16` on AArch64).
     - **Con**: `std`'s `.contracts` and `.theorem` are built per-target. The other library crates' proofs are written once, but each host still checks them, since the MIR's type check and the statics' first values are stated for the build's target alone.
   - **Option S2 — Single target-polymorphic `library/std` using `ThisTarget`-indexed specs + runtime/const target dispatch (no `#[cfg]` in `.rt`)**:
     - Requires an intrinsic or `const` exposing target arch in MIR (or `statx`-only for `Metadata`, failing on kernels without `statx`, plus moving the 29 legacy wrappers out of `std::os::linux` into an x86-only crate).
     - **Con**: Breaks `x86_64-linux` `std::os::linux::{open,dup2,poll,...}` API and fails if `statx` returns `EPERM`/`ENOSYS` in sandboxes (which `extended.rt:21` explicitly supports via `fstat`/`newfstatat` fallback).

### 4.4 `#![targets(...)]`, `BuildTarget`, CLI, and Bazel

- **`BuildTarget` (`resolve/src/collect/options.rt`)**: Add `BuildTarget::AArch64Linux` (`"aarch64-linux"`, encoded as `1u8`; update `CollectOptionsBuildTarget.antt`).
- **`Edition::Year2026::default_targets()`**: The owner has decided that a crate with no `#![targets(...)]` supports every target that all its dependencies support, so `library/*` needs no edit, and the doc comment *"so a new compiler never makes an old crate claim another target"* changes ([ADR-0001-004](../adr/0001-004-multi-target-linux-std-model.md)). Of the 244 compiler crates that write `#![targets("x86_64-linux")]`, [only those built into an AArch64 `rattle` or its tests](#compiler-crates-by-target) need both.
- **CLI (`compiler/cli/src/arguments.rt`)**: Add `--target x86_64-linux|aarch64-linux`, defaulting to the compiler's own host target, so zero existing x86-64 invocations break. The owner has since decided that `rattle` refuses any other target, so the flag is only a check ([ADR-0001-004](../adr/0001-004-multi-target-linux-std-model.md)). Generalize `--processor` from `uses_avx512: bool` to a target-aware processor enum (e.g., `X86V3`, `X86V4`, `AArch64V8_2` — feeding `#10`/`#11`).
- **Bazel (`bazel/{rules,proofs,BUILD,checked}.bzl`)**: Wire Bazel's target platform (`@platforms//cpu:x86_64` vs. `@platforms//cpu:aarch64`, or a `string_flag //bazel:target`) to pass `--target`, select `linux_logic` / `checked_linux_logic` for the target, and partition `build/checked/` by target when `--define checked=take` is used.

### 4.5 Handoff Notes for `#10` and `#11`

- **For `#10` (Backend code-sharing seam)**: `compiler/backend/runtime/src/calls.rt` is generated by `logic/linux/generate.sh` (301 x86-64 entries `(name, sysno, narrow_bits)`). An AArch64 runtime needs its own 272-entry table generated from AArch64 `Row.antt`, uses `SYS_PRLIMIT64` (`#261`) (standardized modern syscall; note `SYS_GETRLIMIT` `#163` is also active on Linux 6.18 arm64 via `__ARCH_WANT_SET_GET_RLIMIT`), and must respect `CONFIG_CLONE_BACKWARDS` for `SYS_CLONE`. `ignore_action` (`32` B `struct sigaction`) is identical on AArch64.
- **For `#11` (Trusted AArch64 theorem spec)**: `compiler/proving/prover/specs/Verdict.antt` (`WasChecked`) and `compiler/cli/verified/proofs/Guarantee.antt` hardcode `RattleLanguage.Target.x86_64`, `RattleLinux.SystemCalls.linux_calls`, and `RattleAssembly.Encoding.assemble` (`has_avx512 : Bool`). Note `@zeroae/antt-aarch64@0.1.0`'s `Sysno.getrlimit` (`#163`) matches Linux 6.18 arm64 (`__ARCH_WANT_SET_GET_RLIMIT` in `arch/arm64/include/uapi/asm/unistd.h` / `syscall_64.tbl`), so no upstream removal is needed (verified in [0001-014](0001-014-antt-aarch64-compliance-audit.md)).
