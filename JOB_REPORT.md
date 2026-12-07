# Job 5 — user accounts and file permissions

## What was built

Several people can sign in. Each account has a name, a numeric id, an admin flag, a home folder `/home/<name>`, and a password stored only as a random salt plus a SHA-256 hash (the salt is mixed in, then the hash is stirred 2000 more times). The text of the password is never written to disk. Records live in `.users`. An older disk that only has the single `.account` line is read once and becomes the first admin.

The first account is still **Tenketsu**, id **1000**, admin. `getuid` and `geteuid` return that id until someone switches with `su`. `getgid` / `getegid` stay 1000.

Terminal commands: `users`, `adduser [-a] NAME [PASSWORD]`, `passwd` (and `passwd USER NEW` for an admin), `su NAME [PASSWORD]`. An admin can switch without the other person's password. Settings has a Users page (add, remove, promote). You cannot remove yourself or the last admin. Removing a user keeps their home folder.

TKFS2 inodes are still 128 bytes. Owner and mode sit in bytes that used to be padding. A zero owner means the admin. A zero mode means 0644 for a file and 0755 for a folder, so an old disk still opens. New files are owned by whoever is signed in. `open`, `unlink` / `rmdir`, `mkdir`, and `rename` return **-13 (EACCES)** when that login may not do it. An admin is allowed through. `.users` and `.account` are mode 0600.

## CI

