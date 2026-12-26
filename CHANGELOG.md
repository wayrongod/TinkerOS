# Changelog

All notable changes to TinkerOS are documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

### Planned

- APIC/IOAPIC, SMP, AHCI, RTC and USB.
- Own filesystem, installer and framebuffer GUI.
- Signals, COW fork and separate coreutils binaries.

## [0.23.0] - 2026-12-27

### Added

- Kernel shell commands `date` and `diag`. Boot protocol v2 passes the firmware clock to the kernel.
- Host tests for calendar and storage. Two QEMU boots test the serial console, user programs, pipes and persisted files.
- Automatic mounting of /TINKFS.TFS. Run `tfs sync` to persist changes.

### Fixed

- Support TinkFS append in the shell and free file buffers after printing.
- Keep existing data on failed TinkFS allocation. Delay freeing replaced FAT32 clusters until the directory entry is written.
- Use the ESP length for formatting, preserve backup GPT metadata and report the partition length in sectors.
- Compare heap usage against the pre-test baseline. Accept CR, LF and CRLF on COM1.

## [0.22.0] - 2026-12-05

### Added

- `tinkfs_rename`. `tinkfs rename OLD NEW` / `tinkfs mv`. 

## [0.21.0] - 2026-12-05

### Added

- `tinkfs_append`. `vfs_append` routes `/tinkfs/NAME`. TinkFS append.

## [0.20.0] - 2026-12-05

### Added

- TinkFS exposed through VFS under `/tinkfs`. `vfs_read_file`,
  `vfs_write`, `vfs_create`, `vfs_remove`, `vfs_cat`, `vfs_list` route
  `/tinkfs/NAME` to TinkFS (flat namespace, auto-mount `/TINKFS.TFS`);
  FAT32 ESP remains `/`. Works from kernel shell and ring-3 user space
  (`write /tinkfs/X`, `cat /tinkfs/X`, `echo > /tinkfs/X`, `rm /tinkfs/X`,
  `ls /tinkfs` kernel).
- `tinkfs_strip` `/tinkfs[/...]` prefix.

## [0.19.0] - 2026-12-05

### Added

- `TinkFS`, a custom own filesystem (`kernel/src/tinkfs.c`), independent of
  FAT32. `TINKFS_MAGIC`, version, superblock + file-table + contiguous data
  layout, `TINKFS_MAX_FILES 32`, `TINKFS_BLOCK_SIZE 512`, `TINKFS_DATA_BLOCKS`.
- `tinkfs_format`, `tinkfs_mount`, `tinkfs_sync`, `tinkfs_create`,
  `tinkfs_write`, `tinkfs_read`, `tinkfs_remove`, `tinkfs_list`,
  `tinkfs_exists`, `tinkfs_file_size`. Flat single-directory, contiguous
  block allocation. Persisted by `tinkfs_sync` to a FAT32-backed file
  (`/TINKFS.TFS` by default) while FAT32 ESP remains the boot/root fs.
- Kernel shell `tinkfs`/`tfs`: `format|mount|sync|list|write NAME TEXT|cat
  NAME|rm NAME`, auto-mounts `/TINKFS.TFS`.
- Own FS runs alongside FAT32; boot still reads `KERNEL.ELF` from FAT32 ESP.

## [0.18.0] - 2026-12-05

### Added

- Separate coreutils binaries in `/BIN`: `ls cat cp mv rm mkdir touch write
  append echo ps pid ppid kill clear`, in addition to multi-call `/BIN/CORE`
  (still supported via `argv[0]`/`core` dispatch). Same `coreutils.c`,
  copied to `::/BIN/<name>`.
- User shell resolves external commands to `/bin/<command>` (paths starting
  with `/` used as-is); `/bin/core` kept as fallback-compatible multi-call.
  Works for pipelines and `run PATH`.

### Changed

- `execute_command` no longer hardcodes `/bin/core`; `run_pipeline` execs
  `/bin/<argv[0]>`.

## [0.17.0] - 2026-12-05

### Added

