#include "core.h"
#define USTACK 0x7fffff000000UL
#define STSZ (8UL << 20)
#define LD_BASE 0x7ffffb000000UL
#define APP_BASE 0x555560000000UL
static char argbuf[131072], path[MAXPATH], interp[MAXPATH];
static u64 argptrs[2048];
static int argument(char *const *argv, int *p, int *n) {
    int i = 0;
    if (!argv)
        return 0;
    while (argv[i]) {
        if (*n > 2045 || *p >= sizeof argbuf)
            return -E2BIG;
        int k = strnlen(argv[i], sizeof argbuf - *p) + 1;
        if (k > sizeof argbuf - *p)
            return -E2BIG;
        argptrs[(*n)++] = USTACK + STSZ - sizeof argbuf + *p;
        memcpy(argbuf + *p, argv[i++], k);
        *p += k;
    }
    return i;
}
static int program(Node *f, Elf64_Ehdr *e, Elf64_Phdr *ph) {
    if (!f)
        return -ENOENT;
    if (nread(f, 0, e, sizeof *e) != sizeof *e || memcmp(e->e_ident, ELFMAG, 4) ||
        e->e_machine != EM_X86_64 || e->e_phnum > 64 || e->e_phentsize != sizeof *ph)
        return -ENOEXEC;
    int n = e->e_phnum * sizeof *ph;
    return nread(f, e->e_phoff, ph, n) == n ? 0 : -ENOEXEC;
}
static u64 load(Node *f, Elf64_Ehdr *e, Elf64_Phdr *ph, u64 base) {
    u64 limit = 0;
    for (int i = 0; i < e->e_phnum; i++) {
        Elf64_Phdr *h = ph + i;
        if (h->p_type != PT_LOAD || !h->p_memsz)
            continue;
        u64 addr = base + h->p_vaddr, a = DN(addr), stop = addr + h->p_filesz, end = UP(addr + h->p_memsz);
        int mode = (h->p_flags & 1 ? 4 : 0) | (h->p_flags & 2 ? 2 : 0) | (h->p_flags & 4 ? 1 : 0);
        if (end > UEND || addr < a || end <= a || stop > end)
            panic("bad ELF segment");
        if (h->p_filesz) {
            if (map(a, stop - a, mode, MAP_PRIVATE | MAP_FIXED, f, DN(h->p_offset)) < 0)
                panic("ELF map");
            if (h->p_memsz > h->p_filesz && (mode & 2))
                memset((void *)stop, 0, UP(stop) - stop);
            a = UP(stop);
        }
        if (end > a && map(a, end - a, mode, MAP_ANONYMOUS | MAP_PRIVATE | MAP_FIXED, NULL, 0) < 0)
            panic("ELF bss");
        limit = max(limit, end);
    }
    return limit;
}
int image(Frame *r, const char *name, char *const *argv, char *const *envp) {
    if (pathof(path, AT_FDCWD, name))
        return -ENOENT;
    Node *f = lookup(path), *ld = NULL;
    Elf64_Ehdr e, l;
    Elf64_Phdr ph[64], lp[64];
    int rc = program(f, &e, ph);
    if (rc) {
        logk("elf %s failed: %d\n", path, rc);
        return rc;
    }
    for (int i = 0; i < e.e_phnum; i++)
        if (ph[i].p_type == PT_INTERP) {
            if (ph[i].p_filesz > sizeof interp)
                return -ENOEXEC;
            nread(f, ph[i].p_offset, interp, ph[i].p_filesz);
            ld = lookup(interp);
            if ((rc = program(ld, &l, lp)))
                return rc;
        }
    int p = 0, n = 0, argc = argument(argv, &p, &n);
    if (argc < 0)
        return argc;
    argptrs[n++] = 0;
    if (argument(envp, &p, &n) < 0)
        return -E2BIG;
    argptrs[n++] = 0;
    VM *m = vm_create(), *old = VMNOW;
    if (!m)
        return -ENOMEM;
    P->vm = m;
    activate(m->pml);
    vm_drop(old);
    for (int fd = 0; fd < MAXFD; fd++)
        if (P->fds[fd].flags & FD_CLOEXEC)
            close_fd(P, fd);
    for (int i = 1; i <= 64; i++)
        if (P->actions[i].handler != 1)
            P->actions[i] = (Action){};
    cur->alt = (stack_t){.ss_flags = SS_DISABLE};
    cur->ctid = NULL;
    cur->fs = cur->gs = 0;
    wmsr(0xc0000100, 0);
    wmsr(0xc0000101, 0);
    cpy(P->exe, path, sizeof P->exe);
    cpy(cur->label, strrchr(path, '/') + 1, sizeof cur->label);
    u64 base = e.e_type == ET_DYN ? APP_BASE : 0;
    m->heap = m->brk = UP(load(f, &e, ph, base)) + 0x100000;
    if (ld)
        load(ld, &l, lp, LD_BASE);
    map(USTACK, STSZ, 3, MAP_FIXED | MAP_PRIVATE | MAP_ANONYMOUS, NULL, 0);
    u64 at = USTACK + STSZ - sizeof argbuf;
    memcpy((void *)at, argbuf, p);
    u32 *rand = (void *)(at -= 16);
    for (int i = 0; i < 4; i++)
        rand[i] = random32();
    char *arch = (void *)(at -= 16);
    cpy(arch, "x86_64", 16);
    char *execname = (void *)(at -= MAXPATH);
    cpy(execname, path, MAXPATH);
    u32 cap, revision;
    asm volatile("cpuid" : "=d"(cap), "=a"(revision) : "a"(1) : "ebx", "ecx");
    u64 aux[] = {AT_PHDR,     base + e.e_phoff + (base ? 0 : DN(ph[0].p_vaddr)),
                 AT_PHNUM,    e.e_phnum,
                 AT_PHENT,    sizeof(Elf64_Phdr),
                 AT_PAGESZ,   PAGE,
                 AT_BASE,     ld ? LD_BASE : 0,
                 AT_ENTRY,    base + e.e_entry,
                 AT_FLAGS,    0,
                 AT_UID,      1000,
                 AT_EUID,     1000,
                 AT_GID,      1000,
                 AT_EGID,     1000,
                 AT_SECURE,   0,
                 AT_RANDOM,   (u64)rand,
                 AT_EXECFN,   (u64)execname,
                 AT_CLKTCK,   100,
                 AT_PLATFORM, (u64)arch,
                 AT_HWCAP,    cap,
                 AT_HWCAP2,   0,
                 AT_NULL,     0};
    u64 *sp = (void *)((at - sizeof aux - (n + 1) * 8) & ~15UL);
    *sp = argc;
    memcpy(sp + 1, argptrs, n * 8);
    memcpy(sp + 1 + n, aux, sizeof aux);
    *r = (Frame){.ip = ld ? LD_BASE + l.e_entry : base + e.e_entry,
                 .sp = (u64)sp,
                 .cs = CODE,
                 .ss = DATA,
                 .fl = 0x202};
    logk("[%lu ms] exec %d ring3 %s%s%s\n", now() / MS, P->pid, path, argc > 1 ? " " : "",
         argc > 1 ? (char *)argptrs[1] : "");
    if (cur->parent) {
        cur->parent->state = RUN;
        cur->parent = NULL;
    }
    return 0;
}
