/* A normal 32-bit Windows console program (built with MinGW). The same .exe runs on real Windows. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
int main(int argc, char **argv) {
    printf("Hello from a real Windows .exe!\n");
    printf("Built for 32-bit Windows; running on Tenketsu OS.\n\n");
    printf("arguments (%d):", argc);
    for (int i = 0; i < argc; i++) printf(" [%s]", argv[i]);
    printf("\n");
    char name[64]; DWORD n = sizeof(name);
    if (GetComputerNameA(name, &n)) printf("computer name : %s\n", name);
    SYSTEMTIME t; GetLocalTime(&t);
    printf("local time    : %04d-%02d-%02d %02d:%02d:%02d\n", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    printf("process id    : %lu\n", (unsigned long)GetCurrentProcessId());
    printf("uptime        : %lu ms\n", (unsigned long)GetTickCount());
    char *buf = malloc(100);
    strcpy(buf, "malloc + strcpy");
    strcat(buf, " + strcat");
    printf("memory test   : %s (%d chars)\n", buf, (int)strlen(buf));
    free(buf);
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE); DWORD w;
    const char *msg = "kernel32 WriteFile to the console works too\n";
    WriteFile(h, msg, (DWORD)strlen(msg), &w, NULL);
    return 0;
}