- `SYS_POLL 26`, `SYS_SELECT 27`. `struct pollfd`, `POLLIN`, `POLLOUT`,
  `POLLERR`, `POLLHUP`, `POLLNVAL`, `struct tinker_timeval`,
  `struct tinker_fd_set`, `FD_SETSIZE`.
- `poll(fds, nfds, timeout_ms)` and `select(nfds, readfds, writefds,
  exceptfds, timeout)`: readiness on regular files, console, pipe-read
  (`POLLIN`, `POLLHUP` on closed write end) and pipe-write (`POLLOUT`,
  `POLLERR` no readers); `POLLNVAL`; nonblocking (`timeout 0`), infinite
  (`-1`/`NULL`), millisecond timeout via `timer_ticks`; ready processes
  `scheduler_yield` and rescan. `select` maps to `poll_fd`.
- `keyboard_pending()`, `serial_pending()`.
- libc `sys_poll`, `sys_select`.
- `/BIN/POLLTEST`: empty-pipe nonblocking, `POLLIN`, read after poll,
  `POLLHUP`, `select`.

## [0.16.0] - 2026-12-05

### Added

- Copy-on-write `fork`. `vmm_clone_user_pml4_cow` shares user pages read-only
  with a software `PTE_COW` bit in both parent and child instead of eagerly
  copying; `process->pages` for the child records shared frames.
- Physical-page reference counting in `pmm`: `pmm_ref_page`, `pmm_refcount`,
  `pmm_free_page` decrements shared refs and only frees at zero; allocated
  pages start at refcount 1. `process_replace_page` updates `process->pages`
  when COW splits a frame.
- `vmm_handle_cow_fault` on page-fault (vector 14, write bit): copies a shared
  frame when `pmm_refcount > 1`, remaps, otherwise just clears `PTE_COW`/sets
  `PTE_WRITE`, `invlpg`; `vmm_tlb_flush` full reload after cloning; parent
  shell pages marked read-only before child runs. `SYS_FORK` uses COW.
  `exec` still rebuilds a fresh address space; `fork`+`exec` no longer pays
  for a full page copy.
- `/BIN/COWTEST`: verifies child-private writes, parent isolation across
  4 KiB pages, `waitpid`, and that the parent can write afterwards.
- `exec`, pipes, signals and `waitpid` compose with COW.

## [0.15.0] - 2026-12-05

### Added

- Unix-like signals. Per-process handler table, pending/blocked masks,
  `SYS_KILL 22`, `SYS_SIGNAL 23`, `SYS_SIGRETURN 24`, `SYS_PAUSE 25`.
- Signal numbers `SIGHUP SIGINT SIGQUIT SIGKILL SIGTERM SIGCHLD SIGCONT
  SIGSTOP`, `NSIG 32`, `SIG_DFL`, `SIG_IGN`. `SIGKILL`/`SIGSTOP` cannot be
  caught or ignored. Default action terminates `SIGHUP/SIGINT/SIGQUIT/
  SIGKILL/SIGTERM`, ignores `SIGCHLD/SIGCONT/SIGSTOP`, other signals ignored;
  exit code is `128 + sig`. `fork` inherits handlers/mask, clears pending;
  `exec` preserves them.
- Safe user-handler delivery on the full interrupt frame: `struct sigframe`
  saved on the user stack, handler entered with `rdi = sig`, a kernel-mapped
  executable trampoline page at `SIGTRAMP_VA` calling `SYS_SIGRETURN`, and
  `syscall_switch_frame` iretq restoring the original frame. Delivery happens
  on scheduler return to user mode only. `SYS_KILL` with `sig == 0` checks
  existence. `scheduler_wake_signal()`.
- libc `sys_kill`, `sys_signal`, `sys_pause`, `sig_handler_t`.
- `/BIN/SIGTEST`: SIGINT handler + restore, SIGTERM default kill (143),
  SIGKILL (137).
- coreutils `kill PID [SIG]` (default SIGTERM).
- Kernel `pipe` retained; signals compose with `fork`/`exec`/`waitpid`/pipes.

## [0.14.0] - 2026-12-05

### Added

