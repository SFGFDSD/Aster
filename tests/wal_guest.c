/* Ring 3 exercise for the backing services used by native IndexedDB.
 * Synthetic store on a throwaway two-file boot volume. No GTK or WebKit. */
#define _GNU_SOURCE
#include <fcntl.h>
#include <sys/syscall.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include <errno.h>
#include "../api.h"
#define D "/home/aster/Documents"
#define SET D "/.aster"
#define DB D AS_INDEX_PREFIX "101"
#define V DB "/v1"
#define PUBLIC D "/IndexedDB.sqlite3-shm"
#define MAP V "/IndexedDB.sqlite3-shm"
#define LOG V "/IndexedDB.sqlite3-wal"
#define MAIN V "/IndexedDB.sqlite3"
static long raw(long n, long a, long b, long c, long d, long e, long f) {
    register long p4 __asm__("r10") = d;
    register long p5 __asm__("r8") = e;
    register long p6 __asm__("r9") = f;
    long r;
    __asm__ volatile("syscall"
                     : "=a"(r)
                     : "a"(n), "D"(a), "S"(b), "d"(c), "r"(p4), "r"(p5), "r"(p6)
                     : "rcx", "r11", "memory");
    return r;
}
#define sys(n, a, b, c) raw(SYS_##n, (long)(a), (long)(b), (long)(c), 0, 0, 0)
#define log(m) sys(write, 2, m "\n", sizeof(m))
#define clean(id, k) raw(AS_CLEAN_WEB, id, k, 0, 0, 0, 0)
#define query() raw(AS_QUERY, (long)&hw, sizeof hw, ASTER_INFO_VERSION, 0, 0, 0)
#define require(x)                                                                                           \
    do {                                                                                                     \
        if (!(x)) {                                                                                          \
            log("FAIL " #x);                                                                                 \
            finish(1);                                                                                       \
        }                                                                                                    \
    } while (0)
static Info hw;
static void finish(int f) {
    raw(AS_POWER, 0, f, 0, 0, 0, 0);
    for (;;) {
    }
}
static int create(const char *p) {
    int fd = sys(open, p, O_CREAT | O_EXCL | O_RDWR, 0600);
    require(fd >= 0);
    return fd;
}
static void exists(const char *p, int ok) {
    struct stat st;
    require(sys(stat, p, &st, 0) == (ok ? 0 : -ENOENT));
}
static void put(const char *p) {
    int fd = create(p);
    require(sys(write, fd, "abc", 3) == 3);
    require(!sys(close, fd, 0, 0));
}
static long map(int fd, int mode) {
    return raw(SYS_mmap, 0, 4096, mode, MAP_SHARED, fd, 0);
}
static unsigned char from[8781], to[8781];
__attribute__((force_align_arg_pointer)) void _start(void) {
    require(!query());
    if (!hw.fs_generation) {
        require(!sys(mkdir, SET, 0700, 0));
        require(!sys(mkdir, DB, 0700, 0));
        require(!sys(mkdir, V, 0700, 0));
        int f = create(PUBLIC);
        require(!sys(ftruncate, f, 4096, 0));
        require(map(f, PROT_READ | PROT_WRITE) == -EACCES);
        long ro = map(f, PROT_READ);
        require(ro > 0);
        require(sys(mprotect, ro, 4096, PROT_READ | PROT_WRITE) == -EACCES);
        require(!sys(munmap, ro, 4096, 0));
        put(LOG);
        put(SET "/State-101");
        put(SET "/State-1010");
        put(SET "/Source-101");
        require(!sys(mkdir, D AS_INDEX_PREFIX "1010", 0700, 0));
        int main = create(MAIN);
        require(!sys(ftruncate, main, 4096, 0));
        require(map(main, PROT_WRITE) == -EACCES);
        require(!sys(close, main, 0, 0));
        require(!query());
        int n = hw.fs_entries, b = hw.fs_alloc;
        int g = create(MAP);
        require(!sys(ftruncate, g, 32768, 0));
        long one = map(g, PROT_WRITE | PROT_READ), two = map(g, PROT_READ);
        require(one > 0 && two > 0);
        *(volatile char *)one = 42;
        require(*(volatile char *)two == 42);
        require(!query() && hw.fs_entries == n && hw.fs_alloc == b);
        require(sys(rename, MAP, V "/out", 0) == -EXDEV);
        require(sys(rename, V, DB "/moved", 0) == -EBUSY);
        require(!sys(close, g, 0, 0));
        require(clean(101, WEB_DATA) == -EBUSY);
        exists(LOG, 1);
        exists(SET "/State-101", 1);
        int dir = sys(open, DB, O_RDONLY | O_DIRECTORY, 0);
        Usage u;
        require(dir >= 0 && !raw(AS_DISKUSE, dir, (long)&u, 0, 0, 0, 0));
        require(u.allocated == 8192 && u.files == 2 && u.logical == 4099);
        require(!sys(close, dir, 0, 0));
        require(!sys(mkdir, AS_WEB_TMP "7", 0700, 0));
        put(AS_WEB_TMP "7/cache");
        require(!clean(7, WEB_SCRATCH));
        exists(AS_WEB_TMP "7", 0);
        int src = create("/tmp/blob"), dst = create(V "/1.blob");
        for (int i = 0; i < sizeof from; i++)
            from[i] = (i * 37) ^ 5;
        require(sys(write, src, from, sizeof from) == sizeof from);
        long a = 0, bpos = 4097;
        require(raw(SYS_sendfile, dst, src, (long)&a, 4097, 0, 0) == 4097 && a == 4097);
        require(raw(SYS_copy_file_range, src, (long)&a, dst, (long)&bpos, sizeof from, 0) ==
                sizeof from - 4097);
        require(a == sizeof from && bpos == a && sys(lseek, dst, 0, SEEK_CUR) == 4097);
        require(sys(lseek, src, 0, SEEK_CUR) == sizeof from);
        require(raw(SYS_sendfile, dst, src, -1, 1, 0, 0) == -EFAULT);
        require(raw(SYS_copy_file_range, src, 0, dst, 0, 1, 1) == -EINVAL);
        require(!sys(fsync, dst, 0, 0));
        log("PASS shared volatile index, durable main and WAL, safe copy offsets, busy rejected");
    } else {
        exists(PUBLIC, 1);
        exists(LOG, 1);
        exists(MAIN, 1);
        exists(MAP, 0);
        int fd = sys(open, V "/1.blob", O_RDONLY, 0);
        require(fd >= 0 && sys(read, fd, to, sizeof to) == sizeof to);
        for (int i = 0; i < sizeof to; i++)
            require(to[i] == (unsigned char)((i * 37) ^ 5));
        require(clean(101, WEB_REMOVE) == -EBUSY);
        exists(SET "/State-101", 1);
        require(!sys(close, fd, 0, 0));
        require(!query());
        int gen = hw.fs_generation;
        require(!clean(101, WEB_DATA));
        require(!query() && hw.fs_generation == gen + 1);
        exists(DB, 0);
        exists(LOG, 0);
        exists(SET "/State-101", 0);
        exists(SET "/Source-101", 1);
        require(!clean(101, WEB_REMOVE));
        exists(SET "/Source-101", 0);
        exists(PUBLIC, 1);
        exists(SET "/State-1010", 1);
        exists(D AS_INDEX_PREFIX "1010", 1);
        log("PASS cold WAL, 8781 blob bytes, targeted clear and source receipt removal");
    }
    finish(0);
}
