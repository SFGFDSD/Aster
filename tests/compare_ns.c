/* Separate host process, no VM API, no attachment. Does this build's IPRT
   timestamp fall in the CLOCK_MONOTONIC brackets in this namespace? */
#define _POSIX_C_SOURCE 200809L
#include <stdint.h>
#include <stdio.h>
#include <time.h>
extern uint64_t RTTimeNanoTS(void);
extern int RTR3InitExe(int, char ***, unsigned);
static uint64_t mono(void) {
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t))
        return 0;
    return (uint64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}
int main(int argc, char **argv) {
    if (RTR3InitExe(argc, &argv, 0))
        return 2;
    int misses = 0;
    for (int n = 0; n < 128; n++) {
        uint64_t a = mono(), b = RTTimeNanoTS(), c = mono();
        if (a == 0 || c < a || b < a || c < b)
            ++misses;
        printf("%llu %llu %llu\n", (unsigned long long)a, (unsigned long long)b, (unsigned long long)c);
    }
    fprintf(stderr, "Local time-base comparison: %d outside 128 brackets\n", misses);
    return !!misses;
}