- Branch: `job5-users`
- Commit: `0c632cd`
- Run: **47834555836** — [Build Tenketsu OS](https://github.com/dattebayostorm-jpg/tenketsu-kernel/actions/runs/47834555836)
- Conclusion: **success**. `gh run view 47834555836 --log-failed` was empty.

Build compiled. No new warnings in `desktop.c`, `vfs.c`, or `linuxfs.c`. Serial log on boot: `users: signed in as Tenketsu (admin)`, `users: id 1000`, `users: accounts 1`.

## Test results

| Check | Result |
| --- | --- |
| Build | passed |
| BusyBox Unix processes | **13/14** passed |
| SDK selftest | **24/24** passed (`SDK SELFTEST PASSED 24/24`) |
| Crypto self-test | ALL PASS (mask 31) |
| Memory manager self-test | PASS |

BusyBox failures: only **Ctrl+C** (`sleep 30` then Ctrl+C, `BB-INT-OK` never printed). That was already 13/14 on this branch before this job (see job 2 in `CURSOR_QUEUE.md`). File redirect, which writes `/home/bb.txt`, passed. SDK file create / read / rename / delete under `/home` passed.

## Not finished

- No separate CI program that creates a second user and checks that a non-admin gets EACCES. The permission checks are in the kernel; the existing tests run as the admin (id 1000), so they do not exercise a denial.
- There is no group id per user. A file is either yours or "everyone else".
- The terminal shows a password as you type it. It is hashed before it is saved, and the hash file is mode 0600, but the command line itself is not hidden.
- Ctrl+C in the BusyBox shell is still the one failing Unix test. That belongs to job 2, not this change.

# Job 7 — dynamic linking

## What was built

`lin_build` in `src/linux.c` now runs dynamically linked i386 ELF programs, not only static ones.

- If the program has `PT_INTERP` (the tests use `/lib/ld-linux.so.2`), that interpreter is loaded from Tenketsu's disk, or from `/usb` when the same path is missing on the disk. It is mapped at `0x18000000`, below the lazy mmap window (`0x20000000`–`0x3E000000`). The CPU starts at the interpreter's entry.
- The auxiliary vector describes the program: `AT_PHDR`, `AT_PHENT`, `AT_PHNUM`, and `AT_ENTRY` are the program's, with the load bias added. `AT_BASE` (7) is the interpreter's base (`0` when there is no interpreter).
- An `ET_DYN` program whose link address sits below the user window is placed at `0x08048000`, rounded up to its `PT_LOAD` alignment. `ET_EXEC` and an `ET_DYN` that is already inside the window keep bias 0, so static BusyBox is unchanged.
- For a dynamic exec only, the kernel adds `LD_LIBRARY_PATH=/lib:/lib/i386-linux-gnu:/usr/lib:/usr/lib/i386-linux-gnu` when the caller did not already pass one. Static programs do not get that variable.
- `l_mmap` already copied a file into a private mapping. `MAP_FIXED` now replaces an earlier reservation, including a file map at a byte offset. `munmap` drops the page-table entries for the range. `mprotect` stays a no-op (pages remain writable).
- `pread64` reads at the low 32 bits of the offset (`esi`) and returns `EOVERFLOW` if the high half (`edi`) is not zero. `openat` keeps `O_CLOEXEC`, and exec closes those fds. `fstat64` already filled the i386 `stat64` layout. `readlink` of `/proc/self/exe` was already implemented.
- `vfs_std_dirs` creates `/lib`, `/usr`, and `/usr/lib` on a new disk and on an existing disk at mount time.
- `vm_unmap` clears leaf page-table entries inside the program window. The frames stay on the process list and are freed when the process exits.

CI builds three dynamic programs (`tools/linux/dynhello.c`, `dynmath.c`, `dynthread.c`) with `gcc -m32` and no `-static`. `tools/dyntest.py` copies the libraries `ldd` names onto a FAT disk, BusyBox copies them onto Tenketsu's disk at the same paths, then runs the three programs.

## CI

Green run: **47847523160**, attempt 2, kernel job **146734958361** (25m10s).
https://github.com/dattebayostorm-jpg/tenketsu-kernel/actions/runs/47847523160
Commit on `job7-dynlink`: `2d4b446`.

Earlier attempts on this branch:

1. Run **47840827671** (commit `2d05dc6`) compiled and the dynamic test printed `DYNAMIC LINK TEST: 4/4 passed`, then the job was cancelled at the 25-minute workflow limit during "Program files from a USB disk". The limit is now 40 minutes. The dynamic test was not removed and does not use `|| true`.
2. Run **47847523160** attempt 1 died in the Tools step: `apt-get install` hit its existing `timeout 600` (exit 124) while the package mirror was slow. Same commit was rerun; attempt 2 installed the tools and finished green.

## Test results (run 47847523160, attempt 2)

Dynamic linking step, required (a failure fails the job):

- `PASS copy libs`
- `PASS dynhello` — serial `DYN-HELLO-OK`
- `PASS dynmath` — serial `DYN-MATH-OK`
- `PASS dynthread` — serial `DYN-THREAD-OK`
- `DYNAMIC LINK TEST: 4/4 passed`
- Serial, three times: `linux: interpreter /lib/ld-linux.so.2 base 402653184` (`0x18000000`)

On this runner, `ldd` listed `libc.so.6` and `/lib/ld-linux.so.2` for all three programs. Current glibc provides libm and libpthread from `libc.so.6`, so those two libraries were not separate files. `sqrt` and `pthread_create` still ran, which is what the two markers check.

The rest of the workflow completed, including Build, BusyBox, the desktop video, USB, NVMe, Ethernet, audio, SATA, the microphone, program files, and Tenketsu Boot. Publish was skipped by the workflow (it only publishes from the main branch).

Unix processes: `BUSYBOX UNIX TEST: 13/14 passed`, `FAIL Ctrl+C`. That step already ignores its exit code. It is the Job 2 failure and was already failing before this work. The env check in that suite still passed, so static BusyBox did not pick up `LD_LIBRARY_PATH`.

Build succeeded. The new `/*` inside the `lin_build` comment was removed; this run does not show `-Wcomment`. The unused-variable warnings (`lin_brk`, `lin_brk0`, and others outside this job) were already in the tree.

## Unfinished

- `mprotect` does not change page permissions. Mappings stay writable.
- `munmap` forgets the addresses but does not return the frames until the process exits. A later touch inside the lazy mmap window can fault in a fresh zero page.
- `openat` handles an absolute path and `AT_FDCWD`. A path relative to some other directory fd is not implemented. glibc 2.39/2.41 `ld.so` opens libraries by full path, which is what the test uses.
- The loader does not follow symlinks. The test copies the real library bytes onto the `PT_INTERP` path.
- There is no vDSO and no `AT_SYSINFO`. glibc falls back to `int 0x80`.
- `pread64` rejects an offset at or above 4GB.
- The kernel injects `LD_LIBRARY_PATH` for dynamic programs. ld.so's own built-in directories are also created (`/lib`, `/usr/lib`).
- Job 2 Ctrl+C is still 13/14. Job 8 (tpkg) was not part of this job.

# Job 3 - Sockets for programs

Branch `job3-sockets`. Linux programs can open IPv4 TCP and UDP sockets. The desktop polls the network card while a program waits, the same way pipes already sleep and retry.

## What was built

- Socket table beside the kernel's own single TCP connection (ports 20000-39000, so they do not collide with the browser or with DNS on port 53000).
- File kind 6: read, write, and close on a socket. Blocking calls sleep one tick and run again (`LBLOCK`).
- `socketcall` (102) and the direct i386 calls: socket 359, bind 361, connect 362, listen 363, accept4 364, getsockopt 365, setsockopt 366, getsockname 367, getpeername 368, sendto 369, sendmsg 370, recvfrom 371, recvmsg 372, shutdown 373. Also poll (168), ppoll (309), and select (142).
- TCP client (connect, send, recv, close) and UDP `sendto` / `recvfrom`. Listen and accept are there too. IPv6 and `socketpair` return an error.
- Virtual `/etc/hosts` (with `example.com` filled in by the kernel resolver), `resolv.conf`, `nsswitch.conf`, `services`, `host.conf`, and `protocols`, so BusyBox wget can resolve a name.
- CI: `tools/progs/sockhttp.c` (static glibc, its own UDP DNS query, then a TCP GET) in the program-files step, and `/usb/busybox wget -O - http://example.com` in the BusyBox step. Both QEMU runs use `-nic user,model=rtl8139`.

## CI

Green run: **47846235912** (commit `00adb8d`, "Include fcntl.h so the glibc socket client compiles on CI").
https://github.com/dattebayostorm-jpg/tenketsu-kernel/actions/runs/47846235912

The first push, run **47835961127** (commit `0b879ea`), built the kernel and passed wget, but `sockhttp.c` did not compile (`open` had no declaration). That is fixed. No third code round.

Build step: success. The socket files added no new warnings. Older unused-function warnings in other files are unchanged.

## Test results

Program files (glibc, SDK, Windows exe):

- glibc C program: **22/22**
- SDK selftest: **24/24**
- SDK procs, uidemo, imageview, sysmon, fetch: all true
- glibc sockets: **true**
  - `SOCK DNS server 10.0.2.3`
  - `SOCK DNS 104.20.23.154`
  - `SOCK HTTP HTTP/1.1 200 OK`
- Windows `bench.exe`: ran

BusyBox unix test: **14/15**

- Passed: echo, pipe, ls + grep, for loop, exit code, file redirect, execve, env, big pipe, SIGPIPE, background + wait, keyboard -> cat, Ctrl+D ends cat, **wget** (page body contains "Example Domain")
- Failed: **Ctrl+C** (still the Job 2 failure; it was already 13/14 before sockets). The other 13 original tests still pass. Unknown syscalls list was empty.

## Not finished

- Ctrl+C in the BusyBox shell is still open. It belongs to Job 2. This job did not change signal delivery, and the same test failed on the base commit.
- TCP only retransmits the SYN, not a lost data segment. QEMU's user-mode network delivered the GET and the status line, so the CI client passed without data retransmit.
- Listen/accept is implemented and not covered by these tests.
- `SO_SNDTIMEO` is stored as accepted and does not time out a send. `SO_RCVTIMEO` does.
