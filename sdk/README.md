# Tenketsu SDK 1.0

Make your own programs for Tenketsu OS: terminal tools, window apps with buttons and text boxes, games with
graphics and sound, programs that download from the internet or start other programs.

Everything is in **one header**, `include/tenketsu.h`, with no C library underneath. Programs are a few KB and
start instantly. The full function list is in **[docs/API.md](docs/API.md)**.

| What you get | Examples |
|---|---|
| printf, strings, malloc/free, maths (sin, sqrt, pow...), random numbers, date and time | `selftest`, `hello` |
| Files and folders: read, write, copy, rename, list, file info | `files` |
| Processes: start programs, wait for them, pipes, environment, Ctrl+C and other signals | `procs` |
| Threads and locks | `threads` |
| Desktop windows: shapes, gradients, the OS's own fonts, mouse and keyboard | `balls`, `sketch` |
| Images: load and save BMP/PPM, screenshots of your window | `imageview` |
| UI toolkit: buttons, text boxes, checkboxes, sliders, lists, progress bars | `uidemo` |
| Sound: tones, notes, melodies | `piano` |
| Internet: download a page or file (HTTP and HTTPS) with one call | `fetch` |
| System: desktop notifications, memory/CPU/uptime info | `sysmon` |

Tenketsu runs 32-bit x86 programs. There are three ways to write one:

| Way | What you write | Build with | Size |
|---|---|---|---|
| **Tenketsu SDK** (this folder) | C with `tenketsu.h` | `make -C sdk` | a few KB |
| **Normal Linux C** | any C program using glibc (printf, malloc, fopen, pthreads...) | `gcc -m32 -static app.c -o app` | about 700 KB |
| **Windows** | a C program for Windows (console or MessageBox) | `i686-w64-mingw32-gcc app.c -o app.exe` | about 50 KB |

## Quick start (on Linux, or WSL on Windows)

```sh
sudo apt install gcc-multilib          # 32-bit support for gcc
make -C sdk                            # builds every example into sdk/out/
make -C sdk new NAME=myapp             # your own window app, from the template: sdk/myapp.c
make -C sdk APP=myapp                  # -> sdk/out/myapp
```

Copy the programs onto a USB stick formatted as **FAT32**, plug it in, open the Terminal in Tenketsu and type:

```
ls /usb
/usb/selftest            checks the whole SDK on this computer
/usb/uidemo &            window apps: add & so the Terminal stays free
/usb/piano &
/usb/fetch https://example.com
```

`tasks` lists running programs; `kill <pid>` stops one. Programs can also be copied to Tenketsu's own disk
(`cp /usb/myapp /home`) and started with `./myapp` from that folder. You can also run them from the BusyBox shell
(`/usb/busybox sh`).

## Your first window app

```c
#define TK_MAIN
#include "tenketsu.h"

int tk_main(int argc, char **argv) {
    tk_window win;
    if (tk_window_open(&win, 400, 240, "Hello") < 0) return 1;
    tk_ui ui; tk_ui_init(&ui, &win);
    int clicks = 0;
    for (;;) {
        tk_event ev;
        tk_ui_begin(&ui);
        while (tk_poll(&win, &ev)) { if (ev.type == TK_EV_CLOSE) return 0; tk_ui_feed(&ui, &ev); }
        tk_clear(&win, TK_UI_BG);
        if (tk_button(&ui, 20, 20, 140, 36, "Click me")) clicks++;
        tk_textf(&win, 20, 80, TK_UI_TEXT, TK_FONT_UI, "clicked %d times", clicks);
        tk_ui_end(&ui);
        tk_show(&win);
        tk_sleep_ms(16);
    }
}
```

## Your first terminal program

```c
#define TK_MAIN
#include "tenketsu.h"

int tk_main(int argc, char **argv) {
    tk_printf("hello! I got %d arguments\n", argc - 1);
    char page[4096];
    if (tk_http_get("http://example.com", page, sizeof(page)) > 0) tk_printf("the internet works\n");
    return 0;
}
```

## Runs on Linux too

Sections 1-8 of the header (text, memory, maths, time, files, processes, threads) use the Linux i386 system calls,
so those programs run unchanged on Linux. Windows, images on screen, UI, sound, internet and notifications are
Tenketsu's own system calls (1000-1011); on Linux they return an error, and `tk_is_tenketsu()` tells you where you are.

## What works and what doesn't yet (honest list)

Works: everything in the table above, plus normal glibc programs and BusyBox (a shell with 300+ commands).

Not yet: network sockets for programs (use `tk_http_get`), HTTPS certificate checking, MP3/PNG/JPEG decoding,
64-bit programs, dynamically linked programs (build with `-static`), more than 4 program windows at once, and the
USB stick is read-only.

## How it works

Tenketsu loads the ELF file into a private, protected address space and runs it in user mode (ring 3). Each
`int 0x80` system call is answered by Tenketsu's own kernel code, written from scratch: `src/linux.c` and
`src/linuxfs.c` (files, memory, time), `src/process.c` (fork, exec, wait, pipes, signals, keyboard input),
`src/gfx.c` (program windows, fonts, sound, internet, notifications). Windows `.exe` files go to Tenketsu's own PE
loader and Windows API layer (`src/win32.c`).
