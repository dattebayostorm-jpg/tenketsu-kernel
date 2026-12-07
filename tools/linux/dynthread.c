/* Dynamic program that uses libpthread (clone + a real thread). */
#include <pthread.h>
#include <stdio.h>
static void *worker(void *arg) {
    (void)arg;
    return (void *)1;
}
int main(void) {
    pthread_t th;
    void *ret = 0;
    if (pthread_create(&th, 0, worker, 0) != 0) { printf("DYN-THREAD-BAD\n"); return 1; }
    if (pthread_join(th, &ret) != 0 || ret != (void *)1) { printf("DYN-THREAD-BAD\n"); return 1; }
    printf("DYN-THREAD-OK\n");
    return 0;
}
