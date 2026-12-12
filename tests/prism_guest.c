/* Freestanding ring-3 regression, only ever installed in a throwaway image.
 * Deliberately exercise the ABI without glibc or the desktop. */
#include <errno.h>
#include <fcntl.h>
#include <sys/syscall.h>
#include "../api.h"

#define ROOT "/home/aster/Documents/"
#define MARK ROOT "state"
#define BODY ROOT "data"
#define TMP "/tmp/incoming"
#define PAGE 4096L
#define LIMIT (((32768L - 97L) / 8L) * PAGE)
static long call(long n, long a, long b, long c) {
    long value;
    __asm__ volatile("syscall" : "=a"(value) : "a"(n), "D"(a), "S"(b), "d"(c) : "rcx", "r11", "memory");
    return value;
}
#define sys(n, a, b, c) call(SYS_##n, (long)(a), (long)(b), (long)(c))
#define say(s) sys(write, 2, s "\n", sizeof(s))
#define test(e)                                                                                              \
    do {                                                                                                     \
        if (!(e)) {                                                                                          \
            say("[prism-test] FAIL: " #e);                                                                   \
            stop();                                                                                          \
        }                                                                                                    \
    } while (0)
static void stop(void) {
    call(AS_POWER, 0, 0, 0);
    for (;;)
        __asm__ volatile("pause");
}
static long create(const char *name) {
    return sys(open, name, O_CREAT | O_EXCL | O_RDWR, 0600);
}
static void check_name(const char *name, char expected) {
    char ch = 0;
    long fd = sys(open, name, O_RDONLY, 0);
    test(fd >= 0);
    test(sys(read, fd, &ch, 1) == 1 && ch == expected);
    test(sys(close, fd, 0, 0) == 0);
}
static void inspect(long file) {
    char tag, data;
    test(sys(read, file, &tag, 1) == 1);
    long payload = sys(open, BODY, O_RDONLY, 0);
    test(payload >= 0);
    long size = sys(lseek, payload, 0, 2);
    test((tag == 'A' && size == LIMIT - PAGE) || (tag == 'B' && size == PAGE + 1));
    test(sys(lseek, payload, 0, 0) == 0);
    test(sys(read, payload, &data, 1) == 1 && data == 'x');
    test(sys(read, payload, &data, 1) == 1 && data == 0);
    test(sys(lseek, payload, -1, 2) == size - 1);
    test(sys(read, payload, &data, 1) == 1 && data == tag);
    test(create(ROOT "new") == -ENOSPC);
    if (tag == 'A')
        say("[prism-test] PASS read A: full area, 96 entries");
    else
        say("[prism-test] PASS read B: 2 pages plus tag, 96 entries");
}
__attribute__((force_align_arg_pointer)) void _start(void) {
    Info info;
    test(call(AS_INFO, (long)&info, 0, 0) >= 0 && info.fs_max == LIMIT);
    long marker = sys(open, MARK, O_RDONLY, 0);
    if (marker >= 0) {
        inspect(marker);
        stop();
    }
    test(marker == -ENOENT);
    /* The on-disk name has 480 bytes including the final NUL. */
    char path[481] = ROOT;
    for (int i = sizeof(ROOT) - 1; i < 480; i++)
        path[i] = 'a';
    test(create(path) == -ENAMETOOLONG);
    path[479] = 0;
    /* Keep handles open: closing the last descriptor of a document
     * publishes a dirty bank as well. Only the two fsyncs should commit. */
    test(create(path) >= 0);
    test(sys(unlink, path, 0, 0) == 0);
    marker = create(MARK);
    test(marker >= 0 && sys(write, marker, "A", 1) == 1);
    long body = create(BODY);
    test(body >= 0 && sys(write, body, "x", 1) == 1);
    test(sys(ftruncate, body, LIMIT - PAGE, 0) == 0);
    test(sys(ftruncate, body, LIMIT - PAGE + 1, 0) == -ENOSPC);
    test(sys(lseek, body, -1, 2) == LIMIT - PAGE - 1);
    test(sys(write, body, "A", 1) == 1);
    test(sys(write, body, "!", 1) == -ENOSPC);
    long tmp = create(TMP);
    test(tmp >= 0 && sys(write, tmp, "B", 1) == 1);
    test(sys(ftruncate, tmp, PAGE + 1, 0) == 0);
    test(sys(rename, TMP, MARK, 0) == -ENOSPC);
    check_name(TMP, 'B');
    check_name(MARK, 'A');
    char name[] = ROOT "f00";
    for (int i = 0; i < 94; i++) {
        name[sizeof name - 3] = '0' + i / 10;
        name[sizeof name - 2] = '0' + i % 10;
        test(create(name) >= 0);
    }
    test(create(ROOT "one-too-many") == -ENOSPC);
    test(sys(mkdir, ROOT "dir", 0700, 0) == -ENOSPC);
    test(sys(ftruncate, tmp, 1, 0) == 0);
    test(sys(fsync, body, 0, 0) == 0);
    test(sys(rename, TMP, MARK, 0) == 0);
    check_name(MARK, 'B');
    test(sys(ftruncate, body, PAGE + 1, 0) == 0);
    test(sys(lseek, body, PAGE, 0) == PAGE);
    test(sys(write, body, "B", 1) == 1);
    test(sys(fsync, tmp, 0, 0) == 0);
    say("[prism-test] PASS limits, rename, sparse file and commits A/B");
    stop();
}
