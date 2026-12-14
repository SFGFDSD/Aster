#include "core.h"
/* Userspace binary personality. Unimplemented operations return ENOSYS; in
 * particular there is no Linux kernel, system service or VM behind these. */
static int clonefd(int old, int fd, int flags) {
    Desc *d = fdget(old);
    if (!d || fd < 0 || fd >= MAXFD)
        return -EBADF;
    if (old == fd)
        return fd;
    close_fd(P, fd);
    return assign(P, fd, d, flags & O_CLOEXEC);
}
static int fctl(int fd, int op, u64 value) {
    Desc *d = fdget(fd);
    if (!d)
        return -EBADF;
    switch (op) {
        case F_GETFD: return P->fds[fd].flags;
        case F_SETFD: P->fds[fd].flags = value & 1; return 0;
        case F_GETFL: return d->flags;
        case F_SETFL: d->flags = (d->flags & O_ACCMODE) | (value & ~O_ACCMODE); return 0;
        case F_DUPFD:
        case F_DUPFD_CLOEXEC: return assign(P, value, d, op == F_DUPFD_CLOEXEC);
        case F_GETLK:
        case F_SETLK:
        case F_SETLKW: return file_range(d, op, (struct flock *)value);
        case 1032: return 65536;
        case 1033: d->value |= value; return 0;
        case 1034: return d->value;
        default: return -EINVAL;
    }
}
static int user_meta(int fd, const char *name, struct stat *st, int flags) {
    if (!USER_OK(st, sizeof *st))
        return -EFAULT;
    return meta(fd, name, st, flags);
}
static int statx_k(int fd, const char *s, int flags, struct statx *x) {
    if (!USER_OK(x, sizeof *x))
        return -EFAULT;
    struct stat st;
    int rc = meta(fd, s, &st, flags);
    if (rc < 0)
        return rc;
    /* The GIO file backend in this runtime needs the complete basic set
     * when probing MIME. No STATX_BTIME; access and change are session-only. */
    *x = (struct statx){.stx_mask = STATX_BASIC_STATS,
                        .stx_blksize = st.st_blksize,
                        .stx_nlink = st.st_nlink,
                        .stx_mode = st.st_mode,
                        .stx_uid = st.st_uid,
                        .stx_gid = st.st_gid,
                        .stx_ino = st.st_ino,
                        .stx_size = st.st_size,
                        .stx_blocks = st.st_blocks,
                        .stx_dev_minor = st.st_dev};
    x->stx_atime.tv_sec = st.st_atime;
    x->stx_ctime.tv_sec = st.st_ctime;
    x->stx_mtime.tv_sec = st.st_mtime;
    return 0;
}
static int limit(int type, struct rlimit *old) {
    if (!old)
        return 0;
    u64 curval = RLIM_INFINITY, maxval = RLIM_INFINITY;
    if (type == RLIMIT_STACK)
        curval = 8 << 20;
    if (type == RLIMIT_NOFILE)
        curval = maxval = MAXFD;
    if (type == RLIMIT_NPROC)
        curval = maxval = MAXTASK;
    if (type == RLIMIT_CORE)
        curval = 0;
    *old = (struct rlimit){curval, maxval};
    return 0;
}
static int action(int sig, Action *act, Action *old) {
    if (sig <= 0 || sig > 64)
        return -EINVAL;
    if (old)
        *old = P->actions[sig];
    if (act)
        P->actions[sig] = *act;
    return 0;
}
static int mask(int how, const u64 *set, u64 *old) {
    u64 m = cur->mask;
    if (set) {
        if (how == 0)
            cur->mask |= *set;
        else if (how == 1)
            cur->mask &= ~*set;
        else if (how == 2)
            cur->mask = *set;
        else
            return -EINVAL;
        cur->mask &= ~(1UL << (SIGKILL - 1));
    }
    if (old)
        *old = m;
    return 0;
}
static int sockm(int fd, int send, void *data, int len, int flags, void *addr, void *n) {
    struct iovec v = {data, len};
    struct msghdr msg = {.msg_name = addr,
                         .msg_namelen = send ? (u32)(u64)n
                                        : n  ? *(u32 *)n
                                             : 0,
                         .msg_iov = &v,
                         .msg_iovlen = 1};
    int rc = doio(fdget(fd), send, &msg, flags);
    if (!send && n && rc >= 0)
        *(u32 *)n = msg.msg_namelen;
    return rc;
}
static int devctl(int fd, u64 op, void *arg) {
    if (op == FIOCLEX || op == FIONCLEX)
        return fctl(fd, F_SETFD, op == FIOCLEX);
    return ioctl_k(fdget(fd), op, arg);
}
static int timer(Desc *o, int flags, int set, int clock, struct itimerspec *val, struct itimerspec *old) {
    if (!o || o->type != D_TIMER)
        return -EBADF;
    u64 n = now();
    if (old) {
        tswrite(&old->it_interval, o->period);
        tswrite(&old->it_value, o->next > n ? o->next - n : 0);
    }
    if (set) {
        u64 ts = tsread(&val->it_value);
        o->period = tsread(&val->it_interval);
        o->next = !ts           ? 0
                  : (flags & 1) ? ts - max(0L, min((i64)ts - 1, (i64)(clk(o->pos) - now())))
                                : ts + now();
        o->value = 0;
        wake();
    }
    return 0;
}
static int unhandled(u64 n, u64 a, u64 b, u64 c) {
    static int seen[1024];
    if (n >= 1024 || seen[n]++ < 3)
        logk("[%d] ENOSYS %lu (%p,%p,%p)\n", cur->tid, n, a, b, c);
    return -ENOSYS;
}
/* File-to-file path only. The staging page is kernel-owned; it cannot go
 * through the user I/O entry point, which rejects non-user addresses. In
 * particular libstdc++ uses sendfile when copying a WebKit Blob to disk. */
