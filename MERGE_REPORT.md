# Merge into `unix`

Six feature branches merged with `git merge --no-ff`, in this order: `job2-ctrlc`, `job5-users`, `job4-cow`, `job7-dynlink`, `job3-sockets`, `job6-installer`. Conflicts kept both sides. File-descriptor kinds stayed unique: 1 terminal, 2 TKFS2, 3 FAT `/usb`, 4 `/dev/null`, 5 pipe, 6 socket, 7 virtual `/etc` file. Copy-on-write fork still takes a reference on pipe and socket descriptors.

## CI

- Branch: `unix`
- Commit: `92358bc` (merge of `job6-installer`)
- Run: **47862878796** — https://github.com/dattebayostorm-jpg/tenketsu-kernel/actions/runs/47862878796
- Conclusion: **success** (25m41s). One run, no fix-up round.

## Test results

| Check | Result |
| --- | --- |
| Build | passed (kernel linked; existing unused-symbol warnings only) |
| BusyBox Unix processes + wget | **15/15** passed (the original 14, including Ctrl+C / `BB-INT-OK`, plus wget). Page body contains "Example Domain". |
| SDK selftest | **24/24** (`SDK SELFTEST PASSED 24/24`) |
| USB write | **9/9** (`USB WRITE TEST PASSED 9/9`). `mtype` of `renamed.txt` printed `hello usb!`. |
| fsck.fat | `fsck.fat 4.2`: `Free cluster summary uninitialized (should be 125036)`, then `22 files, 3986/129022 clusters`. No filesystem errors. Same FSInfo notice as the previous green `unix` run **47843003422**. |
| Dynamic link | **4/4** (`PASS copy libs`, `PASS dynhello`, `PASS dynmath`, `PASS dynthread`). Interpreter base `402653184` (`0x18000000`). |
| Sockets client | passed. `SOCK DNS server 10.0.2.3`, `SOCK DNS 104.20.23.154`, `SOCK HTTP HTTP/1.1 200 OK`. |
| Installer / OVMF boot | `INSTALLER OK: True`. GPT ESP LBA 2048, data LBA 75776. `Booted from the installed disk: True`. Serial: `disk: TKFS2 partition`, `tkboot: jumping to the kernel`. |
| glibc | **22/22** (`GLIBC TEST PASSED 22/22`) |

Also in that run: SDK procs, uidemo, imageview, sysmon, and fetch all true. Copy-on-write counters after BusyBox: 17780 pages shared, 236 copied, 0 still shared at the end. Unknown syscalls list empty for BusyBox and for the dynamic programs.

## Not covered by this run

These were already unfinished on the feature branches. This run did not add a failure for them.

- `mprotect` does not change page permissions. `munmap` drops the page-table entries and frees the frames when the process exits.
- No vDSO. Directory-fd relative `openat` and symlinks are not implemented.
- TCP retransmits the SYN only, not a lost data segment. `SO_SNDTIMEO` is accepted and does not time out a send.
- No CI user other than the admin, so an EACCES denial is not exercised. There is no per-user group id. The terminal shows a password as it is typed.
- `fsck.fat` still prints that the free-cluster summary in the FAT32 info sector was left uninitialized. It did that on `unix` before this merge, and it does not report a broken directory or a bad chain.
