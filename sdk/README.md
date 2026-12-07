# Tenketsu SDK 0.2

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
make -C sdk                            # builds out/hello, out/files, out/threads, out/balls, out/sketch
```

Copy the programs onto a USB stick formatted as **FAT32**, plug it in, open the Terminal in Tenketsu and type:

```
ls /usb
/usb/hello one two
/usb/files
/usb/threads
/usb/balls &        # opens a window: bouncing balls (click, Space, Q)
/usb/sketch &       # opens a window: draw with the mouse, S saves /home/sketch.ppm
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
| Windows (0.2) | `tk_window_open`, `tk_show`, `tk_poll`, `tk_wait`, `tk_window_close` |
| Drawing (0.2) | `tk_clear`, `tk_pixel`, `tk_rect`, `tk_line`, `tk_circle`, `tk_text` (the OS's own fonts), `tk_text_width`, `tk_font_height` |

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

## Windows and graphics (new in 0.2)

A program can open real desktop windows. It draws into its own pixel buffer (`win.pix`, one `0xRRGGBB` number per
pixel) and calls `tk_show` to put the frame on screen. Keys and mouse clicks in the window come back as events.

```c
#define TK_MAIN
#include "tenketsu.h"

int tk_main(int argc, char **argv) {
    tk_window win;
    if (tk_window_open(&win, 400, 300, "My window") < 0) return 1;
    tk_event ev;
    for (;;) {
        while (tk_poll(&win, &ev)) {
            if (ev.type == TK_EV_CLOSE) return 0;              /* the user clicked the red button */
            if (ev.type == TK_EV_DOWN) tk_circle(&win, ev.x, ev.y, 10, 0x22D3EE);
        }
        tk_text(&win, 20, 20, "Click anywhere", 0xFFFFFF, TK_FONT_UI);
        tk_show(&win);
        tk_sleep_ms(16);
    }
}
```

Events: `TK_EV_KEY` (`ev.key`), `TK_EV_DOWN` / `TK_EV_UP` / `TK_EV_DRAG` (`ev.x`, `ev.y`), `TK_EV_CLOSE`.
Use `tk_wait` instead of `tk_poll` for apps that only change when the user does something: the program then uses no
CPU while it waits. Up to 4 program windows can be open at once; they close when the program exits.
Windows are a Tenketsu feature (system calls 1000-1007), so `balls` and `sketch` run on Tenketsu only; the rest of
the SDK also runs on Linux.
