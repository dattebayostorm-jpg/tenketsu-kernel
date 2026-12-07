# Tenketsu SDK 0.2 - builds the examples. Needs gcc with 32-bit support (on Ubuntu/Debian: sudo apt install gcc-multilib).
#   make            build every example into out/
#   make APP=myapp  build myapp.c (in this folder) the same way
CC ?= gcc
SDKFLAGS = -m32 -static -nostdlib -fno-pie -no-pie -fno-stack-protector -fno-builtin -fno-tree-loop-distribute-patterns \
           -fno-asynchronous-unwind-tables -O2 -Wall -Wl,--build-id=none -I include
EXAMPLES = hello files threads balls sketch

all: $(addprefix out/,$(EXAMPLES)) $(if $(APP),out/$(APP))

out/%: examples/%.c include/tenketsu.h
	@mkdir -p out; $(CC) $(SDKFLAGS) -o $@ $<

ifdef APP
out/$(APP): $(APP).c include/tenketsu.h
	@mkdir -p out; $(CC) $(SDKFLAGS) -o $@ $<
endif

clean:
	rm -rf out
.PHONY: all clean
