#pragma once
#define _GNU_SOURCE
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdarg.h>
#include <string.h>
#include <limits.h>
#include <errno.h>
#include <elf.h>
/* Constants and wire layouts for the application ABI. No host code is linked. */
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/statfs.h>
#include <sys/statvfs.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/epoll.h>
#include <poll.h>
#include <sys/sysinfo.h>
#include <sys/uio.h>
#include <sys/ioctl.h>
#include <sys/utsname.h>
#include <sys/resource.h>
#include <sys/time.h>
#include <sys/syscall.h>
#include <sys/timerfd.h>
#include <sys/eventfd.h>
#include <netinet/in.h>
#include <sched.h>
#include <signal.h>
#include <time.h>
#include <dirent.h>
#include <linux/futex.h>
#include <linux/sched.h>
#include <linux/prctl.h>
#include "../api.h"
typedef uint64_t u64;
typedef int64_t i64;
typedef uint32_t u32;
typedef uint16_t u16;
typedef uint8_t u8;
#define PACK __attribute__((packed))
#define AL(n) __attribute__((aligned(n)))
#define NEVER __attribute__((noreturn))
#define countof(a) (int)(sizeof(a) / sizeof((a)[0]))
#define min(a, b)                                                                                            \
    ({                                                                                                       \
        __auto_type x_ = (a);                                                                                \
        __auto_type y_ = (b);                                                                                \
        x_ < y_ ? x_ : y_;                                                                                   \
    })
#define max(a, b)                                                                                            \
    ({                                                                                                       \
        __auto_type x_ = (a);                                                                                \
        __auto_type y_ = (b);                                                                                \
        x_ > y_ ? x_ : y_;                                                                                   \
    })
