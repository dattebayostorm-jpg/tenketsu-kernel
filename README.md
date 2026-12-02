# Tenketsu Kernel

A 32-bit x86 kernel written from scratch by Tenketsu Systems: no Linux, no libc.

**0.1 has:** multiboot boot code, our own GDT and IDT, remapped PIC and exception handling, PIT timer (uptime, sleep),
PS/2 keyboard driver, VGA text screen driver with scrolling and colours, a memory map + allocator, and the `tsh` shell
(help, about, mem, uptime, echo, calc, color, logo, clear, reboot, halt).

Build: `make iso` (needs gcc-multilib, grub-pc-bin, xorriso) · Run: `make run` (QEMU).
Every push is built and boot-tested in QEMU on GitHub, and screenshots are attached to the `latest` release.

**Roadmap:** paging + a real allocator → multitasking → a filesystem → user programs → framebuffer graphics → USB/network drivers.