- `SYS_PIPE`: anonymous pipes with a 4 KiB ring buffer per pipe, blocking
  read/write, EOF when the write end is closed, EPIPE when no readers,
  reference counting, and `SYS_DUP2` for duplicating descriptors.
- Per-process file table now covers fd 0–2 with `PROCESS_FILE_CONSOLE`
  (stdin/stdout/stderr) and supports `PROCESS_FILE_REGULAR`,
  `PROCESS_FILE_PIPE_READ`, `PROCESS_FILE_PIPE_WRITE`. `PROCESS_MAX_FILES`
  is now 16. Pipes survive `fork`; `exec` keeps descriptors; process exit
  closes descriptors and drops pipe references. Blocked pipe readers/writers
  are woken by `scheduler_wake_pipe()`.
- `SYS_PIPE 20`, `SYS_DUP2 21` in the shared ABI; libc `sys_pipe`,
  `sys_dup2`. Regular-file `SYS_WRITE`/`SYS_READ` and console fds go through
  a unified descriptor dispatch.
- User shell `/BIN/SH`: pipelines `cmd1 ARGS | cmd2 ARGS | cmd3 ARGS` and
  redirection `cmd > file`, `cmd >> file`, `cmd < file`. Each stage is a
  separate `fork` + `exec`, connected with pipes and `dup2`, closed on the
  parent side, and reaped with `waitpid`. `run PATH` works inside pipelines.
- coreutils `cat` with no arguments reads stdin until EOF; `/BIN/PIPETEST`
  exercises a 20000-byte blocking pipe.
- Kernel `pipe.c` module.

### Changed

- `struct process_file` uses `kind` instead of `used`; `process_copy_files`
  duplicates console/regular/pipe descriptors with pipe reference counting
  and regular-file buffer copies.

## [0.13.0] - 2026-12-04

### Added

- `SYS_FORK`: clones the user PML4 and every user page, creates a child
  kernel stack, copies the open-file table and returns 0 in the child.
- `SYS_EXEC`: builds the new ELF in a staging address space, swaps the
  image on success, allocates a fresh kernel stack, switches CR3 and
  enters the new entry point. Failure leaves the old image intact.
- `SYS_WAITPID` with an exit status, `TINKER_WAIT_NOHANG`, `SYS_GETPPID`,
  `parent_pid` tracking and zombie processes. Exited children keep their
  pid and exit code until reaped; kernel-shell children are reaped
  automatically.
- `/BIN/FORKTEST`: demonstrates `fork`, `waitpid` and an exit status of 42.
- `ppid` coreutils command.

### Changed

- User shell now starts `/BIN/CORE` and external programs with
  `fork` + `exec` and waits with `waitpid`, instead of `spawn`.
- `runbg` prints the pid of the started process; background children are
  reaped before the next prompt.
- `SYS_EXIT` prints a non-zero status message only for direct kernel-shell
  children, so forked test processes stay quiet.
- `process_alloc()` recycles the oldest zombie when the process table is
  full; `process_release_image()` frees pages and PML4 in one place.

## [0.12.0] - 2026-12-04

### Added

- `argc`/`argv` for user-space programs. `elf_spawn()` builds the initial
  stack with argument strings, a pointer array and `argc`.
- `user/crt0.S`: `_start` reads `argc`/`argv`, calls `main()` and exits with
  its return code.
- `SYS_SPAWN(path, argv, wait)` accepts an argument vector; `run PATH ARGS`
  and `runbg PATH ARGS` pass arguments to the child.
- Multi-call coreutils binary `/BIN/CORE` with `ls`, `cat`, `cp`, `mv`,
  `rm`, `mkdir`, `touch`, `write`, `append`, `echo`, `ps`, `pid` and
  `clear`. It can also be called as `run /bin/core COMMAND ARGS`.
- User shell now runs coreutils as a child ELF through `spawn` and waits
  for it, instead of duplicating every command in the shell.

### Changed

- `/BIN/HELLO` and `/BIN/SH` now use `main(argc, argv)` via `crt0.S`.
- `SYS_EXIT` prints a message only for a non-zero exit code, so normal
  coreutils runs stay quiet.

## [0.11.0] - 2026-12-04

### Added

