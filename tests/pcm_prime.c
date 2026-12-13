/* AC'97 startup and idle restart, no WebKit, GStreamer or test hook. This
 * runs as pid 1 on an isolated two-file test disk, never on the desktop.
 * Synthetic stream: four short beeps surrounding a paced stereo tone. */
#include <sys/syscall.h>
#include <time.h>
#include "../api.h"
static long call(long n, long a, long b, long c) {
    long r;
    __asm__ volatile("syscall" : "=a"(r) : "a"(n), "D"(a), "S"(b), "d"(c) : "rcx", "r11", "memory");
    return r;
}
#define go(n, a, b, c) call(n, (long)(a), (long)(b), (long)(c))
#define say(s) go(SYS_write, 2, s "\n", sizeof(s))
static void finish(int ok) {
    if (ok)
        say("[pace] submitted 85440 stereo frames");
    else
        say("[pace] FAIL");
    go(AS_POWER, 0, 0, 0);
    for (;;) {
    }
}
static long stamp(void) {
    struct timespec t;
    if (go(SYS_clock_gettime, CLOCK_MONOTONIC, &t, 0))
        finish(0);
    return t.tv_sec * 1000000000L + t.tv_nsec;
}
static void until(long end) {
    long dt = end - stamp();
    if (dt > 0) {
        struct timespec t = {dt / 1000000000L, dt % 1000000000L};
        if (go(SYS_nanosleep, &t, 0, 0))
            finish(0);
    }
}
static int16_t part[480][2];
static void play(int count, int pitch) {
    /* Exactly 10 ms per part, each containing whole cycles in both channels. */
    for (int i = 0; i < 480; i++) {
        part[i][0] = i * pitch % 48000 < 24000 ? 2700 : -2700;
        part[i][1] = i * (pitch + 300) % 48000 < 24000 ? 2100 : -2100;
    }
    long start = stamp();
    for (int n = 0; n < count; n++) {
        /* Stalls of 25 ms, followed by catch-up to the original clock. */
        int drift = n == 31 || n == 76 || n == 127 ? 25 : 0;
        until(start + (n * 10 + drift) * 1000000L);
        if (go(AS_AUDIO, part, sizeof part, 0) != sizeof part)
            finish(0);
    }
    until(stamp() + 340000000L);
}
__attribute__((force_align_arg_pointer)) void _start(void) {
    Info i;
    if (go(AS_QUERY, &i, sizeof i, ASTER_INFO_VERSION) || !i.pcm || i.played)
        finish(0);
    play(1, 1000);
    play(2, 800);
    play(170, 500);
    play(3, 700);
    play(2, 900);
    finish(!go(AS_QUERY, &i, sizeof i, ASTER_INFO_VERSION) && i.played == 85440);
}
