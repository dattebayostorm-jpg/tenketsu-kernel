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

## The real gap: architecture (read this first)
Today Tenketsu is ONE program: kernel + desktop + ~95 apps compiled into a single binary, all running with full
kernel power. That is why it feels like a demo even with many features:
- one bug in any app can freeze or crash the whole system
- apps cannot be installed, updated or removed - they are baked into the kernel
- nobody else can write apps for it (no SDK, no stable interface)
- everything runs one at a time (no multitasking), nothing is isolated (no memory protection)

A real OS is layers, each one replaceable, with hard walls between them:

    apps            separate program files on disk - installed, updated, removed on their own
    libraries       C library, GUI toolkit, Tenketsu SDK, Win32 + Linux compatibility
    services        window server (compositor), audio server, network manager, login, updater, indexer
    system calls    the stable contract between programs and the kernel (never breaks old apps)
    kernel          memory + processes + scheduler + drivers + file systems + network stack
    hardware

So the core of the plan is to turn Tenketsu from one program into that stack, in this order:
1. 64-bit kernel (in progress)
2. Paging + processes: every program in its own protected memory, a crash kills only that program
3. A stable system call interface for Tenketsu's own programs (files, windows, input, sound, network, time)
4. A window server: apps draw into their own buffers, the server composites them; the desktop shell becomes a program
5. Move apps out of the kernel one by one into separate program files on the disk (Cursor's apps become real apps)
6. SDK: C library + GUI toolkit + headers + docs, so anyone can build Tenketsu apps
7. Then everything else in the inventory sits on top of this, the same way it does on Windows, Linux and macOS

What makes an OS trustworthy is mostly invisible: stable interfaces that never break apps, isolation, data that is
never lost (journaling, crash-safe saves), updates that can be rolled back, and a testing machine that runs every
build on every change (our CI already does this - keep growing it).

## Milestone 1 - Solid core  (DONE 6 Dec 2026)
- [x] Switch to 64-bit (x86-64) - long mode, 32-bit Linux + Windows programs in compatibility mode
- [x] Paging: each program gets its own protected memory (kernel-only pages, demand-paged heap/stack, pages freed on exit, poke test)
- [x] Real memory manager: kernel heap with free + physical page frame allocator (self-test at boot)
- [x] Multitasking: programs are pre-empted tasks (own kernel stack + address space), desktop stays live, sleep without CPU, background (&), tasks/kill/Ctrl+C; threads inside one program (clone, futex, TLS, own FPU/SSE state per task; CI: 4 threads, exact count)
- [x] File system: TKFS2 on disk - folders, files up to 4 GB, inode table, block bitmap, cache; /home mirrors the apps; cd/pwd/mkdir/tree/cp/mv/df; FAT32 reader at /usb (long names, folders, copy into TKFS2), read-only

## Milestone 2 - Boots on a real laptop (Alienware first)
- [x] Tenketsu Boot: our own UEFI bootloader (no GRUB): GOP screen, loads the kernel ELF, memory map, 64-bit hand-off - tested through OVMF firmware
- [x] Native resolution: Tenketsu Boot picks the screen's own shape up to 1920x1200 (tested 1920x1200 on OVMF); kernel heap 128 MB
- [x] Firmware memory map: the heap and page allocator use only RAM the firmware marks free (GRUB + Tenketsu Boot); kernel moved to 32 MB, clear of UEFI-reserved low memory (found by CI under OVMF); `memmap` command
- [~] ACPI: tables (RSDT/XSDT, FADT, MADT CPU count), real power off (_S5), reset register - done; battery %, lid, sleep need an AML interpreter (next)
- [x] USB 3 (xHCI) -> USB keyboard, mouse, storage (own driver: rings, enumeration, HID boot, bulk-only SCSI; FAT32 on pen drives)
- [x] NVMe SSD, read-only: admin + I/O queues, Identify, Read, GPT/MBR partitions (tested: Windows-style GPT SSD left byte-for-byte unchanged)
- [~] Intel HD Audio: speakers done (CORB/RIRB, codec path to speaker/headphones/line out, 48 kHz DMA stream; all app beeps use it; CI measures 440/880 Hz in the recording); microphone recording + playback (input stream DMA, CI: 2 s captured)
- [x] SATA SSDs/HDDs (AHCI), read-only: IDENTIFY, READ DMA EXT, GPT/MBR partitions (CI: disk left unchanged)
- [~] All CPU cores: every core is woken (ACPI MADT, INIT/SIPI, 16->64-bit start-up code; CI: 4 of 4 online); programs on many cores next
- [x] USB stick package (tenketsu-usb.zip) + REAL-LAPTOP.md safety guide for the first real boot
- [x] Boot log on the stick: tenketsu/bootlog.txt (all kernel messages + every PCI device with its driver status), saved at boot, sign-in, `savelog` and on a crash; `hwinfo` command; only writes to our own boot stick (CI-tested, incl. a foreign stick left untouched)
- [ ] I2C touchpad
- [~] Wired Ethernet: Intel e1000/e1000e done (DHCP + DNS tested); Realtek RTL8111/8125 (common in laptops) next
- [x] Safety guard: never format a disk that has partitions or data (tested with a disk that has an MBR)

## Milestone 3 - Runs real software
- [x] Run program files from the disk or a USB stick (`/usb/app args`, `./app`, `exec`): Linux ELF and Windows .exe
- [x] Linux: ~100 system calls; normal glibc C programs built with `gcc -m32 -static` work (printf with floats, malloc/mmap, files, folders, opendir, time, pthreads + TLS; CI: 22/22 checks). fork/exec/wait, pipes, signals, process groups and keyboard input for programs (terminal line discipline: echo, backspace, Enter, Ctrl+C, Ctrl+D, raw mode) all work; BusyBox shell runs - 13 of 14 CI checks pass. Next: sockets for programs.
- [~] Windows: console programs done; next GUI windows (user32/gdi32), then SDL2 for 2D games
- [x] Tenketsu SDK 1.0: `sdk/` with tenketsu.h (printf/malloc/maths, files, processes, threads, windows/graphics, images, UI toolkit, sound, internet, notifications, system info), examples, Makefile, README; tenketsu-sdk.zip in the release (CI runs the examples from a USB disk).
- [ ] Package format + App Store installs that survive restart

## In progress (7 Dec 2026)
- [x] FAT32 write (create, write, rename, delete on USB sticks)
- [~] Sockets for programs (TCP/UDP; today only `tk_http_get` / HTTP client)
- [~] Copy-on-write fork (fork copies every page today)
- [~] User accounts + permissions (passwords and names exist; multiple users, file permissions, sandboxing next)
- [~] Installer to disk (with clear warnings; never formats a disk that has partitions or data)
- [~] Ctrl+C in BusyBox (SIGINT reaches programs; job control / Ctrl+Z not yet)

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

## Everything a full OS has - the complete inventory (Claude owns this list)
Not waiting to be told: this is every part a real desktop OS needs. [x] done, [~] partial, [ ] to build.

**Kernel core:** [x] 64-bit boot · [x] paging + per-process memory · [x] physical memory manager · [x] kernel heap with free ·
[ ] processes + threads + scheduler · [ ] mutexes, semaphores, wait queues · [ ] timers (APIC/HPET), high-res clock ·
[ ] SMP (all CPU cores) · [~] system call layer · [ ] signals / process kill · [ ] pipes + shared memory between programs ·
[~] crash handling (user programs: done) · [ ] kernel logs (dmesg) · [ ] power management (sleep, hibernate, CPU frequency)

**Storage:** [x] own disk format (TKFS2) · [~] file system with folders + timestamps (permissions: not yet) · [~] FAT32 (read) · [ ] exFAT ·
[ ] NTFS read · [ ] ext4 read · [ ] disk partitions (GPT/MBR) · [ ] disk cache · [ ] journaling (no corruption on power loss) ·
[ ] file encryption · [ ] trash/recovery ([~] Recycle Bin) · [ ] file search index

**Drivers:** [x] PS/2 keyboard + mouse · [x] framebuffer · [~] ATA disk · [x] RTL8139 network · [ ] UEFI GOP screen ·
[ ] ACPI (power, battery, lid, buttons) · [ ] PCIe · [x] USB xHCI + HID + mass storage ([ ] hubs) · [ ] NVMe · [ ] AHCI SATA ·
[ ] Intel HD Audio (speakers, mic, headphones) · [ ] I2C touchpad · [ ] Intel/Realtek Ethernet · [ ] Wi-Fi (long term) ·
[ ] Bluetooth (long term) · [ ] webcam (USB video) · [ ] brightness, keyboard backlight · [ ] printers (IPP over network) ·
[ ] multiple monitors · [ ] GPU acceleration (Intel first; NVIDIA not realistic)

**Networking:** [x] IPv4, DHCP, DNS, TCP, UDP, HTTP · [x] TLS 1.3 · [ ] certificate verification · [ ] IPv6 · [ ] HTTP/2 ·
[ ] Wi-Fi security (WPA2/WPA3) · [ ] VPN · [~] firewall · [ ] network file sharing · [ ] proxy settings

**Security:** [x] password login (salted hash) · [ ] multiple users + permissions · [ ] admin prompts (like UAC) ·
[ ] app sandboxing + permissions (camera, mic, files) · [ ] secure boot signing · [ ] disk encryption · [ ] updates signed + verified ·
[ ] audit log · [ ] antivirus-style scanner

**Desktop + UI:** [x] window manager, dock, launcher, lock screen, notifications, quick settings, wallpapers, themes ·
[x] shortcuts, emoji, clipboard history, snipping · [ ] virtual desktops · [ ] snap layouts · [ ] window animations at 60 fps ·
[ ] fonts: any TrueType font, Hindi/Telugu/all Indian scripts · [ ] high-DPI scaling · [ ] accessibility: screen reader, captions,
high contrast, voice typing · [ ] drag and drop between apps · [ ] widgets

**Programs + compatibility:** [~] Linux programs · [~] Windows .exe (console done) · [ ] Windows GUI apps (user32/gdi32) ·
[ ] SDL2 games · [x] JavaScript engine · [ ] Python runtime · [ ] own C library + SDK · [ ] dynamic libraries (.so/.dll loading) ·
[ ] package manager + App Store installs · [ ] auto-updates

**Apps (Cursor):** [x] ~95 apps · [ ] real web browser engine (CSS layout, more JS) · [ ] media player (MP3/MP4 decoding) ·
[ ] PDF viewer · [ ] image formats (PNG/JPEG decode) · [ ] office files (DOCX/XLSX open) · [ ] email client · [ ] camera app

**System tools:** [x] terminal + shell · [x] task manager · [x] settings / control panel · [ ] installer to disk ·
[ ] recovery mode + safe mode · [ ] backup/restore to USB · [ ] system restore points · [ ] diagnostics / hardware info · [ ] OTA updates

## Every small thing (the details that make an OS feel finished)
**Keyboard shortcuts:** [x] Win (launcher) · [x] Win+D · [x] Win+E · [x] Win+L · [x] Win+. emoji · [x] Win+V clipboard ·
[x] Win+arrows snap · [x] Alt+Tab / Alt+Shift+Tab · [x] Alt+F4 · [x] Ctrl+Alt+Del · [x] PrtSc · [x] Win+I · [x] Win+A · [x] Win+N ·
[x] Win+Plus/Minus magnifier · [x] Win+Ctrl+O on-screen keyboard · [x] F2 rename · [ ] Win+Shift+S snip region · [ ] Win+Tab task view ·
[ ] Win+Ctrl+D/arrows virtual desktops · [ ] Win+1..9 open pinned app · [ ] Win+R run box · [ ] Win+X power menu · [ ] Win+K cast ·
[ ] Win+P projector mode · [ ] Win+H voice typing · [ ] Win+M minimize all · [ ] Ctrl+Shift+Esc task manager · [ ] Win+Pause about ·
[ ] Alt+Space window menu · [ ] Ctrl+scroll zoom everywhere · [ ] Ctrl+Backspace word delete · [ ] Shift+Delete skip bin ·
[ ] Ctrl+Shift+N new folder · [ ] F5 refresh · [ ] F11 full screen · [ ] media keys (play/pause/next) · [ ] volume + brightness keys
**Text everywhere:** [~] copy/cut/paste/undo · [ ] redo (Ctrl+Y) in every app · [ ] double-click selects word, triple-click line ·
[ ] Shift+arrows select · [ ] Ctrl+arrows jump words · [ ] Home/End/PageUp/PageDown · [ ] right-click Cut/Copy/Paste menu ·
[ ] spell check (English + Hindi + Telugu) · [ ] autocorrect · [ ] text prediction · [ ] caps lock indicator · [ ] IME for Indian scripts
**Mouse + windows:** [x] drag, resize corner, double-click title maximize · [x] shake to minimize · [x] show-desktop corner ·
[ ] resize from every edge · [ ] snap layouts on hover of maximize · [ ] snap assist (pick 2nd window) · [ ] window previews on dock hover ·
[ ] minimize/restore animations · [ ] middle-click closes · [ ] scroll on volume icon changes volume · [ ] cursor themes + sizes ·
[ ] mouse speed / natural scrolling / left-handed settings · [ ] touchpad gestures (3-finger swipe, pinch zoom)
**Taskbar / dock:** [x] pinned apps · [x] running dots · [ ] pin/unpin by right-click · [ ] drag to reorder · [ ] badge counts ·
[ ] progress on icon (downloads) · [ ] jump lists (recent files per app) · [ ] auto-hide · [ ] position (bottom/left/right) ·
[ ] system tray icons · [ ] calendar flyout on clock click · [ ] seconds on clock option
**Notifications:** [x] toasts · [x] notification centre · [x] Do Not Disturb · [ ] focus sessions timer · [ ] per-app notification settings ·
[ ] reply from notification · [ ] sounds per event · [ ] notification history persists after restart
**Quick settings:** [x] panel · [x] night light (+auto schedule) · [ ] volume slider with output picker · [ ] brightness slider ·
[ ] battery % + saver mode · [ ] airplane mode · [ ] hotspot · [ ] Bluetooth toggle · [ ] screen rotation lock · [ ] cast · [ ] edit tiles
**Files:** [x] delete to bin, F2 rename · [ ] folders + breadcrumbs · [ ] tabs · [ ] grid/list/details views · [ ] sort + group ·
[ ] thumbnails for images · [ ] preview pane · [ ] file properties (size, dates) · [ ] copy progress + pause · [ ] undo delete/move ·
[ ] zip / unzip · [ ] favourites / quick access · [ ] recent files · [ ] open with... · [ ] default apps per file type · [ ] drag to dock
**Personalization:** [x] wallpapers, accent colour, accent from wallpaper · [x] custom picture as wallpaper · [ ] wallpaper slideshow ·
[ ] light/dark mode switch (all apps) · [ ] transparency toggle · [ ] lock screen picture · [ ] user account picture · [ ] font size ·
[ ] sound themes · [ ] startup sound toggle · [ ] screensaver choice + timeout ([x] screensaver exists)
**Time + region:** [x] clock · [ ] set date/time + timezone · [ ] sync time from internet (NTP) · [ ] 12/24 hour · [ ] date formats ·
[ ] region + language settings · [ ] Indian calendar (Saka) + festivals in calendar · [ ] world clocks ([x] app exists)
**Power:** [x] shutdown, restart, lock · [ ] sleep + wake · [ ] hibernate · [ ] lid close action · [ ] power button action ·
[ ] battery health · [ ] low battery warning · [ ] screen off timeout · [ ] scheduled shutdown
**Sound:** [ ] volume mixer per app · [ ] output/input device picker · [ ] mic level meter · [ ] mono audio · [ ] system sounds
**Accounts:** [x] password · [x] set name · [ ] PIN · [ ] picture password · [ ] multiple users + switch user · [ ] guest account ·
[ ] parental controls · [ ] password reset hint / recovery key
**Help + polish:** [x] tips app · [ ] first-run tour · [ ] "What's new" after updates · [ ] search everything (apps, files, settings) from launcher ·
[ ] calculator in launcher search · [ ] error dialogs with "copy details" · [ ] "not responding" detection with Wait/Close ·
[ ] crash reports saved to a file · [ ] storage sense (clean temp files) · [ ] about page with hardware + version