- Writable file descriptors in user space. `SYS_OPEN` honours
  `TINKER_OPEN_WRITE`, `TINKER_OPEN_CREATE`, `TINKER_OPEN_TRUNC` and
  `TINKER_OPEN_APPEND`; `SYS_WRITE` now writes to file descriptors as well
  as the console.
- `SYS_LSEEK` allows seeking past the end of writable files and zero-fills
  the gap on the next write.
- `process_close_files()` flushes dirty file buffers to FAT32 through VFS,
  so data survives `close`, `exit` and reboot.
- User-shell commands `write PATH TEXT`, `append PATH TEXT`, `cp SRC DST`
  and `mv SRC DST`.

### Changed

- Open-file entries track `path`, `writable`, `append` and `dirty` state.
- File data is kept in a per-process memory buffer while open; the write
  is committed on close or process exit.

## [0.10.0] - 2026-12-04

### Added

- Shared syscall ABI in `include/tinkeros/syscall.h`: write, read, open,
  close, lseek, getpid, yield, spawn, readdir, getproc, mkdir, create,
  remove and clear.
- Minimal user-space libc (`user/libc.c`): syscall wrappers, strings,
  console output, integer/hex printing and line input.
- User-space shell `/BIN/SH` with `help`, `echo`, `pid`, `ls`, `cat`,
  `mkdir`, `touch`, `rm`, `run`, `runbg`, `ps`, `clear` and `exit`.
- Per-process open-file table; file data is loaded through VFS and released
  when the process exits.
- Kernel shell command `user` (alias `sh`) that starts `/BIN/SH` in ring 3.

### Changed

- `syscall_entry.S` saves the user return state and argument registers on
  the per-process kernel stack, so preemption during a syscall is safe.
- `syscall_init()` runs once during boot instead of on every ELF launch.
- The stale `pkg` mock was removed; `tink` is the only package manager.
- `/BIN/HELLO` now uses the shared user-space libc.

## [0.9.0] - 2026-12-01

### Added

- Preemptive round-robin scheduler driven by the PIT tick and `int $0xff`.
- Process table with `PROCESS_READY`, `RUNNING`, `WAITING` and `EXITED`
  states, per-process kernel stacks and saved interrupt frames.
- Per-process CR3: ELF tasks now get their own user PML4; kernel half is
  shared, user mappings are created with `vmm_map_page_in()`.
- `runbg PATH` starts an ELF executable without waiting, `wait PID` blocks
  until a child exits, and `ps` lists process state and CR3.
- `vmm_destroy_user_pml4()` releases user page tables on process exit.

### Changed

- `SYS_EXIT` requests scheduler exit instead of halting the CPU, so control
  returns to the parent shell.
- Stack canaries use the global guard symbol, which remains valid after CR3
  switches.

## [0.8.0] - 2026-12-01

### Added

- ELF64 loader (`elf.c`): `run PATH` reads an executable from the
  filesystem, maps PT_LOAD segments with R/W/X and user permissions,
  zeroes BSS, allocates a user stack and enters ring 3.

### Changed

- Demo user program is now a real ELF binary shipped as `/BIN/hello`.

## [0.7.0] - 2026-12-01

### Added

- Package manager `tink` with `list`, `info`, `install`, `remove` and
  `installed`. Repository lives in `/REPO` on the ESP, manifests in
  `/var/tink`. Install copies package files and records a manifest.

### Changed

- Demo package `hello` is shipped in the image.

## [0.6.0] - 2026-12-01

### Added

- Package manager `tink`: `list`, `info`, `install`, `remove`, `installed`.
  Repository is `/REPO` on the ESP, manifests are stored in `/var/tink`.
  Install copies package files into the filesystem and records a manifest.

### Changed

- Demo package `hello` is now shipped in the image under `/REPO/hello`.

## [0.5.0] - 2026-12-01

### Added

- Ring 3 support: user code/data segments in the GDT, TSS with RSP0,
  user-mapped code and stack pages, SYSCALL/SYSRET and a dispatcher with
  `SYS_WRITE` and `SYS_EXIT`.
- Demonstration user program: prints `Hello user` through a syscall and
  exits cleanly via `sys_exit`.
