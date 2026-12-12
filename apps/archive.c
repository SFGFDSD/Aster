#include "aster.h"
#include <zlib.h>
/* Small ZIP32 engine (UTF-8 names, stored and deflated streams, extended
 * UTC timestamps). Reject exotic records rather than guessing a path. */
#define LIMIT_BYTES (64u << 20)
#define JOB_LIMIT (128u << 20)
#define MAX_ENTRIES 2048
#define DIRBIT 0x10
typedef struct {
    char src[512], dst[512];
    uint32_t size, compressed, crc, start;
    int method, dir;
    time_t time;
    uint64_t oid, replace;
} Part;
static struct {
    int mode, at, active, cancel, skipped, dos, fractional;
    GHashTable *names;
    char root[512], temp[512], final[512];
    GArray *tasks;
    GByteArray *zip;
    uint8_t *src;
    size_t n;
    uint64_t length, charge;
} job;
static unsigned seq;
static int safe(const char *name) {
    if (!*name || *name == '/' || strchr(name, '\\') || strchr(name, ':') || strpbrk(name, "\r\n\t") ||
        !g_utf8_validate(name, -1, NULL))
        return 0;
    int depth = 0;
    for (const char *s = name;;) {
        const char *t = strchr(s, '/');
        size_t n = t ? (size_t)(t - s) : strlen(s);
        if (++depth > 48 || n < 1 || n > 255 || (n == 1 && s[0] == '.') || (n == 2 && !strncmp(s, "..", 2)))
            return 0;
        char part[256];
        memcpy(part, s, n);
        part[n] = 0;
        if (!portable_component(part))
            return 0;
        if (!t)
            return 1;
        s = t + 1;
    }
}
static int queue(Part p) {
    if (job.tasks->len >= MAX_ENTRIES || g_hash_table_contains(job.names, p.dst))
        return 0;
    g_hash_table_add(job.names, g_strdup(p.dst));
    job.length += p.size;
    job.charge += (p.size + 4095ULL) & ~4095ULL;
    if (job.length > JOB_LIMIT || p.size > LIMIT_BYTES)
        return 0;
    g_array_append_val(job.tasks, p);
    return 1;
}
static int scan(const char *src, const char *dest, int level) {
    struct stat st;
    if (stat(src, &st) || level > 48 || strlen(dest) >= 477 || st.st_size > LIMIT_BYTES ||
        (!job.mode && (!safe(dest) || st.st_mtime < 0 || (uint64_t)st.st_mtime > UINT32_MAX)))
        return 0;
    Part p = {.size = st.st_size, .dir = S_ISDIR(st.st_mode), .time = st.st_mtime, .oid = st.st_ino};
    STR(p.src, src);
    STR(p.dst, dest);
    if (job.mode == 2) {
        struct stat at;
        if (!stat(dest, &at)) {
            if (level || p.dir || !S_ISREG(at.st_mode))
                return 0;
            p.replace = at.st_ino;
        }
    }
    if (!queue(p))
        return 0;
    if (!p.dir)
        return 1;
    DIR *d = opendir(src);
    if (!d)
        return 0;
    struct dirent *e;
    int ok = 1;
    while (ok && (e = readdir(d))) {
        if (EQ(e->d_name, ".") || EQ(e->d_name, ".."))
            continue;
        char a[512], b[512];
        ok = FMT(a, "%s/%s", src, e->d_name) < 480 && FMT(b, "%s/%s", dest, e->d_name) < 480 &&
             scan(a, b, level + 1);
    }
    closedir(d);
    return ok;
}
static uint32_t u16(const uint8_t *p) {
    return p[0] + (p[1] << 8);
}
static uint32_t u32(const uint8_t *p) {
    return u16(p) + (u16(p + 2) << 16);
}
static void bytes(const void *p, int n) {
    g_byte_array_append(job.zip, p, n);
}
static void d16(uint16_t n) {
    bytes(&n, 2);
}
static void d32(uint32_t n) {
    bytes(&n, 4);
}
static uint32_t stampzip(time_t t) {
    struct tm l;
    localtime_r(&t, &l);
    return (unsigned)CLAMP(l.tm_year - 80, 0, 127) << 25 | (l.tm_mon + 1) << 21 | l.tm_mday << 16 |
           l.tm_hour << 11 | l.tm_min << 5 | l.tm_sec / 2;
}
/* Some archivers only store the extended time in the local header. Never
 * guess a time when two explicit UTC mtimes contradict each other. */
