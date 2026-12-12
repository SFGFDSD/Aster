/* Cold and warm runs on the production kernel. Hold the batch open until a
 * sync barrier so that there are 1000 files, not 1000 independent commits. */
#define _GNU_SOURCE
#include <fcntl.h>
#include <sys/syscall.h>
#include <sys/stat.h>
#include <errno.h>
#include "../api.h"
#define DIRNAME "/home/aster/Documents/千叶"
static long call(long n, long a, long b, long c, long d) {
    register long four __asm__("r10") = d;
    long result;
    __asm__ volatile("syscall"
                     : "=a"(result)
                     : "a"(n), "D"(a), "S"(b), "d"(c), "r"(four)
                     : "rcx", "r11", "memory");
    return result;
}
#define go(n, a, b, c) call(SYS_##n, (long)(a), (long)(b), (long)(c), 0)
#define log(s) go(write, 2, s "\n", sizeof(s))
static void off(void) {
    call(AS_POWER, 0, 0, 0, 0);
    for (;;) {
    }
}
#define require(q)                                                                                           \
    do {                                                                                                     \
        if (!(q)) {                                                                                          \
            log("FAIL " #q);                                                                                 \
            off();                                                                                           \
        }                                                                                                    \
    } while (0)
static Info hw;
#define update() require(!call(AS_QUERY, (long)&hw, sizeof hw, ASTER_INFO_VERSION, 0))
static char *filename(int k) {
    static char path[] = DIRNAME "/作品0000.txt";
    for (int j = 0; j < 4; j++) {
        path[sizeof path - 6 - j] = '0' + k % 10;
        k /= 10;
    }
    return path;
}
__attribute__((force_align_arg_pointer)) void _start(void) {
    update();
    int cold = hw.fs_generation, fd = -1;
    uint64_t first = 0;
    if (!cold)
        require(!go(mkdir, DIRNAME, 0700, 0));
    for (int i = 0; i < 1000; i++) {
        char *p = filename(i);
        fd = go(open, p, cold ? O_RDONLY : O_CREAT | O_EXCL | O_RDWR, 0600);
        require(fd >= 0);
        if (!cold)
            require(go(write, fd, &i, sizeof i) == sizeof i);
        else {
            int v;
            require(go(read, fd, &v, sizeof v) == sizeof v && v == i);
        }
        struct stat st;
        require(!go(stat, p, &st, 0) && st.st_size == 4 && st.st_blocks == 8 && st.st_ino > first);
        first = st.st_ino;
    }
    int d = go(open, DIRNAME, O_DIRECTORY, 0);
    Usage count;
    require(d >= 0 && !call(AS_DISKUSE, d, (long)&count, 0, 0));
    require(count.files == 1000 && count.logical == 4000 && count.allocated == 4096000);
    update();
    require(hw.fs_entries == 1001 && hw.fs_alloc == 4096000);
    require(!go(sync, 0, 0, 0));
    update();
    require(hw.fs_generation == 1);
    if (cold) {
        log("PASS cold 1000 payloads, paths, ids and allocated blocks");
    } else {
        log("PASS wrote 1000 files in one commit");
    }
    off();
}