- SMAP is disabled in `syscall_init` so the kernel can read user buffers.

### Changed

- Boot banner now runs the user-mode demonstration before the shell.

## [0.4.1] - 2026-12-01

### Added

- FAT32 write support: create/remove files and directories, overwrite and
  append, copy. Free-cluster allocation, cluster chaining, directory slot
  reuse and empty-directory checks.

### Changed

- FAT32 is now read/write on the ESP.

## [0.4.0] - 2026-12-01

### Added

- ATA PIO driver: IDENTIFY, read and write sectors by LBA28 on the primary
  master (`ata.c`), with `disks` and `readsect` shell commands.
- GPT parser (`gpt.c`) locating the ESP by its type GUID.
- FAT32 read-only filesystem (`fat32.c`) on the ESP: BPB, FAT chains,
  8.3 directory entries, `ls` and `cat`.
- VFS layer (`vfs.c`) with `vfs_init`, `vfs_list` and `vfs_cat`.
- QEMU default machine switched to `pc` (i440fx) so the legacy IDE
  controller is available; q35 needs AHCI (planned).

### Changed

- Boot banner reports the detected ATA drive.
- `make run`/`make run-headless` now use `-M pc`.

## [0.3.2] - 2026-12-01

### Added

- Guard pages around the kernel heap (pages immediately before and after
  the heap are left unmapped).
- `-fstack-protector-strong` for the kernel, with `__stack_chk_guard` and
  `__stack_chk_fail()` in `stack_protector.c`.

### Changed

- Roadmap: guard pages and stack canary marked complete for milestone 3.

## [0.3.1] - 2026-12-01

### Added

- `archive/pre-git/`: recovered 0.1.0/0.2.0 boot logs, the 0.2.0 framebuffer
  screenshot, the first UEFI hello application and its ESP image. The source
  trees for those milestones were never under git and are not preserved.
- Backup assets in every release: full source tarball, git bundle with all
  branches and tags, `BUILD-INFO.txt` and a combined `SHA256SUMS`.
- `make backup` and `scripts/package-release.sh` for building the complete
  backup set locally.
- Virtual memory manager: `vmm_map_page`, `vmm_unmap_page` and
  `vmm_map_range` walk and extend the loader's page tables through the HHDM,
  with `invlpg` and NX support.
- Kernel heap: 64 MiB mapped at `0xffffffff80400000`, `kmalloc`/`kfree`
  with a coalescing first-fit free list and 16-byte alignment.
- Shell commands `heap` and `heaptest`; `mem` now shows heap usage in pages.
- Boot banner prints the heap range.

## [0.3.0] - 2026-12-01

First public release: a self-contained UEFI-booted core kernel with an
interactive shell, interrupts and a physical page allocator.

### Added

- Own GDT, TSS and a dedicated kernel stack.
- IDT with 256 vectors and exception handlers that dump the vector, error
  code, `CR2`, RIP/CS/RFLAGS/RSP/SS and all general-purpose registers.
- PIC remap to `0x20`/`0x28`, PIT at 100 Hz, tick counter and uptime.
- PS/2 keyboard driver (scancode set 1) with Shift and Caps Lock, plus
  serial input on COM1; both feed the same shell.
- Physical page allocator (4 KiB bitmap) covering the first 4 GiB, with
  `mem` and `memtest` shell commands.
- Interactive kernel shell with `help`, `info`, `mem`, `memtest`, `logo`,
  `pkg`, `uptime`, `echo`, `clear`, `fault`, `reboot` and `halt`.
- Tinker ASCII logo from fastfetch embedded in the kernel.
- Deliberate `fault` command that triggers a real page fault to exercise the
  exception path end to end.
- `VERSION` file as the single source of truth for the kernel, loader and
  release artifacts.
- Release pipeline: `make dist`, `scripts/release.sh`, changelog notes and a
  GitHub Actions workflow that publishes tagged builds.

### Verified

- Self-written `BOOTX64.EFI` loads `KERNEL.ELF` from the FAT32 ESP, builds
  identity/HHDM/kernel page tables, calls `ExitBootServices` and jumps to the
  higher-half kernel at `0xffffffff80000000`.
