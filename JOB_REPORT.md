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
