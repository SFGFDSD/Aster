#include "core.h"
/* PrismFS: immutable pageable extents, scratch files and two persistent banks.
 * A commit writes to the inactive bank and publishes its header last. */
#define TABLE_LBA 2048
#define BANK_SECTORS 32768
#define DOC_LIMIT 96
#define HEAD_SECT (1 + DOC_LIMIT)
#define MAXFILE (1UL << 30)
struct PACK Header {
    char tag[8];
    u32 files, base, generation, crc;
    u32 guard;
    char reserved[484];
};
struct PACK Entry {
    char name[480];
    u32 lba, size, mode;
    u64 stamp;
    u32 data_crc;
    u8 reserved[8];
};
_Static_assert(sizeof(struct Header) == 512, "Prism header");
/* The base word is an LBA on the read-only volume and a feature word
 * in document headers. Flag 0 remains readable for the early preview. */
#define BANK_CHECKED 1u
#define FNV_INITIAL 2166136261u
_Static_assert(sizeof(struct Entry) == 512, "Prism index");
static Node pool[MAXNODES];
static int last;
static u32 db, generation;
static int dirty, active, loading;
static struct Entry records[DOC_LIMIT];
static u32 hash(const char *s) {
    u32 a = 5381;
    while (*s)
        a = (a * 33) ^ (u8)*s++;
    return a;
}
static u32 hash_bytes(u32 h, void *p, size_t n) {
    for (u8 *a = p; n--; a++)
        h = (h ^ *a) * 16777619;
    return h;
}
static u32 checksum(void *p, size_t n) {
    return hash_bytes(FNV_INITIAL, p, n);
}
static void nameit(Node *n, const char *name) {
    cpy(n->path, name, MAXPATH);
    n->hash = hash(n->path);
}
Node *lookup(const char *name) {
    u32 h = hash(name);
    for (int i = 0; i < last; i++)
        if (pool[i].live == 1 && pool[i].hash == h && equ(pool[i].path, name))
            return pool + i;
    return NULL;
}
Node *newnode(const char *name, int mode, int kind) {
    for (int i = 0; i < MAXNODES; i++)
        if (!pool[i].live) {
            Node *n = &pool[i];
            *n = (Node){.live = 1, .mode = mode, .kind = kind, .mtime = clk(0) / NS};
            nameit(n, name);
            last = max(last, i + 1);
            return n;
        }
    return NULL;
}
static int persistent(Node *n) {
    return n && n->live == 1 && prefix(n->path, DOCS "/");
}
/* Plan a replacement before touching an existing name. The on-disk charge
 * includes the last partial page of each file. A rejected rename leaves both
 * names and the published generation intact. */
static int doc_room(const char *name, u64 size, Node *src, Node *dst) {
    if (loading || !prefix(name, DOCS "/"))
        return 0;
    if (strlen(name) >= sizeof records[0].name)
        return -ENAMETOOLONG;
    if (size > hw.fs_max)
        return -ENOSPC;
    u64 bytes = UP(size);
    unsigned count = 1;
    for (int i = 0; i < last; i++) {
        Node *n = pool + i;
        if (n != src && n != dst && persistent(n)) {
            bytes += UP(n->len);
            if (bytes > hw.fs_max || ++count > DOC_LIMIT)
                return -ENOSPC;
        }
    }
    return 0;
}
void fs_changed(Node *n) {
    if (!loading && persistent(n))
        dirty = 1;
}
void acquire(Node *n) {
    if (n)
        n->refs++;
}
void release(Node *n) {
    if (!n)
        return;
    if (--n->refs < 0)
        panic("inode refs %s", n->path);
    if (!n->refs && n->live == 2) {
        resize(n, 0);
        drop(n->indirect);
        n->indirect = NULL;
        n->live = 0;
    }
}
void nuke(Node *n) {
    if (n) {
        fs_changed(n);
        n->live = 2;
        acquire(n);
        release(n);
    }
}
static u32 *slot(Node *n, u64 off, int make) {
    if (off >= MAXFILE)
        return NULL;
    if (!n->indirect) {
        if (!make)
            return NULL;
        n->indirect = page();
    }
    u32 *p = &n->indirect[off >> 22];
    if (!*p) {
        if (!make)
            return NULL;
        *p = palloc();
    }
    return (u32 *)ptr(*p) + ((off >> 12) & 1023);
}
/* Read-ahead for the immutable system volume only. A single bus-master
 * request brings in eight pages and never crosses a 64 KiB PRDT boundary.
 * The volatile cache cannot return stale bytes from either writable bank. */