- Boot in QEMU/OVMF with a 1280x800 GOP framebuffer: Tinker logo, memory map,
  device summary and `tinker@tinkeros:/#` prompt.
- Page fault dump reports vector 14, error code `0x2` and the correct `CR2`.
- Keyboard input through QMP `sendkey` and serial input through a Unix socket.
- `reboot` resets the machine through the 8042 controller; `halt` stops the CPU.
- Framebuffer text is not mirrored and every glyph of the logo decodes with
  zero unknown cells against `font8x8_basic`.

### Changed

- `pmm_total_pages()` now reports usable RAM instead of the full 4 GiB range,
  so `mem` no longer overstates memory usage.
- Memory-map totals are clamped to the highest usable RAM address, so MMIO
  regions no longer show up as tens of gigabytes of "reserved" memory.
- Version unified to 0.3.0 across the Makefile, loader and kernel.

### Fixed

- Framebuffer font rendering was horizontally mirrored; glyph columns are now
  read LSB-first.

## [0.2.0]

Internal milestone, not published as a release: the boot path became fully
self-contained. Limine was removed and replaced by `BOOTX64.EFI`, the kernel
moved to the higher half, and the first framebuffer console, `kprintf`,
GPT/ESP image builder and QEMU run targets appeared.

[Unreleased]: https://github.com/wayrongod/TinkerOS/compare/v0.23.0...HEAD
[0.23.0]: https://github.com/wayrongod/TinkerOS/compare/v0.22.0...v0.23.0
[0.22.0]: https://github.com/wayrongod/TinkerOS/compare/v0.21.0...v0.22.0
[0.21.0]: https://github.com/wayrongod/TinkerOS/compare/v0.20.0...v0.21.0
[0.20.0]: https://github.com/wayrongod/TinkerOS/compare/v0.19.0...v0.20.0
[0.19.0]: https://github.com/wayrongod/TinkerOS/compare/v0.18.0...v0.19.0
[0.18.0]: https://github.com/wayrongod/TinkerOS/compare/v0.17.0...v0.18.0
[0.17.0]: https://github.com/wayrongod/TinkerOS/compare/v0.16.0...v0.17.0
[0.16.0]: https://github.com/wayrongod/TinkerOS/compare/v0.15.0...v0.16.0
[0.15.0]: https://github.com/wayrongod/TinkerOS/compare/v0.14.0...v0.15.0
[0.14.0]: https://github.com/wayrongod/TinkerOS/compare/v0.13.0...v0.14.0
[0.13.0]: https://github.com/wayrongod/TinkerOS/compare/v0.12.0...v0.13.0
[0.12.0]: https://github.com/wayrongod/TinkerOS/compare/v0.11.0...v0.12.0
[0.11.0]: https://github.com/wayrongod/TinkerOS/compare/v0.10.0...v0.11.0
[0.10.0]: https://github.com/wayrongod/TinkerOS/compare/v0.9.0...v0.10.0
[0.9.0]: https://github.com/wayrongod/TinkerOS/compare/v0.8.0...v0.9.0
[0.8.0]: https://github.com/wayrongod/TinkerOS/compare/v0.7.0...v0.8.0
[0.7.0]: https://github.com/wayrongod/TinkerOS/compare/v0.6.0...v0.7.0
[0.6.0]: https://github.com/wayrongod/TinkerOS/compare/v0.5.0...v0.6.0
[0.5.0]: https://github.com/wayrongod/TinkerOS/compare/v0.4.1...v0.5.0
[0.4.1]: https://github.com/wayrongod/TinkerOS/compare/v0.4.0...v0.4.1
[0.4.0]: https://github.com/wayrongod/TinkerOS/compare/v0.3.2...v0.4.0
[0.3.2]: https://github.com/wayrongod/TinkerOS/compare/v0.3.1...v0.3.2
[0.3.1]: https://github.com/wayrongod/TinkerOS/compare/v0.3.0...v0.3.1
[0.3.0]: https://github.com/wayrongod/TinkerOS/releases/tag/v0.3.0
