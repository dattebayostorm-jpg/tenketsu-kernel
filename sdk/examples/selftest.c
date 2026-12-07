/* Tenketsu SDK example: selftest. Checks every part of the SDK that doesn't need a window and scores itself.
   CI runs it on Tenketsu from a USB disk. Also a good tour of the API. */
#define TK_MAIN
#include "tenketsu.h"

static int pass, total;
static void check(const char *name, int ok) { total++; pass += ok != 0; tk_printf("  %s %s\n", ok ? "PASS" : "FAIL", name); }
static int near(double a, double b) { return tk_fabs(a - b) < 1e-6 * (tk_fabs(b) + 1); }
static volatile int got_signal;
static void on_usr1(int s) { got_signal = s; }
static int count_cb(const char *name, int is_dir, void *ctx) { (void)is_dir; if (tk_streq(name, "b.txt") || tk_streq(name, "sub")) (*(int *)ctx)++; return 0; }

int tk_main(int argc, char **argv) {
    if (argc > 1 && tk_streq(argv[1], "child")) { tk_printf("hello from child %s\n", argc > 2 ? argv[2] : ""); return 42; }
    tk_printf("Tenketsu SDK %s self-test\n", TK_SDK_VERSION);

    /* text + printf */
    char b[128];
    tk_snprintf(b, sizeof(b), "%d|%5d|%-4d|%05d|%x|%X|%s|%c|%.2f|%u", -42, 7, 3, 42, 255, 255, "ok", 'Z', 3.14159, 4000000000u);
    check("printf formats", tk_streq(b, "-42|    7|3   |00042|ff|FF|ok|Z|3.14|4000000000"));
    tk_snprintf(b, 6, "%s", "truncated"); check("snprintf truncates safely", tk_streq(b, "trunc"));
    check("strings", tk_strcmp("abc", "abd") < 0 && tk_strstr("hello world", "wor") && tk_strchr("abc", 'c') && tk_atoi(" -17") == -17 && near(tk_atof("2.5e2"), 250));

    /* memory */
    char *p = tk_malloc(100); tk_strcpy(p, "kept"); p = tk_realloc(p, 5000);
    int *arr = tk_calloc(1000, 4); int zero = 1; for (int i = 0; i < 1000; i++) if (arr[i]) zero = 0;
    tk_free(arr); int *again = tk_malloc(4000);
    check("malloc / realloc keeps data / calloc zeroes", p && tk_streq(p, "kept") && zero);
    check("free reuses memory", again == arr);
    char *big = tk_malloc(3 * 1024 * 1024); if (big) { big[0] = 1; big[3 * 1024 * 1024 - 1] = 2; }
    check("big allocation (3 MB)", big && big[3 * 1024 * 1024 - 1] == 2);

    /* maths + random */
    check("sqrt, sin, cos", near(tk_sqrt(2), 1.4142135623730951) && near(tk_sin(TK_PI / 2), 1) && near(tk_cos(0), 1));
    check("exp, log, pow", near(tk_exp(1), 2.718281828459045) && near(tk_log(2.718281828459045), 1) && near(tk_pow(2, 10), 1024) && near(tk_pow(9, 0.5), 3));
    check("floor, ceil, atan2", tk_floor(-1.5) == -2 && tk_ceil(1.2) == 2 && near(tk_atan2(1, 1), TK_PI / 4));
    int inrange = 1; for (int i = 0; i < 1000; i++) { int r = tk_rand_range(3, 7); if (r < 3 || r > 7) inrange = 0; }
    check("random numbers in range", inrange);

    /* time + date */
    tk_date d; tk_now(&d);
    tk_printf("  now: %04d-%02d-%02d %02d:%02d:%02d\n", d.year, d.month, d.day, d.hour, d.minute, d.second);
    check("date", d.year >= 2024 && d.month >= 1 && d.month <= 12 && d.day >= 1 && d.day <= 31);
    tk_u32 t0 = tk_ticks_ms(); tk_sleep_ms(200); tk_u32 dt = tk_ticks_ms() - t0;
    check("sleep 200 ms", dt >= 180 && dt < 1000);

    /* files + folders */
    tk_mkdir("/home/sdktest"); tk_mkdir("/home/sdktest/sub");
    check("write + read a file", tk_write_file("/home/sdktest/a.txt", "hello", 5) == 5 && tk_read_file("/home/sdktest/a.txt", b, 64) == 5);
    tk_append_file("/home/sdktest/a.txt", " world", 6);
    tk_stat st; int sr = tk_stat_path("/home/sdktest/a.txt", &st);
    check("append + file info", sr == 0 && st.size == 11 && !st.is_dir);
    check("copy + rename", tk_copy_file("/home/sdktest/a.txt", "/home/sdktest/c.txt") == 11 && tk_rename("/home/sdktest/c.txt", "/home/sdktest/b.txt") == 0 && !tk_exists("/home/sdktest/c.txt"));
    int found = 0; int n = tk_list_dir("/home/sdktest", count_cb, &found);
    check("list a folder", n == 3 && found == 2);
    tk_remove("/home/sdktest/a.txt"); tk_remove("/home/sdktest/b.txt"); tk_rmdir("/home/sdktest/sub");
    check("remove files + folders", tk_rmdir("/home/sdktest") == 0);

    /* processes, pipes, environment, signals */
    char *cargv[] = { "selftest", "child", "x", 0 };
    int code = tk_run("/proc/self/exe", cargv);
    check("run a program and get its exit code (fork + exec + wait)", code == 42);
    char out[128]; code = tk_run_capture("/proc/self/exe", cargv, out, sizeof(out));
    check("capture a program's output through a pipe", code == 42 && tk_streq(out, "hello from child x\n"));
    check("environment (PATH)", tk_getenv("PATH") != 0);
    tk_on_signal(10, on_usr1); tk_kill(tk_pid(), 10);
    for (int i = 0; i < 50 && !got_signal; i++) tk_sleep_ms(10);
    check("signal handler (SIGUSR1)", got_signal == 10);

    /* threads */
    /* (see examples/threads.c) */

    /* system */
    tk_sysinfo si;
    if (tk_is_tenketsu()) {
        tk_system_info(&si);
        tk_printf("  system: %u MB RAM, %u MB free, up %u s, screen %ux%u, cpu %s\n", si.mem_total_kb / 1024, si.mem_free_kb / 1024, si.uptime_s, si.screen_w, si.screen_h, si.cpu);
        check("system info", si.mem_total_kb > 0 && si.screen_w > 0);
        check("notification", tk_notify("SDK self-test", "every check ran") == 0);
        check("sound", tk_tone(660, 50) == 0);
    } else tk_print("  (not on Tenketsu: system, sound and window checks skipped)\n");

    tk_printf("SDK SELFTEST %s %d/%d\n", pass == total ? "PASSED" : "FAILED", pass, total);
    return pass == total ? 0 : 1;
}
