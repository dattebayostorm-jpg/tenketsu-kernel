/* A normal Linux C program, built with the usual tools: gcc -m32 -static -pthread cprog.c
   Nothing here is written for Tenketsu: it uses glibc (printf, malloc, stdio files, opendir, pthreads, time).
   It checks each feature and prints a score; CI runs it inside Tenketsu from a FAT32 USB disk. */
#include <dirent.h>
#include <errno.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static int pass, total;
static void check(const char *what, int ok) {
    total++; if (ok) pass++;
    printf("  [%s] %s\n", ok ? " ok " : "FAIL", what);
}
static __thread int tls_value;                     /* each thread has its own copy (TLS via set_thread_area) */
static long shared_sum;
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static void *worker(void *arg) {
    int id = (int)(long)arg; tls_value = id * 1000;
    long local = 0; for (int i = 1; i <= 10000; i++) local += i;
    pthread_mutex_lock(&mu); shared_sum += local; pthread_mutex_unlock(&mu);
    return (void *)(long)(tls_value == id * 1000);
}
static int cmp(const void *a, const void *b) { return *(const int *)a - *(const int *)b; }

int main(int argc, char **argv) {
    printf("Hello from glibc on Tenketsu! argc=%d\n", argc);
    for (int i = 0; i < argc; i++) printf("  argv[%d] = %s\n", i, argv[i]);
    check("arguments passed", argc == 3 && strcmp(argv[1], "hello") == 0 && atoi(argv[2]) == 42);
    check("environment (HOME)", getenv("HOME") != NULL);

    double x = sqrt(2.0) * 3.0;                    /* x87 / SSE floating point */
    char fb[64]; snprintf(fb, sizeof fb, "%.4f", x);
    printf("  sqrt(2)*3 = %s, pi ~ %.5f\n", fb, acos(-1.0));
    check("floating point printf", strcmp(fb, "4.2426") == 0);

    char *small = malloc(100); strcpy(small, "small block");
    size_t big_n = 8u * 1024 * 1024; unsigned char *big = malloc(big_n);   /* > 128 KB: glibc uses mmap */
    int bigok = big != NULL; if (big) { for (size_t i = 0; i < big_n; i += 4096) big[i] = (unsigned char)i; for (size_t i = 0; i < big_n; i += 4096) if (big[i] != (unsigned char)i) bigok = 0; }
    check("malloc small (brk)", small && strcmp(small, "small block") == 0);
    check("malloc 8 MB (mmap)", bigok);
    free(big); free(small);

    int arr[] = { 9, 3, 7, 1, 8, 2 }; qsort(arr, 6, sizeof arr[0], cmp);
    check("qsort", arr[0] == 1 && arr[5] == 9);

    mkdir("/home", 0755);
    check("mkdir", mkdir("/home/ctest", 0755) == 0 || errno == EEXIST);
    FILE *f = fopen("/home/ctest/notes.txt", "w");
    check("fopen for writing", f != NULL);
    if (f) { for (int i = 0; i < 100; i++) fprintf(f, "line %d of the test file\n", i); fclose(f); }
    struct stat st; int sr = stat("/home/ctest/notes.txt", &st);
    printf("  notes.txt is %ld bytes\n", sr == 0 ? (long)st.st_size : -1L);
    check("stat size", sr == 0 && st.st_size > 2000);
    f = fopen("/home/ctest/notes.txt", "r"); char line[128] = ""; int lines = 0;
    if (f) { while (fgets(line, sizeof line, f)) lines++; fclose(f); }
    check("read the file back (100 lines)", lines == 100);
    f = fopen("/home/ctest/notes.txt", "a"); if (f) { fputs("appended\n", f); fclose(f); }
    struct stat st2; stat("/home/ctest/notes.txt", &st2);
    check("append", st2.st_size == st.st_size + 9);

    check("chdir + getcwd", chdir("/home/ctest") == 0 && getcwd(line, sizeof line) && strcmp(line, "/home/ctest") == 0);
    check("relative open", access("notes.txt", F_OK) == 0);
    DIR *d = opendir("."); int found = 0;
    if (d) { struct dirent *e; while ((e = readdir(d))) if (strcmp(e->d_name, "notes.txt") == 0) found = 1; closedir(d); }
    check("opendir / readdir", found);
    check("rename", rename("notes.txt", "renamed.txt") == 0 && access("renamed.txt", F_OK) == 0);
    check("unlink", unlink("renamed.txt") == 0 && access("renamed.txt", F_OK) != 0);

    FILE *u = fopen("/usb/readme.txt", "r"); char ub[64] = "";
    if (u) { if (!fgets(ub, sizeof ub, u)) ub[0] = 0; fclose(u); }
    printf("  /usb/readme.txt: %s", ub[0] ? ub : "(missing)\n");
    check("read a file on the USB disk", strncmp(ub, "Tenketsu USB test", 17) == 0);
    FILE *nw = fopen("/usb/cprog-w.txt", "w");
    int wok = nw && fputs("ok\n", nw) >= 0;
    if (nw) fclose(nw);
    if (wok) unlink("/usb/cprog-w.txt");
    check("write and remove a file on the USB disk", wok && access("/usb/cprog-w.txt", F_OK) != 0);

    time_t now = time(NULL); struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0); usleep(200000); clock_gettime(CLOCK_MONOTONIC, &t1);
    long ms = (t1.tv_sec - t0.tv_sec) * 1000 + (t1.tv_nsec - t0.tv_nsec) / 1000000;
    printf("  time() = %ld, usleep(200 ms) took %ld ms\n", (long)now, ms);
    check("time is after 2025", now > 1735689600);
    check("sleep about 200 ms", ms >= 180 && ms <= 400);

    pthread_t th[4]; int tok = 1;
    tls_value = 7;
    for (long i = 0; i < 4; i++) if (pthread_create(&th[i], NULL, worker, (void *)(i + 1))) tok = 0;
    for (int i = 0; i < 4; i++) { void *r = 0; pthread_join(th[i], &r); if (!r) tok = 0; }
    printf("  4 threads summed %ld (want %ld)\n", shared_sum, 4L * 50005000L);
    check("pthreads + mutex", shared_sum == 4L * 50005000L);
    check("thread-local storage", tok && tls_value == 7);

    printf("GLIBC TEST %s %d/%d\n", pass == total ? "PASSED" : "FAILED", pass, total);
    return pass == total ? 0 : 1;
}