static i64 copy_sys(int infd, i64 *inoff, int outfd, i64 *outoff, u64 count) {
    Desc *src = fdget(infd), *dst = fdget(outfd);
    if (!src || !dst || (src->flags & O_ACCMODE) == O_WRONLY || (dst->flags & O_ACCMODE) == O_RDONLY)
        return -EBADF;
    if (src->type != D_FILE || dst->type != D_FILE || !src->file || !dst->file || !S_ISREG(src->file->mode) ||
        !S_ISREG(dst->file->mode) || src->file->kind != N_REG || dst->file->kind != N_REG ||
        (dst->flags & O_APPEND) || src == dst)
        return -EINVAL;
    if ((inoff && !USER_OK(inoff, sizeof *inoff)) || (outoff && !USER_OK(outoff, sizeof *outoff)))
        return -EFAULT;
    i64 a = inoff ? *inoff : src->pos, b = outoff ? *outoff : dst->pos;
    if (a < 0 || b < 0)
        return -EINVAL;
    if ((u64)a >= src->file->len || !count)
        return 0;
    count = min(min(count, src->file->len - a), 0x7ffff000UL);
    if (src->file == dst->file && (u64)(a > b ? a - b : b - a) < count)
        return -EINVAL;
    u8 tmp[4096];
    u64 sent = 0;
    while (sent < count) {
        i64 r = nread(src->file, a + sent, tmp, min(sizeof tmp, count - sent));
        if (r <= 0) {
            if (!sent)
                return r;
            break;
        }
        i64 w = nwrite(dst->file, b + sent, tmp, r);
        if (w <= 0) {
            if (!sent)
                return w;
            break;
        }
        sent += w;
        if (w < r)
            break;
    }
    if (inoff)
        *inoff = a + sent;
    else
        src->pos = a + sent;
    if (outoff)
        *outoff = b + sent;
    else
        dst->pos = b + sent;
    return sent;
}
/* Only local, non-realtime thread scheduling is supported. A fixed clock
 * VM does not implement utilization clamps. Expose this via EINVAL so the
 * application can submit its portable nice/policy fallback. */
