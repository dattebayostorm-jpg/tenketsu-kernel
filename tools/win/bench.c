/* A small Windows benchmark: primes, sorting, 64-bit and floating-point maths. */
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <windows.h>
static char sieve[200001];
static int cmp(const void *a, const void *b) { return *(const int *)a - *(const int *)b; }
int main(void) {
    DWORD t0 = GetTickCount();
    int count = 0;
    for (int i = 2; i <= 200000; i++) if (!sieve[i]) { count++; for (int j = i * 2; j <= 200000; j += i) sieve[j] = 1; }
    printf("primes below 200000 : %d\n", count);
    int a[12]; srand(42);
    for (int i = 0; i < 12; i++) a[i] = rand() % 1000;
    qsort(a, 12, sizeof(int), cmp);
    printf("sorted with qsort   :");
    for (int i = 0; i < 12; i++) printf(" %d", a[i]);
    printf("\n");
    long long f0 = 0, f1 = 1;
    for (int i = 0; i < 80; i++) { long long t = f0 + f1; f0 = f1; f1 = t; }
    printf("fibonacci(80)       : %lld\n", f0);
    double pi = 0; for (int k = 0; k < 200000; k++) pi += (k % 2 ? -4.0 : 4.0) / (2 * k + 1);
    printf("pi (Leibniz series) : %.5f\n", pi);
    printf("square root of 2    : %.6f\n", sqrt(2.0));
    printf("time taken          : %lu ms\n", (unsigned long)(GetTickCount() - t0));
    return 0;
}
