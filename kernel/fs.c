#include "core.h"
/* PrismFS 2. System volumes are immutable. Each personal-root slot has
 * a directory plus an ordered CRC-protected page map. Both generations
 * share unmodified blocks. Invalidate the other slot before reuse. */
#define TABLE_LBA 2048
#define DOC_LIMIT 4096
#define LIMIT 131072u
#define META (8 + DOC_LIMIT + LIMIT / 64)
#define MAXFILE (1UL << 30)
struct PACK Header {
    char tag[8];
    u32 files, base, generation, crc, pages, mapcrc, next, guard;
    u8 padding[472];
};
struct PACK Entry {
    char name[480];
    u32 lba, size, mode;
    u64 stamp;
    u32 data_crc;
    u64 id;
};
struct Part {
    u32 block, crc;
};
_Static_assert(sizeof(struct Header) == 512, "header");
_Static_assert(sizeof(struct Entry) == 512, "directory");
static Node pool[MAXNODES];
static int last, dirty, active, loading, recount = 1;
static u32 db, generation, nextid = 1;
static struct Entry records[DOC_LIMIT] AL(4096);
static struct Part map_a[LIMIT] AL(4096), map_b[LIMIT] AL(4096);
static struct Part *old = map_a, *fresh = map_b;
static u32 nold, crctab[256];
static u8 inuse[LIMIT * 2], slice[65536] AL(65536);
static u32 fixed_entries;
static int witnessed;
static u32 body(void) {
    return db + 2 * META;
}
static void crc_init(void) {
    for (u32 i = 0; i < 256; i++) {
        u32 c = i;
        for (int j = 0; j < 8; j++)
            c = (c >> 1) ^ (0xedb88320u & -(c & 1));
        crctab[i] = c;
    }
}
static u32 checksum(const void *p, u32 n) {
    const u8 *b = p;
    u32 x = ~0u;
    while (n--)
        x = crctab[(x ^ *b++) & 255] ^ (x >> 8);
    return ~x;
}
static int rooted(const char *s) {
    return equ(s, DOCS) || prefix(s, DOCS "/");
}
static int below(const char *s, const char *root) {
    return prefix(s, root) && s[strlen(root)] == '/';
}
static int immutable(const char *s) {
    return equ(s, "/usr") || equ(s, "/lib") || equ(s, "/lib64") || equ(s, "/etc") || prefix(s, "/etc/") ||
           equ(s, "/system") || prefix(s, "/system/") || prefix(s, "/usr/") || prefix(s, "/lib/") ||
           prefix(s, "/lib64/");
}
/* A usable fallback may be the last recoverable copy. Never publish over it. */
static int frozen(void) {
    return hw.fs_health != 0;
}
static int damaged(void) {
    hw.fs_health = 2;
    logk("Prism locked read-only after IO or checksum error\n");
    return -EIO;
}
static int valid_path(const char *s) {
    if (!prefix(s, DOCS "/") || strlen(s) >= 480)
        return 0;
    for (const char *a = s + sizeof(DOCS);;) {
        const char *b = strchr(a, '/');
        int n = b ? b - a : strlen(a);
        if (!n || n > 255 || (n == 1 && *a == '.') || (n == 2 && *a == '.' && a[1] == '.'))
            return 0;
        if (!b)
            return 1;
        a = b + 1;
    }
}
static u32 hash(const char *s) {
    u32 a = 5381;
    while (*s)
        a = (a * 33) ^ (u8)*s++;
    return a;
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
            if (!loading)
                n->access_sec = n->change_sec = n->mtime;
            nameit(n, name);
            last = max(last, i + 1);
            return n;
        }
    return NULL;
}
/* SQLite's WAL index is reconstructible shared memory, never journal data.
 * The exception only applies to new, kernel-tagged files in the reserved
 * app store. Nothing imported or previously persistent is reclassified. */
