# Tenketsu SDK 1.0 - API reference

One header: `#include "tenketsu.h"`. No C library is needed. Put `#define TK_MAIN` before the include in exactly
one file; your program starts at `int tk_main(int argc, char **argv)`, and its return value is the exit code.

Errors are negative numbers (`-2` no such file, `-12` out of memory...). `tk_error_text(err)` turns one into words.

Sections 1-8 use the Linux i386 system calls, so those programs also run on Linux. Sections 9-14 are Tenketsu's
own (system calls 1000-1011). On Linux they return an error instead of crashing, and `tk_is_tenketsu()` tells you
which system you are on.

---

## 1. System calls
| Function | What it does |
|---|---|
| `tk_sys0` ... `tk_sys5(n, a, b, c, d, e)` | Raw system call `n` with up to 5 arguments (int 0x80) |
| `tk_error_text(err)` | A short English explanation of an error number |

## 2. Text and printf
| Function | What it does |
|---|---|
| `tk_printf(fmt, ...)` | Print formatted text: `%d %i %u %x %X %o %c %s %p %f %%`, flags `- 0 + space`, width, `.precision`, `ll` for 64-bit |
| `tk_fprintf(fd, fmt, ...)` | The same to any file (`2` = error output) |
| `tk_snprintf(buf, cap, fmt, ...)`, `tk_vsnprintf` | Format into a buffer; always 0-terminated, never overflows; returns the full length |
| `tk_print(s)`, `tk_eprint(s)`, `tk_print_int(n)` | Print a string / to error output / a number |
| `tk_strlen`, `tk_strcpy`, `tk_strncpy0(d, s, cap)`, `tk_strcat` | Lengths and copies (`tk_strncpy0` always ends with 0) |
| `tk_streq`, `tk_strcmp`, `tk_strncmp`, `tk_starts_with` | Compare |
| `tk_strchr`, `tk_strrchr`, `tk_strstr` | Search |
| `tk_memcpy`, `tk_memmove`, `tk_memset`, `tk_memcmp` | Memory blocks |
| `tk_isdigit`, `tk_isalpha`, `tk_isspace`, `tk_tolower`, `tk_toupper` | Characters |
| `tk_atoi(s)`, `tk_atof(s)`, `tk_itoa(n, buf12)` | Text to numbers and back |

## 3. Memory
| Function | What it does |
|---|---|
| `tk_malloc(n)`, `tk_free(p)`, `tk_calloc(n, size)`, `tk_realloc(p, n)` | A heap: freed blocks are reused; blocks over 1 MB come straight from the system |
| `tk_strdup(s)` | A copy of a string in new memory |
| `tk_alloc(bytes)` | Zeroed whole pages from the system (kept until the program exits) |

## 4. Maths and random numbers
| Function | What it does |
|---|---|
| `tk_sqrt`, `tk_sin`, `tk_cos`, `tk_tan`, `tk_atan`, `tk_atan2(y, x)` | Using the CPU's maths unit (radians) |
| `tk_exp`, `tk_log` (natural), `tk_pow(x, y)` | Powers and logarithms |
| `tk_floor`, `tk_ceil`, `tk_round`, `tk_fabs`, `tk_abs` | Rounding and sizes |
| `tk_min`, `tk_max`, `tk_clamp(v, lo, hi)` | Integers |
| `tk_rand()`, `tk_rand_range(lo, hi)`, `tk_srand(seed)` | Fast random numbers (seeded at start-up) |
| `TK_PI` | 3.14159... |

## 5. Program, time and date
| Function | What it does |
|---|---|
| `tk_exit(code)`, `tk_pid()`, `tk_parent_pid()`, `tk_yield()` | The program itself |
| `tk_time()` | Seconds since 1 January 1970 (UTC) |
| `tk_ticks_ms()` | Milliseconds since the computer started |
| `tk_sleep_ms(ms)` | Wait without using the CPU |
| `tk_now(&date)` | Local date and time (IST): `year month day hour minute second weekday` |

## 6. Files and folders
Tenketsu's own disk is read-write (`/home` is a good place); the USB stick (`/usb`) is read-only.

