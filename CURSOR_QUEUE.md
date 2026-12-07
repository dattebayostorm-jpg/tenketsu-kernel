# Cursor job queue - Tenketsu kernel (written by Claude, 7 Dec 2026)

Run the jobs ONE AT A TIME, in this order (they touch the same files). All work on branch `unix`.
Rules for every job: don't switch branches; no libc (kmemcpy, scpy, scat, kstrlen, kstreq, kmalloc/kfree);
unity build (`src/kernel.c` -> `src/desktop.c` includes everything; process.c and gfx.c are last); declare before use;
-Wall clean; plain-English comments; no local gcc - CI compiles. After each job: commit with a clear message ending
`Co-Authored-By: Cursor <noreply@cursor.com>`, push, and check CI (`gh run list -b unix -L 1`, `gh run view <id> --log-failed`).
If the Build step fails, fix it before the next job. Append a short summary to the job's section below.

How to start one (PowerShell, in this folder):
```
powershell -ExecutionPolicy Bypass -File "$env:LOCALAPPDATA\cursor-agent\agent.ps1" -p --trust --force --workspace . --model grok-4.7-high "Do job N in CURSOR_QUEUE.md"
```

---

## Job 1 - FAT32 write (USB sticks writable)
Full brief: CURSOR_FAT32W.md (running now).

## Job 2 - Ctrl+C in the BusyBox shell
CI (tools/bbtest.py) shows 13/14: after `sleep 30` + Ctrl+C, `echo BB-INT-OK` never prints. Signal delivery is in
src/process.c (sig_send, sig_sched, sig_deliver, sig_on_return, l_sigreturn, tty_key). The serial log now has
"signal: handler for signal N in pid P" and "signal: NAME stopped, pid P by signal N" lines (read the CI log of the
"Unix processes test" step). Find out whether ash (the shell) died or hangs, and fix it. Likely suspects: ash
longjmps out of its SIGINT handler (so the mask set in sig_deliver stays - fine), wait4 returning before the signal is
handled, or SIGINT reaching ash while it is not interactive. Keep all 13 passing tests passing.

## Job 3 - Sockets for programs (TCP, UDP, DNS)
Linux programs need socketcall (102) and the direct calls (359 socket, 362 connect, 361 bind, 363 listen, 364 accept4,
369/370 sendto/recvfrom, 373 shutdown, 365 getsockopt, 366 setsockopt, 367 getsockname, 368 getpeername).
Tenketsu's own TCP/IP stack is in src/net.c (look at tcp_get, dns_resolve, net_init, the UDP send used by DHCP/DNS).
Add LFd kind 6 = socket in linuxfs.c (read/write/close work on it). Start with: AF_INET SOCK_STREAM client
(connect + send + recv + close, blocking with LBLOCK like pipes in process.c), and SOCK_DGRAM UDP sendto/recvfrom
(enough for DNS from glibc). The network stack must only be driven where it is safe: if it is only polled from the
desktop loop, do the work in a desktop tick (see how gfx.c sdk_desktop_tick runs web_get for http_get) and let the
program wait with LBLOCK. Test: add a CI step that builds a tiny glibc client (gcc -m32 -static) that connects to
example.com:80, sends GET, prints the status line; run it in progtest.py; also `/usb/busybox wget -O - http://example.com`
in bbtest.py.

## Job 4 - Copy-on-write fork
proc_fork in src/process.c copies every page (vm_copy_from). Make it copy-on-write: share frames read-only between
parent and child with a per-frame reference count (page frame allocator in src/mm.c, page tables in src/vm.c), copy
on the write fault (int 14 with error code bit 1 in isr_handler -> vm_fault), free a frame only when its count drops
to 0 (vm_free). Page-table frames are NOT shared. Keep BusyBox test 13+/14 and the SDK selftest passing; print in
`procs` / `tasks` how many pages were shared.

## Job 5 - User accounts + file permissions
Today there is one password login (src/desktop.c acct_*). Add: several users (name, salted SHA-256 password hash -
see crypto.c - home folder /home/<name>), an admin flag, `users`, `adduser`, `passwd`, `su` terminal commands; file
owner + mode bits in TKFS2 inodes (src/vfs.c; keep old disks readable: missing owner = admin, mode 0644/0755);
checks in linuxfs.c open/unlink/mkdir/rename (EACCES = -13); getuid/geteuid return the logged-in user's id
(today fixed 1000). Settings app: add/remove users. Never store plain passwords.

Done on `job5-users`: up to 16 users in `.users` (name, id, admin flag, salt, SHA-256 hash — never the password).
The first account stays id 1000 and admin, so getuid/geteuid stay 1000 until `su`. Each user gets `/home/<name>`.
Inode uid/mode live in the old pad bytes (0 means admin, 0644/0755). open/unlink/mkdir/rename return -13 when
the login may not do it. Settings has a Users page to add and remove people. `adduser [-a] NAME [PASSWORD]`,
`passwd`, `su NAME [PASSWORD]`, `users`. CI run 47834555836: build green, SDK selftest 24/24, BusyBox 13/14
(Ctrl+C was already the missing one).

## Job 6 - Installer to disk (safe)
A terminal command `install-tenketsu` + an Installer app: copies Tenketsu Boot (BOOTX64.EFI) and the kernel to a
disk's EFI partition. SAFETY FIRST: only to a disk that disk_blank() says is EMPTY (no partition table, no data), or
to an EFI partition the user names, after typing the disk's size to confirm; never touch a disk with Windows on it
without a second confirmation. Write a GPT with one EFI System Partition (FAT32) + a TKFS2 data partition. Test in CI
with a blank qemu disk: install, then boot that disk alone under OVMF (see tools/uefitest.py) and check the serial log.
