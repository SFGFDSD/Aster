/* Independent ring-3 quota and commit regression. With 384 MiB RAM this
 * cannot work if the implementation keeps an entire 512 MiB volume in RAM. */
#define _GNU_SOURCE
#include <fcntl.h>
#include <sys/statfs.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <errno.h>
#include "../api.h"
#define D "/home/aster/Documents/"
#define MB (1UL << 20)
static long call(long n, long a, long b, long c, long d) {
    register long d4 __asm__("r10") = d;
    long v;
    __asm__ volatile("syscall" : "=a"(v) : "a"(n), "D"(a), "S"(b), "d"(c), "r"(d4) : "rcx", "r11", "memory");
    return v;
}
#define s(n, a, b, c) call(SYS_##n, (long)(a), (long)(b), (long)(c), 0)
#define info() call(AS_QUERY, (long)&hw, sizeof hw, ASTER_INFO_VERSION, 0)
#define log(m) s(write, 2, m "\n", sizeof(m))
static void done(void) {
    call(AS_POWER, 0, 1, 0, 0);
    while (1) {
    }
}
#define check(c)                                                                                             \
    do {                                                                                                     \
        if (!(c)) {                                                                                          \
            log("FAIL " #c);                                                                                 \
            done();                                                                                          \
        }                                                                                                    \
    } while (0)
static Info hw;
static Volume volumes[2];
static int make(char *n) {
    return s(open, n, O_RDWR | O_CREAT | O_EXCL, 0600);
}
__attribute__((force_align_arg_pointer)) void _start(void) {
    struct statfs v;
    check(info() == 0);
    check(call(AS_VOLUMES, (long)volumes, 2, 0, 0) == 2 && volumes[0].flags == (VOL_READ | VOL_PERSIST) &&
          volumes[1].capacity == 512 * MB && volumes[1].max_file == 512 * MB &&
          volumes[1].rollback == 512 * MB && volumes[1].metadata == 6299648);
    if (hw.fs_generation) {
        char t = 0;
        check(hw.fs_entries == 4096 && hw.fs_alloc == 512 * MB);
        int a = s(open, D "huge", O_RDONLY, 0);
        check(a >= 0);
        check(s(lseek, a, -1, 2) == 512 * MB - 1 && s(read, a, &t, 1) == 1 && t == 'X');
        check(s(write, a, "Y", 1) == -EBADF);
        check(s(open, D "kept", O_RDONLY, 0) >= 0);
        check(s(rmdir, D "n0088", 0, 0) == 0);
        check(s(unlink, D "huge", 0, 0) == 0);
        check(!s(sync, 0, 0, 0));
        check(info() == 0 && hw.fs_alloc == 0 && hw.fs_entries == 4094);
        check(s(lseek, a, -1, 2) == 512 * MB - 1 && s(read, a, &t, 1) == 1 && t == 'X');
        check(!s(close, a, 0, 0));
        log("PASS cold 4096 entries / 512 MiB, release");
        done();
    }
    int a = make(D "huge");
    check(a >= 0);
    int empty = make(D "kept");
    check(empty >= 0);
    for (int q = 0; q < 5; q++) {
        int n = ((int[]){0, 1, 4095, 4096, 4097})[q];
        check(s(ftruncate, a, n, 0) == 0);
        check(s(statfs, D, &v, 0) == 0 && v.f_bavail == 131072 - ((n + 4095) / 4096));
    }
    check(!s(ftruncate, a, 512 * MB - 4096, 0));
    check(s(write, empty, "OK", 2) == 2);
    int newer = make("/tmp/.as-save-full");
    check(newer >= 0 && !s(ftruncate, newer, 4097, 0));
    check(s(rename, "/tmp/.as-save-full", D "kept", 0) == -ENOSPC);
    int before = s(open, D "kept", O_RDONLY, 0);
    char prior[4] = {};
    check(before >= 0 && s(read, before, prior, sizeof prior) == 2 && prior[0] == 'O' && prior[1] == 'K');
    check(!s(close, before, 0, 0) && !s(ftruncate, empty, 0, 0));
    log("PASS failed replacement, reopened 2 original bytes");
    check(s(ftruncate, a, 512 * MB, 0) == 0 && s(lseek, a, -1, 2) == 512 * MB - 1 &&
          s(write, a, "X", 1) == 1);
    check(s(write, empty, "Y", 1) == -ENOSPC);
    int tmp = make("/tmp/.as-save-sample");
    check(tmp >= 0 && s(write, tmp, "Y", 1) == 1);
    check(s(rename, "/tmp/.as-save-sample", D "kept", 0) == -ENOSPC);
    struct stat st;
    check(s(stat, D "kept", &st, 0) == 0 && st.st_size == 0);
    log("PASS preserved old file on ENOSPC");
    int f = s(open, D "huge", O_RDWR, 0);
    check(f >= 0);
    check(s(flock, a, LOCK_EX | LOCK_NB, 0) == 0 && s(flock, f, LOCK_SH | LOCK_NB, 0) == -EAGAIN);
    check(s(flock, a, LOCK_UN, 0) == 0 && s(flock, f, LOCK_SH | LOCK_NB, 0) == 0);
    log("PASS advisory flock conflict");
    for (int i = 0; i < 4094; i++) {
        char name[] = D "n0000";
        int a = i;
        for (int j = 2; j < 6; j++) {
            name[sizeof name - j] = '0' + a % 10;
            a /= 10;
        }
        check(!s(mkdir, name, 0700, 0));
    }
    check(s(mkdir, D "extra", 0700, 0) == -ENOSPC);
    check(s(statfs, D, &v, 0) == 0 && !v.f_ffree && !v.f_bavail);
    log("PASS allocation 512 MiB including holes, 4096 entries");
    check(!s(fsync, a, 0, 0));
    log("PASS published full root");
    done();
}
