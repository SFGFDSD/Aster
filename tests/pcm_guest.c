/* Ring-3 tone generator for a separate, disposable audio-path probe.
 * Not installed on the Aster desktop disk. No files, libc or media decoder. */
#include <sys/syscall.h>
#include "../api.h"

static long call(long n, long a, long b, long c) {
    long value;
    __asm__ volatile("syscall" : "=a"(value) : "a"(n), "D"(a), "S"(b), "d"(c) : "rcx", "r11", "memory");
    return value;
}
#define log(s) call(SYS_write, 2, (long)s "\n", sizeof(s))
static void stop(void) {
    call(AS_POWER, 0, 0, 0);
    for (;;)
        __asm__ volatile("pause");
}
static int triangle(int sample, int hz) {
    /* 48 kHz, no floating point. Each 100 ms period contains whole cycles. */
    int phase = sample * hz % 48000;
    if (phase > 24000)
        phase = 48000 - phase;
    return (phase - 12000) / 3;
}
static int16_t block[2][4800][2];
__attribute__((force_align_arg_pointer)) void _start(void) {
    Info hw;
    if (call(AS_QUERY, (long)&hw, sizeof hw, ASTER_INFO_VERSION) || !hw.pcm || hw.played) {
        log("[pcm-test] FAIL: need idle AC97");
        stop();
    }
    for (int i = 0; i < 4800; i++) {
        block[0][i][0] = triangle(i, 440);
        block[0][i][1] = triangle(i, 660);
        block[1][i][0] = triangle(i, 880);
        block[1][i][1] = triangle(i, 550);
    }
    log("[pcm-test] stereo 48000 S16LE: L 440 -> 880 Hz, R 660 -> 550 Hz");
    for (int i = 0; i < 24; i++) {
        long n = sizeof block[0];
        if (call(AS_AUDIO, (long)block[i / 12], n, 0) != n) {
            log("[pcm-test] FAIL: PCM write");
            stop();
        }
    }
    /* Let the emulated device and host audio driver drain before ACPI S5. */
    long delay[2] = {1, 0};
    call(SYS_nanosleep, (long)delay, 0, 0);
    if (call(AS_QUERY, (long)&hw, sizeof hw, ASTER_INFO_VERSION) || hw.played != 115200)
        log("[pcm-test] FAIL: frame counter");
    else
        log("[pcm-test] PASS: guest submitted 115200 stereo frames");
    stop();
}