static int wal_index(const char *name) {
    /* SQLite reconstructs this index after boot. Only newly-created -shm
     * companions of a real SQLite file, below our own reserved directory.
     * Never promote user data, a user .blob, or WAL contents to shared RAM. */
    if (prefix(name, DOCS AS_PROFILE "/")) {
        int n = strlen(name);
        if (n >= MAXPATH || !equ(name + n - 4, "-shm"))
            return 0;
        char main[MAXPATH];
        cpy(main, name, sizeof(main));
        main[n - 4] = 0;
        Node *db = lookup(main);
        return db && S_ISREG(db->mode) &&
               (equ(main + n - 12, ".sqlite3") || equ(main + n - 11, ".sqlite") || equ(main + n - 7, ".db") ||
                equ(main + n - 17, ".localstorage"));
    }
    if (!prefix(name, DOCS AS_INDEX_PREFIX))
        return 0;
    const char *p = name + sizeof(DOCS AS_INDEX_PREFIX) - 1;
    if (*p < '1' || *p > '9')
        return 0;
    while (*p >= '0' && *p <= '9')
        p++;
    return prefix(p, "/v1/") && equ(strrchr(p, '/'), "/IndexedDB.sqlite3-shm");
}
static int persistent(Node *n) {
    return n && n->live == 1 && n->kind != N_WAL_INDEX && prefix(n->path, DOCS "/");
}
/* Plan a replacement before touching an existing name. The on-disk charge
 * includes the last partial page of each file. A rejected rename leaves both
 * names and the published generation intact. */
