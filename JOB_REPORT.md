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
