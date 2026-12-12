#include "core.h"
#include <ucontext.h>
void kstack(u64);
Task tasks[MAXTASK], *cur;
Proc procs[MAXPROC];
int io_epoch;
/* Standard XSAVE layout for x87/SSE/AVX. A host which exposes AVX in
 * CPUID must also switch the upper halves of YMM0..15 across guest threads.
 * Older VBox CPU profiles run the same binaries on the FXSAVE path. */
static int avx;
static u8 initial[832] AL(64);
static void fp_save(void *p) {
    if (avx)
        asm volatile("xsave64 (%0)" ::"r"(p), "a"(7), "d"(0) : "memory");
    else
        asm volatile("fxsave64 (%0)" ::"r"(p) : "memory");
}
static void fp_restore(const void *p) {
    if (avx)
        asm volatile("xrstor64 (%0)" ::"r"(p), "a"(7), "d"(0) : "memory");
    else
        asm volatile("fxrstor64 (%0)" ::"r"(p) : "memory");
}
static int seq = 1, active_tasks;
static u64 dispatch, last_tick;
static Proc *process(Proc *parent, int tid) {
    for (int i = 0; i < MAXPROC; i++)
        if (!procs[i].pid) {
            Proc *p = &procs[i];
            memset(p, 0, sizeof *p);
            p->pid = tid;
            p->ppid = parent ? parent->pid : 0;
            if (parent) {
                memcpy(p->actions, parent->actions, sizeof p->actions);
                memcpy(p->exe, parent->exe, MAXPATH);
                memcpy(p->cwd, parent->cwd, MAXPATH);
                for (int j = 0; j < MAXFD; j++) {
                    p->fds[j] = parent->fds[j];
                    if (p->fds[j].d)
                        p->fds[j].d->refs++;
                }
            } else
                cpy(p->cwd, "/", MAXPATH);
            return p;
        }
    return NULL;
}
static Task *newtask(void) {
    for (int i = 0; i < MAXTASK; i++)
        if (!tasks[i].state && cur != tasks + i) {
            Task *t = tasks + i;
            memset(t, 0, offsetof(Task, stack));
            t->tid = seq++;
            t->state = RUN;
            t->alt.ss_flags = SS_DISABLE;
            memcpy(t->fp, initial, sizeof initial);
            u64 *s = (void *)(t->stack + STACK - sizeof(Frame));
            t->regs = (Frame *)s;
            *--s = (u64)first_frame;
            for (int j = 0; j < 6; j++)
                *--s = 0;
            t->ksp = (u64)s;
            active_tasks = max(active_tasks, i + 1);
            return t;
        }
    return NULL;
}
static void switch_to(Task *t) {
    Task *old = cur;
    cur = t;
    kstack((u64)t->stack + STACK);
    if (!old || old->p != t->p)
        activate(P->vm->pml);
    wmsr(0xc0000100, t->fs);
    wmsr(0xc0000101, t->gs);
    if (old)
        fp_save(old->fp);
    fp_restore(t->fp);
    u64 trash;
    context_switch(old ? &old->ksp : &trash, t->ksp);
}
void wake(void) {
    io_epoch++;
    for (Task *t = tasks; t < tasks + active_tasks; t++)
        if (t->state == WAIT)
            t->state = RUN;
}
void tick(void) {
    u64 stamp = now();
    if (stamp - last_tick < 500000)
        return;
    last_tick = stamp;
    dev_tick();
    net_tick();
}
void yield(void) {
    int i = cur - tasks;
    cur->cpu_time += now() - dispatch;
    for (;;) {
        tick();
        u64 stamp = now();
        Task *next = NULL;
        for (int j = 0; j < active_tasks; j++) {
            if (++i >= active_tasks)
                i = 0;
            Task *t = tasks + i;
            if (t->state >= WAIT && t->state <= FUTEX) {
                if (t->pending & ~t->mask)
                    t->rc = -EINTR, t->state = RUN;
                else if (t->until <= stamp)
                    t->rc = -ETIMEDOUT, t->state = RUN;
            }
            if (t->state == RUN) {
                next = t;
                break;
            }
        }
        if (next) {
            dispatch = stamp;
            if (next != cur)
                switch_to(next);
            return;
        }
        asm volatile("sti; hlt; cli" ::: "memory");
    }
}
static int block(int mode, u64 deadline) {
    if (cur->pending & ~cur->mask)
        return -EINTR;
    if (deadline <= now())
        return -ETIMEDOUT;
    cur->until = deadline;
    cur->rc = 0;
    cur->state = mode;
    yield();
    return cur->rc;
}
int pause_until(u64 d) {
    return block(WAIT, d);
}
int sleep_ns(u64 ns) {
    if (ns < 1000) {
        yield();
        return 0;
    }
    int r = block(SLEEP, now() + ns);
    return r == -ETIMEDOUT ? 0 : r;
}
static int wake_key(u64 key, int n, u32 mask) {
    int w = 0;
    for (Task *t = tasks; t < tasks + active_tasks && w < n; t++)
        if (t->state == FUTEX && t->futkey == key && (mask & t->bits))
            t->state = RUN, t->rc = 0, w++;
    return w;
}
int futex_op(u32 *a, int op, u32 val, void *timeout, u32 *b, u32 val3) {
    int cmd = op & FUTEX_CMD_MASK;
    if (!USER_OK(a, 4) || ((u64)a & 3))
        return -EINVAL;
    if (cmd == FUTEX_WAIT || cmd == FUTEX_WAIT_BITSET) {
        if (*(volatile u32 *)a != val)
            return -EAGAIN;
        u64 until = MAXTIME;
        if (timeout) {
            u64 ts = tsread(timeout);
            if (cmd == FUTEX_WAIT)
                until = now() + ts;
            else if (op & FUTEX_CLOCK_REALTIME)
                until = ts > wall ? ts - wall : 0;
            else
                until = ts;
        }
        cur->fut = a;
        cur->futkey = key_for((u64)a);
        cur->bits = cmd == FUTEX_WAIT ? ~0u : val3;
        int rc = block(FUTEX, until);
        cur->fut = NULL;
        return rc;
    }
    if (cmd == FUTEX_WAKE || cmd == FUTEX_WAKE_BITSET)
        return wake_key(key_for((u64)a), val, cmd == FUTEX_WAKE ? ~0u : val3);
    if (cmd == FUTEX_REQUEUE || cmd == FUTEX_CMP_REQUEUE) {
        if (cmd == FUTEX_CMP_REQUEUE && *a != val3)
            return -EAGAIN;
        u64 k = key_for((u64)a);
        int w = wake_key(k, val, ~0u);
        u32 v = *(volatile u32 *)b;
        (void)v;
        u64 next = key_for((u64)b);
        int left = (int)(u64)timeout;
        for (Task *t = tasks; t < tasks + active_tasks && left > 0; t++)
            if (t->state == FUTEX && t->futkey == k)
                t->futkey = next, t->fut = b, w++, left--;
        return w;
    }
    if (cmd == FUTEX_WAKE_OP) {
        int fn = val3 >> 28, cmp = (val3 >> 24) & 15, x = (int)(val3 << 8) >> 20, y = (int)(val3 << 20) >> 20;
        if (fn & 8)
            x = 1 << (x & 31);
        int prev = *b;
        switch (fn & 7) {
            case 0: *b = x; break;
            case 1: *b += x; break;
            case 2: *b |= x; break;
            case 3: *b &= ~x; break;
            case 4: *b ^= x; break;
        }
        int cond[] = {prev == y, prev != y, prev<y, prev <= y, prev> y, prev >= y};
        return wake_key(key_for((u64)a), val, ~0u) +
               (cmp < 6 && cond[cmp] ? wake_key(key_for((u64)b), (int)(u64)timeout, ~0u) : 0);
    }
    return -ENOSYS;
}
i64 clone_task(Frame *r, u64 flags, u64 stack, u32 *pt, u32 *ct, u64 tls) {
    Task *t = newtask();
    if (!t)
        return -EAGAIN;
    t->mask = cur->mask;
    if (!cur->reset_qos)
        t->nice = cur->nice, t->policy = cur->policy;
    t->fs = (flags & CLONE_SETTLS) ? tls : cur->fs;
    t->gs = cur->gs;
    if (flags & CLONE_THREAD)
        t->p = P;
    else {
        Proc *p = process(P, t->tid);
        if (!p) {
            t->state = DEAD;
            return -EAGAIN;
        }
        if (flags & CLONE_VM) {
            p->vm = VMNOW;
            p->vm->refs++;
        } else
            p->vm = vm_fork(VMNOW);
        if (!p->vm) {
            p->pid = 0;
            t->state = DEAD;
            return -ENOMEM;
        }
        t->p = p;
    }
    t->p->threads++;
    cpy(t->label, cur->label, 32);
    fp_save(t->fp);
    *t->regs = *r;
    t->regs->ax = 0;
    if (stack)
        t->regs->sp = stack;
    if ((flags & CLONE_PARENT_SETTID) && pt)
        *pt = t->tid;
    if (flags & CLONE_CHILD_CLEARTID)
        t->ctid = ct;
    if ((flags & CLONE_CHILD_SETTID) && ct) {
        Proc *save = P;
        if (t->p != save) {
            cur->p = t->p;
            activate(VMNOW->pml);
        }
        *ct = t->tid;
        if (t->p != save) {
            cur->p = save;
            activate(VMNOW->pml);
        }
    }
    int tid = t->tid;
    if (flags & CLONE_VFORK) {
        t->parent = cur;
        cur->state = VFORK;
        yield();
    }
    return tid;
}
#define BIT(n) (1UL << ((n) - 1))
int deliver(int pid, int tid, int sig) {
    if (sig < 0 || sig > 64)
        return -EINVAL;
    for (Task *t = tasks; t < tasks + active_tasks; t++)
        if (t->state && (!tid || t->tid == tid) && (pid <= 0 || t->p->pid == pid)) {
            if (!sig)
                return 0;
            Action *a = t->p->actions + sig;
            if (a->handler == 1 ||
                (!a->handler && (sig == SIGCHLD || sig == SIGURG || sig == SIGWINCH || sig == SIGCONT)))
                return 0;
            t->pending |= BIT(sig);
            return 0;
        }
    return -ESRCH;
}
void quit(int code, int group) {
    Proc *p = P;
    for (Task *t = tasks; t < tasks + active_tasks; t++)
        if (t->state && t->p == p && (t == cur || group)) {
            if (t->ctid && key_for((u64)t->ctid)) {
                *t->ctid = 0;
                wake_key(key_for((u64)t->ctid), 1, ~0u);
            }
            if (t->parent)
                t->parent->state = RUN;
            t->state = DEAD;
            p->threads--;
        }
    if (!p->threads) {
        logk("[%lu ms] exit %d %s status %x (free %d MiB)\n", now() / MS, p->pid, p->exe, code, nfree / 256);
        for (int j = 0; j < MAXFD; j++)
            if (p->fds[j].d)
                close_fd(p, j);
        activate(0x1000);
        vm_drop(p->vm);
        p->vm = NULL;
        p->exited = 1;
        p->code = code;
        if (p->ppid)
            deliver(p->ppid, 0, SIGCHLD);
        else if (p->pid == 1)
            panic("desktop terminated");
    }
    cur->p = NULL;
    wake();
    yield();
    panic("exit resumed");
}
int wait_task(int pid, int *status, int opts) {
    for (;;) {
        int child = 0;
        for (Proc *p = procs; p < procs + MAXPROC; p++)
            if (p->pid && p->ppid == P->pid && (pid <= 0 || p->pid == pid)) {
                child = 1;
                if (p->exited) {
                    int r = p->pid;
                    if (status)
                        *status = p->code;
                    p->pid = 0;
                    return r;
                }
            }
        if (!child)
            return -ECHILD;
        if (opts & 1)
            return 0;
        if (pause_until(MAXTIME))
            return -EINTR;
    }
}
/* x86-64 rt_sigframe, including the context read by JSC's thread sampler. */
typedef struct {
    u64 trampoline;
    ucontext_t uc;
    siginfo_t info;
    u8 raw[896];
} Sigframe;
static int handle_sig(Frame *r, int sig, u64 addr) {
    Action a = P->actions[sig];
    if (a.handler == 1)
        return 1;
    if (!a.handler || sig == SIGKILL) {
        logk("signal %d to %d:%d (%s) rip ", sig, P->pid, cur->tid, cur->label);
        trace_addr(r->ip);
        logk("\n");
        quit(sig, 1);
    }
    u64 sp = r->sp;
    if ((a.flags & SA_ONSTACK) && cur->alt.ss_sp && !(cur->alt.ss_flags & SS_DISABLE)) {
        u64 base = (u64)cur->alt.ss_sp;
        if (sp < base || sp >= base + cur->alt.ss_size)
            sp = base + cur->alt.ss_size;
    }
    Sigframe *s = (void *)(((sp - 128 - sizeof(Sigframe)) & ~15UL) - 8);
    memset(s, 0, sizeof *s);
    s->trampoline = a.restorer;
    s->uc.uc_stack = cur->alt;
    *(u64 *)&s->uc.uc_sigmask = cur->mask;
    u64 regs[] = {r->r8, r->r9, r->r10, r->r11, r->r12, r->r13,    r->r14, r->r15,
                  r->di, r->si, r->bp,  r->bx,  r->dx,  r->ax,     r->cx,  r->sp,
                  r->ip, r->fl, CODE,   r->err, r->no,  cur->mask, addr};
    memcpy(s->uc.uc_mcontext.gregs, regs, sizeof regs);
    void *fp = (void *)(((u64)s->raw + 63) & ~63UL);
    s->uc.uc_mcontext.fpregs = fp;
    fp_save(fp);
    s->info.si_signo = sig;
    s->info.si_code = SI_TKILL;
    s->info.si_pid = P->pid;
    s->info.si_uid = 1000;
    if (addr)
        s->info.si_code = SEGV_MAPERR, s->info.si_addr = (void *)addr;
    r->ip = a.handler;
    r->sp = (u64)s;
    r->di = sig;
    r->si = (u64)&s->info;
    r->dx = (u64)&s->uc;
    r->ax = 0;
    cur->mask |= a.mask;
    if (!(a.flags & SA_NODEFER))
        cur->mask |= BIT(sig);
    return 1;
}
int sigreturn_k(Frame *r) {
    Sigframe *s = (void *)(r->sp - 8);
    greg_t *g = s->uc.uc_mcontext.gregs;
    if (!USER_OK(s, sizeof *s) || (u64)g[16] >= UEND)
        quit(11, 1);
    *r = (Frame){g[7],  g[6],  g[5],  g[4],  g[3],  g[2], g[1], g[0],  g[8], g[9],
                 g[10], g[11], g[12], g[14], g[13], 0,    0,    g[16], CODE, (g[17] & 0x254dd5) | 0x202,
                 g[15], DATA};
    cur->mask = *(u64 *)&s->uc.uc_sigmask;
    void *f = s->uc.uc_mcontext.fpregs;
    if (f) {
        size_t bytes = avx ? 832 : 512;
        if (!USER_OK(f, bytes))
            quit(SIGSEGV, 1);
        u8 *tmp = cur->fp;
        memcpy(tmp, f, bytes);
        /* Do not let bad MXCSR / supervisor state fault inside XRSTOR. */
        *(u32 *)(tmp + 24) &= 0xffbf;
        if (avx) {
            *(u64 *)(tmp + 512) &= 7;
            memset(tmp + 520, 0, 56);
        }
        fp_restore(tmp);
    }
    return 0;
}
static void check(Frame *r) {
    u64 pending = cur->pending & (~cur->mask | BIT(SIGKILL));
    if (pending) {
        int sig = __builtin_ctzl(pending) + 1;
        cur->pending &= ~BIT(sig);
        handle_sig(r, sig, 0);
    }
}
void first_run(Frame *r) {
    check(r);
}
void handle(Frame *r) {
    if (r->no >= 32 && r->no < 48) {
        if (r->no >= 40)
            outb(0xa0, 32);
        outb(0x20, 32);
        if (r->cs != CODE)
            return;
        cur->regs = r;
        tick();
        /* One CPU: background work receives smaller preemption budgets,
         * not an unbounded wait behind JavaScript and decoder workers. */
        u64 quantum = cur->policy == SCHED_IDLE                       ? 800000
                      : (cur->policy == SCHED_BATCH || cur->nice > 5) ? 1600000
                                                                      : 3500000;
        if (now() - dispatch >= quantum)
            yield();
    } else if (r->no == 128) {
        cur->regs = r;
        cur->sc = r->ax;
        if (r->ax == SYS_rt_sigreturn)
            sigreturn_k(r);
        else
            r->ax = sys(r);
    } else {
        u64 addr = r->no == 14 ? cr2() : 0;
        if (r->no == 14) {
            if (r->cs == CODE && nfree < 4096 && P->pid != 1 &&
                equ(P->exe, "/usr/lib/x86_64-linux-gnu/webkit2gtk-4.1/WebKitWebProcess")) {
                logk("Low memory: terminating web content pid %d\n", P->pid);
                quit(SIGKILL, 1);
            }
            if (fault(addr, r->err))
                return;
        }
        logk("\nexception %lu error=%p cr2=%p ip=%p sp=%p cs=%p ax=%p bx=%p di=%p si=%p dx=%p\n", r->no,
             r->err, addr, r->ip, r->sp, r->cs, r->ax, r->bx, r->di, r->si, r->dx);
        if (!cur || !P || r->cs != CODE)
            panic("kernel exception pid %d tid %d syscall %d", cur && P ? P->pid : 0, cur ? cur->tid : 0,
                  cur ? cur->sc : 0);
        logk("%d:%d %s ", P->pid, cur->tid, cur->label);
        trace_addr(r->ip);
        logk(" ; ");
        trace_addr(addr);
        logk("\n");
        int sig = r->no == 6 ? SIGILL : r->no == 3 ? SIGTRAP : r->no == 0 ? SIGFPE : SIGSEGV;
        if (cur->mask & BIT(sig) || P->actions[sig].handler == 1)
            quit(sig, 1);
        handle_sig(r, sig, addr);
    }
    check(r);
}
void sched_init(void) {
    u32 caps, mx_leaf;
    asm volatile("cpuid" : "=c"(caps), "=a"(mx_leaf) : "a"(1) : "ebx", "edx");
    if ((caps & 0x14000000) == 0x14000000) {
        u32 states;
        asm volatile("cpuid" : "=a"(states), "=c"(mx_leaf) : "a"(0xd), "c"(0) : "ebx", "edx");
        if ((states & 7) == 7) {
            u64 ctl;
            asm volatile("mov %%cr4,%0" : "=r"(ctl));
            ctl |= 1ul << 18;
            asm volatile("mov %0,%%cr4" ::"r"(ctl) : "memory");
            asm volatile("xsetbv" ::"c"(0), "a"(7), "d"(0) : "memory");
            avx = 1;
        }
    }
    u32 mx = 0x1f80;
    asm volatile("fninit; ldmxcsr %0" ::"m"(mx));
    fp_save(initial);
    logk("CPU state: %s\n", avx ? "XSAVE x87/SSE/AVX" : "FXSAVE x87/SSE");
}
void start(void) {
    Task *t = newtask();
    cur = t;
    Proc *p = t->p = process(NULL, t->tid);
    p->threads = 1;
    p->vm = vm_create();
    activate(p->vm->pml);
    for (int i = 0; i < 3; i++)
        diropen(AT_FDCWD, "/dev/console", i ? O_WRONLY : O_RDONLY, 0);
    char *args[] = {"/system/aster", NULL};
    char *env[] = {"HOME=" ROOT,
                   "USER=aster",
                   "LANG=C.UTF-8",
                   "TZ=Asia/Shanghai",
                   "PATH=/system:/usr/bin:/bin",
                   "TMPDIR=/tmp",
                   "XDG_RUNTIME_DIR=/tmp/run",
                   "XDG_CACHE_HOME=" ROOT "/.cache",
                   "GSETTINGS_BACKEND=memory",
                   "GDK_BACKEND=broadway",
                   "BROADWAY_DISPLAY=:0",
                   "GTK_IM_MODULE=simple",
                   "GTK_USE_PORTAL=0",
                   "NO_AT_BRIDGE=1",
                   "GIO_USE_VOLUME_MONITOR=unix",
                   "GIO_USE_PROXY_RESOLVER=dummy",
                   "GIO_USE_NETWORK_MONITOR=base",
                   "WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS=1",
                   "WEBKIT_DISABLE_COMPOSITING_MODE=1",
                   "WEBKIT_DISABLE_DMABUF_RENDERER=1",
                   "WEBKIT_SKIA_ENABLE_CPU_RENDERING=1",
                   "WEBKIT_GST_DISABLE_GL_SINK=1",
                   "WEBKIT_GST_ALLOW_PLAYBACK_OF_INVISIBLE_VIDEOS=1",
                   "WEBKIT_DISABLE_MEMORY_PRESSURE_MONITOR=1",
                   "WEBKIT_SKIA_CPU_PAINTING_THREADS=1",
                   "GST_PLUGIN_SYSTEM_PATH=/system/gst",
                   "GST_REGISTRY=/tmp/gst.bin",
                   "GST_PLUGIN_FEATURE_RANK=astersink:1024",
                   "G_TLS_CA_FILE=/etc/ssl/certs/ca-certificates.crt",
                   "GALLIUM_DRIVER=softpipe",
                   "LIBGL_ALWAYS_SOFTWARE=1",
                   "G_SLICE=always-malloc",
                   "MALLOC_ARENA_MAX=2",
                   "JSC_useConcurrentGC=false",
                   "JSC_numberOfGCMarkers=1",
                   "JSC_useFTLJIT=false",
                   "JSC_useDFGJIT=false",
                   NULL};
    int r = image(t->regs, args[0], args, env);
    if (r < 0)
        panic("cannot load desktop %d", r);
    cur = NULL;
    dispatch = now();
    switch_to(t);
    panic("returned");
}
