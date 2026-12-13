/* A minimal diagnostic for a disposable kernel-only disk. Requires the lab
 * driver. No private host: only a fresh, isolated X display with test text. */
#include <sys/syscall.h>
#include <time.h>
#include "../api.h"
static long call(long n, long a, long b, long c) {
    long result;
    __asm__ volatile("syscall" : "=a"(result) : "a"(n), "D"(a), "S"(b), "d"(c) : "rcx", "r11", "memory");
    return result;
}
#define go(n, a, b, c) call(n, (long)(a), (long)(b), (long)(c))
#define say(s) go(SYS_write, 2, s "\n", sizeof(s))
static void end(void) {
    go(AS_POWER, 0, 0, 0);
    for (;;) {
    }
}
#define check(x)                                                                                             \
    do {                                                                                                     \
        if (!(x)) {                                                                                          \
            say("FAIL: " #x);                                                                                \
            end();                                                                                           \
        }                                                                                                    \
    } while (0)
static HostLink l;
static Info i;
static uint16_t text[65536];
static const uint16_t reply[] = u"Aster 灯廊\r\n09 🙂";
static const uint16_t expected[] = u"Host 天空\r\nHi ⭐";
static void size(int x, int y) {
    check(!go(AS_RESOLUTION, x, y, 0));
    check(!go(AS_QUERY, &i, sizeof i, ASTER_INFO_VERSION));
    check(i.width == x && i.height == y);
}
__attribute__((force_align_arg_pointer)) void _start(void) {
    check(!go(AS_LINK, &l, sizeof l, 0));
    check(l.flags & LINK_MODE);
    check(go(AS_RESOLUTION, 3870, 810, 0) < 0);
    check(go(AS_RESOLUTION, 800, 599, 0) < 0);
    check(go(AS_HOSTTEXT, TEXT_SEND, reply, sizeof reply) < 0);
    if (!(l.flags & LINK_HOST)) {
        size(1920, 1080);
        size(2560, 1440);
        check(go(AS_RESOLUTION, 1366, 768, 0) < 0);
        size(1360, 768);
        size(800, 600);
        size(1280, 800);
        check(go(AS_HOSTTEXT, TEXT_BEGIN, 0, 0) < 0);
        say("PASS no-host modes");
        end();
    }
    check(l.flags & LINK_MOUSE);
    check(l.flags & LINK_FIT);
    check(!go(AS_HOSTTEXT, TEXT_BEGIN, 0, 0));
    int current = 0, sent = 0, took = 0, ack = 0, clicked = 0, reopened = 0;
    for (int j = 0; j < 14000; j++) {
        struct timespec pause = {.tv_nsec = 12500000};
        go(SYS_nanosleep, &pause, 0, 0);
        Event e;
        while (go(AS_EVENT, &e, 0, 0) == 1) {
            if (e.type == 3 && e.buttons == 1 && e.x == 591 && e.y == 317) {
                clicked = 1;
                say("at 591,317");
            }
            if (e.type == 2 && e.down && e.code == 31) {
                check(!go(AS_HOSTTEXT, TEXT_SEND, reply, sizeof reply));
                sent = 1;
                say("text offered");
                /* While the test host requests UTF-8, do not call AS_LINK at
                 * all. Under software emulation a frame can take longer than
                 * the host data-request deadline. The kernel must still serve
                 * an offer already authorized by pid 1. */
                struct timespec gap = {.tv_sec = 12};
                check(!go(SYS_nanosleep, &gap, 0, 0));
                say("polling resumed");
            }
            if (e.type == 2 && e.down && e.code == 1)
                end();
        }
        check(!go(AS_LINK, &l, sizeof l, 0));
        check(l.text_state != TEXT_ERROR);
        if (current != l.hint_serial) {
            size(l.hint_w, l.hint_h);
            current = l.hint_serial;
        }
        if (l.text_state == TEXT_READY && !ack) {
            ack = 1;
            say("text ready");
        }
        if (l.text_in && !took) {
            long n = go(AS_HOSTTEXT, TEXT_TAKE, text, sizeof text);
            check(n == sizeof expected);
            for (int k = 0; k < n / 2; k++)
                check(text[k] == expected[k]);
            took = 1;
            say("text received");
        }
        if (sent && !reopened) {
            check(l.text_out > 0);
            say("PASS service while user interface asleep");
        }
        if (sent && l.text_out && took && clicked && !reopened) {
            reopened = 1;
            check(!go(AS_HOSTTEXT, TEXT_END, 0, 0));
            say("text disabled");
        } else if (reopened == 1 && !go(AS_HOSTTEXT, TEXT_BEGIN, 0, 0)) {
            reopened = 2;
        } else if (reopened == 2 && l.text_state == TEXT_READY) {
            check(!go(AS_HOSTTEXT, TEXT_END, 0, 0));
            check(!l.text_error);
            say("PASS mode pointer UTF16 disconnect and reopen");
            end();
        }
    }
    say("FAIL lab timeout");
    end();
}
