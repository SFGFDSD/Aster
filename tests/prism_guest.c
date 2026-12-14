/* Independent user-mode tests: normal system disk never passed to this program. */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <sys/syscall.h>
#include <sys/statfs.h>
#include <sys/stat.h>
#include <time.h>
#include <sys/utsname.h>
#include "../api.h"
#define D "/home/aster/Documents/"
#define OLD D "作品"
#define NEW D "改名"
#define NOTE "/test.txt"
#define MB 1048576L
#ifdef FAULT_GUEST
#define LAPS 1
#else
#define LAPS 1024
#endif
static long call(long n, long a, long b, long c, long d) {
    register long param __asm__("r10") = d;
    long value;
    __asm__ volatile("syscall"
                     : "=a"(value)
                     : "a"(n), "D"(a), "S"(b), "d"(c), "r"(param)
                     : "rcx", "r11", "memory");
    return value;
}
#define sys(n, a, b, c) call(SYS_##n, (long)(a), (long)(b), (long)(c), 0)
#define say(s) sys(write, 2, s "\n", sizeof(s))
static void stop(void) {
    call(AS_POWER, 0, 1, 0, 0);
    for (;;)
        __asm__ volatile("pause");
}
#define test(e)                                                                                              \
    do {                                                                                                     \
        if (!(e)) {                                                                                          \
            say("FAIL: " #e);                                                                                \
            stop();                                                                                          \
        }                                                                                                    \
    } while (0)
/* Compare through the NUL. This test is freestanding and the fixed utsname
 * fields are longer than the expected literals, including their NULs. */
static int literal(const char *field, const char *value) {
    while (*value)
        if (*field++ != *value++)
            return 0;
    return *field == 0;
}
static int make(const char *p) {
    return sys(open, p, O_CREAT | O_EXCL | O_RDWR, 0644);
}
static int basic(int fd, long stamp) {
    struct statx m;
    register long flags __asm__("r10") = STATX_BASIC_STATS;
    register struct statx *out __asm__("r8") = &m;
    long ret;
    __asm__ volatile("syscall"
                     : "=a"(ret)
                     : "a"(SYS_statx), "D"((long)fd), "S"(""), "d"(AT_EMPTY_PATH), "r"(flags), "r"(out)
                     : "memory", "rcx", "r11");
    return !ret && (m.stx_mask & STATX_BASIC_STATS) == STATX_BASIC_STATS && !(m.stx_mask & STATX_BTIME) &&
           m.stx_mtime.tv_sec == stamp && m.stx_dev_minor == 2;
}
static char large[65536];
__attribute__((force_align_arg_pointer)) void _start(void) {
    Info info;
    struct stat s;
    struct statfs v;
    long ts = 1709222399;
    info.fs_alloc = 123;
    test(!call(AS_INFO, (long)&info, 0, 0, 0) && info.fs_alloc == 123);
    test(call(AS_QUERY, (long)&info, sizeof info - 1, ASTER_INFO_VERSION, 0) == -EINVAL);
    test(call(AS_QUERY, (long)&info, sizeof info, 99, 0) == -EINVAL);
    test(call(AS_QUERY, (long)&info, sizeof info, ASTER_INFO_VERSION, 0) == 0 && info.fs_max == 512 * MB);
    if (info.fs_health == 2) {
        test(make(D "never") == -EROFS);
        say("PASS read-only");
        stop();
    }
    int f = sys(open, NEW NOTE, O_RDONLY, 0);
    if (f >= 0) {
        if (info.fs_health == 1) {
            test(make(D "untouched") == -EROFS);
            test(sys(statfs, D, &v, 0) == 0 && v.f_bavail == 0);
            say("PASS fallback protected");
        }
        char c = 0;
        test(sys(read, f, &c, 1) == 1 && (c == 'A' || c == 'B'));
        test(sys(fstat, f, &s, 0) == 0 && s.st_mtime == ts && s.st_size == 4097);
        test(s.st_atime > 0 && s.st_ctime == 0 && basic(f, ts));
        int g = sys(open, NEW "/media", O_RDONLY, 0);
        test(g >= 0);
        test(sys(lseek, g, -1, 2) == LAPS * 65536L - 1);
        test(sys(read, g, &c + 0, 1) == 1 && c == 'Z');
        test(sys(lseek, f, 0, 0) == 0 && sys(read, f, &c, 1) == 1);
        if (c == 'B')
            say("PASS snapshot-B");
        else
            say("PASS snapshot-A");
        stop();
    }
    struct utsname build;
    test(!sys(uname, &build, 0, 0));
    test(literal(build.sysname, "Aster"));
    test(literal(build.release, "0.12.0-dev.1"));
    test(literal(build.machine, "x86_64"));
    say("PASS uname Aster 0.12.0-dev.1 x86_64");
    test(sys(mkdir, OLD, 0755, 0) == 0);
    test(sys(mkdir, OLD "/空", 0755, 0) == 0);
    f = make(OLD NOTE);
    test(f >= 0);
    test(sys(write, f, "A", 1) == 1);
    test(sys(ftruncate, f, 4097, 0) == 0);
    test(sys(statfs, D, &v, 0) == 0 && v.f_blocks == 131072 && v.f_bavail == 131070 && v.f_ffree == 4093);
    test(sys(ftruncate, f, 512 * MB + 1, 0) == -ENOSPC);
    test(sys(rename, OLD, OLD "/空/内", 0) == -EINVAL);
    test(sys(rename, OLD, NEW, 0) == 0);
    test(sys(stat, OLD NOTE, &s, 0) == -ENOENT && sys(stat, NEW NOTE, &s, 0) == 0);
    struct timespec t[2] = {{ts, 0}, {ts, 0}};
    test(sys(utimensat, AT_FDCWD, NEW NOTE, t) == 0);
    t[0].tv_sec = ts - 10;
    test(sys(utimensat, AT_FDCWD, NEW NOTE, t) == 0);
    test(sys(fstat, f, &s, 0) == 0 && s.st_atime == ts - 10 && s.st_mtime == ts && s.st_ctime > 0 &&
         basic(f, ts));
    say("PASS AS_INFO old boundary, versioned query, statx and distinct time fields");
    int g = make(NEW "/media");
    test(g >= 0);
    large[65535] = 'Z';
    for (int i = 0; i < LAPS; i++) {
        large[0] = i;
        test(sys(write, g, large, sizeof large) == sizeof large);
    }
    test(sys(fsync, f, 0, 0) == 0);
    test(sys(lseek, f, 0, 0) == 0 && sys(write, f, "B", 1) == 1);
    test(sys(utimensat, AT_FDCWD, NEW NOTE, t) == 0);
#ifdef FAULT_GUEST
    test(sys(fsync, f, 0, 0) == -EIO);
    test(make(D "after") == -EROFS);
    say("PASS IO rejected");
    stop();
#else
    test(sys(fsync, f, 0, 0) == 0);
    test(sys(statfs, NEW, &v, 0) == 0 && v.f_bavail == 131072 - 2 - 16384);
    int fd = sys(open, NEW, O_DIRECTORY, 0);
    Usage u;
    test(fd >= 0 && call(AS_DISKUSE, fd, (long)&u, 0, 0) == 0);
    test(u.folders == 1 && u.files == 2 && u.logical == 64 * MB + 4097 && u.allocated == 64 * MB + 8192);
    test(sys(open, "/system/aster", O_WRONLY | O_TRUNC, 0) == -EROFS);
    test(sys(open, NEW NOTE, O_TRUNC | O_RDONLY, 0) == -EACCES);
    test(sys(fsync, -1, 0, 0) == -EBADF);
    say("PASS create");
    stop();
#endif
}