struct Attr {
    u32 size, policy;
    u64 flags;
    int nice;
    u32 priority;
    u64 runtime, deadline, period;
    u32 lo, hi;
};
static Task *own_thread(int id) {
    if (!id || id == cur->tid)
        return cur;
    for (int i = 0; i < MAXTASK; i++)
        if (tasks[i].state && tasks[i].p == P && tasks[i].tid == id)
            return tasks + i;
    return NULL;
}
static int sched_attr(int id, struct Attr *s, int flags) {
    if (id < 0 || flags)
        return -EINVAL;
    Task *t = own_thread(id);
    if (!t)
        return -ESRCH;
    if (!USER_OK(s, 48))
        return -EFAULT;
    if (s->size < 48 || s->size > sizeof *s)
        return -E2BIG;
    if ((s->flags & ~1UL) || s->priority)
        return -EINVAL;
    if (s->policy != SCHED_OTHER && s->policy != SCHED_BATCH && s->policy != SCHED_IDLE)
        return -EPERM;
    if (s->nice < 0)
        return -EPERM;
    t->nice = min(s->nice, 19);
    t->policy = s->policy;
    t->reset_qos = s->flags & 1;
    return 0;
}
#define A ((void *)a)
#define B ((void *)b)
#define C ((void *)c)
#define D ((void *)d)
#define E ((void *)e)
#define F ((void *)f)
#define SC(x) case SYS_##x
static i64 invoke(Frame *r) {
    u64 n = r->ax, a = r->di, b = r->si, c = r->dx, d = r->r10, e = r->r8, f = r->r9;
    Desc *o = fdget(a);
    struct stat st;
    if (n >= AS_INFO && n <= AS_HOSTTEXT)
        return native(n, a, b, c, d, e, f);
    switch (n) {
        SC(exit) : SC(exit_group) : quit((a & 255) << 8, n == SYS_exit_group);
        SC(getpid) : return P->pid;
        SC(getppid) : return P->ppid;
        SC(gettid) : return cur->tid;
        SC(getuid) : SC(getgid) : SC(geteuid) : SC(getegid) : return 1000;
        SC(getresgid) : SC(getresuid) : *(int *)a = *(int *)b = *(int *)c = 1000;
        return 0;
        SC(getgroups) : if (a) * (int *)b = 1000;
        return 1;
        SC(getpgid) : SC(getpgrp) : SC(getsid) : return 1;
        SC(setsid) : return P->pid;
        SC(clone) : return clone_task(r, a, b, C, D, e);
        SC(clone3) : {
            struct clone_args *x = A;
            if (b < 64)
                return -EINVAL;
            return clone_task(r, x->flags, x->stack ? x->stack + x->stack_size : 0, (void *)x->parent_tid,
                              (void *)x->child_tid, x->tls);
        }
        SC(fork) : return clone_task(r, 0, 0, NULL, NULL, 0);
        SC(vfork) : return clone_task(r, CLONE_VM | CLONE_VFORK, 0, NULL, NULL, 0);
        SC(execve) : return image(r, A, B, C);
        SC(wait4) : if (d) memset(D, 0, sizeof(struct rusage));
        return wait_task(a, B, c);
        SC(waitid) : {
            int pid = (a == 0) ? -1 : a == 3 ? (fdget(b) ? fdget(b)->value : -2) : b;
            if (pid == -2)
                return -EBADF;
            siginfo_t *si = C;
            memset(si, 0, sizeof *si);
            int status = 0, k = wait_task(pid, &status, d);
            if (k < 0)
                return k;
            if (k > 0) {
                si->si_pid = k;
                si->si_uid = 1000;
                si->si_signo = SIGCHLD;
                si->si_code = (status & 127) ? CLD_KILLED : CLD_EXITED;
                si->si_status = (status & 127) ? status & 127 : status >> 8;
            }
            return 0;
        }
        SC(pidfd_open) : {
            Desc *t = desc(D_PID, 0);
            if (!t)
                return -ENFILE;
            t->value = a;
            return install(t, O_CLOEXEC);
        }
        SC(pidfd_send_signal) : if (!o || o->type != D_PID) return -EBADF;
        return deliver(o->value, 0, b);
        SC(kill) : return deliver(a, 0, b);
        SC(tgkill) : return deliver(a, b, c);
        SC(tkill) : return deliver(0, a, b);
        SC(rt_sigaction) : return action(a, B, C);
        SC(rt_sigprocmask) : return mask(a, B, C);
        SC(rt_sigpending) : *(u64 *)a = cur->pending;
        return 0;
        SC(rt_sigsuspend) : {
            u64 save = cur->mask;
            cur->mask = *(u64 *)a;
            while (!(cur->pending & ~cur->mask))
                pause_until(MAXTIME);
            cur->mask = save;
            return -EINTR;
        }
        SC(sigaltstack) : if (b) * (stack_t *)b = cur->alt;
        if (a)
            cur->alt = *(stack_t *)a;
        return 0;
        SC(set_tid_address) : cur->ctid = A;
        return cur->tid;
        SC(set_robust_list) : return 0;
        SC(rseq) : return -ENOSYS;
        SC(arch_prctl) : if (b >= UEND) return -EPERM;
        switch (a) {
            case 0x1002:
                cur->fs = b;
                wmsr(0xc0000100, b);
                return 0;
            case 0x1001:
                cur->gs = b;
                wmsr(0xc0000101, b);
                return 0;
            case 0x1003: *(u64 *)b = cur->fs; return 0;
            case 0x1004: *(u64 *)b = cur->gs; return 0;
        }
        return -EINVAL;
        SC(prctl) : switch (a) {
            case PR_SET_NAME: cpy(cur->label, B, 16); return 0;
            case PR_GET_NAME: cpy(B, cur->label, 16); return 0;
            case PR_GET_DUMPABLE: return 1;
            case PR_SET_DUMPABLE:
            case PR_SET_PDEATHSIG:
            case PR_SET_VMA:
            case PR_SET_TIMERSLACK: return 0;
            default: return -EINVAL;
        }
        SC(futex) : return futex_op(A, b, c, D, E, f);
        SC(sched_yield) : yield();
        return 0;
        SC(sched_getaffinity) : if (b < 8 || b > 4096) return -EINVAL;
        *(u64 *)c = 1;
        return 8;
        SC(sched_setattr) : return sched_attr(a, B, c);
        SC(sched_get_priority_min) : return a == SCHED_FIFO || a == SCHED_RR ? 1 : 0;
        SC(sched_get_priority_max) : return a == SCHED_FIFO || a == SCHED_RR ? 99 : 0;
        SC(sched_getscheduler) : {
            Task *t = own_thread(a);
            return t ? t->policy | (t->reset_qos ? SCHED_RESET_ON_FORK : 0) : -ESRCH;
        }
        SC(sched_getparam) : if (!own_thread(a)) return -ESRCH;
        *(int *)b = 0;
        return 0;
        SC(sched_setscheduler) : {
            Task *t = own_thread(a);
            if (!t)
                return -ESRCH;
            int pol = b & ~SCHED_RESET_ON_FORK;
            if (pol != SCHED_OTHER && pol != SCHED_BATCH && pol != SCHED_IDLE)
                return -EPERM;
            if (!USER_OK(c, 4) || *(int *)c)
                return -EINVAL;
            t->policy = pol;
            t->reset_qos = !!(b & SCHED_RESET_ON_FORK);
            return 0;
        }
        SC(sched_setparam) : if (!own_thread(a)) return -ESRCH;
        return USER_OK(b, 4) && !*(int *)b ? 0 : -EINVAL;
        SC(getpriority) : SC(setpriority) : {
            if (a != PRIO_PROCESS)
                return -EINVAL;
            Task *t = own_thread(b);
            if (!t)
                return -ESRCH;
            if (n == SYS_getpriority)
                return 20 - t->nice;
            if ((int)c < 0)
                return -EPERM;
            t->nice = min((int)c, 19);
            return 0;
        }
        SC(getcpu) : if (a) * (u32 *)a = 0;
        if (b)
            *(u32 *)b = 0;
        return 0;
        SC(uname) : {
            struct utsname *x = A;
            if (!USER_OK(x, sizeof *x))
                return -EFAULT;
            memset(x, 0, sizeof *x);
            cpy(x->sysname, "Aster", 65);
            cpy(x->nodename, "aster", 65);
            cpy(x->release, "0.12.0-dev.1", 65);
            cpy(x->version, "Aster / AMD64 application ABI", 65);
            cpy(x->machine, "x86_64", 65);
            return 0;
        }
        SC(sysinfo) : {
            struct sysinfo *s = A;
            memset(s, 0, sizeof *s);
            s->uptime = now() / NS;
            s->totalram = ntotal * PAGE;
            s->freeram = nfree * PAGE;
            s->mem_unit = 1;
            s->procs = 1;
            return 0;
        }
        SC(prlimit64) : return limit(b, D);
        SC(getrlimit) : return limit(a, B);
        SC(setrlimit) : return -EPERM;
        SC(getrusage) : memset(B, 0, sizeof(struct rusage));
        return 0;
        SC(getrandom) : if (b && !USER_OK(a, b)) return -EFAULT;
        for (u64 i = 0; i < b; i += 4) {
            u32 v = random32();
            memcpy(A + i, &v, min(b - i, 4UL));
        }
        return b;
        SC(clock_gettime) : tswrite(B, a == CLOCK_THREAD_CPUTIME_ID ? cur->cpu_time : clk(a));
        return 0;
        SC(clock_getres) : tswrite(B, 1);
        return 0;
        SC(time) : {
            i64 sec = clk(0) / NS;
            if (a)
                *(i64 *)a = sec;
            return sec;
        }
        SC(gettimeofday) : {
            u64 x = clk(0);
            if (a)
                *(struct timeval *)a = (struct timeval){x / NS, (x % NS) / 1000};
            if (b)
                memset(B, 0, 8);
            return 0;
        }
        SC(nanosleep) : return sleep_ns(tsread(A));
        SC(clock_nanosleep) : {
            u64 ns = tsread(C), base = (b & 1) ? clk(a) : 0;
            return ns > base ? sleep_ns(ns - base) : 0;
        }
        SC(mmap) : return map(a, b, c, d, fdget(e) ? fdget(e)->file : NULL, f);
        SC(munmap) : return unmap(a, b);
        SC(mremap) : return remap(a, b, c, d, e);
        SC(mprotect) : return protect(a, b, c);
        SC(madvise) : return advise(a, b, c);
        SC(brk) : {
            VM *m = VMNOW;
            if (a < m->heap || a - m->heap > 1024UL * 1024 * 1024)
                return m->brk;
            u64 old = UP(m->brk), sz = UP(a);
            if (sz > old &&
                map(old, sz - old, 3, MAP_FIXED_NOREPLACE | MAP_PRIVATE | MAP_ANONYMOUS, NULL, 0) < 0)
                return m->brk;
            if (sz < old)
                unmap(sz, old - sz);
            m->brk = a;
            return a;
        }
        SC(mincore) : if (!USER_OK(a, b)) return -EINVAL;
        for (u64 i = 0; i < UP(b) / PAGE; i++)
            ((u8 *)c)[i] = !!key_for(a + i * PAGE);
        return 0;
    SC(mlock) : SC(munlock) : SC(msync) : SC(membarrier) : case SYS_fadvise64:
        return 0;
        SC(openat) : return diropen(a, B, c, d);
        SC(open) : return diropen(AT_FDCWD, A, b, c);
        SC(creat) : return diropen(AT_FDCWD, A, O_CREAT | O_WRONLY | O_TRUNC, b);
        SC(close) : if (!o) return -EBADF;
        close_fd(P, a);
        return 0;
        SC(close_range) : for (int j = min(a, (u64)MAXFD); j < MAXFD && j <= b; j++) {
            if (c & 4)
                P->fds[j].flags = 1;
            else
                close_fd(P, j);
        }
        return 0;
        SC(dup) : return assign(P, 0, o, 0);
        SC(dup2) : return clonefd(a, b, 0);
        SC(dup3) : return clonefd(a, b, c);
        SC(fcntl) : return fctl(a, b, c);
        SC(ioctl) : return devctl(a, b, C);
    SC(read) : case SYS_write:
        return transfer(a, n == SYS_write, B, c, -1);
    SC(pread64) : case SYS_pwrite64:
        return transfer(a, n == SYS_pwrite64, B, c, d);
    SC(readv) : case SYS_writev: {
        struct msghdr m = {.msg_iov = B, .msg_iovlen = c};
        return doio(o, n == SYS_writev, &m, 0);
    }
        SC(lseek) : if (!o) return -EBADF;
        if (o->type != D_FILE) return -ESPIPE;
        {
            i64 x = (i64)b + (c == SEEK_CUR ? o->pos : c == SEEK_END ? (i64)o->file->len : 0);
            if (x < 0)
                return -EINVAL;
            o->pos = x;
            return x;
        }
        SC(sendfile) : return copy_sys(b, C, a, NULL, d);
        SC(copy_file_range) : return f ? -EINVAL : copy_sys(a, B, c, D, e);
        SC(ftruncate) : if (!o || !o->file || (o->flags & O_ACCMODE) == O_RDONLY) return -EBADF;
        if (S_ISDIR(o->file->mode))
            return -EISDIR;
        return resize(o->file, b);
        SC(fallocate) : if (!o || !o->file) return -EBADF;
        if (b)
            return -EOPNOTSUPP;
        return resize(o->file, max(o->file->len, c + d));
        SC(memfd_create) : {
            Node *node = newnode("", S_IFREG | 0600, 0);
            if (!node)
                return -ENOSPC;
            node->live = 2;
            Desc *t = desc(D_FILE, O_RDWR);
            if (!t) {
                nuke(node);
                return -ENFILE;
            }
            t->file = node;
            acquire(node);
            return install(t, b & 1 ? O_CLOEXEC : 0);
        }
        SC(fstat) : return user_meta(a, NULL, B, AT_EMPTY_PATH);
    SC(lstat) : case SYS_stat:
        return user_meta(AT_FDCWD, A, B, 0);
        SC(newfstatat) : return user_meta(a, B, C, d);
        SC(statx) : return statx_k(a, B, c, E);
        SC(access) : return meta(AT_FDCWD, A, &st, 0);
    SC(faccessat) : case SYS_faccessat2:
        return meta(a, B, &st, n == SYS_faccessat2 ? d : 0);
        SC(statfs) : return volstat(AT_FDCWD, A, B);
        SC(fstatfs) : return volstat(a, NULL, B);
        SC(getdents64) : return listdir(o, B, c);
        SC(readlink) : return readlinkat_k(AT_FDCWD, A, B, c);
        SC(readlinkat) : return readlinkat_k(a, B, C, d);
        SC(getcwd) : {
            int k = strlen(P->cwd) + 1;
            if (b < k)
                return -ERANGE;
            memcpy(A, P->cwd, k);
            return k;
        }
    SC(chdir) : case SYS_truncate:
    case SYS_mkdir:
    case SYS_unlink:
    case SYS_rmdir:
        return pathop(n, AT_FDCWD, A, 0, NULL, b);
        SC(mkdirat) : return pathop(SYS_mkdir, a, B, 0, NULL, c);
        SC(unlinkat) : return pathop(c & AT_REMOVEDIR ? SYS_rmdir : SYS_unlink, a, B, 0, NULL, 0);
        SC(link) : return pathop(n, AT_FDCWD, A, AT_FDCWD, B, 0);
        SC(rename) : return pathop(n, AT_FDCWD, A, AT_FDCWD, B, 0);
    SC(renameat) : case SYS_renameat2:
        return pathop(SYS_rename, a, B, c, D, n == SYS_renameat2 ? e : 0);
        SC(fsync) : SC(fdatasync) : if (!o || !o->file) return -EBADF;
        return sync_docs();
        SC(sync) : return sync_docs();
        SC(umask) : return 022;
    SC(fchmod) : case SYS_fchown:
    case SYS_chmod: return 0;
    case SYS_flock: return file_flock(o, b);
    case SYS_utimensat:
        return set_times(a, B, C, d);
    SC(inotify_init1) : case SYS_inotify_init:
        return -ENOSYS;
    SC(pipe) : case SYS_pipe2:
        return pair_k(SOCK_STREAM | (n == SYS_pipe2 ? b : 0), A, 1);
    SC(eventfd) : case SYS_eventfd2: {
        int fl = n == SYS_eventfd2 ? b : 0;
        Desc *t = desc(D_EVENT, fl);
        if (!t)
            return -ENFILE;
        t->kind = fl;
        t->value = a;
        return install(t, fl);
    }
        SC(timerfd_create) : {
            Desc *t = desc(D_TIMER, b);
            if (!t)
                return -ENFILE;
            t->pos = a;
            return install(t, b);
        }
        SC(timerfd_settime) : return timer(o, b, 1, 0, C, D);
        SC(timerfd_gettime) : return timer(o, 0, 0, 0, NULL, B);
        SC(socketpair) : if (a != AF_UNIX) return -EAFNOSUPPORT;
        return pair_k(b, D, 0);
        SC(socket) : return socket_k(a, b, c);
    SC(connect) : case SYS_bind:
    case SYS_listen:
    case SYS_getsockname:
    case SYS_getpeername:
    case SYS_getsockopt:
    case SYS_setsockopt:
    case SYS_shutdown:
    case SYS_accept:
    case SYS_accept4:
        return socket_op(n, o, B, c, D, E);
    SC(sendmsg) : case SYS_recvmsg:
        return doio(o, n == SYS_sendmsg, B, c);
    SC(sendto) : case SYS_recvfrom:
        return sockm(a, n == SYS_sendto, B, c, d, E, F);
    SC(sendmmsg) : case SYS_recvmmsg: {
        struct mmsghdr *v = B;
        int j = 0;
        for (; j < c; j++) {
            int k = doio(o, n == SYS_sendmmsg, &v[j].msg_hdr, d | (j ? MSG_DONTWAIT : 0));
            if (k < 0)
                return j ? j : k;
            v[j].msg_len = k;
        }
        return j;
    }
        SC(poll) : return poll_k(A, b, (int)c < 0 ? MAXTIME : c * MS);
        SC(ppoll) : return poll_k(A, b, tsread(C));
        SC(pselect6) : return select_k(a, B, C, D, tsread(E));
        SC(select) : {
            struct timeval *t = E;
            return select_k(a, B, C, D, t ? t->tv_sec * NS + t->tv_usec * 1000 : MAXTIME);
        }
    SC(epoll_create) : case SYS_epoll_create1:
        return install(desc(D_POLL, 0), n == SYS_epoll_create1 ? a : 0);
        SC(epoll_ctl) : return epoll_op(o, b, c, D);
    SC(epoll_wait) : case SYS_epoll_pwait:
        return epoll_wait_k(o, B, c, d);
        default : return unhandled(n, a, b, c);
    }
}
i64 sys(Frame *r) {
    u64 n = r->ax;
#if TRACE
    if (TRACE >= 2 || n == SYS_execve || n == SYS_clone3 || n == SYS_socket || n == SYS_connect)
        logk("%d >%lu %p %p %p %p\n", cur->tid, n, r->di, r->si, r->dx, r->r10);
#endif
    i64 rc = invoke(r);
#if TRACE
    if (TRACE >= 2 ||
        (rc < 0 && rc != -ENOENT && rc != -EAGAIN && rc != -ETIMEDOUT && rc != -ENOTTY && rc != -EEXIST))
        logk("%d <%lu %ld\n", cur->tid, n, rc);
#else
    (void)n;
#endif
    return rc;
}