| Function | What it does |
|---|---|
| `tk_open(path, TK_READ / TK_WRITE / TK_APPEND / TK_RW)`, `tk_read`, `tk_write`, `tk_close`, `tk_seek` | Open files |
| `tk_read_file(path, buf, max)`, `tk_write_file(path, buf, n)`, `tk_append_file` | Whole files in one call |
| `tk_copy_file(from, to)`, `tk_rename(from, to)`, `tk_remove(path)` | Manage files |
| `tk_mkdir`, `tk_rmdir`, `tk_chdir`, `tk_getcwd(buf, cap)` | Folders |
| `tk_exists(path)`, `tk_stat_path(path, &st)`, `tk_file_size(path)` | Information: `st.size`, `st.is_dir`, `st.mtime` |
| `tk_list_dir(path, fn, ctx)` | Calls `fn(name, is_dir, ctx)` for every entry; return non-zero to stop |

## 7. Processes, pipes, environment, signals
| Function | What it does |
|---|---|
| `tk_spawn(path, argv)` | Start another program file; returns its process id |
| `tk_run(path, argv)` | Start it and wait; returns its exit code |
| `tk_run_capture(path, argv, out, cap)` | Run it and collect everything it prints |
| `tk_fork()`, `tk_exec(path, argv, envp)`, `tk_wait_pid(pid)` | The Unix building blocks (`/proc/self/exe` = this program) |
| `tk_pipe(fds)`, `tk_dup2(from, to)` | Connect programs: `fds[0]` reads what `fds[1]` writes |
| `tk_getenv(name)` | Environment variables (`PATH`, `HOME`...) |
| `tk_kill(pid, sig)`, `tk_on_signal(sig, fn)` | Signals: `TK_SIGINT` (Ctrl+C), `TK_SIGTERM`, `TK_SIGKILL`, `TK_SIGCHLD` |

## 8. Threads
| Function | What it does |
|---|---|
| `tk_thread_start(&t, fn, arg, stack_size)`, `tk_join(&t)` | Run `fn(arg)` at the same time as the rest of the program |
| `tk_lock(&m)`, `tk_unlock(&m)` with `tk_mutex m = {0}` | Only one thread at a time inside |

## 9. Windows and drawing (Tenketsu)
A program can open up to 4 real desktop windows (title bar, drag, close). It draws into `win.pix` (one `0xRRGGBB`
number per pixel) and calls `tk_show` to put the frame on screen.

| Function | What it does |
|---|---|
| `tk_window_open(&win, w, h, title)` | Open a window (up to 1280 x 760); returns its id or an error |
| `tk_show(&win)` | Show the current picture |
| `tk_poll(&win, &ev)` | 1 if an event was waiting (for games and animations) |
| `tk_wait(&win, &ev)` | Sleep until the next event (for normal apps: no CPU while idle) |
| `tk_window_close(&win)` | Close it (it also closes when the program exits) |
| Events | `ev.type`: `TK_EV_KEY` (`ev.key`; arrows `TK_KEY_UP/DOWN/LEFT/RIGHT`), `TK_EV_DOWN` / `TK_EV_UP` / `TK_EV_DRAG` (`ev.x`, `ev.y`; `ev.key` 1 = left, 2 = right button), `TK_EV_CLOSE` |
| `tk_clear`, `tk_pixel`, `tk_get_pixel`, `tk_blend_pixel` | Pixels |
| `tk_rect`, `tk_rect_alpha`, `tk_rect_outline`, `tk_round_rect`, `tk_gradient` | Rectangles |
| `tk_line`, `tk_thick_line`, `tk_circle`, `tk_circle_outline`, `tk_triangle` | Shapes |
| `tk_text(&win, x, y, s, colour, font)`, `tk_textf(...)`, `tk_text_center` | Text in Tenketsu's own anti-aliased fonts; returns the width |
| `tk_text_width(s, font)`, `tk_font_height(font)` | Measure text |
| Fonts | `TK_FONT_SMALL`, `TK_FONT_UI`, `TK_FONT_BOLD`, `TK_FONT_BIG`, `TK_FONT_TITLE` |
| `tk_rgb(r, g, b)`, `tk_mix(a, b, t)` | Make and blend colours (`t` 0-255) |