static int doc_room(const char *name, u64 size, Node *src, Node *dst) {
    if (loading || !prefix(name, DOCS "/"))
        return 0;
    if (frozen())
        return -EROFS;
    if (!valid_path(name))
        return -ENAMETOOLONG;
    if (!nextid || nextid == UINT32_MAX)
        return -EOVERFLOW;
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
    if (!loading && n)
        n->change_sec = clk(0) / NS;
    if (!loading && persistent(n)) {
        dirty = 1;
        recount = 1;
        if (!n->object_id && nextid)
            n->object_id = nextid++;
    }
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
        if (n->retired) {
            for (unsigned j = 0; j < 256; j++)
                drop(n->retired[j]);
            drop(n->retired);
            n->retired = NULL;
        }
        drop(n->indirect);
        n->indirect = NULL;
        n->live = 0;
    }
}
/* Keep open-but-unlinked descriptors independent of the next root map. */
static struct Part backing(Node *n, u32 k) {
    if (n->retired)
        return n->retired[k / 512][k % 512];
    return old[n->map_start + k];
}
static int detach(Node *n) {
    if (!n || !n->refs || !n->map_count || n->retired)
        return 0;
    /* Pin just the page identifiers. A 512 MiB open-but-unlinked object
  * costs at most 257 extra RAM pages, not 131072. */
    if ((n->map_count + 511) / 512 + 4097u > (u32)nfree)
        return -ENOMEM;
    n->retired = page();
    for (u32 i = 0; i < n->map_count; i += 512) {
        n->retired[i / 512] = page();
        memcpy(n->retired[i / 512], old + n->map_start + i,
               min(n->map_count - i, 512u) * sizeof(struct Part));
    }
    return 0;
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
static int page_read(struct Part p, void *to) {
    if (p.block >= 2 * LIMIT || block_io(body() + p.block * 8, 8, to, 0) || checksum(to, PAGE) != p.crc)
        return damaged();
    return 0;
}
u32 npage(Node *n, u64 off, int make) {
    u32 *p = slot(n, off, make);
    if (!p)
        return 0;
    if (!*p && make) {
        *p = palloc();
        if (n->disk && off < n->len)
            fetch_page(n->disk + DN(off) / 512, ptr(*p));
        else if (off / PAGE < n->map_count && page_read(backing(n, off / PAGE), ptr(*p))) {
            pfree(*p);
            *p = 0;
        }
    }
    return *p;
}
int resize(Node *n, u64 size) {
    if (size > MAXFILE)
        return -EFBIG;
    if (n->disk)
        return -EROFS;
    if (persistent(n) && frozen())
        return -EROFS;
    if (size > n->len && persistent(n)) {
        int error = doc_room(n->path, size, n, NULL);
        if (error)
            return error;
    }
    if (size < n->len && size % PAGE && size / PAGE < n->map_count && !npage(n, size, 1))
        return -EIO;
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
    if (size != n->len)
        n->mtime = clk(0) / NS;
    n->map_count = min((u64)n->map_count, UP(size) / PAGE);
    n->len = size;
    n->touched = 1;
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
        if (!p && off / PAGE < n->map_count) {
            if (page_read(backing(n, off / PAGE), slice))
                return -EIO;
            memcpy(b + done, slice + off % PAGE, k);
        } else if (!p)
            memset(b + done, 0, k);
        else
            memcpy(b + done, ptr(p) + off % PAGE, k);
        done += k;
        off += k;
    }
    if (done)
        n->access_sec = clk(0) / NS;
    return done;
}
i64 nwrite(Node *n, u64 off, const void *b, u64 size) {
    if (n->disk)
        return -EROFS;
    if (size > MAXFILE || off > MAXFILE - size)
        return -EFBIG;
    if (!size)
        return 0;
    if (persistent(n) && frozen())
        return -EROFS;
    if ((persistent(n) || prefix(n->path, "/tmp/.as-")) && nfree < 8192 + (int)(UP(size) / PAGE))
        return -ENOMEM;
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
    n->touched = 1;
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
/* The header and page map are disjoint. Neither is trusted until checked. */
static int sectors_io(u32 lba, u32 sectors, void *p, int wr) {
    while (sectors) {
        u32 n = min(sectors, 96u);
        if (block_io(lba, n, p, wr))
            return -EIO;
        lba += n;
        sectors -= n;
        p += n * 512;
    }
    return 0;
}
static int valid_root(u32 bank, struct Header *h) {
    u32 start = db + bank * META;
    if (memcmp(h->tag, "PRISMC02", 8) || h->files > DOC_LIMIT || h->base != 2 || h->pages > LIMIT ||
        !h->next || checksum(h, 36) != h->guard)
        return 0;
    if (sectors_io(start + 8, h->files, records, 0) || checksum(records, h->files * 512) != h->crc)
        return 0;
    if (sectors_io(start + 8 + DOC_LIMIT, (h->pages + 63) / 64, old, 0) ||
        checksum(old, h->pages * 8) != h->mapcrc)
        return 0;
    memset(inuse, 0, sizeof inuse);
    u32 index = 0;
    for (u32 i = 0; i < h->files; i++) {
        struct Entry *e = records + i;
        u32 len = UP(e->size) / PAGE;
        if (e->stamp > INT64_MAX || e->size > LIMIT * PAGE || e->name[479] || !valid_path(e->name) ||
            !e->id || e->id >= h->next || e->lba != index || len > h->pages - index ||
            !(S_ISREG(e->mode) || (S_ISDIR(e->mode) && !e->size)) ||
            checksum(old + index, len * 8) != e->data_crc)
            return 0;
        const char *sep = strrchr(e->name, '/');
        int pl = sep - e->name, par = pl == (int)strlen(DOCS);
        for (u32 j = 0; j < h->files; j++) {
            struct Entry *v = records + j;
            if (v->name[479])
                return 0;
            if (j < i && (e->id == v->id || equ(e->name, v->name)))
                return 0;
            if (!par && S_ISDIR(v->mode) && strlen(v->name) == (u64)pl && !memcmp(v->name, e->name, pl))
                par = 1;
        }
        if (!par)
            return 0;
        index += len;
    }
    if (index != h->pages)
        return 0;
    /* Verify before exposing any inode. Use a bounded read-ahead window. */
    for (u32 i = 0; i < h->pages;) {
        u32 k = 1, b = old[i].block;
        if (b >= LIMIT * 2)
            return 0;
        while (k < 16 && i + k < h->pages && b + k < LIMIT * 2 && old[i + k].block == b + k)
            k++;
        if (block_io(body() + 8 * b, 8 * k, slice, 0))
            return 0;
        for (u32 j = 0; j < k; j++)
            if (inuse[b + j]++ || checksum(slice + j * PAGE, PAGE) != old[i + j].crc)
                return 0;
        i += k;
    }
    return 1;
}
static void load_docs(void) {
    struct Header h[2] = {};
    u8 zero[512] = {};
    int has[2];
    for (int i = 0; i < 2; i++) {
        if (block_io(db + i * META, 1, h + i, 0)) {
            damaged();
            return;
        }
        has[i] = !!memcmp(h + i, zero, 512);
    }
    struct Header witness;
    if (block_io(db + 1, 1, &witness, 0)) {
        damaged();
        return;
    }
    witnessed = !memcmp(witness.tag, "PRISMW02", 8);
    if (!has[0] && !has[1]) {
        if (memcmp(&witness, zero, 512))
            damaged();
        return;
    }
    for (int i = 0; i < 2; i++)
        if (has[i] && (memcmp(h[i].tag, "PRISMC02", 8) || checksum(&h[i], 36) != h[i].guard))
            hw.fs_health = 1;
    active = has[1] && (!has[0] || (int32_t)(h[1].generation - h[0].generation) > 0);
    if (!valid_root(active, &h[active])) {
        if (has[active]) {
            hw.fs_health = 1;
            logk("Prism rejected root %d, trying alternate\n", active);
        }
        active = !active;
        if (!valid_root(active, &h[active])) {
            damaged();
            return;
        }
    }
    if (hw.fs_health)
        logk("Prism fallback mounted read-only\n");
    struct Header *r = h + active;
    generation = r->generation;
    nextid = r->next;
    nold = r->pages;
    for (u32 i = 0; i < r->files; i++) {
        struct Entry *e = records + i;
        Node *n = newnode(e->name, e->mode, 0);
        if (!n) {
            damaged();
            return;
        }
        n->len = e->size;
        n->mtime = e->stamp;
        n->object_id = e->id;
        n->map_start = e->lba;
        n->map_count = UP(e->size) / PAGE;
    }
    logk("Prism restored generation %u, %u entries, %u blocks\n", generation, r->files, r->pages);
}
void volume_info(void) {
    if (recount) {
        hw.fs_used = hw.fs_alloc = hw.fs_entries = 0;
        for (int i = 0; i < last; i++)
            if (persistent(pool + i)) {
                hw.fs_used += pool[i].len;
                hw.fs_alloc += UP(pool[i].len);
                hw.fs_entries++;
            }
        recount = 0;
    }
    hw.fs_generation = generation;
    static u64 then;
    if (hw.uptime >= then) {
        then = hw.uptime + 500;
        int p = 0, t = 0;
        for (int i = 0; i < MAXPROC; i++)
            p += !!procs[i].pid;
        for (int i = 0; i < MAXTASK; i++)
            t += !!tasks[i].state;
        extern int used_desc(void);
        hw.processes = p;
        hw.tasks = t;
        hw.descriptors = used_desc();
    }
}
static Node *pending[DOC_LIMIT];
int sync_docs(void) {
    if (!dirty)
        return 0;
    if (frozen())
        return -EROFS;
    u32 start = db + (!active) * META;
    u32 i = 0, ix = 0, seek = 0, written = 0;
    struct Header blank = {};
    memset(inuse, 0, sizeof inuse);
    for (u32 j = 0; j < nold; j++)
        inuse[old[j].block] = 1;
    u32 reserved = nold;
    for (int j = 0; j < last; j++) {
        Node *n = pool + j;
        if (n->live == 2 && n->retired)
            for (u32 k = 0; k < n->map_count; k++) {
                u32 b = backing(n, k).block;
                if (!inuse[b]) {
                    inuse[b] = 1;
                    reserved++;
                }
            }
    }
    for (int j = 0; j < last; j++) {
        Node *n = pool + j;
        if (!persistent(n))
            continue;
        u32 np = UP(n->len) / PAGE;
        if (i == DOC_LIMIT || np > LIMIT - ix || !valid_path(n->path))
            return -ENOSPC;
        struct Entry *e = &records[i];
        *e =
            (struct Entry){.size = n->len, .mode = n->mode, .lba = ix, .stamp = n->mtime, .id = n->object_id};
        cpy(e->name, n->path, sizeof e->name);
        pending[i++] = n;
        ix += np;
    }
    if (!nextid)
        return -EOVERFLOW;
    if (reserved + ix > 2 * LIMIT) {
        u32 need = 0;
        for (u32 j = 0; j < i; j++) {
            Node *n = pending[j];
            for (u32 k = 0; k < UP(n->len) / PAGE; k++) {
                if (k >= n->map_count || npage(n, k * PAGE, 0))
                    need++;
            }
        }
        if (reserved + need > 2 * LIMIT)
            return -EBUSY;
    }
    if (block_io(start, 1, &blank, 1) || flush_ide())
        return damaged();
    for (u32 j = 0; j < i; j++) {
        Node *n = pending[j];
        struct Entry *e = records + j;
        u32 np = UP(n->len) / PAGE;
        for (u32 k = 0; k < np; k++) {
            struct Part *r = &fresh[e->lba + k];
            u32 a = npage(n, k * PAGE, 0);
            if (k < n->map_count && !a) {
                *r = old[n->map_start + k];
                continue;
            }
            void *p = a ? ptr(a) : slice;
            if (!a)
                memset(slice, 0, PAGE);
            r->crc = checksum(p, PAGE);
            /* A CRC match is not a content comparison. A mapped page can be
       * dirty even if it hashes to the same value as its predecessor. */
            if (k < n->map_count && old[n->map_start + k].crc == r->crc) {
                struct Part same = old[n->map_start + k];
                if (page_read(same, slice))
                    return -EIO;
                if (!memcmp(slice, p, PAGE)) {
                    *r = same;
                    continue;
                }
            }
            while (seek < LIMIT * 2 && inuse[seek])
                seek++;
            if (seek == LIMIT * 2)
                return damaged();
            r->block = seek++;
            if (block_io(body() + r->block * 8, 8, p, 1))
                return damaged();
            written++;
        }
        e->data_crc = checksum(fresh + e->lba, np * 8);
    }
    struct Header r = {.tag = "PRISMC02",
                       .files = i,
                       .base = 2,
                       .generation = generation + 1,
                       .crc = checksum(records, 512 * i),
                       .pages = ix,
                       .mapcrc = checksum(fresh, ix * 8),
                       .next = nextid};
    r.guard = checksum(&r, 36);
    if (ix % 64)
        memset(fresh + ix, 0, 8 * (64 - ix % 64));
    if (sectors_io(start + 8, i, records, 1) || sectors_io(start + 8 + DOC_LIMIT, (ix + 63) / 64, fresh, 1) ||
        flush_ide() || block_io(start, 1, &r, 1) || flush_ide() || block_io(start, 1, &blank, 0) ||
        memcmp(&blank, &r, sizeof r))
        return damaged();
    for (u32 j = 0; j < i; j++) {
        Node *n = pending[j];
        n->map_start = records[j].lba;
        n->map_count = UP(n->len) / PAGE;
        if (n->touched && n->indirect) {
            for (u32 k = 0; k < n->map_count; k++) {
                u32 *p = slot(n, k * PAGE, 0);
                if (p && *p && pfrefs(*p) == 1) {
                    pfree(*p);
                    *p = 0;
                }
            }
            n->touched = 0;
        }
    }
    if (!witnessed) {
        struct Header witness = {.tag = "PRISMW02"};
        if (block_io(db + 1, 1, &witness, 1) || flush_ide())
            return damaged();
        witnessed = 1;
    }
    struct Part *swap = old;
    old = fresh;
    fresh = swap;
    nold = ix;
    active = !active;
    generation++;
    dirty = 0;
    volume_info();
    logk("Prism commit %u, %u records, %u bytes, %u new blocks\n", generation, i, hw.fs_used, written);
    return 0;
}
void fs_init(void) {
    crc_init();
    loading = 1;
    struct Header h;
    disk_io(TABLE_LBA, 1, &h, 0);
    if (memcmp(h.tag, "ASTERFS3", 8) || h.files > MAXNODES - 128)
        panic("PrismFS superblock not found (use IDE primary master)");
    /* Reject incompatible geometry before considering any personal writes.
     * Compare with both the BIOS partition and the fixed table end. */
    db = h.base;
    fixed_entries = h.files;
    u8 mbr[512];
    u32 first, count;
    disk_io(0, 1, mbr, 0);
    memcpy(&first, mbr + 454, 4);
    memcpy(&count, mbr + 458, 4);
    u64 end = (u64)db + 2 * META + 16 * LIMIT;
    if (first != TABLE_LBA || count >= (1u << 28) - TABLE_LBA || end > (u64)first + count || db % 8 ||
        !h.files || db < TABLE_LBA + 1 + h.files || h.files > MAXNODES - DOC_LIMIT - 128)
        panic("Prism invalid partition; refusing to mount");
    u32 extent = (TABLE_LBA + 1 + h.files + 7) & ~7u;
    hw.fs_max = LIMIT * PAGE;
    hw.fs_limit = DOC_LIMIT;
    for (u32 i = 0; i < h.files;) {
        int k = min(h.files - i, 96);
        disk_io(TABLE_LBA + 1 + i, k, records, 0);
        for (int j = 0; j < k; j++) {
            struct Entry *e = &records[j];
            if (e->name[479] || *e->name != '/' || rooted(e->name) || lookup(e->name) ||
                (!S_ISREG(e->mode) && (!S_ISDIR(e->mode) || e->size)) ||
                (e->size ? (e->lba != extent || e->size > MAXFILE) : e->lba != 0))
                panic("Prism invalid fixed extent");
            extent += ((u64)e->size + 4095) / 4096 * 8;
            if (extent > db)
                panic("Prism system overlaps personal root");
            Node *n = newnode(e->name, e->mode, 0);
            if (!n)
                panic("Prism system index full");
            n->len = e->size;
            n->disk = e->lba;
            n->mtime = e->stamp;
        }
        i += k;
    }
    if (extent != db)
        panic("Prism fixed table end mismatch");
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
    volume_info();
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
    Node *n = lookup(b);
    return n && S_ISDIR(n->mode) ? n : NULL;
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
static void touch_parent(const char *b) {
    Node *d = parent(b);
    if (d && persistent(d)) {
        d->mtime = clk(0) / NS;
        fs_changed(d);
    }
}
int diropen(int fd, const char *s, int flags, int mode) {
    char b[MAXPATH];
    int rc = pathof(b, fd, s);
    if (rc)
        return rc;
    Node *n = resolve(b);
    if ((flags & O_ACCMODE) == 3)
        return -EINVAL;
    if ((flags & O_TRUNC) && (flags & O_ACCMODE) == O_RDONLY)
        return -EACCES;
    if (n && ((flags & O_CREAT) && (flags & O_EXCL)))
        return -EEXIST;
    if (!loading && ((flags & O_ACCMODE) != O_RDONLY || (flags & (O_CREAT | O_TRUNC))) &&
        (immutable(b) || (rooted(b) && frozen())))
        return -EROFS;
    if (!n && (flags & O_CREAT)) {
        if (!parent(b))
            return -ENOENT;
        int ram = wal_index(b);
        if (!ram && (rc = doc_room(b, 0, NULL, NULL)))
            return rc;
        n = newnode(b, S_IFREG | (mode & 0777), ram ? N_WAL_INDEX : N_REG);
        if (!n)
            return -ENOSPC;
        fs_changed(n);
        touch_parent(b);
    }
    if (!n)
        return -ENOENT;
    if ((flags & O_DIRECTORY) && !S_ISDIR(n->mode))
        return -ENOTDIR;
    if (S_ISDIR(n->mode) && (flags & O_ACCMODE) != O_RDONLY)
        return -EISDIR;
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
        if ((rc = resize(n, 0)))
            return rc;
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
    st->st_dev = persistent(n) || equ(n->path, DOCS) ? 2 : n->disk || immutable(n->path) ? 1 : 3;
    st->st_ino = n->object_id ? (u64)n->object_id + MAXNODES + 1 : 2 + n - pool;
    st->st_mode = n->mode;
    st->st_uid = st->st_gid = 1000;
    st->st_nlink = 1;
    st->st_size = n->len;
    st->st_blocks = UP(n->len) / 512;
    st->st_blksize = 4096;
    /* Do not copy mtime into unrelated fields. Only mtime is durable. */
    st->st_atime = n->access_sec;
    st->st_ctime = n->change_sec;
    st->st_mtime = n->mtime;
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
        e->d_ino = n->object_id ? (u64)n->object_id + MAXNODES + 1 : 2 + n - pool;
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
    if (op != SYS_chdir &&
        (equ(b, DOCS) || equ(b, "/") || below(DOCS, b) || immutable(b) || (frozen() && rooted(b))))
        return -EROFS;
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
        touch_parent(b);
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
        if (!S_ISDIR(n->mode) && op == SYS_rmdir)
            return -ENOTDIR;
        if ((rc = detach(n)))
            return rc;
        touch_parent(b);
        nuke(n);
        return 0;
    }
    if (op == SYS_link) {
        if (rooted(b) || S_ISDIR(n->mode))
            return -ENOTSUP;
        if ((rc = pathof(z, newfd, t)))
            return rc;
        if (!parent(z))
            return -ENOENT;
        if (rooted(z) || immutable(z))
            return -ENOTSUP;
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
        if (immutable(z) || equ(z, DOCS))
            return -EROFS;
        if (mode & ~1)
            return -EINVAL;
        Node *o = lookup(z);
        if (o == n)
            return 0;
        if (n->kind == N_WAL_INDEX || (o && o->kind == N_WAL_INDEX) || wal_index(z))
            return -EXDEV;
        int tree = S_ISDIR(n->mode);
        if ((rooted(b) && !rooted(z)) || (tree && rooted(b) != rooted(z)))
            return -EXDEV;
        if (tree && below(z, b))
            return -EINVAL;
        if ((rc = doc_room(z, n->len, n, o)))
            return rc;
        if (o) {
            if (o->disk)
                return -EROFS;
            if (mode & 1)
                return -EEXIST;
            if (tree != !!S_ISDIR(o->mode))
                return tree ? -ENOTDIR : -EISDIR;
            if (tree)
                for (int i = 0; i < last; i++)
                    if (child(o, pool + i))
                        return -ENOTEMPTY;
        }
        int x = strlen(b), y = strlen(z);
        if (tree)
            for (int i = 0; i < last; i++) {
                Node *v = pool + i;
                if (v->live == 1 && below(v->path, b) && v->kind == N_WAL_INDEX)
                    return -EBUSY;
                if (v->live == 1 && below(v->path, b) &&
                    strlen(v->path) - x + y >= (rooted(z) ? 480 : MAXPATH))
                    return -ENAMETOOLONG;
            }
        /* Never detach a still-live map on a rejected long-path rename. */
        if (o) {
            if ((rc = detach(o)))
                return rc;
            if (prefix(b, "/tmp/.as-save-"))
                n->object_id = o->object_id;
            nuke(o);
        }
        touch_parent(b);
        touch_parent(z);
        fs_changed(n);
        nameit(n, z);
        fs_changed(n);
        if (tree) {
            char tmp[MAXPATH];
            for (int i = 0; i < last; i++) {
                Node *v = pool + i;
                if (v->live == 1 && below(v->path, b)) {
                    memcpy(tmp, z, y);
                    cpy(tmp + y, v->path + x, MAXPATH - y);
                    nameit(v, tmp);
                    fs_changed(v);
                }
            }
            for (int j = 0; j < MAXPROC; j++)
                if (procs[j].pid && (equ(procs[j].cwd, b) || below(procs[j].cwd, b))) {
                    memcpy(tmp, z, y);
                    cpy(tmp + y, procs[j].cwd + x, MAXPATH - y);
                    cpy(procs[j].cwd, tmp, MAXPATH);
                }
        }
        return 0;
    }
    if (op == SYS_truncate)
        return S_ISDIR(n->mode) ? -EISDIR : resize(n, mode);
    return -ENOSYS;
}

/* Only the shell can request deletion, and only within its reserved
 * namespaces. Do not tear apart a store while SQLite still owns a handle.
 * There is no scheduling inside the walk. Hide the complete set, publish
 * one new root and only then free it. On a rejected commit keep all nodes.
 * This removes live names, not old sectors or independent backups. */
int clean_web(u64 id, u64 what) {
    if (!id || id > INT32_MAX || (what != WEB_SCRATCH && what != WEB_DATA && what != WEB_REMOVE))
        return -EINVAL;
    int durable = what != WEB_SCRATCH;
    if (durable && (id <= 100 || frozen()))
        return -EROFS;
    char root[88], state[88], receipt[88], icon[88];
    text(root, sizeof root, durable ? DOCS AS_INDEX_PREFIX "%u" : AS_WEB_TMP "%u", (u32)id);
    text(state, sizeof state, DOCS "/.aster/State-%u", (u32)id);
    text(receipt, sizeof receipt, DOCS "/.aster/Source-%u", (u32)id);
    text(icon, sizeof icon, DOCS AS_ICON_PREFIX "%u", (u32)id);
    static Node *take[MAXNODES];
    int count = 0;
    for (int i = 0; i < last; i++) {
        Node *n = pool + i;
        if (n->live != 1)
            continue;
        if (equ(n->path, root)) {
            if (!S_ISDIR(n->mode))
                return -ENOTDIR;
        } else if (!below(n->path, root)) {
            if (!durable || (!equ(n->path, state) &&
                             !(what == WEB_REMOVE && (equ(n->path, receipt) || equ(n->path, icon)))))
                continue;
            if (!S_ISREG(n->mode))
                return -EINVAL;
        }
        if (n->refs || n->disk)
            return -EBUSY;
        take[count++] = n;
    }
    if (!count)
        return 0;
    for (int i = 0; i < count; i++)
        take[i]->live = 3;
    if (durable) {
        touch_parent(root);
        dirty = recount = 1;
        int rc = sync_docs();
        if (rc) {
            for (int i = 0; i < count; i++)
                take[i]->live = 1;
            recount = 1;
            return rc;
        }
    }
    for (int i = 0; i < count; i++)
        nuke(take[i]);
    return 0;
}
static Node *stat_node(int fd, const char *name) {
    char b[MAXPATH];
    if (name)
        return pathof(b, fd, name) ? NULL : resolve(b);
    Desc *d = fdget(fd);
    return d ? d->file : NULL;
}
int volstat(int fd, const char *name, struct statfs *s) {
    if (!USER_OK(s, sizeof *s))
        return -EFAULT;
    Node *n = stat_node(fd, name);
    if (!n)
        return -ENOENT;
    volume_info();
    memset(s, 0, sizeof(*s));
    s->f_type = 0x41535452;
    s->f_frsize = s->f_bsize = PAGE;
    s->f_namelen = 255;
    if (rooted(n->path)) {
        s->f_blocks = LIMIT;
        s->f_bfree = LIMIT - hw.fs_alloc / PAGE;
        s->f_bavail = frozen() ? 0 : s->f_bfree;
        s->f_files = DOC_LIMIT;
        s->f_ffree = DOC_LIMIT - hw.fs_entries;
        if (frozen())
            s->f_flags = ST_RDONLY;
    } else if (n->disk || immutable(n->path) || equ(n->path, "/")) {
        s->f_blocks = db / 8;
        s->f_flags = ST_RDONLY;
    } else {
        s->f_blocks = ntotal;
        s->f_bfree = s->f_bavail = nfree;
        s->f_files = MAXNODES;
        for (int i = 0; i < MAXNODES; i++)
            s->f_ffree += !pool[i].live;
    }
    return 0;
}
int set_times(int fd, const char *name, const struct timespec *ts, int flags) {
    if (flags & ~(AT_SYMLINK_NOFOLLOW | AT_EMPTY_PATH))
        return -EINVAL;
    if (ts && !USER_OK(ts, 2 * sizeof *ts))
        return -EFAULT;
    Node *n = stat_node(fd, name && !*name && (flags & AT_EMPTY_PATH) ? NULL : name);
    if (!n)
        return -ENOENT;
    if (n->disk || immutable(n->path) || (rooted(n->path) && frozen()))
        return -EROFS;
    if (ts)
        for (int i = 0; i < 2; i++) {
            if (ts[i].tv_nsec != UTIME_OMIT && ts[i].tv_nsec != UTIME_NOW &&
                (ts[i].tv_sec < 0 || ts[i].tv_nsec < 0 || ts[i].tv_nsec >= 1000000000))
                return -EINVAL;
        }
    u64 now = clk(0) / NS;
    if (!ts || ts[0].tv_nsec != UTIME_OMIT) {
        n->access_sec = (!ts || ts[0].tv_nsec == UTIME_NOW) ? now : ts[0].tv_sec;
        n->change_sec = now;
    }
    if (ts && ts[1].tv_nsec == UTIME_OMIT)
        return 0;
    n->mtime = (!ts || ts[1].tv_nsec == UTIME_NOW) ? now : ts[1].tv_sec;
    fs_changed(n);
    return 0;
}
/* Fixed stores only. No hot-plug capability is advertised. */
int volumes(Volume *out, int cap) {
    if (!cap)
        return 2;
    if (cap < 2)
        return -ENOBUFS;
    if (!USER_OK(out, sizeof(Volume) * 2))
        return -EFAULT;
    volume_info();
    out[0] = (Volume){.root = "/system",
                      .unit = PAGE,
                      .flags = VOL_READ | VOL_PERSIST,
                      .items = fixed_entries,
                      .limit = fixed_entries,
                      .capacity = (u64)db * 512,
                      .allocated = (u64)db * 512};
    out[1] = (Volume){.root = DOCS,
                      .unit = PAGE,
                      .flags = VOL_READ | VOL_PERSIST | (frozen() ? 0 : (VOL_WRITE | VOL_RENAME | VOL_MTIME)),
                      .items = hw.fs_entries,
                      .limit = DOC_LIMIT,
                      .capacity = hw.fs_max,
                      .allocated = hw.fs_alloc,
                      .available = frozen() ? 0 : hw.fs_max - hw.fs_alloc,
                      .max_file = hw.fs_max,
                      .metadata = 2ULL * META * 512,
                      .rollback = hw.fs_max};
    return 2;
}

/* In-memory metadata walk. It never follows links, reads payloads, opens a
 * hierarchy of descriptors or recursively calls a user stack. */
int diskuse(int fd, Usage *out) {
    if (!USER_OK(out, sizeof *out))
        return -EFAULT;
    Desc *d = fdget(fd);
    if (!d || !d->file)
        return -EBADF;
    Node *at = d->file;
    if (at->live != 1)
        return -ENOENT;
    if (!rooted(at->path) && !immutable(at->path))
        return -ENOTSUP;
    if (hw.fs_health == 2 && rooted(at->path))
        return -EIO;
    Usage u = {};
    for (int i = 0; i < last; i++) {
        Node *n = pool + i;
        if (n->live != 1 || n->kind == N_WAL_INDEX)
            continue;
        if (n != at && (!S_ISDIR(at->mode) || !below(n->path, at->path)))
            continue;
        if (S_ISDIR(n->mode)) {
            if (n != at)
                u.folders++;
        } else {
            u.files++;
            u.logical += n->len;
            u.allocated += UP(n->len);
        }
    }
    *out = u;
    return 0;
}
