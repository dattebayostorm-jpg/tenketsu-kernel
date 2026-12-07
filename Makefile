# Tenketsu OS build: make -> build/tenketsu.kernel, make iso -> tenketsu-kernel.iso, make run -> QEMU
CFLAGS = -m64 -march=x86-64 -mtune=generic -mno-red-zone -mno-mmx -mno-sse -mno-sse2 -mcmodel=small -Wno-pointer-to-int-cast -Wno-int-to-pointer-cast -std=gnu11 -ffreestanding -fno-builtin -fno-pie -fno-stack-protector -nostdlib -O2 -Wall -Wextra -Wno-misleading-indentation -Isrc
ASFLAGS = --64
UCFLAGS = -m32 -march=i686 -std=gnu11 -ffreestanding -fno-builtin -fno-pie -fno-stack-protector -nostdlib -O2 -fno-asynchronous-unwind-tables -fno-tree-loop-distribute-patterns -Wall -Wno-unused-function
LIBGCC := $(shell gcc -m64 -print-libgcc-file-name)
LIBGCC32 := $(shell gcc -m32 -print-libgcc-file-name)
LINUXBINS = build/linux/hello.o build/linux/primes.o build/linux/countdown.o build/linux/poke.o build/linux/threads.o
WINBINS = build/win/hello.o build/win/bench.o build/win/notes.o build/win/msgbox.o build/win32u.o
WALLS = build/wall0.o build/wall0b.o build/wall1.o build/wall1b.o build/wall2.o build/wall2b.o build/wall3.o build/wall3b.o
all: build/tenketsu.kernel
src/assets.h build/wall0.raw build/wall0b.raw build/wall1.raw build/wall1b.raw build/wall2.raw build/wall2b.raw build/wall3.raw build/wall3b.raw: tools/assets.py tools/art/wall_tenketsu.png
	@mkdir -p build; python3 tools/assets.py src/assets.h build
build/wall%.o: build/wall%.raw
	cd build && objcopy -I binary -O elf64-x86-64 -B i386:x86-64 wall$*.raw wall$*.o
build/kernel.o: src/kernel.c src/desktop.c src/apps2.c src/apps3.c src/net.c src/crypto.c src/tls.c src/disk.c src/js.c src/tsh.c src/linux.c src/browser.c src/apps4.c src/apps5.c src/apps6.c src/extra.c src/apps7.c src/apps8.c src/apps9.c src/extA.c src/extB.c src/extC.c src/extD.c src/ui_fx.c src/shell_ui.c src/shell_ui2.c src/extE.c src/extF.c src/win32.c src/usb.c src/nvme.c src/ahci.c src/acpi.c src/smp.c src/hda.c src/hdamic.c src/fat.c src/vfs.c src/linuxfs.c src/runfile.c src/install.c src/assets.h
	@mkdir -p build; gcc $(CFLAGS) -c $< -o $@
build/linux/%: tools/linux/%.c
	@mkdir -p build/linux; gcc -m32 -static -nostdlib -fno-pie -no-pie -fno-stack-protector -fno-builtin -O2 -Wl,--build-id=none -o $@ $<
build/linux/%.o: build/linux/%
	cd build/linux && objcopy -I binary -O elf64-x86-64 -B i386:x86-64 $* $*.o
build/win/msgbox.exe: tools/win/msgbox.c
	@mkdir -p build/win; i686-w64-mingw32-gcc -O2 -s -mwindows -Wl,--dynamicbase -o $@ $<
build/win/%.exe: tools/win/%.c
	@mkdir -p build/win; i686-w64-mingw32-gcc -O2 -s -Wl,--dynamicbase -o $@ $<
build/win/%.o: build/win/%.exe
	cd build/win && objcopy -I binary -O elf64-x86-64 -B i386:x86-64 $*.exe $*.o
build/win32u.bin: src/win32u.c src/win32u.ld
	@mkdir -p build; gcc $(UCFLAGS) -c src/win32u.c -o build/win32u.32.o && ld -m elf_i386 -T src/win32u.ld -o build/win32u.elf build/win32u.32.o $(LIBGCC32) && objcopy -O binary build/win32u.elf $@
build/win32u.o: build/win32u.bin
	cd build && objcopy -I binary -O elf64-x86-64 -B i386:x86-64 win32u.bin win32u.o
build/%.o: src/%.s
	@mkdir -p build; as $(ASFLAGS) $< -o $@
build/tpkg.o: tools/tpkg
	@mkdir -p build
	cp tools/tpkg build/tpkg
	cd build && objcopy -I binary -O elf64-x86-64 -B i386:x86-64 tpkg tpkg.o
build/tenketsu.kernel: build/boot.o build/isr.o build/kernel.o build/tpkg.o $(WALLS) $(LINUXBINS) $(WINBINS) src/linker.ld
	ld -m elf_x86_64 -z max-page-size=0x1000 -T src/linker.ld -o $@ build/boot.o build/isr.o build/kernel.o build/tpkg.o $(WALLS) $(LINUXBINS) $(WINBINS) $(LIBGCC)
	grub-file --is-x86-multiboot $@ && echo "multiboot OK"
build/BOOTX64.EFI: boot/tkboot.c
	@mkdir -p build; x86_64-w64-mingw32-gcc -O2 -ffreestanding -nostdlib -nostartfiles -fno-stack-protector -mno-red-zone -fshort-wchar -Wall -Wl,--subsystem,10 -e efi_main -o $@ $<
# a UEFI boot partition with Tenketsu Boot + the kernel (no GRUB): build/esp.img
esp: build/BOOTX64.EFI build/tenketsu.kernel
	rm -f build/esp.img; dd if=/dev/zero of=build/esp.img bs=1M count=64 2>/dev/null; mkfs.vfat -F 32 -n TKBOOT build/esp.img >/dev/null
	objcopy --strip-debug build/tenketsu.kernel build/kernel.elf
	mmd -i build/esp.img ::/EFI ::/EFI/BOOT ::/tenketsu; mcopy -i build/esp.img build/BOOTX64.EFI ::/EFI/BOOT/BOOTX64.EFI; mcopy -i build/esp.img build/kernel.elf ::/tenketsu/kernel.elf
iso: build/tenketsu.kernel
	objcopy --strip-debug build/tenketsu.kernel iso/boot/tenketsu.kernel
	grub-mkrescue -o tenketsu-kernel.iso iso
run: iso
	qemu-system-x86_64 -cdrom tenketsu-kernel.iso -m 256 -rtc base=localtime
clean:
	rm -rf build tenketsu-kernel.iso iso/boot/tenketsu.kernel src/assets.h