static int extra_time(const uint8_t *q, int n, time_t *stamp) {
    while (n >= 4) {
        int tag = u16(q), sz = u16(q + 2);
        q += 4;
        n -= 4;
        if (sz > n)
            return 0;
        time_t utc = -1;
        if (tag == 0x5455) {
            if (!sz)
                return 0;
            if (q[0] & 1) {
                if (sz < 5)
                    return 0;
                utc = u32(q + 1);
            }
        } else if (tag == 10 && sz >= 4) {
            int x = 4;
            while (x + 4 <= sz) {
                int key = u16(q + x), k = u16(q + x + 2);
                x += 4;
                if (k > sz - x)
                    return 0;
                if (key == 1) {
                    if (k < 24)
                        return 0;
                    uint64_t ft = ((uint64_t)u32(q + x + 4) << 32) | u32(q + x);
                    if (!ft)
                        break;
                    if (ft < 116444736000000000ULL)
                        return 0;
                    ft -= 116444736000000000ULL;
                    if (ft % 10000000)
                        job.fractional = 1;
                    utc = ft / 10000000;
                    break;
                }
                x += k;
            }
        }
        if (utc >= 0) {
            if (*stamp >= 0 && utc != *stamp)
                return 0;
            *stamp = utc;
        }
        q += sz;
        n -= sz;
    }
    return !n;
}
static time_t dos_time(uint32_t d) {
    job.dos = 1;
    struct tm l = {.tm_sec = (d & 31) * 2,
                   .tm_min = d >> 5 & 63,
                   .tm_hour = d >> 11 & 31,
                   .tm_mday = d >> 16 & 31,
                   .tm_mon = ((int)(d >> 21) & 15) - 1,
                   .tm_year = (d >> 25) + 80,
                   .tm_isdst = -1};
    time_t t = mktime(&l);
    return t >= 0 && stampzip(t) == d ? t : -1;
}
static void zip_header(Part *p, int central) {
    int n = strlen(p->dst) + p->dir;
    d32(central ? 0x02014b50 : 0x04034b50);
    if (central)
        d16(20);
    d16(20);
    d16(0x800);
    d16(p->method);
    d32(stampzip(p->time));
    d32(p->crc);
    d32(p->compressed);
    d32(p->size);
    d16(n);
    d16(9);
    if (central) {
        d16(0);
        d16(0);
        d16(0);
        d32(p->dir ? DIRBIT : 0);
        d32(p->start);
    }
    bytes(p->dst, n - p->dir);
    if (p->dir)
        bytes("/", 1);
    d16(0x5455);
    d16(5);
    uint8_t f = 1;
    bytes(&f, 1);
    d32(p->time);
}
static int parse_zip(void) {
    uint8_t *z = job.src;
    int end = (int)job.n - 22;
    while (end >= 0 && end > (int)job.n - 65559 && u32(z + end) != 0x06054b50)
        end--;
    if (end < 0 || u32(z + end) != 0x06054b50 || u32(z + end + 4) != 0 ||
        end + 22 + u16(z + end + 20) != job.n)
        return 0;
    int n = u16(z + end + 10);
    size_t c = u32(z + end + 16);
    size_t limit = c;
    if (n > MAX_ENTRIES || u16(z + end + 8) != n || c + u32(z + end + 12) != (size_t)end)
        return 0;
    for (int i = 0; i < n; i++) {
        if (c + 46 > job.n)
            return 0;
        const uint8_t *e = z + c;
        if (u32(e) != 0x02014b50 || (u16(e + 8) & 1))
            return 0;
        int len = u16(e + 28), ex = u16(e + 30);
        c += 46 + len + ex + u16(e + 32);
        if (c > (size_t)end || len < 1 || len > 462 || memchr(e + 46, 0, len))
            return 0;
        Part p = {.method = u16(e + 10),
                  .crc = u32(e + 16),
                  .size = u32(e + 24),
                  .compressed = u32(e + 20),
                  .time = -1};
        if (p.method != 8 && p.method != 0)
            return 0;
        if ((u32(e + 38) >> 16 & 0170000) == 0120000)
            return 0;
        size_t l = u32(e + 42);
        if (l + 30 + len > limit || (u16(z + l + 6) & 1) || u32(z + l) != 0x04034b50 ||
            u16(z + l + 26) != len || u16(z + l + 8) != p.method || memcmp(z + l + 30, e + 46, len))
            return 0;
        int extra = u16(z + l + 28);
        l += 30 + len;
        if (l + extra > limit || !extra_time(e + 46 + len, ex, &p.time) || !extra_time(z + l, extra, &p.time))
            return 0;
        if (p.time < 0)
            p.time = dos_time(u32(e + 12));
        l += extra;
        if (p.time < 0 || l + p.compressed > limit)
            return 0;
        p.start = l;
        char nm[512];
        memcpy(nm, e + 46, len);
        nm[len] = 0;
        if (nm[len - 1] == '/') {
            p.dir = 1;
            nm[len - 1] = 0;
            if (p.size || p.crc)
                return 0;
        }
        if (!safe(nm) || FMT(p.dst, "%s/%s", job.temp, nm) >= 479 || !queue(p))
            return 0;
    }
    return c == (size_t)end;
}
static int setdate(const char *s, time_t t) {
    struct timespec ts[2] = {{t, 0}, {t, 0}};
    return utimensat(AT_FDCWD, s, ts, 0) == 0;
}
static int one(Part *p) {
    if (job.mode != 1) {
        struct stat st;
        if (stat(p->src, &st) || st.st_ino != p->oid || st.st_mtime != p->time || st.st_size != p->size)
            return 0;
    }
    if (job.mode == 0) {
        p->start = job.zip->len;
        if (p->dir) {
            zip_header(p, 0);
            return 1;
        }
        gchar *s = NULL;
        gsize n;
        if (!g_file_get_contents(p->src, &s, &n, NULL) || n != p->size) {
            g_free(s);
            return 0;
        }
        p->crc = crc32(0, (uint8_t *)s, n);
        z_stream z = {};
        uint8_t *buff = g_malloc(compressBound(n) + 48);
        z.next_in = (void *)s;
        z.avail_in = n;
        z.next_out = buff;
        z.avail_out = compressBound(n) + 48;
        int ok = deflateInit2(&z, 5, Z_DEFLATED, -15, 8, Z_DEFAULT_STRATEGY) == Z_OK &&
                 deflate(&z, Z_FINISH) == Z_STREAM_END;
        deflateEnd(&z);
        p->method = ok && z.total_out < n ? 8 : 0;
        p->compressed = p->method ? z.total_out : n;
        zip_header(p, 0);
        bytes(p->method ? (void *)buff : (void *)s, p->compressed);
        g_free(s);
        g_free(buff);
        return 1;
    }
    if (job.mode == 1) {
        char *dir = g_path_get_dirname(p->dst);
        int ok = g_mkdir_with_parents(dir, 0755) == 0;
        g_free(dir);
        if (!ok)
            return 0;
    }
    if (p->dir)
        return !mkdir(p->dst, 0755) || ((job.mode == 1 || job.mode == 3) && errno == EEXIST);
    if (job.mode == 2) {
        struct stat at;
        int present = !stat(p->dst, &at);
        if (p->replace ? (!present || at.st_ino != p->replace) : present)
            return 0;
    }
    if ((job.mode == 1 || job.mode == 3) && !access(p->dst, F_OK))
        return 0;
    uint8_t *data = NULL;
    int ok = 1;
    if (job.mode == 2 || job.mode == 3) {
        gsize n;
        ok = g_file_get_contents(p->src, (gchar **)&data, &n, NULL) && n == p->size;
    } else {
        data = g_malloc(p->size + 1);
        if (p->method == 8) {
            z_stream z = {};
            z.next_in = job.src + p->start;
            z.avail_in = p->compressed;
            z.next_out = data;
            z.avail_out = p->size + 1;
            ok = inflateInit2(&z, -15) == Z_OK && inflate(&z, Z_FINISH) == Z_STREAM_END &&
                 z.total_out == p->size && z.total_in == p->compressed;
            inflateEnd(&z);
        } else if (p->compressed != p->size)
            ok = 0;
        else
            memcpy(data, job.src + p->start, p->size);
        if (ok)
            ok = crc32(0, data, p->size) == p->crc;
    }
    if (ok) {
        char t[110];
        FMT(t, "/tmp/.as-copy-%u", ++seq);
        int fd = open(t, O_CREAT | O_EXCL | O_WRONLY, 0600);
        ok = fd >= 0 && write(fd, data, p->size) == p->size && setdate(t, p->time) && !rename(t, p->dst) &&
             !fsync(fd);
        if (fd >= 0)
            close(fd);
        if (!ok)
            unlink(t);
    }
    g_free(data);
    return ok;
}
static int finish(void) {
    if (!job.mode) {
        uint32_t start = job.zip->len;
        for (unsigned i = 0; i < job.tasks->len; i++)
            zip_header(&g_array_index(job.tasks, Part, i), 1);
        uint32_t len = job.zip->len - start;
        d32(0x06054b50);
        d32(0);
        d16(job.tasks->len);
        d16(job.tasks->len);
        d32(len);
        d32(start);
        d16(0);
        return access(job.final, F_OK) != 0 && store(job.final, job.zip->data, job.zip->len);
    }
    for (int i = (int)job.tasks->len - 1; i >= 0; i--) {
        Part *p = &g_array_index(job.tasks, Part, i);
        if (p->dir && !setdate(p->dst, p->time))
            return 0;
    }
    if ((job.mode == 1 || job.mode == 3) && (access(job.final, F_OK) == 0 || rename(job.temp, job.final)))
        return 0;
    return commit();
}
static void clean(const char *p) {
    DIR *d = opendir(p);
    if (!d)
        return;
    struct dirent *e;
    while ((e = readdir(d))) {
        if (EQ(e->d_name, ".") || EQ(e->d_name, ".."))
            continue;
        char n[520];
        FMT(n, "%s/%s", p, e->d_name);
        struct stat st;
        if (stat(n, &st))
            continue;
        if (S_ISDIR(st.st_mode))
            clean(n);
        else
            unlink(n);
    }
    closedir(d);
    rmdir(p);
}
static void stop(const char *notice) {
    int install = job.mode == 3, success = job.active == 0;
    if ((job.mode == 1 || install) && *job.temp && job.active == 2) {
        clean(job.temp);
        if (!commit() || !access(job.temp, F_OK))
            notice = "未发布 · 清理未完成，请检查个人卷";
    }
    if (job.names)
        g_hash_table_unref(job.names);
    if (job.tasks)
        g_array_free(job.tasks, TRUE);
    if (job.zip)
        g_byte_array_unref(job.zip);
    g_free(job.src);
    memset(&job, 0, sizeof job);
    files_refresh();
    toast(notice);
    if (install)
        site_copied(success);
}
void zip_start(const char *name, GPtrArray *sources, int mode) {
    if (job.active || hw.fs_health) {
        if (sources)
            g_ptr_array_unref(sources);
        toast(hw.fs_health ? "个人卷只读 · 请先恢复" : "请先结束当前任务");
        if (mode == 3)
            site_copied(0);
        return;
    }
    job.active = 1;
    job.names = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    job.mode = mode;
    job.tasks = g_array_new(FALSE, FALSE, sizeof(Part));
    int ok = 1;
    if (!mode) {
        STR(job.final, name);
        job.zip = g_byte_array_new();
    }
    if (mode == 1) {
        struct stat st;
        ok = !stat(name, &st) && st.st_size >= 22 && st.st_size <= (JOB_LIMIT + (2u << 20)) &&
             hw.ram_free > 120 + st.st_size / 1048576 &&
             g_file_get_contents(name, (char **)&job.src, &job.n, NULL);
        STR(job.root, name);
        char *s = strrchr(job.root, '.');
        if (s)
            *s = 0;
        STR(job.final, job.root);
        if (!*base(job.root))
            ok = 0;
        for (int i = 2; ok && !access(job.final, F_OK); i++) {
            char n[512];
            if (FMT(n, "%s (%d)", job.root, i) >= 479 || i > 4100) {
                ok = 0;
                break;
            }
            STR(job.final, n);
        }
        FMT(job.temp, CFG "/unpack-%lu-%u", (unsigned long)time(NULL), ++seq);
        ok = ok && parse_zip() && mkdir(job.temp, 0700) == 0;
        if (ok)
            job.active = 2;
    }
    if (mode == 3) {
        struct stat st;
        char dst[512];
        STR(job.final, name);
        FMT(job.temp, CFG "/replica-%ld-%u", (long)time(NULL), ++seq);
        const char *src = sources->pdata[0];
        ok = !stat(src, &st) && !mkdir(job.temp, 0700);
        if (ok) {
            job.active = 2;
            if (S_ISDIR(st.st_mode))
                STR(dst, job.temp);
            else
                ok = FMT(dst, "%s/%s", job.temp, base(src)) < 480;
            if (ok)
                ok = scan(src, dst, 0);
        }
        g_ptr_array_unref(sources);
        sources = NULL;
    }
    if (sources) {
        for (unsigned i = 0; ok && i < sources->len; i += mode == 2 ? 2 : 1)
            ok = scan(sources->pdata[i], mode == 2 ? sources->pdata[i + 1] : base(sources->pdata[i]), 0);
        g_ptr_array_unref(sources);
    }
    if (!ok || job.tasks->len == 0 || hw.ram_free < 90 + job.length / 524288)
        stop("任务未启动 · 检查格式、内存或路径（单项上限 64 MiB）");
    else if (mode && mode != 2 && job.tasks->len > hw.fs_limit - hw.fs_entries)
        stop("条目数不足 · 无法展开");
    else if (mode && mode != 2 && job.charge > (uint64_t)hw.fs_max - hw.fs_alloc)
        stop("个人卷可分配空间不足");
    else
        dirty = 1;
}
int zip_busy(void) {
    return job.active;
}
void zip_skipped(int n) {
    if (job.active && job.mode == 2)
        job.skipped = n;
}
void zip_cancel(void) {
    job.cancel = 1;
}
void zip_tick(void) {
    if (!job.active)
        return;
    if (job.cancel) {
        stop(job.mode == 2 ? "已取消 · 已经复制完成的文件保留" : "已取消 · 未切换到新版本或发布新文件");
        return;
    }
    if (job.at < (int)job.tasks->len) {
        if (!one(&g_array_index(job.tasks, Part, job.at))) {
            stop("操作部分失败 · 请核对空间、CRC 和同名项目");
            return;
        }
        job.at++;
        dirty = 1;
        return;
    }
    int ok = finish();
    if (ok)
        job.active = 0;
    if (ok && job.mode == 2) {
        char msg[135];
        FMT(msg, "复制完成 %u 项（含子项）· 跳过 %d 个来源", job.tasks->len, job.skipped);
        stop(msg);
        return;
    }
    stop(!ok                               ? "提交失败 · 请核验个人卷"
         : job.mode == 0                   ? "ZIP 已保存"
         : job.mode == 1 && job.fractional ? (job.dos ? "已解压 · DOS 本地时间 2 秒，其他时间精确到秒"
                                                      : "已解压 · 时间已舍去不足 1 秒的部分")
         : job.mode == 1 ? (job.dos ? "已解压 · 部分时间按 DOS 本地时间（2 秒精度）" : "已解压到同目录")
                         : "复制完成");
}
void job_paint(void) {
    if (!job.active)
        return;
    int x = MW() - 354, y = HOME_Y + AVH - 91;
    rect(x, y, 337, 72, 9, PANEL, 1);
    border(x, y, 337, 72, 9, LINE, 1);
    char b[200];
    FMT(b, "%s   %d / %d  ·  Esc 取消",
        job.mode == 3   ? "应用副本"
        : job.mode == 2 ? "复制"
        : job.mode      ? "解压"
                        : "打包",
        job.at, job.tasks->len);
    label(b, x + 14, y + 23, 293, 13, 1, INK, -1);
    rect(x + 14, y + 48, 304, 5, 2, SOFT, 1);
    rect(x + 14, y + 48, 304 * job.at / MAX(1, job.tasks->len), 5, 2, ACCENT, 1);
}
