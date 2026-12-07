/* Dynamic (not -static) i386 program. CI copies ld-linux.so.2 and libc onto the disk, then runs this. */
#include <stdio.h>
int main(void) {
    printf("DYN-HELLO-OK\n");
    return 0;
}
