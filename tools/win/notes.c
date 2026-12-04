/* A Windows program that saves a file and reads it back with the C library (fopen/fprintf/fgets). */
#include <stdio.h>
#include <windows.h>
int main(void) {
    SYSTEMTIME t; GetLocalTime(&t);
    FILE *f = fopen("C:\Users\Public\windows-notes.txt", "w");
    if (!f) { printf("could not create the file\n"); return 1; }
    fprintf(f, "This file was written by notes.exe, a Windows program.\n");
    fprintf(f, "Saved on %02d/%02d/%04d at %02d:%02d.\n", t.wDay, t.wMonth, t.wYear, t.wHour, t.wMinute);
    fprintf(f, "Tenketsu OS stores it on its own disk.\n");
    fclose(f);
    printf("saved windows-notes.txt - reading it back:\n\n");
    f = fopen("windows-notes.txt", "r");
    char line[128];
    while (f && fgets(line, sizeof(line), f)) printf("  | %s", line);
    if (f) fclose(f);
    return 0;
}