## 10. Images
| Function | What it does |
|---|---|
| `tk_image_load(&im, path)` | Load a `.bmp` (24/32-bit) or `.ppm` (P6) file |
| `tk_image_new(&im, w, h)`, `tk_image_free(&im)` | Make an empty image |
| `tk_draw_image(&win, &im, x, y)`, `tk_draw_image_scaled(&win, &im, x, y, w, h)` | Draw it (top byte of a pixel = transparency) |
| `tk_image_save_bmp(pix, w, h, path)`, `tk_window_save(&win, path)` | Save a picture or a screenshot of your window as `.bmp` |

## 11. UI toolkit
Immediate mode: every frame, feed it the events, then call the widgets. They draw themselves and tell you what happened.

```c
tk_ui ui; tk_ui_init(&ui, &win);
for (;;) {
    tk_ui_begin(&ui);
    while (tk_poll(&win, &ev)) { if (ev.type == TK_EV_CLOSE) return 0; tk_ui_feed(&ui, &ev); }
    tk_clear(&win, TK_UI_BG);
    if (tk_button(&ui, 20, 20, 120, 34, "Save")) save();
    tk_ui_end(&ui); tk_show(&win); tk_sleep_ms(16);
}
```

| Widget | Returns |
|---|---|
| `tk_button(&ui, x, y, w, h, label)` | 1 when clicked |
| `tk_checkbox(&ui, x, y, label, &value)` | 1 when changed |
| `tk_slider(&ui, x, y, w, &value, min, max)` | 1 while it changes |
| `tk_textbox(&ui, x, y, w, buf, cap)` | 1 when Enter is pressed (click to type in it) |
| `tk_list(&ui, x, y, w, h, items, n, &selected, &scroll)` | 1 when the selection changes (click or arrow keys) |
| `tk_progress(&ui, x, y, w, value, max)`, `tk_label(&ui, x, y, text)` | - |
| Colours | `TK_UI_BG`, `TK_UI_PANEL`, `TK_UI_TEXT`, `TK_UI_DIM`, `TK_UI_ACCENT` (or set `ui.accent`) |

## 12. Sound
| Function | What it does |
|---|---|
| `tk_tone(hz, ms)` | Start a tone (returns at once; it stops by itself) |
| `tk_play(hz, ms)` | A tone, and wait for it |
| `tk_silence()`, `tk_beep()` | Stop / a short beep |
| `tk_note_hz("C4")` | Note name to frequency (`C#5`, `Bb3`...; A4 = 440 Hz) |
| `tk_melody("C4:200 E4:200 G4:400 R:100")` | Play notes (`R` = rest, times in ms) |

## 13. Internet
| Function | What it does |
|---|---|
| `tk_http_get(url, buf, cap)` | Download a page or file (`http://` and `https://`, follows redirects, up to 1 MB). Waits for it; returns the bytes or an error |

The download runs on Tenketsu's own network stack (DHCP, DNS, TCP, TLS 1.3, all written from scratch). Note: HTTPS
certificates are not checked yet, so don't send passwords over it.

## 14. System
| Function | What it does |
|---|---|
| `tk_notify(title, text)` | A desktop notification |
| `tk_system_info(&si)` | `mem_total_kb`, `mem_free_kb`, `uptime_s`, `cpus`, `screen_w`, `screen_h`, `programs`, `cpu` (name) |
| `tk_is_tenketsu()` | 1 on Tenketsu OS, 0 on Linux |

---

## Examples (`sdk/examples`)
| Program | Shows |
|---|---|
| `hello` | Arguments, time, process id |
| `files` | Files and folders |
| `threads` | 4 threads sharing a counter |
| `selftest` | Checks every non-window part of the SDK and scores itself |
| `procs` | fork, exec, wait, a pipe to a worker, catching Ctrl+C |
| `fetch` | Download a web page (`/usb/fetch https://example.com`) |
| `balls` | Animation in a window, mouse and keys |
| `sketch` | Drawing with the mouse, saving a picture |
| `uidemo` | Every UI widget, a notification, a screenshot |
| `piano` | Sound: click or type to play, P for a melody |
| `imageview` | Load and show BMP/PPM pictures |
| `sysmon` | Live system information with a graph |

Start your own: `make new NAME=myapp` (a window app) or `make console NAME=mytool` (a terminal program),
then `make APP=myapp`.