#define READ_AHEAD 64
#define CACHE_WAYS 64
static u8 cache[CACHE_WAYS][READ_AHEAD * 512] AL(32768);
static u32 sectors[CACHE_WAYS];
static void fetch_page(u32 lba, void *page) {
    u32 sector = lba & ~(READ_AHEAD - 1), index = (sector / READ_AHEAD) % CACHE_WAYS;
    if ((lba & 7) || lba < TABLE_LBA || lba + 8 > db) {
        disk_io(lba, 8, page, 0);
        return;
    }
    if (sectors[index] != sector) {
        disk_io(sector, READ_AHEAD, cache[index], 0);
        sectors[index] = sector;
    }
    memcpy(page, cache[index] + 512 * (lba - sector), PAGE);
}
u32 npage(Node *n, u64 off, int make) {
    u32 *p = slot(n, off, make);
    if (!p)
        return 0;
    if (!*p && make) {
        *p = palloc();
        if (n->disk && off < n->len)
            fetch_page(n->disk + DN(off) / 512, ptr(*p));
    }
    return *p;
}
int resize(Node *n, u64 size) {
    if (size > MAXFILE)
        return -EFBIG;
    if (n->disk)
        return -EROFS;
    if (size > n->len && persistent(n)) {
        int error = doc_room(n->path, size, n, NULL);
        if (error)
            return error;
    }
    if (size < n->len && n->indirect) {
        if (size % PAGE) {
            u32 a = npage(n, size, 0);
            if (a)
                memset(ptr(a) + (size % PAGE), 0, PAGE - size % PAGE);
        }
        for (int i = UP(size) >> 22; i < 1024 && ((u64)i << 22) < n->len; i++)
            if (n->indirect[i]) {
                u32 *pp = ptr(n->indirect[i]);
                int start = UP(size) > (i << 22) ? (UP(size) >> 12) & 1023 : 0;
                for (int j = start; j < 1024; j++)
                    if (pp[j])
                        pfree(pp[j]), pp[j] = 0;
                if (!start) {
                    pfree(n->indirect[i]);
                    n->indirect[i] = 0;
                }
            }
    }
    n->len = size;
    fs_changed(n);
    return 0;
}
i64 nread(Node *n, u64 off, void *b, u64 size) {
    if (off >= n->len)
        return 0;
    size = min(n->len - off, size);
    u64 done = 0;
    while (done < size) {
        u64 k = min(PAGE - (off % PAGE), size - done);
        u32 p = npage(n, off, !!n->disk);
        if (!p)
            memset(b + done, 0, k);
        else
            memcpy(b + done, ptr(p) + off % PAGE, k);
        done += k;
        off += k;
    }
    return done;
}
i64 nwrite(Node *n, u64 off, const void *b, u64 size) {
    if (n->disk)
        return -EROFS;
    if (size > MAXFILE || off > MAXFILE - size)
        return -EFBIG;
    if (!size)
        return 0;
    if (off + size > n->len && persistent(n)) {
        int error = doc_room(n->path, off + size, n, NULL);
        if (error)
            return error;
    }
    u64 done = 0;
    while (done < size) {
        u64 k = min(PAGE - off % PAGE, size - done);
        u32 p = npage(n, off, 1);
        if (!p)
            break;
        memcpy(ptr(p) + off % PAGE, b + done, k);
        done += k;
        off += k;
    }
    n->len = max(n->len, off);
    n->mtime = clk(0) / NS;
    fs_changed(n);
    return done;
}
void putdata(const char *name, const char *value) {
    Node *n = lookup(name);
    if (!n)
        n = newnode(name, S_IFREG | 0644, N_REG);
    if (n && !n->disk) {
        resize(n, 0);
        nwrite(n, 0, value, strlen(value));
    }
}
static Node *dir(const char *path) {
    Node *n = lookup(path);
    if (!n)
        n = newnode(path, S_IFDIR | 0755, 0);
    return n;
}
/* Only the chosen candidate is read in depth. No file is exposed until
 * the entire directory and, on new disks, every payload have been checked.
 * FNV detects accidental damage, not malicious changes or replay. */
