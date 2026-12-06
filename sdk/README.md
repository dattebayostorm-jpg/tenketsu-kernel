# Tenketsu SDK 0.1

Make your own programs for Tenketsu OS.

Tenketsu runs 32-bit x86 programs. There are three ways to write one:

| Way | What you write | Build with | Size |
|---|---|---|---|
| **Tenketsu SDK** (this folder) | C with `tenketsu.h`, no C library | `make -C sdk` | a few KB |
| **Normal Linux C** | any C program using glibc (printf, malloc, fopen, pthreads...) | `gcc -m32 -static app.c -o app` | about 700 KB |
| **Windows** | a C program for Windows (console or MessageBox) | `i686-w64-mingw32-gcc app.c -o app.exe` | about 50 KB |

The Tenketsu SDK uses the Linux i386 system-call interface, so an SDK program also runs on Linux.

## Quick start (on Linux, or WSL on Windows)

```sh
sudo apt install gcc-multilib          # 32-bit support for gcc
make -C sdk                            # builds out/hello, out/files, out/threads
```

Copy the programs onto a USB stick formatted as **FAT32**, plug it in, open the Terminal in Tenketsu and type:

```
ls /usb
/usb/hello one two
/usb/files
/usb/threads
```

Add `&` at the end to run a program in the background. `tasks` lists running programs; `kill <pid>` stops one.

Programs can also be copied to Tenketsu's own disk first (`cp /usb/hello /home`) and started with `./hello` from that folder.

## Your own program

```c
#define TK_MAIN
#include "tenketsu.h"

int tk_main(int argc, char **argv) {
    tk_print("my first Tenketsu program\n");
    return 0;
}
```

Save it as `sdk/myapp.c`, then `make -C sdk APP=myapp`. The program is `sdk/out/myapp`.

## What `tenketsu.h` gives you

| Area | Functions |
|---|---|
| Text | `tk_print`, `tk_print_int`, `tk_itoa`, `tk_atoi`, `tk_strlen`, `tk_streq`, `tk_memcpy`, `tk_memset` |
| Program | `tk_exit`, `tk_pid`, `tk_yield` |
| Time | `tk_time` (seconds since 1970), `tk_ticks_ms`, `tk_sleep_ms` |
| Files | `tk_open`, `tk_read`, `tk_write`, `tk_close`, `tk_read_file`, `tk_write_file`, `tk_mkdir`, `tk_remove`, `tk_exists` |
| Memory | `tk_alloc` (zeroed pages) |
| Threads | `tk_thread_start`, `tk_join` |

Files: your program can read and write anywhere on Tenketsu's disk (`/home` is a good place). The USB stick (`/usb`) is read-only for now.

## What works and what doesn't yet (honest list)

Works: reading and writing files and folders, threads, memory, time and sleep, command-line arguments,
glibc programs (printf with floats, malloc, stdio files, opendir, pthreads with thread-local storage).

Not yet: reading the keyboard from a program (it gets end-of-file), `fork`/`exec` (starting other programs),
pipes, network sockets, signals, graphics windows for SDK programs, 64-bit programs, and dynamically linked
programs (build with `-static`). These are next on the roadmap.

## How it works

Tenketsu loads the ELF file into a private, protected address space and runs it in user mode (ring 3). Each
`int 0x80` system call is answered by Tenketsu's own kernel code (written from scratch, see `src/linux.c` and
`src/linuxfs.c`). Windows `.exe` files go to Tenketsu's own PE loader and Windows API layer (`src/win32.c`).
