#include "core.h"
/* PTEs own references. VMA ranges are sparse, including WebKit's gigantic
 * reservations. Only touched pages, or dirty private copies, cost RAM. */
static u32 refs[PAGECOUNT];
static u32 head, water, end;
int ntotal, nfree;
static VM spaces[MAXPROC + 2];
#define PA 0x000ffffffffff000UL
#define V 1UL
#define W 2UL
#define U 4UL
#define COW 0x200UL
#define NX (1UL << 63)
void vm_init(void) {
    water = UP(phys(bss_end));
    end = min((u64) * (u32 *)ptr(0x9200), MAXMEM) & ~4095UL;
    if (water + 128 * 1024 * 1024 > end)
        panic("not enough RAM");
    ntotal = nfree = (end - water) / PAGE;
    logk("VM %u MiB available, kernel end %x\n", nfree / 256, water);
}
u32 palloc(void) {
    u32 a = head;
    if (a)
        head = *(u32 *)ptr(a);
    else if (water < end)
        a = water, water += PAGE;
    else
        panic("out of RAM");
    refs[a >> 12] = 1;
    --nfree;
    u64 *d = ptr(a), c = 512;
    asm volatile("rep stosq" : "+D"(d), "+c"(c) : "a"(0) : "memory");
    return a;
}
void *page(void) {
    return ptr(palloc());
}
void pfref(u32 a) {
    refs[a >> 12]++;
}
int pfrefs(u32 a) {
    return refs[a >> 12];
}
void pfree(u32 a) {
    if (!a || a >= end || !refs[a >> 12])
        panic("free %x", a);
    if (!--refs[a >> 12]) {
        *(u32 *)ptr(a) = head;
        head = a;
        nfree++;
    }
}
void drop(void *p) {
    if (p)
        pfree(phys(p));
}
VM *vm_create(void) {
    for (int i = 0; i < countof(spaces); i++)
        if (!spaces[i].refs) {
            VM *m = spaces + i;
            m->refs = 1;
            m->n = 0;
            m->pml = palloc();
            u64 *t = ptr(m->pml);
            t[256] = t[511] = 0x2003;
            return m;
        }
    return NULL;
}
static u64 *pte(VM *m, u64 a, int make) {
    u64 *t = ptr(m->pml);
    for (int i = 39; i >= 21; i -= 9) {
        u64 *p = t + ((a >> i) & 511);
        if (!*p) {
            if (!make)
                return NULL;
            *p = palloc() | U | W | V;
        }
        t = ptr(*p & PA);
    }
    return t + ((a >> 12) & 511);
}
static int find(VM *m, u64 a) {
    int lo = 0, hi = m->n;
    while (lo < hi) {
        int mid = (lo + hi) / 2;
        if (m->v[mid].hi <= a)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo;
}
static Vma *containing(VM *m, u64 a) {
    int i = find(m, a);
    return i < m->n && m->v[i].lo <= a ? &m->v[i] : NULL;
}
static void erase(VM *m, int a, int b) {
    if (a >= b)
        return;
    for (int i = a; i < b; i++)
        release(m->v[i].file);
    memmove(m->v + a, m->v + b, (m->n - b) * sizeof(Vma));
    m->n -= b - a;
}
static int insert(VM *m, int i, Vma v) {
    if (m->n >= MAXVMA)
        return -ENOMEM;
    memmove(m->v + i + 1, m->v + i, (m->n - i) * sizeof(Vma));
    m->v[i] = v;
    m->n++;
    acquire(v.file);
    return 0;
}
static int split(VM *m, u64 a) {
    int i = find(m, a);
    if (i >= m->n || m->v[i].lo >= a)
        return i;
    Vma v = m->v[i];
    v.off += a - v.lo;
    v.lo = a;
    if (insert(m, i + 1, v))
        panic("VMA capacity");
    m->v[i].hi = a;
    return i + 1;
}
static int combine(VM *m, int i) {
    if (i < 0 || i >= m->n - 1)
        return 0;
    Vma *a = &m->v[i], *b = a + 1;
    if (a->hi == b->lo && a->file == b->file && a->prot == b->prot && a->flags == b->flags &&
        (!a->file || a->off + (a->hi - a->lo) == b->off)) {
        a->hi = b->hi;
        erase(m, i + 1, i + 2);
        return 1;
    }
    return 0;
}
static u64 access_bits(int prot) {
    return (prot ? U : 0) | (prot & 2 ? W : 0) | (prot & 4 ? 0 : NX);
}
/* Walk allocated branches only. op -1 removes pages, -2 destroys the tree. */
static void edit(u64 *pt, int level, u64 lo, u64 hi, int op) {
    u64 size = 1UL << level;
    for (u64 a = lo; a < hi;) {
        u64 *p = pt + ((a >> level) & 511), b = min((a & -size) + size, hi);
        if (*p) {
            u32 pa = *p & PA;
            if (level == 12) {
                if (op < 0) {
                    pfree(pa);
                    *p = 0;
                } else
                    *p = pa | V | (*p & COW) | (access_bits(op) & (*p & COW ? ~W : ~0UL));
            } else {
                edit(ptr(pa), level - 9, a, b, op);
                if (op == -2)
                    pfree(pa);
            }
        }
        a = b;
    }
}
static void zap(VM *m, u64 a, u64 b, int op) {
    edit(ptr(m->pml), 39, a, b, op);
    activate(m->pml);
}
void vm_drop(VM *m) {
    if (!m || --m->refs)
        return;
    edit(ptr(m->pml), 39, 0, UEND, -2);
    pfree(m->pml);
    erase(m, 0, m->n);
}
static void branch(VM *m, u64 *src, u64 *dst, int lvl, u64 base) {
    for (int i = 0; i < (lvl == 39 ? 256 : 512); i++)
        if (src[i]) {
            u64 a = base + ((u64)i << lvl);
            u32 pa = src[i] & PA;
            if (lvl > 12) {
                u32 b = palloc();
                dst[i] = b | U | V | W;
                branch(m, ptr(pa), ptr(b), lvl - 9, a);
            } else {
                Vma *v = containing(m, a);
                if (!v || !(v->flags & MAP_SHARED))
                    src[i] = (src[i] | COW) & ~W;
                pfref(pa);
                dst[i] = src[i];
            }
        }
}
VM *vm_fork(VM *m) {
    VM *c = vm_create();
    if (!c)
        return NULL;
    c->brk = m->brk;
    c->heap = m->heap;
    for (int i = 0; i < m->n; i++)
        insert(c, i, m->v[i]);
    branch(m, ptr(m->pml), ptr(c->pml), 39, 0);
    activate(m->pml);
    return c;
}
int fault(u64 addr, u64 err) {
    if (addr >= UEND || !cur || !P || !VMNOW)
        return 0;
    VM *m = VMNOW;
    u64 a = DN(addr);
    Vma *v = containing(m, a);
    int write = err & 2;
    if (!v || !v->prot || (write && !(v->prot & 2)) || ((err & 16) && !(v->prot & 4)))
        return 0;
    u64 *t = pte(m, a, 1);
    u32 pa = *t & PA;
    if (*t) {
        if (!write || !(*t & COW))
            return 0;
        if (pfrefs(pa) > 1) {
            u32 new = palloc();
            memcpy(ptr(new), ptr(pa), PAGE);
            pfree(pa);
            pa = new;
        }
        *t = pa | V | access_bits(v->prot);
        invl(a);
        return 1;
    }
    u64 bits = access_bits(v->prot) | V;
    if (v->file) {
        u64 off = v->off + (a - v->lo);
        if (off >= UP(v->file->len))
            return 0;
        u32 file = npage(v->file, off, 1);
        if (!file)
            return 0;
        if (write && !(v->flags & MAP_SHARED)) {
            pa = palloc();
            memcpy(ptr(pa), ptr(file), PAGE);
        } else {
            pa = file;
            pfref(pa);
            if (!(v->flags & MAP_SHARED))
                bits = (bits & ~W) | COW;
        }
    } else
        pa = palloc();
    *t = pa | bits;
    invl(a);
    return 1;
}
u64 key_for(u64 a) {
    if (a >= UEND)
        return 0;
    u64 *p = pte(VMNOW, a, 0);
    if (!p || !*p)
        return 0;
    return (*p & PA) + (a & 4095);
}
void trace_addr(u64 a) {
    Vma *v = containing(VMNOW, a);
    if (!v) {
        logk("unmapped @%p", a);
        return;
    }
    logk("%s+%p [%p..%p prot %d]", v->file ? v->file->path : "anon", v->off + a - v->lo, v->lo, v->hi,
         v->prot);
}
void vm_maps(Node *n) {
    char line[768];
    resize(n, 0);
    for (int i = 0; i < VMNOW->n; i++) {
        Vma *v = VMNOW->v + i;
        int p = v->prot;
        int l =
            text(line, sizeof line, "%p-%p %c%c%c%c %08lx 00:01 %d %s\n", v->lo, v->hi, p & 1 ? 'r' : '-',
                 p & 2 ? 'w' : '-', p & 4 ? 'x' : '-', v->flags & MAP_SHARED ? 's' : 'p', v->off, !!v->file,
                 v->file                     ? v->file->path
                 : v->lo == 0x7fffff000000UL ? "[stack]"
                                             : "");
        nwrite(n, n->len, line, l);
    }
}
int unmap(u64 a, u64 n) {
    n = UP(n);
    if (!n || a != DN(a) || a >= UEND || n > UEND - a)
        return -EINVAL;
    VM *m = VMNOW;
    int i = find(m, a);
    if (i >= m->n || m->v[i].lo >= a + n)
        return 0;
    int x = split(m, a), y = split(m, a + n);
    zap(m, a, a + n, -1);
    erase(m, x, y);
    return 0;
}
static u64 gap(VM *m, u64 n) {
    u64 high = 0x7f00f0000000UL;
    for (int i = m->n - 1; i >= 0; i--) {
        if (m->v[i].lo >= high)
            continue;
        if (n <= high && high - n >= m->v[i].hi)
            return high - n;
        high = m->v[i].lo;
    }
    return high > n + 65536 ? high - n : 0;
}
i64 map(u64 a, u64 n, int prot, int flags, Node *f, u64 off) {
    VM *m = VMNOW;
    if (!n || n > UEND - PAGE || off != DN(off))
        return -EINVAL;
    n = UP(n);
    if (flags & MAP_ANONYMOUS)
        f = NULL;
    else if (!f)
        return -EBADF;
    /* Until dirty shared pages can be charged and journalled correctly,
     * persistent and fixed mappings may be shared only for reading. */
    if (f && (f->disk || (f->kind != N_WAL_INDEX && prefix(f->path, DOCS "/"))) && (flags & MAP_SHARED) &&
        (prot & PROT_WRITE))
        return -EACCES;
    if (f && f->kind == N_ZERO)
        f = NULL;
    if (m->n >= MAXVMA - 4)
        return -ENOMEM;
    int fixed = flags & (MAP_FIXED | MAP_FIXED_NOREPLACE);
    if (fixed && (a != DN(a) || a < PAGE || a > UEND - n))
        return -EINVAL;
    a = DN(a);
    int i = find(m, a);
    int ok = a >= 65536 && a <= UEND - n && (i == m->n || m->v[i].lo >= a + n);
    if (!ok) {
        if (flags & MAP_FIXED_NOREPLACE)
            return -EEXIST;
        if (fixed)
            unmap(a, n);
        else
            a = gap(m, n);
    }
    if (!a)
        return -ENOMEM;
    i = find(m, a);
    Vma v = {a, a + n, off, f, prot & 7, flags & MAP_SHARED};
    if (insert(m, i, v))
        return -ENOMEM;
    combine(m, i);
    combine(m, i - 1);
    return a;
}
int protect(u64 a, u64 n, int p) {
    if (a != DN(a) || a >= UEND || n > UEND - a)
        return -EINVAL;
    if (!n)
        return 0;
    n = UP(n);
    VM *m = VMNOW;
    int x = split(m, a), y = split(m, a + n);
    if (x == y)
        return -ENOMEM;
    if (p & PROT_WRITE)
        for (int i = x; i < y; i++) {
            Node *f = m->v[i].file;
            if (f && (m->v[i].flags & MAP_SHARED) &&
                (f->disk || (f->kind != N_WAL_INDEX && prefix(f->path, DOCS "/"))))
                return -EACCES;
        }
    for (int i = x; i < y; i++)
        m->v[i].prot = p & 7;
    zap(m, a, a + n, p & 7);
    for (int i = y - 1; i >= x - 1; i--)
        combine(m, i);
    return 0;
}
int advise(u64 a, u64 n, int adv) {
    if (a != DN(a) || a >= UEND || n > UEND - a)
        return -EINVAL;
    if (adv == MADV_DONTNEED || adv == MADV_REMOVE)
        zap(VMNOW, a, a + UP(n), -1);
    return 0;
}
i64 remap(u64 a, u64 n, u64 size, int flags, u64 dest) {
    VM *m = VMNOW;
    Vma *v = containing(m, a);
    n = UP(n);
    size = UP(size);
    if (!v || !size || a != DN(a) || a + n > v->hi)
        return -EINVAL;
    Vma src = *v;
    if (!(flags & MREMAP_FIXED)) {
        if (size <= n) {
            if (size < n)
                unmap(a + size, n - size);
            return a;
        }
        if (a + n == v->hi) {
            int i = find(m, a + n);
            if ((i == m->n || m->v[i].lo >= a + size) && a + size < UEND) {
                v->hi = a + size;
                return a;
            }
        }
        if (!(flags & MREMAP_MAYMOVE))
            return -ENOMEM;
        dest = 0;
    }
    i64 ret = map(dest, size, src.prot, (src.file ? 0 : MAP_ANONYMOUS) | src.flags | (dest ? MAP_FIXED : 0),
                  src.file, src.off + a - src.lo);
    if (ret < 0)
        return ret;
    for (u64 b = 0; b < min(n, size); b += 4096) {
        u64 *t = pte(m, a + b, 0);
        if (t && *t) {
            *pte(m, ret + b, 1) = *t;
            *t = 0;
        }
    }
    unmap(a, n);
    return ret;
}