static int bank_valid(int bank, struct Header *h) {
    u32 start = db + bank * BANK_SECTORS;
    static u8 scratch[PAGE] AL(4096);
    if (memcmp(h->tag, "ASTBANK2", 8) || h->files > DOC_LIMIT)
        return 0;
    if (h->base == BANK_CHECKED) {
        if (h->guard != checksum(h, offsetof(struct Header, guard)))
            return 0;
    } else if (h->base || h->guard)
        return 0;
    if (h->files)
        disk_io(start + 1, h->files, records, 0);
    if (checksum(records, h->files * 512) != h->crc)
        return 0;
    u32 off = start + HEAD_SECT;
    for (unsigned i = 0; i < h->files; i++) {
        struct Entry *e = records + i;
        if (e->name[479] || !prefix(e->name, DOCS "/") || !e->name[sizeof(DOCS)] || e->size > hw.fs_max ||
            e->lba != off || off + UP(e->size) / 512 > start + BANK_SECTORS ||
            !(S_ISREG(e->mode) || (S_ISDIR(e->mode) && !e->size)))
            return 0;
        for (const char *s = e->name + sizeof(DOCS);;) {
            const char *end = strchr(s, '/');
            size_t len = end ? (size_t)(end - s) : strlen(s);
            if (!len || (len == 1 && *s == '.') || (len == 2 && s[0] == '.' && s[1] == '.'))
                return 0;
            if (!end)
                break;
            s = end + 1;
        }
        for (unsigned j = 0; j < i; j++)
            if (equ(e->name, records[j].name))
                return 0;
        if (h->base == BANK_CHECKED) {
            u32 crc = FNV_INITIAL;
            for (unsigned j = 0; j < e->size; j += PAGE) {
                disk_io(off + j / 512, PAGE / 512, scratch, 0);
                crc = hash_bytes(crc, scratch, min(PAGE, e->size - j));
            }
            if (crc != e->data_crc)
                return 0;
        }
        off += UP(e->size) / 512;
    }
    return 1;
}
static void load_docs(void) {
    struct Header h[2];
    for (int i = 0; i < 2; i++)
        disk_io(db + i * BANK_SECTORS, 1, h + i, 0);
    int candidate = (int32_t)(h[1].generation - h[0].generation) > 0;
    active = candidate;
    if (!bank_valid(active, h + active)) {
        if (!memcmp(h[active].tag, "ASTBANK2", 8))
            logk("Prism rejected bank %d, trying alternate\n", active);
        active = !active;
        if (!bank_valid(active, h + active)) {
            active = 0;
            return;
        }
    }
    generation = h[active].generation;
    for (int i = 0; i < h[active].files; i++) {
        struct Entry *e = &records[i];
        if (!prefix(e->name, DOCS "/") || e->name[479] || e->size > hw.fs_max)
            continue;
        Node *n = lookup(e->name);
        if (!n)
            n = newnode(e->name, e->mode, 0);
        if (!n || n->disk)
            continue;
        resize(n, e->size);
        n->mtime = e->stamp;
        for (int j = 0; j < e->size; j += 4096)
            disk_io(e->lba + j / 512, 8, ptr(npage(n, j, 1)), 0);
        hw.fs_used += n->len;
    }
    logk("Prism restored generation %u, %d bytes\n", generation, hw.fs_used);
}
int sync_docs(void) {
    if (!dirty)
        return 0;
    u32 start = db + (!active) * BANK_SECTORS;
    u32 off = start + HEAD_SECT;
    int count = 0, used = 0;
    for (int i = 0; i < last; i++)
        if (persistent(pool + i)) {
            Node *n = pool + i;
            if (count >= DOC_LIMIT || off + UP(n->len) / 512 > start + BANK_SECTORS || strlen(n->path) >= 480)
                return -ENOSPC;
            struct Entry *e = records + count++;
            *e = (struct Entry){.lba = off, .size = n->len, .mode = n->mode, .stamp = n->mtime};
            cpy(e->name, n->path, sizeof e->name);
            off += UP(n->len) / 512;
            used += n->len;
        }
    struct Header h = {.tag = "ASTBANK2", .files = count, .base = BANK_CHECKED, .generation = generation + 1};
    struct Header empty = {};
    disk_io(start, 1, &empty, 1);
    for (int i = 0; i < count; i++) {
        struct Entry *e = records + i;
        Node *n = lookup(e->name);
        e->data_crc = FNV_INITIAL;
        for (unsigned j = 0; j < e->size; j += PAGE) {
            void *p = ptr(npage(n, j, 1));
            e->data_crc = hash_bytes(e->data_crc, p, min(PAGE, e->size - j));
            disk_io(e->lba + j / 512, PAGE / 512, p, 1);
        }
    }
    h.crc = checksum(records, count * 512);
    h.guard = checksum(&h, offsetof(struct Header, guard));
    if (count)
        disk_io(start + 1, count, records, 1);
    disk_io(start, 1, &h, 1);
    generation++;
    active = !active;
    hw.fs_used = used;
    dirty = 0;
    logk("Prism commit %d, %d files, %d bytes\n", generation, count, used);
    return 0;
}
void fs_init(void) {
    loading = 1;
    struct Header h;
    disk_io(TABLE_LBA, 1, &h, 0);
    if (memcmp(h.tag, "ASTERFS2", 8) || h.files > MAXNODES - 128)
        panic("PrismFS superblock not found (use IDE primary master)");
    db = h.base;
    hw.fs_max = DN((BANK_SECTORS - HEAD_SECT) * 512);
    for (u32 i = 0; i < h.files;) {
        int k = min(h.files - i, DOC_LIMIT);
        disk_io(TABLE_LBA + 1 + i, k, records, 0);
        for (int j = 0; j < k; j++) {
            struct Entry *e = &records[j];
            Node *n = newnode(e->name, e->mode, 0);
            n->len = e->size;
            n->disk = e->lba;
            n->mtime = e->stamp;
        }
        i += k;
    }
    logk("Prism %d system objects, bank sector %u\n", h.files, db);
    const char *dirs[] = {"/",
                          "/dev",
                          "/dev/shm",
                          "/tmp",
                          "/tmp/run",
                          "/var",
                          "/var/tmp",
                          "/var/cache",
                          "/var/cache/fontconfig",
                          "/run",
                          "/proc",
                          "/proc/self",
                          "/proc/self/fd",
                          "/proc/self/task",
                          "/sys",
                          "/home",
                          ROOT,
                          DOCS,
                          ROOT "/.cache",
                          ROOT "/.local",
                          ROOT "/.local/share",
                          ROOT "/.config"};
    for (int i = 0; i < countof(dirs); i++)
        dir(dirs[i]);
    const char *dev[] = {"null", "zero", "urandom", "random", "console", "aster", "dsp"};
    int kind[] = {N_NULL, N_ZERO, N_RANDOM, N_RANDOM, N_LOG, N_INPUT, N_AUDIO};
    for (int i = 0; i < countof(dev); i++) {
        char s[64];
        text(s, sizeof s, "/dev/%s", dev[i]);
        newnode(s, S_IFCHR | 0666, kind[i]);
    }
    putdata(
        "/proc/self/status",
        "Name:\taster\nUid:\t1000\t1000\t1000\t1000\nGid:\t1000\t1000\t1000\t1000\nThreads:\t1\nSeccomp:\t0\n");
    putdata("/proc/self/statm", "8192 4096 256 1 0 4096 0\n");
    putdata("/proc/self/cgroup", "0::/\n");
    putdata(
        "/proc/cpuinfo",
        "processor\t: 0\nvendor_id\t: GenuineIntel\nmodel name\t: Aster Virtual CPU\nflags\t\t: fpu tsc cx8 cmov mmx fxsr sse sse2\n\n");
    putdata("/proc/self/maps", "");
    putdata("/proc/meminfo", "");
    putdata("/sys/devices/system/cpu/online", "0\n");
    putdata("/sys/devices/system/cpu/possible", "0\n");
    putdata("/etc/resolv.conf", "nameserver 10.0.2.3\noptions timeout:2 attempts:2\n");
    load_docs();
    loading = 0;
}
int pathof(char *buf, int fd, const char *path) {
    if (!path || !*path)
        return -ENOENT;
    int pos = 0;
    if (*path != '/') {
        const char *base = P->cwd;
        if (fd != AT_FDCWD) {
            Desc *d = fdget(fd);
            if (!d || !d->file)
                return -EBADF;
            base = d->file->path;
        }
        cpy(buf, base, MAXPATH);
        pos = strlen(buf);
        if (pos == 1)
            pos = 0;
    }
    while (*path) {
        if (*path == '/') {
            path++;
            continue;
        }
        const char *s = path;
        while (*path && *path != '/')
            path++;
        int n = path - s;
        if (n == 1 && *s == '.')
            continue;
        if (n == 2 && s[0] == '.' && s[1] == '.') {
            while (pos > 0 && buf[--pos] != '/')
                ;
            continue;
        }
        if (pos + 1 + n >= MAXPATH)
            return -ENAMETOOLONG;
        buf[pos++] = '/';
        memcpy(buf + pos, s, n);
        pos += n;
    }
    if (pos == 0)
        buf[pos++] = '/';
    buf[pos] = 0;
    if (prefix(buf, "/proc/") && buf[6] >= '0' && buf[6] <= '9' && number(buf + 6) == P->pid) {
        char *s = strchr(buf + 6, '/');
        if (s) {
            int k = strlen(s);
            memmove(buf + 10, s, k + 1);
            memcpy(buf + 6, "self", 4);
        }
    }
    return 0;
}
static Node *parent(const char *s) {
    char b[MAXPATH];
    cpy(b, s, sizeof b);
    char *p = strrchr(b, '/');
    if (!p || p == b)
        return lookup("/");
    *p = 0;
    return lookup(b);
}
static Node *resolve(const char *b) {
    if (equ(b, "/proc/self/exe"))
        return lookup(P->exe);
    if (equ(b, "/proc/self/cwd"))
        return lookup(P->cwd);
    if (prefix(b, "/proc/self/fd/")) {
        Desc *d = fdget(number(b + 14));
        return d ? d->file : NULL;
    }
    return lookup(b);
}
int diropen(int fd, const char *s, int flags, int mode) {
    char b[MAXPATH];
    int rc = pathof(b, fd, s);
    if (rc)
        return rc;
    Node *n = resolve(b);
    if (n && ((flags & O_CREAT) && (flags & O_EXCL)))
        return -EEXIST;
    if (!n && (flags & O_CREAT)) {
        if (!parent(b))
            return -ENOENT;
        if ((rc = doc_room(b, 0, NULL, NULL)))
            return rc;
        n = newnode(b, S_IFREG | (mode & 0777), 0);
        if (!n)
            return -ENOSPC;
        fs_changed(n);
    }
    if (!n)
        return -ENOENT;
    if ((flags & O_DIRECTORY) && !S_ISDIR(n->mode))
        return -ENOTDIR;
    if (n->disk && (flags & O_ACCMODE) != O_RDONLY)
        return -EROFS;
    if (equ(b, "/proc/self/maps"))
        vm_maps(n);
    if (equ(b, "/proc/meminfo")) {
        char mb[256];
        text(mb, sizeof mb, "MemTotal: %d kB\nMemFree: %d kB\nMemAvailable: %d kB\nSwapTotal: 0 kB\n",
             ntotal * 4, nfree * 4, nfree * 4);
        putdata(b, mb);
    }
    if ((flags & O_TRUNC) && !S_ISDIR(n->mode))
        resize(n, 0);
    Desc *d = desc(D_FILE, flags);
    if (!d)
        return -ENFILE;
    d->file = n;
    acquire(n);
    return install(d, flags);
}
int meta(int fd, const char *name, struct stat *st, int flags) {
    Node *n;
    char b[MAXPATH];
    memset(st, 0, sizeof *st);
    if ((!name || !*name) && (flags & AT_EMPTY_PATH)) {
        if (fd == AT_FDCWD)
            n = lookup(P->cwd);
        else {
            Desc *d = fdget(fd);
            if (!d)
                return -EBADF;
            n = d->file;
            if (!n) {
                st->st_mode = (d->type == D_UNIX || d->type == D_TCP ? S_IFSOCK : S_IFIFO) | 0600;
                st->st_blksize = 4096;
                return 0;
            }
        }
    } else {
        int rc = pathof(b, fd, name);
        if (rc)
            return rc;
        n = resolve(b);
    }
    if (!n)
        return -ENOENT;
    st->st_dev = 1;
    st->st_ino = 2 + n - pool;
    st->st_mode = n->mode;
    st->st_uid = st->st_gid = 1000;
    st->st_nlink = 1;
    st->st_size = n->len;
    st->st_blocks = (n->len + 511) / 512;
    st->st_blksize = 4096;
    st->st_atime = st->st_mtime = st->st_ctime = n->mtime;
    return 0;
}
static const char *child(Node *dir, Node *n) {
    int k = strlen(dir->path);
    if (n->live != 1 || !prefix(n->path, dir->path) || n == dir)
        return NULL;
    if (k > 1 && n->path[k++] != '/')
        return NULL;
    const char *s = n->path + k;
    return (*s && !strchr(s, '/')) ? s : NULL;
}
int listdir(Desc *d, void *b, int len) {
    if (!d || !d->file || !S_ISDIR(d->file->mode))
        return -ENOTDIR;
    int pos = 0;
    for (int i = d->pos; i < last + 2; i++) {
        Node *n = i < 2 ? d->file : pool + i - 2;
        const char *s = i < 2 ? (i ? ".." : ".") : child(d->file, n);
        if (!s) {
            d->pos++;
            continue;
        }
        int k = (offsetof(struct dirent64, d_name) + strlen(s) + 8) & ~7;
        if (pos + k > len)
            break;
        struct dirent64 *e = b + pos;
        e->d_ino = 2 + n - pool;
        e->d_off = i + 1;
        e->d_reclen = k;
        e->d_type = (n->mode & S_IFMT) >> 12;
        memcpy(e->d_name, s, strlen(s) + 1);
        pos += k;
        d->pos++;
    }
    return pos;
}
int readlinkat_k(int fd, const char *s, char *d, int n) {
    char b[MAXPATH];
    int rc = pathof(b, fd, s);
    if (rc)
        return rc;
    const char *target = NULL;
    if (equ(b, "/proc/self/exe"))
        target = P->exe;
    else if (equ(b, "/proc/self/cwd"))
        target = P->cwd;
    else if (equ(b, "/proc/self")) {
        text(b, sizeof b, "%d", P->pid);
        target = b;
    } else if (prefix(b, "/proc/self/fd/")) {
        Desc *f = fdget(number(b + 14));
        if (f && f->file)
            target = f->file->path;
    }
    if (!target)
        return lookup(b) ? -EINVAL : -ENOENT;
    int k = min((int)strlen(target), n);
    memcpy(d, target, k);
    return k;
}
int pathop(int op, int fd, const char *s, int newfd, const char *t, int mode) {
    char b[MAXPATH], z[MAXPATH];
    int rc = pathof(b, fd, s);
    if (rc)
        return rc;
    Node *n = lookup(b);
    if (op == SYS_mkdir) {
        if (n)
            return -EEXIST;
        if (!parent(b))
            return -ENOENT;
        if ((rc = doc_room(b, 0, NULL, NULL)))
            return rc;
        n = dir(b);
        if (!n)
            return -ENOSPC;
        fs_changed(n);
        return 0;
    }
    if (!n)
        return -ENOENT;
    if (op == SYS_chdir) {
        if (!S_ISDIR(n->mode))
            return -ENOTDIR;
        cpy(P->cwd, b, MAXPATH);
        return 0;
    }
    if (n->disk)
        return -EROFS;
    if (op == SYS_unlink || op == SYS_rmdir) {
        if (S_ISDIR(n->mode)) {
            if (op == SYS_unlink)
                return -EISDIR;
            for (int i = 0; i < last; i++)
                if (child(n, pool + i))
                    return -ENOTEMPTY;
        }
        nuke(n);
        return 0;
    }
    if (op == SYS_link) {
        if ((rc = pathof(z, newfd, t)))
            return rc;
        if (!parent(z))
            return -ENOENT;
        if (lookup(z))
            return -EEXIST;
        if (n->len > 4096)
            return -ENOTSUP;
        if ((rc = doc_room(z, n->len, NULL, NULL)))
            return rc;
        Node *copy = newnode(z, n->mode, n->kind);
        if (!copy)
            return -ENOSPC;
        fs_changed(copy);
        if (n->len)
            nwrite(copy, 0, ptr(npage(n, 0, 1)), n->len);
        return 0;
    }
    if (op == SYS_rename) {
        if ((rc = pathof(z, newfd, t)))
            return rc;
        if (!parent(z))
            return -ENOENT;
        Node *o = lookup(z);
        if (o == n)
            return 0;
        if ((rc = doc_room(z, n->len, n, o)))
            return rc;
        if (o) {
            if (o->disk)
                return -EROFS;
            if (mode & 1)
                return -EEXIST;
            nuke(o);
        }
        fs_changed(n);
        nameit(n, z);
        fs_changed(n);
        return 0;
    }
    if (op == SYS_truncate)
        return resize(n, mode);
    return -ENOSYS;
}