#define KB 0xffffffff80000000UL
#define DM 0xffff800000000000UL
#define PAGE 4096UL
#define UP(n) (((u64)(n) + 4095) & ~4095UL)
#define DN(n) ((u64)(n) & ~4095UL)
#define ptr(n) ((void *)(DM + (u64)(n)))
#define phys(p) ((u64)(p) >= KB ? (u64)(p) - KB : (u64)(p) - DM)
#define NS 1000000000UL
#define MS 1000000UL
#define MAXTIME (1UL << 62)
#define UEND 0x800000000000UL
#define USER_OK(addr, n) ((u64)(addr) >= PAGE && (u64)(addr) < UEND && (u64)(n) <= UEND - (u64)(addr))
#define CODE 35
#define DATA 27
#define MAXPROC 26
#define MAXTASK 264
#define STACK 65536
#define MAXFD 1024
#define MAXDESC 4096
#define MAXPATH 512
#define MAXNODES 8192
#define MAXVMA 16384
#define MAXMEM (2900UL << 20)
#define PAGECOUNT (MAXMEM / PAGE)
#define EPOCH 1797033600UL
#define ROOT "/home/aster"
#define DOCS ROOT "/Documents"
static inline u8 inb(u16 p) {
    u8 x;
    asm volatile("inb %1,%0" : "=a"(x) : "Nd"(p));
    return x;
}
static inline u16 inw(u16 p) {
    u16 x;
    asm volatile("inw %1,%0" : "=a"(x) : "Nd"(p));
    return x;
}
static inline u32 inl(u16 p) {
    u32 x;
    asm volatile("inl %1,%0" : "=a"(x) : "Nd"(p));
    return x;
}
static inline void outb(u16 p, u8 v) {
    asm volatile("outb %0,%1" ::"a"(v), "Nd"(p));
}
static inline void outw(u16 p, u16 v) {
    asm volatile("outw %0,%1" ::"a"(v), "Nd"(p));
}
static inline void outl(u16 p, u32 v) {
    asm volatile("outl %0,%1" ::"a"(v), "Nd"(p));
}
static inline void wmsr(u32 p, u64 v) {
    asm volatile("wrmsr" ::"c"(p), "a"((u32)v), "d"((u32)(v >> 32)));
}
static inline u64 tsc(void) {
    u32 a, d;
    asm volatile("rdtsc" : "=a"(a), "=d"(d));
    return ((u64)d << 32) | a;
}
static inline void activate(u64 pa) {
    asm volatile("mov %0,%%cr3" ::"r"(pa) : "memory");
}
static inline void invl(u64 a) {
    asm volatile("invlpg (%0)" ::"r"(a) : "memory");
}
static inline u64 cr2(void) {
    u64 x;
    asm volatile("mov %%cr2,%0" : "=r"(x));
    return x;
}
static inline void barrier(void) {
    asm volatile("mfence" ::: "memory");
}
static inline void spin(void) {
    asm volatile("pause");
}
extern u8 bss_end[], vectors[];
extern u64 top;
extern void context_switch(u64 *, u64), gdt_set(void *), syscall_gate(void), first_frame(void);
typedef struct {
    u64 r15, r14, r13, r12, r11, r10, r9, r8, di, si, bp, bx, dx, cx, ax, no, err, ip, cs, fl, sp, ss;
} Frame;
typedef struct Node Node;
typedef struct Desc Desc;
typedef struct Task Task;
typedef struct Proc Proc;
typedef struct VM VM;
typedef struct Packet Packet;
typedef struct Channel Channel;
typedef struct {
    u64 lo, hi, off;
    Node *file;
    int prot, flags;
} Vma;
struct VM {
    int refs, n;
    u64 pml, brk, heap;
    Vma v[MAXVMA];
};
struct Node {
    int live, refs, mode, kind;
    u32 disk, hash, map_start, map_count, object_id;
    int touched;
    u64 len, mtime;
    /* Volatile times. Zero means unknown on a restored record. */
    u64 access_sec, change_sec;
    u32 *indirect;
    struct Part **retired;
    char path[MAXPATH];
};
enum { N_REG, N_NULL, N_ZERO, N_RANDOM, N_LOG, N_INPUT, N_PROC, N_AUDIO, N_WAL_INDEX };
enum { D_FILE = 1, D_EVENT, D_TIMER, D_UNIX, D_TCP, D_UDP, D_POLL, D_PID, D_NOTIFY };
struct Desc {
    int refs, type, flags, kind, flock;
    Node *file;
    i64 pos;
    u64 value, next, period;
    Channel *ch;
    void *aux;
};
typedef struct {
    Desc *d;
    int flags;
} Fd;
typedef struct {
    u64 handler, flags, restorer, mask;
} Action;
struct Proc {
    int pid, ppid, threads, exited, code;
    VM *vm;
    Fd fds[MAXFD];
    Action actions[65];
    char exe[MAXPATH], cwd[MAXPATH];
};
enum { DEAD, RUN, WAIT, SLEEP, FUTEX, VFORK };
struct Task {
    int tid, state, rc, intr, trap;
    Proc *p;
    u64 ksp, fs, gs, mask, pending, until;
    u32 *ctid, *fut;
    u64 futkey;
    u32 bits;
    int nice, policy, reset_qos;
    Task *parent;
    Frame *regs;
    stack_t alt;
    u64 cpu_time;
    int sc;
    char label[32];
    u8 fp[832] AL(64);
    u8 stack[STACK] AL(16);
};
extern Proc procs[MAXPROC];
extern Task tasks[MAXTASK], *cur;
#define P (cur->p)
#define VMNOW (P->vm)
extern Info hw;
extern HostLink bridge;
void vbox_start(void);
void vbox_sync(void);
int vbox_position(int *, int *, int force);
int vbox_submit(void *packet, unsigned bytes, unsigned function);
void shared_tick(void);
i64 shared_text(u64 command, u64 data, u64 bytes);
extern u64 wall;
extern int nfree, ntotal, io_epoch;
extern u32 random32(void);
void seed(u64 a);
void logk(const char *, ...);
void panic(const char *, ...) NEVER;
void putsn(const char *, size_t);
char *cpy(char *, const char *, size_t);
int equ(const char *, const char *);
int prefix(const char *, const char *);
int number(const char *);
int text(char *, int, const char *, ...);
void *page(void);
u32 palloc(void);
void pfref(u32);
int pfrefs(u32);
void pfree(u32);
void drop(void *);
u64 now(void);
u64 clk(int id);
u64 tsread(const struct timespec *);
void tswrite(struct timespec *, u64);
void delay(unsigned us);
u32 pci_find(u16 ven, u16 dev);
u32 pci_get(u32 b, int off);
void pci_set(u32 b, int off, u32 val);
void devices_init(void);
void dev_tick(void);
i64 native(int, u64, u64, u64, u64, u64, u64);
void disk_io(u32, u32, void *, int);
int block_io(u32, u32, void *, int);
int flush_ide(void);
void volume_info(void);
int diskuse(int, Usage *);
int volumes(Volume *, int);
int file_flock(Desc *, int);
void release_locks(Node *, int);
int file_range(Desc *, int, struct flock *);
int volstat(int fd, const char *name, struct statfs *st);
int set_times(int fd, const char *name, const struct timespec *times, int flags);
void fs_init(void);
int sync_docs(void);
int clean_web(u64 id, u64 what);
void fs_changed(Node *);
Node *lookup(const char *);
Node *newnode(const char *, int, int);
void acquire(Node *);
void release(Node *);
void nuke(Node *);
void putdata(const char *, const char *);
int resize(Node *, u64);
u32 npage(Node *, u64, int);
i64 nread(Node *, u64, void *, u64);
i64 nwrite(Node *, u64, const void *, u64);
int pathof(char *, int, const char *);
int diropen(int, const char *, int, int);
int meta(int, const char *, struct stat *, int);
int listdir(Desc *, void *, int);
int readlinkat_k(int, const char *, char *, int);
int pathop(int, int, const char *, int, const char *, int);
Desc *desc(int, int);
void close_desc(Desc *);
void close_fd(Proc *, int);
int assign(Proc *, int, Desc *, int);
int install(Desc *, int);
static inline Desc *fdget(int fd) {
    return (unsigned)fd < MAXFD ? P->fds[fd].d : NULL;
}
void vm_init(void);
VM *vm_create(void);
void vm_drop(VM *);
VM *vm_fork(VM *);
i64 map(u64, u64, int, int, Node *, u64);
int unmap(u64, u64);
int protect(u64, u64, int);
int advise(u64, u64, int);
i64 remap(u64, u64, u64, int, u64);
int fault(u64, u64);
u64 key_for(u64);
void trace_addr(u64);
void vm_maps(Node *);
int image(Frame *, const char *, char *const *, char *const *);
void sched_init(void);
void start(void) NEVER;
void yield(void);
int pause_until(u64);
int sleep_ns(u64);
int deliver(int, int, int);
void tick(void);
void wake(void);
void quit(int, int) NEVER;
i64 clone_task(Frame *, u64, u64, u32 *, u32 *, u64);
int wait_task(int, int *, int);
int futex_op(u32 *, int, u32, void *, u32 *, u32);
int sigreturn_k(Frame *);
i64 sys(Frame *);
i64 doio(Desc *, int, struct msghdr *, int);
i64 transfer(int, int, void *, i64, i64);
int ready(Desc *);
int poll_k(void *, int, u64);
int select_k(int, fd_set *, fd_set *, fd_set *, u64);
int epoll_op(Desc *, int, int, struct epoll_event *);
int epoll_wait_k(Desc *, struct epoll_event *, int, int);
int socket_k(int, int, int);
int pair_k(int, int *, int);
int socket_op(int, Desc *, void *, u64, void *, void *);
int ioctl_k(Desc *, u64, void *);
void chan_close(Desc *);
void net_init(void);
void net_tick(void);
int inet_create(Desc *);
void inet_close(Desc *);
i64 inet_io(Desc *, int, struct msghdr *, int);
int inet_ready(Desc *);
int inet_op(int, Desc *, void *, u64, void *, void *);
int has_event(void);
