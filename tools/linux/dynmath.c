/* Dynamic program that actually calls libm, so ld.so has to map more than libc. */
#include <math.h>
#include <stdio.h>
int main(void) {
    double s = sqrt(2.0);
    if (s > 1.414 && s < 1.415) printf("DYN-MATH-OK\n");
    else printf("DYN-MATH-BAD\n");
    return 0;
}
