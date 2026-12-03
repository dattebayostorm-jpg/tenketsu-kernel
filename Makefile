# Tenketsu OS build: make -> build/tenketsu.kernel, make iso -> tenketsu-kernel.iso, make run -> QEMU
CFLAGS = -m32 -std=gnu11 -ffreestanding -fno-builtin -fno-pie -fno-stack-protector -nostdlib -O2 -Wall -Wextra -Isrc
ASFLAGS = --32
FONT ?= /usr/share/consolefonts/Lat15-Terminus16.psf.gz
all: build/tenketsu.kernel
src/font.h: tools/mkfont.py
	python3 tools/mkfont.py $(FONT) > $@
build/kernel.o: src/kernel.c src/font.h
	@mkdir -p build; gcc $(CFLAGS) -c $< -o $@
build/%.o: src/%.s
	@mkdir -p build; as $(ASFLAGS) $< -o $@
build/tenketsu.kernel: build/boot.o build/isr.o build/kernel.o src/linker.ld
	ld -m elf_i386 -T src/linker.ld -o $@ build/boot.o build/isr.o build/kernel.o
	grub-file --is-x86-multiboot $@ && echo "multiboot OK"
iso: build/tenketsu.kernel
	cp build/tenketsu.kernel iso/boot/tenketsu.kernel
	grub-mkrescue -o tenketsu-kernel.iso iso
run: iso
	qemu-system-i386 -cdrom tenketsu-kernel.iso -m 256 -rtc base=localtime
clean:
	rm -rf build tenketsu-kernel.iso iso/boot/tenketsu.kernel
