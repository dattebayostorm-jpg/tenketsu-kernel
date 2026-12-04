# Tenketsu Kernel - Roadmap

**Goal for v1.0:** boots from a USB stick on a real laptop with our own drivers, runs our apps plus simple
Linux and Windows programs safely - every line written by us.

**Long-term goal:** match Windows 11 feature by feature, and beat it where a small, focused OS can win.

Status key: [x] done and tested in CI - [~] started - [ ] not started

## Done so far
- [x] Boots on BIOS and UEFI (GRUB), 32-bit x86, interrupts, timer
- [x] Framebuffer graphics, PS/2 keyboard + mouse, window manager, ~95 apps
- [x] Network stack (RTL8139, DHCP, DNS, TCP, HTTP) + our own crypto and TLS 1.3 client
- [x] Disk file system (files survive reboot)
- [x] User mode; real Linux programs (basic system calls)
- [x] Windows console .exe programs (PE loader + our own kernel32/msvcrt subset)
- [x] tsh shell, TenketsuJS engine
- [x] Crashing or runaway programs are stopped without taking down the OS

## Milestone 1 - Solid core
- [ ] Switch to 64-bit (x86-64)
- [ ] Paging: each program gets its own protected memory
- [ ] Real memory manager (free memory, not just allocate)
- [ ] Multitasking: processes and threads, desktop stays live while programs run
- [ ] File system layer: folders, big files, FAT32 (USB sticks)

## Milestone 2 - Boots on a real laptop (Alienware first)
- [ ] UEFI native-resolution screen
- [ ] ACPI: power off, battery %, lid, sleep
- [ ] USB 3 (xHCI) -> USB keyboard, mouse, storage
- [ ] NVMe SSD (read-only first)
- [ ] Intel audio: speakers + microphone
- [ ] I2C touchpad
- [ ] Wired Ethernet (common Intel / Realtek chips)
- [ ] Safety guard: never write to a disk Tenketsu did not create

## Milestone 3 - Runs real software
- [ ] Many more Linux system calls -> BusyBox and static Linux programs
- [~] Windows: console programs done; next GUI windows (user32/gdi32), then SDL2 for 2D games
- [ ] Tenketsu SDK (our own C library + headers) so anyone can write apps
- [ ] Package format + App Store installs that survive restart

## Milestone 4 - Safe enough to trust
- [ ] HTTPS certificate checking
- [ ] User accounts, file permissions, app sandboxing
- [ ] Installer to a real disk (with clear warnings)
- [ ] Hindi and Telugu text

## Milestone 5 - Match Windows 11, then beat it
Honest rule: we only tick a feature when it works as well as Windows 11 on the same machine.
"Beat" means measurably better (a number or a clear test), not just "we have it too".

| Area | Windows 11 has | Tenketsu: match first | Where we can beat it |
|---|---|---|---|
| Boot | ~10-20 s to desktop | fast boot from USB/SSD | boot in under 3 s |
| Size | ~25+ GB install | small install | whole OS under 100 MB |
| Privacy | telemetry, ads, Microsoft account push | local accounts | zero telemetry, zero ads, offline by default |
| Desktop | Start, taskbar, snap layouts, widgets, virtual desktops | all of these | faster, no lag, themes from your own art |
| Files | Explorer, tabs, search, OneDrive | Files with tabs + search | instant local search |
| Settings | Settings + Control Panel | one Settings app | every setting in one place |
| Apps | Store, Office, Edge, Photos, Media, Clock... | our own versions | lighter and ad-free |
| Shell | PowerShell, Terminal, WSL | tsh + Linux programs | one shell that runs Linux + Windows tools |
| Security | Defender, firewall, BitLocker, Hello | firewall, encryption, PIN | open, auditable security |
| Accessibility | Narrator, magnifier, captions, on-screen keyboard | all of these | Indian-language voices |
| Languages | Indian languages via packs | Hindi + Telugu built in | every Indian language from day one |
| AI | Copilot (cloud) | built-in assistant | runs on-device, works offline |
| Hardware | drivers for almost everything | the common laptop parts | - (Windows will win here for a long time) |
| Games | DirectX, Game Pass, every game | simple 2D games via SDL | - (needs GPU vendors' drivers) |
| Compatibility | every Windows app | simple Windows + Linux apps | runs both kinds side by side |

Things Windows 11 will keep winning for years: hardware drivers (especially NVIDIA GPUs), Wi-Fi,
DirectX games, and running every Windows app. For those, the Debian-based Tenketsu OS is the answer today.

## Who does what
- Claude: kernel, drivers, core systems (everything in Milestones 1-4)
- Cursor: apps, UI, art, App Store front end
