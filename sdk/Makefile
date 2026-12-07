# Tenketsu SDK 1.0 - needs gcc with 32-bit support (Ubuntu/Debian/WSL: sudo apt install gcc-multilib).
#   make                  build every example into out/
#   make APP=myapp        build myapp.c (in this folder)
#   make new NAME=myapp   start a new app from the template (myapp.c, a window app) - then: make APP=myapp
#   make console NAME=x   start a new terminal (text) program instead
#   make clean
CC ?= gcc
SDKFLAGS = -m32 -static -nostdlib -fno-pie -no-pie -fno-stack-protector -fno-builtin -fno-tree-loop-distribute-patterns \
           -fno-asynchronous-unwind-tables -O2 -Wall -Wno-misleading-indentation -Wl,--build-id=none -I include
LIBS = -lgcc
EXAMPLES = hello files threads balls sketch selftest uidemo piano fetch procs imageview sysmon usbwrite

all: $(addprefix out/,$(EXAMPLES)) $(if $(APP),out/$(APP))

out/%: examples/%.c include/tenketsu.h
	@mkdir -p out; $(CC) $(SDKFLAGS) -o $@ $< $(LIBS)

ifdef APP
out/$(APP): $(APP).c include/tenketsu.h
	@mkdir -p out; $(CC) $(SDKFLAGS) -o $@ $< $(LIBS)
endif

new:
	@test -n "$(NAME)" || (echo "usage: make new NAME=myapp"; exit 1)
	@test ! -e $(NAME).c || (echo "$(NAME).c already exists"; exit 1)
	@sed "s/__NAME__/$(NAME)/g" templates/window_app.c > $(NAME).c && echo "created $(NAME).c - build it with: make APP=$(NAME)"

console:
	@test -n "$(NAME)" || (echo "usage: make console NAME=mytool"; exit 1)
	@test ! -e $(NAME).c || (echo "$(NAME).c already exists"; exit 1)
	@sed "s/__NAME__/$(NAME)/g" templates/console_app.c > $(NAME).c && echo "created $(NAME).c - build it with: make APP=$(NAME)"

clean:
	rm -rf out
.PHONY: all clean new console
