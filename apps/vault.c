#include "web.h"
#include <sqlite3.h>
/* A source and an engine group are different objects. Only a currently
 * bound first-party document can change one exact DOM origin. Broader
 * actions use the actual WebKitWebsiteData object, never suffix guesses.
 * No private or installed-app context is passed to the regular manager. */
#define STORE PROFILE "/Data"
#define LOCAL_DB STORE "/LocalStorage"
#define WEB_DB STORE "/IndexedDB/v1"
#define NDATA 14
#define MAX_LIST 1536
static const char bridge[] =
#include "inspect.inc"
    ;
static const char *classes[] = {"Cookie",   "本地存储",     "会话存储",    "IndexedDB",
                                "缓存存储", "服务工作线程", "私有文件系统"};
static const char *kinds[] = {"内存缓存",  "磁盘缓存",  "离线应用",     "会话存储", "本地存储",
                              "WebSQL",    "IndexedDB", "插件数据",     "Cookie",   "设备标识盐",
                              "HSTS 策略", "跟踪保护",  "服务工作线程", "缓存存储"};
typedef struct {
    char *label;
    WebKitWebsiteData *record;
    int origin;
    char *path;
} Place;
typedef struct {
    int group, n;
    gint64 bytes;
    char *key, *meta;
    SoupCookie *cookie;
    GPtrArray *tables;
} Entry;
/* Child rows are read-only; they never receive an ITEM action. */
static int table_of = -1, parent_skip;
static guint tables_seen;
enum { COOKIE_VIEW = 2, PERM_VIEW = 88, TABLE_VIEW = 89 };
static GPtrArray *places, *rows;
static WebKitWebsiteDataManager *store_manager;
static WebKitCookieManager *jar;
static char scope[512], status[256];
static int exact, category = -1, skip, working, errors, partial, loading, capable[7], protect;
static int seq, nav, scanned, which = -1, readback, op, slot, own, selected, nonce, token;
static guint64 began;
static gint64 origin_usage, origin_quota;
static int ambiguous;
static char *target;
static int targetclass, required, uncertain;
/* At most one on-screen receipt, cleared on the next independent read.
 * Only counts, the selected scope and disposition; never a log of values. */
static int previous[7], receipt;
static char result[350], portion[144], verdict[300];
/* Reports describe browser-observable rows, not filesystem bytes or an
 * erasure of the site account. Keep the operation's unit explicit. */
static const char *operation_label(void) {
    if (op == 4)
        return "整个引擎分组";
    if (op == 5)
        return kinds[targetclass];
    if (op == 3 || op == 6)
        return "已选来源类别";
    return classes[targetclass];
}
/* A storage name is opaque site input. Quote non-printing characters,
 * controls and separators for display, NOT for calling the engine. Distinct
 * raw keys (even empty, RTL marks and literal backslashes) stay distinct. */
static char *print_name(const char *raw) {
    GString *b = g_string_new(NULL);
    for (const char *s = raw; *s; s = g_utf8_next_char(s)) {
        gunichar c = g_utf8_get_char(s);
        if (c == '\\')
            g_string_append(b, "\\\\");
        else if (!g_unichar_isprint(c) || g_unichar_type(c) == G_UNICODE_FORMAT ||
                 (g_unichar_isspace(c) && (c != ' ' || s == raw || !s[1])))
            g_string_append_printf(b, "\\u{%04X}", c);
        else
            g_string_append_unichar(b, c);
    }
    if (!*raw)
        g_string_append(b, "（空名称）");
    return g_string_free(b, FALSE);
}
static void key_field(const char *key) {
    char *display = print_name(key);
    char *sum = g_compute_checksum_for_string(G_CHECKSUM_SHA256, key, -1);
    char d[118];
    FMT(d, "名称 · %zu B · 标识 %.10s · 值隐藏", strlen(key), sum);
    askfield(d, display);
    g_free(display);
    g_free(sum);
}
static char *hostpart;
const char *origin_of(const char *uri, char buf[512]) {
    if (!uri || !HTTP(uri))
        return NULL;
    GUri *u = g_uri_parse(uri, G_URI_FLAGS_SCHEME_NORMALIZE, NULL);
    if (!u)
        return NULL;
    char *s = g_uri_join(G_URI_FLAGS_SCHEME_NORMALIZE, g_uri_get_scheme(u), NULL, g_uri_get_host(u),
                         g_uri_get_port(u), "", NULL, NULL);
    g_uri_unref(u);
    if (!s)
        return NULL;
    if (g_str_has_suffix(s, "/"))
        s[strlen(s) - 1] = 0;
    int ok = strlen(s) < 512 && valid_url(s, 0);
    if (ok)
        g_strlcpy(buf, s, 512);
    g_free(s);
    return ok ? buf : NULL;
}
static void drop_place(void *p) {
    Place *v = p;
    g_free(v->label);
    g_free(v->path);
    if (v->record)
        webkit_website_data_unref(v->record);
    g_free(p);
}
static void drop_row(void *p) {
    Entry *r = p;
    g_free(r->key);
    g_free(r->meta);
    if (r->cookie)
        soup_cookie_free(r->cookie);
    if (r->tables)
        g_ptr_array_unref(r->tables);
    g_free(r);
}
static Place *place(const char *name, int is_origin) {
    if (!name || !*name || strlen(name) >= sizeof scope || !g_utf8_validate(name, -1, NULL)) {
        partial = 1;
        return NULL;
    }
    for (int i = 0; i < places->len; i++) {
        Place *p = places->pdata[i];
        if (p->origin == is_origin && EQ(p->label, name))
            return p;
    }
    if (places->len >= MAX_LIST) {
        partial = 1;
        return NULL;
    }
    Place *p = g_new0(Place, 1);
    p->origin = is_origin;
    p->label = g_strdup(name);
    g_ptr_array_add(places, p);
    return p;
}
static int place_cmp(gconstpointer a, gconstpointer b) {
    const Place *x = *(Place **)a, *y = *(Place **)b;
    return x->origin == y->origin ? g_ascii_strcasecmp(x->label, y->label) : y->origin - x->origin;
}
static void append(int group, const char *key, int n, gint64 bytes, const char *meta, SoupCookie *c) {
    if (rows->len >= MAX_LIST || !key || !g_utf8_validate(key, -1, NULL) || strlen(key) > 2048) {
        partial = 1;
        return;
    }
    Entry *r = g_new0(Entry, 1);
    r->group = group;
    r->n = n;
    r->bytes = bytes;
    r->key = g_strdup(key);
    r->meta = g_strdup(meta);
    r->cookie = c ? soup_cookie_copy(c) : NULL;
    g_ptr_array_add(rows, r);
}
/* Engine enumeration order can change between reads. A refresh of an
 * unchanged inventory should not move another name under the pointer. Sort
 * the raw names, never localized labels or truncated display strings. */
static int entry_cmp(gconstpointer a, gconstpointer b) {
    const Entry *x = *(Entry **)a, *y = *(Entry **)b;
    return x->group == y->group ? strcmp(x->key, y->key) : x->group - y->group;
}
static int count(int k) {
    int n = 0;
    for (int j = 0; j < rows->len; j++)
        n += ((Entry *)rows->pdata[j])->group == k;
    return n;
}
static Place *focus_place(void) {
    return *scope && exact != COOKIE_VIEW ? place(scope, exact) : NULL;
}
static WebKitWebsiteData *record(void) {
    Place *p = focus_place();
    return p ? p->record : NULL;
}
static unsigned types(void) {
    WebKitWebsiteData *d = record();
    return d ? webkit_website_data_get_types(d) : 0;
}
static int doc(Tab *t) {
    return t && t->seq && t->view && browser(t->owner) && !t->priv && !t->loading && !t->error && !t->home &&
           t->has_document && HTTP(t->uri) && same_origin(scope, t->uri);
}
static Tab *bound(void) {
    for (int i = 0; i < MAXTABS; i++)
        if (tabs[i].seq == seq && tabs[i].nav == nav && doc(tabs + i))
            return tabs + i;
    return NULL;
}
static void remember_origin(const char *u) {
    char s[512];
    if (origin_of(u, s))
        place(s, 1);
}
/* SQLite is read-only here. No UPDATE, schema operation, IDB decoding,
 * raw value preview or inference of a missing permission from disk names. */
static void scan_folders(const char *path, int local) {
    DIR *d = opendir(path);
    if (!d)
        return;
    struct dirent *e;
    while ((e = readdir(d))) {
        char *s = g_strdup(e->d_name);
        if (local) {
            if (!g_str_has_suffix(s, ".localstorage")) {
                g_free(s);
                continue;
            }
            s[strlen(s) - 13] = 0;
        }
        char *first = strchr(s, '_'), *last = strrchr(s, '_');
        if (first && last && last > first && last[1]) {
            *first++ = 0;
            *last++ = 0;
            char *end = NULL;
            long port = strtol(last, &end, 10);
            if ((EQ(s, "http") || EQ(s, "https")) && *first && end && !*end && port >= 0 && port < 65536 &&
                !strpbrk(first, "/?#@%\\:")) {
                char id[512], uri[512], buf[512];
                FMT(id, "%s_%s_%s", s, first, last);
                if (port)
                    FMT(uri, "%s://%s:%ld", s, first, port);
                else
                    FMT(uri, "%s://%s", s, first);
                Place *g = origin_of(uri, buf) ? place(buf, 1) : NULL;
                if (g && !g->path)
                    g->path = g_strdup(id);
            }
        }
        g_free(s);
    }
    closedir(d);
}
/* Bound optional metadata work on the compositor thread. On time-out
 * show unavailable, never an authoritative zero or an editable partial. */
static guint64 catalogue_start;
static int busy_catalogue(void *unused) {
    return stamp() - catalogue_start > 800;
}
static sqlite3 *reader(const char *path) {
    sqlite3 *db = NULL;
    if (sqlite3_open_v2(path, &db, SQLITE_OPEN_READONLY | SQLITE_OPEN_NOMUTEX, NULL) != SQLITE_OK) {
        sqlite3_close(db);
        return NULL;
    }
    sqlite3_create_collation(db, "IDBKEY", SQLITE_UTF8, NULL, profile_bytes);
    sqlite3_db_config(db, SQLITE_DBCONFIG_TRUSTED_SCHEMA, 0, NULL);
    sqlite3_progress_handler(db, 8192, busy_catalogue, NULL);
    return db;
}
/* The disk catalogue is provisional: it can trail a live transaction.
 * Use one grouped query, never open (which might create/upgrade) the DB
 * with JavaScript. No keys or structured-clone payloads reach the UI. */
static void object_stores(sqlite3 *db, Entry *dbrow) {
    if (tables_seen >= MAX_LIST)
        return;
    const char *q =
        "SELECT s.name,coalesce(c.n,0),coalesce(c.b,0) FROM ObjectStoreInfo s "
        "LEFT JOIN (SELECT objectStoreID,count(*) n,sum(length(value)) b "
        "FROM Records NOT INDEXED GROUP BY objectStoreID) c ON s.id=c.objectStoreID ORDER BY s.id LIMIT 1537";
    sqlite3_stmt *s = NULL;
    if (sqlite3_prepare_v2(db, q, -1, &s, NULL) != SQLITE_OK) {
        sqlite3_finalize(s);
        return;
    }
    GPtrArray *list = g_ptr_array_new_with_free_func(drop_row);
    int rc;
    while ((rc = sqlite3_step(s)) == SQLITE_ROW) {
        const char *name = (const char *)sqlite3_column_text(s, 0);
        if (!name || sqlite3_column_bytes(s, 0) > 1024 ||
            strlen(name) != (size_t)sqlite3_column_bytes(s, 0) || !g_utf8_validate(name, -1, NULL) ||
            tables_seen >= MAX_LIST)
            break;
        Entry *r = g_new0(Entry, 1);
        r->key = g_strdup(name);
        r->n = sqlite3_column_int(s, 1);
        r->bytes = sqlite3_column_int64(s, 2);
        g_ptr_array_add(list, r);
        tables_seen++;
    }
    sqlite3_finalize(s);
    if (rc != SQLITE_DONE) {
        g_ptr_array_unref(list);
        return;
    }
    if (dbrow->tables)
        g_ptr_array_unref(dbrow->tables);
    dbrow->tables = list;
    if (diagnostics)
        fprintf(stderr, "[vault] indexed tables=%u\n", list->len);
}
static Entry *table_owner(void) {
    if (table_of < 0 || table_of >= (int)rows->len)
        return NULL;
    Entry *r = rows->pdata[table_of];
    return r->group == 3 && r->tables ? r : NULL;
}
static void from_sql(Place *p, int live) {
    if (!p || !p->path)
        return;
    catalogue_start = stamp();
    char path[512];
    sqlite3_stmt *st = NULL;
    if (!live) {
        FMT(path, LOCAL_DB "/%s.localstorage", p->path);
        if (!access(path, F_OK)) {
            sqlite3 *db = reader(path);
            if (db && sqlite3_prepare_v2(db, "SELECT key,length(value) FROM ItemTable LIMIT 1201", -1, &st,
                                         NULL) == SQLITE_OK) {
                int r;
                while ((r = sqlite3_step(st)) == SQLITE_ROW) {
                    const char *key = (const char *)sqlite3_column_text(st, 0);
                    if (!key || strlen(key) != (size_t)sqlite3_column_bytes(st, 0)) {
                        partial = 1;
                        break;
                    }
                    append(1, key, 1, sqlite3_column_int64(st, 1) + g_utf8_strlen(key, -1) * 2, NULL, NULL);
                }
                if (r != SQLITE_DONE || count(1) > 1200)
                    partial = 1;
                else
                    capable[1] = 1;
            } else
                partial = 1;
            sqlite3_finalize(st);
            st = NULL;
            sqlite3_close(db);
        }
    }
    FMT(path, WEB_DB "/%s", p->path);
    DIR *d = opendir(path);
    if (!d)
        return;
    struct dirent *e;
    int seen = 0;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.')
            continue;
        if (++seen > 64) {
            partial = 1;
            break;
        }
        char file[512];
        if (FMT(file, "%s/%s/IndexedDB.sqlite3", path, e->d_name) >= sizeof file)
            continue;
        if (access(file, F_OK))
            continue;
        sqlite3 *db = reader(file);
        int ok = 0;
        if (db &&
            sqlite3_prepare_v2(
                db,
                "SELECT value, (SELECT count(*) FROM Records NOT INDEXED), (SELECT count(*) FROM ObjectStoreInfo), (SELECT sum(length(value)) FROM Records NOT INDEXED) FROM IDBDatabaseInfo WHERE key='DatabaseName'",
                -1, &st, NULL) == SQLITE_OK &&
            sqlite3_step(st) == SQLITE_ROW) {
            int n = sqlite3_column_bytes(st, 0);
            const void *data = sqlite3_column_blob(st, 0);
            /* WebKit stores DatabaseName as little-endian UTF-16. x86-64
             * needs no iconv/gconv module. Keep private record values in SQLite. */
            char *name = NULL;
            if (data && n > 0 && n <= 2048 && n % 2 == 0) {
                gunichar2 units[1024];
                memcpy(units, data, n);
                int k;
                for (k = 0; k < n / 2 && units[k]; k++)
                    ;
                if (k == n / 2)
                    name = g_utf16_to_utf8(units, n / 2, NULL, NULL, NULL);
            } else if (!n && sqlite3_column_type(st, 0) == SQLITE_BLOB)
                name = g_strdup("");
            if (name) {
                char detail[128];
                int nr = sqlite3_column_int(st, 1);
                FMT(detail, "%d 个表 · %d 条", sqlite3_column_int(st, 2), nr);
                if (diagnostics)
                    fprintf(stderr, "[vault] measured IndexedDB %d records\n", nr);
                gint64 bytes = sqlite3_column_int64(st, 3);
                if (live) {
                    for (int j = 0; j < rows->len; j++) {
                        Entry *r = rows->pdata[j];
                        if (r->group != 3 || !EQ(r->key, name))
                            continue;
                        r->n = nr;
                        r->bytes = bytes;
                        g_free(r->meta);
                        r->meta = g_strdup(detail);
                        object_stores(db, r);
                    }
                } else {
                    int nrows = rows->len;
                    append(3, name, nr, bytes, detail, NULL);
                    if (rows->len > nrows)
                        object_stores(db, rows->pdata[nrows]);
                }
                ok = 1;
                g_free(name);
            }
        }
        if (!ok && !live)
            partial = 1;
        if (!ok && diagnostics)
            fprintf(stderr, "[vault] count unavailable %d\n", db ? sqlite3_errcode(db) : -1);
        sqlite3_finalize(st);
        st = NULL;
        sqlite3_close(db);
    }
    closedir(d);
    if (!live)
        capable[3] = 1;
}
/* Never turn a one-off delete into a persistent rule implicitly. This
 * combined option is allowed only for a single selected, unpinned document.
 * Close only that document, after a verified read and successful rule save. */
static int sole_document(Tab *t) {
    if (!t || t->pinned || t != view_for(t->owner) || t->loading || !doc(t))
        return 0;
    for (int i = 0; i < MAXTABS; i++) {
        Tab *v = tabs + i;
        if (v != t && v->seq && !v->priv && browser(v->owner) && !v->home && same_origin(v->uri, scope))
            return 0;
    }
    return 1;
}
static void clear_target(void) {
    g_clear_pointer(&target, g_free);
    op = 0;
    readback = 0;
}
/* Short-lived evidence of an EMPTY read, not evidence that cloud data was
 * erased. Remember only hashes for a single scope and optional item. No
 * cookie value, URL path, database record or browsing log goes on disk. */
static struct {
    gchar *origin, *key;
    int exact, op, group, mask, tab;
    guint64 at;
} last;
static gchar *digest_key(const char *s) {
    return g_compute_checksum_for_string(G_CHECKSUM_SHA256, s, -1);
}
static void make_receipt(int residue) {
    receipt = 1;
    int unsure = errors || partial;
    if (!exact) {
        unsigned remaining = types() & selected;
        FMT(portion, "引擎分组 · %s", operation_label());
        if (unsure)
            STR(result, "引擎未能确认范围，请先刷新并复核该组");
        else
            FMT(result, "确认时 %d 类 · 本次仍报告 %d 类", __builtin_popcount((unsigned)selected),
                __builtin_popcount(remaining));
    } else {
        if (op == 1 && target) {
            char *hash = digest_key(target);
            FMT(portion, "%s · 单条 · 标识 %.10s", operation_label(), hash);
            g_free(hash);
        } else
            FMT(portion, "%s · %s", operation_label(), op == 6 ? "清理并限制普通访问" : "本次所选范围");
        GString *out = g_string_new(NULL);
        for (int i = 0; i < 7; i++) {
            if (targetclass >= 0 ? targetclass != i : !(required & (1 << i)))
                continue;
            g_string_append_printf(out, "%s%s %d → ", out->len ? "　" : "", classes[i], previous[i]);
            if (capable[i] != 1 || partial || (i && unsure && !bound()))
                g_string_append(out, "?");
            else
                g_string_append_printf(out, "%d", count(i));
        }
        STR(result, out->str);
        g_string_free(out, TRUE);
    }
    if (unsure)
        STR(verdict,
            "未核实全部结果。先刷新，检查占用和余量；同一请求仍可能稍后完成。已执行的部分不能撤销。");
    else if (residue)
        STR(verdict, "未清空。仍有记录，可能残留或已重写；关闭占用页再复核。未触及云端资料。");
    else if (op == 6)
        STR(verdict, "所选范围已回读为空，并限制普通访问。保留共享 Cookie。不能阻止后台写入。");
    else
        STR(verdict,
            "已回读，所选范围为空。下方为确认时和回读时的清单数。网站可再次写入，本地操作不删除云端内容。");
}
static int matches(const char *s, const char *digest) {
    if (!s || !digest)
        return 0;
    gchar *h = digest_key(s);
    int ok = EQ(h, digest);
    g_free(h);
    return ok;
}
static void remember_empty(void) {
    g_free(last.origin);
    g_free(last.key);
    last = (typeof(last)){digest_key(scope),
                          target ? digest_key(target) : NULL,
                          exact,
                          op,
                          targetclass,
                          required,
                          seq,
                          stamp()};
}
static int appeared_again(void) {
    if (!last.origin || stamp() - last.at > 1800000 || last.exact != exact || !matches(scope, last.origin))
        return 0;
    if (!exact)
        return last.op == 4 ? !!types() : !!(types() & (1u << last.group));
    for (int k = 0; k < rows->len; k++) {
        Entry *r = rows->pdata[k];
        int g = r->group;
        if (g < 0 || g >= COUNT(classes) || capable[g] != 1)
            continue;
        /* Session storage is per tab, not interchangeable across tabs. */
        if (g == 2 && seq != last.tab)
            continue;
        if (last.op == 1 && last.group == g && matches(r->key, last.key))
            return 1;
        if (last.op == 2 && last.group == g)
            return 1;
        if ((last.op == 3 || last.op == 6) && (last.mask & (1 << g)))
            return 1;
    }
    return 0;
}
static void done(void) {
    if (rows)
        g_ptr_array_sort(rows, entry_cmp);
    working = 0;
    loading = 0;
    dirty = 1;
    if (diagnostics && exact == 1 && bound())
        fprintf(stderr, "[vault] protection=%d usage=%d quota=%d\n", protect, origin_usage >= 0,
                origin_quota >= 0);
    if (diagnostics)
        fprintf(stderr, "[vault] sources=%u items=%u exact=%d flags=%u visible=%d partial=%d error=%d\n",
                places->len, rows->len, exact, types(), !!bound(), partial, errors);
    if (readback) {
        if (uncertain)
            errors = 1;
        int residue = 0;
        if (exact) {
            if (op == 1) {
                for (int j = 0; j < rows->len; j++) {
                    Entry *r = rows->pdata[j];
                    if (r->group == targetclass && EQ(r->key, target))
                        residue = 1;
                }
                if (capable[targetclass] != 1)
                    errors = 1;
            } else if (op == 2) {
                residue = count(targetclass);
                if (capable[targetclass] != 1)
                    errors = 1;
            } else
                for (int i = 1; i <= 5; i++)
                    if (required & (1 << i)) {
                        residue += count(i);
                        if (capable[i] != 1)
                            errors = 1;
                    }
            if (targetclass != 0 && (!bound() || seq != own || nav != which))
                errors = 1;
        } else
            residue = op == 4 ? types() : types() & (1u << targetclass);
        if (!commit())
            errors = 1;
        if (errors || partial)
            FMT(status, "%s · 未完成核验，请关闭占用页并刷新。挂起的操作仍可能完成", operation_label());
        else if (residue)
            FMT(status, "%s · 回读仍有 %d %s，可能残留或已重写，未报成功", operation_label(),
                exact ? residue : __builtin_popcount((unsigned)residue), exact ? "项" : "类");
        else if (op == 6) {
            Tab *t = bound();
            if (!sole_document(t) || !set_rule(scope, 1, 1)) {
                errors = 1;
                STR(status, "所选资料已清空 · 未能限制访问，请检查标签、规则和空间");
            } else {
                web_go(t, NULL);
                pick_editor(NULL);
                STR(status, "已回读并关闭该页 · 后续普通访问受限，可在来源权限撤销");
            }
        } else
            FMT(status, "%s · 已回读，%s为空。重载后可再核对", operation_label(),
                op == 1 ? "所选条目" : "所选范围");
        make_receipt(residue);
        if (!residue && !partial && !errors)
            remember_empty();
        if (diagnostics)
            fprintf(stderr, "[vault] scope=%d type=%d remaining=%d verified=%d\n", op, targetclass, !!residue,
                    !residue && !partial && !errors);
        clear_target();
    } else if (errors || partial)
        STR(status, "读取不完整 · 不会据此判定已清空");
    else if (!*scope)
        STR(status, "普通窗口默认保存 · 不包含隐私和独立应用");
    else if (appeared_again()) {
        STR(status, "先前回读为空，现在又有记录 · 可能是重写或同步，无法判断云端");
        if (diagnostics)
            fprintf(stderr, "[vault] reappeared after empty read\n");
    } else if (exact == COOKIE_VIEW)
        STR(status, "普通浏览器 · 所有域的 Cookie 名称、路径和到期信息，值隐藏");
    else if (ambiguous)
        STR(status, "多个同源标签 · 请从目标标签的地址栏查看，未代选会话");
    else if (exact)
        STR(status,
            bound() ? "仅展示名称和用量 · 值已隐藏，大小为估算" : "磁盘概览 · 按条操作需打开此来源并刷新");
    else
        STR(status, "引擎分组可覆盖子域、协议和端口 · 最小范围为一类");
}
static void fetch_snapshot(void);
static void mutation_done(int ok) {
    /* An attempted multi-store removal is not atomic. Re-list even after an
     * engine error but never declare success or close the tab in this case. */
    uncertain = !ok || !commit();
    readback = 1;
    fetch_snapshot();
}
static void dom_reply(GObject *o, GAsyncResult *r, gpointer id) {
    GError *err = NULL;
    JSCValue *v = webkit_web_view_call_async_javascript_function_finish(WEBKIT_WEB_VIEW(o), r, &err);
    if (GPOINTER_TO_INT(id) == token && working) {
        Tab *t = bound();
        char *s =
            t && t->view == WEBKIT_WEB_VIEW(o) && v && jsc_value_is_string(v) ? jsc_value_to_string(v) : NULL;
        if (!s && diagnostics)
            fprintf(stderr, "[vault] inventory rejected %d\n", err ? err->code : -1);
        if (loading == 2)
            mutation_done(s && EQ(s, "submitted"));
        else {
            if (!s || strlen(s) > 1500000)
                errors = 1;
            else {
                gchar **lines = g_strsplit(s, "\n", -1);
                for (gchar **l = lines; *l; l++) {
                    gchar **v = g_strsplit(*l, "\t", 4);
                    if (g_strv_length(v) == 4) {
                        int k = atoi(v[0]);
                        char *name = g_uri_unescape_string(v[3], NULL);
                        if (k >= 1 && k <= 6)
                            append(k, name, atoi(v[1]), g_ascii_strtoll(v[2], NULL, 10), NULL, NULL);
                        else if (k >= 11 && k <= 16 && capable[k - 10] >= 0)
                            capable[k - 10] = 1;
                        else if (k >= 21 && k <= 26)
                            capable[k - 20] = -1;
                        else if (k == 31)
                            protect = !!atoi(v[1]);
                        else if (k == 32)
                            origin_usage = g_ascii_strtoll(v[2], NULL, 10);
                        else if (k == 33)
                            origin_quota = g_ascii_strtoll(v[2], NULL, 10);
                        else if (k == 40)
                            partial = 1;
                        g_free(name);
                    }
                    g_strfreev(v);
                }
                g_strfreev(lines);
            }
            from_sql(focus_place(), 1);
            done();
        }
        g_free(s);
    }
    g_clear_object(&v);
    g_clear_error(&err);
}
static void operate(Tab *t, int action) {
    GVariantDict a;
    g_variant_dict_init(&a, NULL);
    g_variant_dict_insert(&a, "owner", "s", scope);
    g_variant_dict_insert(&a, "action", "i", action);
    g_variant_dict_insert(&a, "mask", "i", required);
    g_variant_dict_insert(&a, "single", "i", op == 1);
    g_variant_dict_insert(&a, "item", "s", target ? target : "");
    GVariant *args = g_variant_ref_sink(g_variant_dict_end(&a));
    webkit_web_view_call_async_javascript_function(t->view, bridge, -1, args, "Aster.Vault", NULL, NULL,
                                                   dom_reply, GINT_TO_POINTER(token));
    g_variant_unref(args);
}
static void cookies_read(GObject *o, GAsyncResult *r, gpointer id) {
    GError *e = NULL;
    GList *all = webkit_cookie_manager_get_all_cookies_finish(WEBKIT_COOKIE_MANAGER(o), r, &e);
    if (GPOINTER_TO_INT(id) == token && working) {
        if (e)
            errors = 1;
        else
            capable[0] = 1;
        for (GList *l = all; l; l = l->next) {
            SoupCookie *c = l->data;
            const char *domain = soup_cookie_get_domain(c), *key = soup_cookie_get_name(c),
                       *path = soup_cookie_get_path(c);
            if (!key || !domain || !path) {
                partial = 1;
                continue;
            }
            if (exact != COOKIE_VIEW && (!hostpart || !soup_cookie_domain_matches(c, hostpart)))
                continue;
            char *ident = g_strdup_printf("%s  ·  %s%s", key, domain, path);
            GDateTime *expires = soup_cookie_get_expires(c);
            char *expiry = expires ? g_date_time_format(expires, "%Y-%m-%d") : NULL;
            char text[96];
            FMT(text, "%s%s%s", expiry ? expiry : "会话", soup_cookie_get_secure(c) ? " · HTTPS" : "",
                soup_cookie_get_http_only(c) ? " · HttpOnly" : "");
            g_free(expiry);
            append(0, ident, 1, strlen(key) + strlen(soup_cookie_get_value(c) ?: ""), text, c);
            g_free(ident);
        }
        Tab *t = bound();
        if (exact == COOKIE_VIEW)
            done();
        else if (t)
            operate(t, 0);
        else {
            if (readback && targetclass != 0)
                errors = 1;
            from_sql(focus_place(), 0);
            done();
        }
    }
    g_list_free_full(all, (GDestroyNotify)soup_cookie_free);
    g_clear_error(&e);
}
static void fetched(GObject *o, GAsyncResult *r, gpointer id) {
    GError *e = NULL;
    GList *data = webkit_website_data_manager_fetch_finish(WEBKIT_WEBSITE_DATA_MANAGER(o), r, &e);
    if (GPOINTER_TO_INT(id) == token && working) {
        if (e)
            errors = 1;
        for (GList *l = data; l; l = l->next) {
            Place *p = place(webkit_website_data_get_name(l->data), 0);
            if (p && !p->record)
                p->record = webkit_website_data_ref(l->data);
        }
        for (int i = 0; i < MAXTABS; i++) {
            Tab *t = tabs + i;
            if (!t->seq || !browser(t->owner) || t->priv || t->home || !HTTP(t->uri))
                continue;
            remember_origin(t->uri);
            /* Never substitute a sibling tab's sessionStorage, even when the
             * originally inspected tab navigates while the list is loading. */
            if (exact == 1 && doc(t) && (!own || t->seq == own) &&
                (!readback || targetclass == 0 || (t->seq == own && t->nav == which))) {
                /* In the global list there is no implicit "first" tab.
                 * Doing that would silently select the wrong sessionStorage. */
                if (!own && seq)
                    ambiguous = 1;
                seq = t->seq;
                nav = t->nav;
            }
        }
        if (ambiguous) {
            seq = nav = 0;
            if (diagnostics)
                fprintf(stderr, "[vault] multiple documents; select in tab\n");
        }
        for (int j = 0; j < 24; j++)
            if (popup_list(j))
                remember_origin(popup_list(j));
        for (int j = 0; rule_at(j); j++)
            if (*rule_at(j))
                remember_origin(rule_at(j));
        scan_folders(LOCAL_DB, 1);
        scan_folders(WEB_DB, 0);
        focus_place();
        g_ptr_array_sort(places, place_cmp);
        if (exact)
            webkit_cookie_manager_get_all_cookies(jar, NULL, cookies_read, id);
        else
            done();
    }
    g_list_free_full(data, (GDestroyNotify)webkit_website_data_unref);
    g_clear_error(&e);
}
static void fetch_snapshot(void) {
    if (!readback)
        receipt = 0;
    if (category == TABLE_VIEW) {
        category = 3;
        skip = parent_skip;
    }
    table_of = -1;
    tables_seen = 0;
    ambiguous = 0;
    origin_usage = origin_quota = -1;
    working = 1;
    loading = 1;
    began = stamp();
    token++;
    scanned++;
    errors = partial = 0;
    seq = nav = 0;
    protect = -1;
    if (!places) {
        places = g_ptr_array_new_with_free_func(drop_place);
        rows = g_ptr_array_new_with_free_func(drop_row);
    }
    g_ptr_array_set_size(places, 0);
    g_ptr_array_set_size(rows, 0);
    memset(capable, 0, sizeof capable);
    g_clear_pointer(&hostpart, g_free);
    if (exact == 1) {
        GUri *u = g_uri_parse(scope, G_URI_FLAGS_NONE, NULL);
        if (u) {
            hostpart = g_strdup(g_uri_get_host(u));
            g_uri_unref(u);
        }
    }
    store_manager = profile_manager();
    if (!store_manager) {
        errors = 1;
        done();
        STR(status, "未打开资料库 · 先备份个人卷，核实空间和读写状态");
        return;
    }
    jar = webkit_website_data_manager_get_cookie_manager(store_manager);
    STR(status, readback ? "正在回读所选范围…" : "读取中…");
    dirty = 1;
    webkit_website_data_manager_fetch(store_manager, WEBKIT_WEBSITE_DATA_ALL, NULL, fetched,
                                      GINT_TO_POINTER(token));
}
void vault_open(Tab *t) {
    if (loading == 2 || readback) {
        toast("正在核验，稍后重试");
        return;
    }
    if (t && (!browser(t->owner) || t->priv || t->loading || t->error || !origin_of(t->uri, scope))) {
        toast("请等待当前页面载入，或在设置中查看网站资料");
        return;
    }
    if (!t)
        scope[0] = 0;
    exact = !!t;
    category = -1;
    skip = 0;
    own = t ? t->seq : 0;
    settings(9);
    pick_editor(NULL);
    clear_target();
    fetch_snapshot();
}
void vault_tick(void) {
    if (working && stamp() - began > 15000) {
        if (diagnostics)
            fprintf(stderr, "[vault] timeout pending=%d verified=0\n", loading == 2 || readback);
        errors = 1;
        working = loading = 0;
        token++;
        clear_target();
        receipt = 0;
        STR(status, "等待超时 · 结果未知，操作仍可能完成，请刷新核对");
        dirty = 1;
    }
}
int vault_pending(void) {
    return loading == 2 || readback;
}
static void removed(GObject *o, GAsyncResult *res, gpointer k) {
    GError *err = NULL;
    int ok = WEBKIT_IS_COOKIE_MANAGER(o)
                 ? webkit_cookie_manager_delete_cookie_finish(WEBKIT_COOKIE_MANAGER(o), res, &err)
                 : webkit_website_data_manager_remove_finish(WEBKIT_WEBSITE_DATA_MANAGER(o), res, &err);
    if (token == GPOINTER_TO_INT(k) && loading == 2)
        mutation_done(ok && !err);
    g_clear_error(&err);
}
static void confirm(int kind, int type, int row) {
    if (working || hw.fs_health || errors || partial || !store_manager) {
        toast("无法完整读取或个人卷只读，已停止");
        return;
    }
    clear_target();
    op = kind;
    targetclass = type;
    slot = row;
    nonce = scanned;
    uncertain = 0;
    Entry *r = row >= 0 && row < rows->len ? rows->pdata[row] : NULL;
    if (kind == 1 && !r)
        return;
    char title[108], desc[280];
    STR(title, "核对删除范围");
    if (exact) {
        Tab *t = bound();
        if ((!t && !(kind == 1 && type == 0)) || (type > 0 && capable[type] != 1)) {
            toast("请先打开对应来源的网页，刷新清单后再操作");
            return;
        }
        if (type == 6 && (!r || r->n != 1)) {
            toast("只允许移除单个文件，保留文件夹");
            return;
        }
        if (kind == 1)
            target = g_strdup(r->key);
        if (kind == 3 || kind == 6) {
            if (kind == 6 && (!sole_document(t) || limited(scope) || strlen(scope) >= 384)) {
                toast("请仅保留此来源的一个未固定标签，并从该标签打开管理");
                return;
            }
            required = 0;
            for (int i = 1; i <= 5; i++)
                if (capable[i] == 1)
                    required |= 1 << i;
            if ((required & 14) != 14) {
                toast("关键类别无法完整核对，改用分类或分组清理");
                return;
            }
            if (kind == 6) {
                STR(title, "清理后仅允许隐私访问？");
                STR(desc,
                    "清除普通页键值、本标签会话、数据库及可查缓存和服务线程。核验后关闭此页，拦截普通导航，草稿可能丢失。保留 Cookie 和私有文件；无法阻止后台或嵌入资源写入。");
            } else
                STR(desc,
                    "仅本地存储、本标签会话、数据库及可查缓存和服务线程。同源页面共享部分数据，可能丢失草稿或离线资料。保留 Cookie、私有文件和授权。");
        } else if (type == 0)
            STR(desc,
                "按 Cookie 名、域与路径删除一条。域内的其他端口或子域也可能共用；可能退出登录。不删除其他 Cookie。");
        else
            FMT(desc, "%s · %s。%s不改授权、其他来源或云端资料。", classes[type],
                kind == 1 ? "仅此条目" : "清除此类",
                type == 3 ? "最小单位为整库；占用时操作可能挂起。"
                          : "可能丢失草稿或离线资料，网页可再写入。");
        if (t) {
            own = t->seq;
            which = t->nav;
        }
    } else {
        if (!record() || !types())
            return;
        unsigned mask = kind == 4 ? types() : types() & (1u << type);
        if (!mask)
            return;
        selected = mask;
        FMT(desc,
            "WebKit 全组可能跨子域、端口和协议。移除%s，可能退出登录并丢失草稿和离线内容；保留授权、独立应用与云端资料。仅删一条请选来源。",
            kind == 4 ? "此组全部已列资料" : kinds[type]);
    }
    ask(STATUS, S_VAULT_OK, ++token, title, desc, "确认删除");
    askfield(exact == COOKIE_VIEW ? "清单 · 下方所选一条"
             : exact              ? "来源 · 协议、主机与端口"
                                  : "引擎分组 · 注意共享范围",
             scope);
    if (target)
        key_field(target);
    if (exact)
        for (int i = 0; i < 7; i++)
            previous[i] = count(i);
    if (kind == 3 || kind == 6) {
        GString *parts = g_string_new(NULL);
        for (int i = 1; i <= 5; i++)
            if (required & (1 << i))
                g_string_append_printf(parts, "%s%s (%d)", parts->len ? " · " : "", classes[i], count(i));
        askfield("将清理的类别（括号内为当前清单数）", parts->str);
        g_string_free(parts, TRUE);
    }
    pick_editor(NULL);
}
static void remove_now(int receipt) {
    if (token != receipt || nonce != scanned || !op || working || hw.fs_health) {
        toast("清单已变化，未删除");
        return;
    }
    began = stamp();
    working = 1;
    loading = 2;
    STR(status, "正在移除…");
    dirty = 1;
    if (!exact) {
        WebKitWebsiteData *p = record();
        if (!p) {
            mutation_done(0);
            return;
        }
        GList one = {.data = p};
        webkit_website_data_manager_remove(store_manager, selected, &one, NULL, removed,
                                           GINT_TO_POINTER(token));
    } else if (op == 1 && targetclass == 0) {
        Entry *r = slot >= 0 && slot < rows->len ? rows->pdata[slot] : NULL;
        if (!r || !r->cookie || !EQ(r->key, target)) {
            mutation_done(0);
            return;
        }
        webkit_cookie_manager_delete_cookie(jar, r->cookie, NULL, removed, GINT_TO_POINTER(token));
    } else {
        Tab *t = bound();
        if (!t || t->seq != own || t->nav != which) {
            mutation_done(0);
            return;
        }
        if (op == 6 && !sole_document(t)) {
            mutation_done(0);
            return;
        }
        operate(t, (op == 3 || op == 6) ? -1 : targetclass);
    }
}
enum {
    BACK = 1,
    RELOAD,
    REPAIR,
    PREV,
    NEXT,
    ERASE,
    PERMS,
    RESET,
    EXCEPTION,
    OPEN_PAGE,
    BLOCK,
    ALLOW,
    ONCE,
    AUDIO_AUTO,
    AUDIO_YES,
    AUDIO_NO,
    RESTRICT,
    RESTORE,
    JAR,
    BUDGET,
    REPORT,
    LIST = 100,
    ITEM = 2000,
    CLASS = 4000,
    DROP = 5000,
    DETAIL = 6000,
    TABLE_INFO = 8000
};
static void describe(char *buf, size_t n, gint64 bytes);
static void entry_info(Entry *r) {
    static const char *hint[] = {
        "域和路径可共享，可能用于保持登录。", "来源键值，大小按键和值的 UTF-16 估算。",
        "只属于当前标签的本次会话。",         "数据库；用量按序列化记录估算，不含索引或日志。",
        "具名缓存；不打开它以免重新创建。",   "仅列注册范围，不会触发重新注册。",
        "仅列顶层名称，文件夹不递归打开。"};
    char title[110], summary[128], size[48];
    FMT(title, "%s · 条目详情", classes[r->group]);
    describe(size, sizeof size, r->bytes);
    if (r->meta)
        FMT(summary, "%s · %s", r->meta, size);
    else if (r->group == 6 && !r->n)
        STR(summary, "文件夹 · 未展开");
    else
        STR(summary, size);
    ask(STATUS, CANCEL, 0, title, hint[r->group], "关闭");
    askfield(exact == COOKIE_VIEW ? "清单" : r->group == 0 ? "来源（Cookie 可能跨端口共享）" : "来源", scope);
    key_field(r->key);
    askfield("可查元数据和估计用量", summary);
    pick_editor(NULL);
}
static int page_rows = 6;
void vault_act(int a, int k) {
    if (a == S_VAULT_OK) {
        remove_now(k);
        return;
    }
    if (working) {
        toast("正在读取或验证，请稍候");
        return;
    }
    if (k == REPAIR) {
        /* Re-runs the same admission checks as boot. Only genuinely corrupt
         * SQLite files are renamed into Documents/Backup; nothing is deleted
         * and the ordinary engine then has to pass the same check again. */
        char msg[220];
        int r = profile_repair(msg, sizeof msg);
        toast(msg);
        if (diagnostics)
            fprintf(stderr, "[vault] repair result=%d\n", r);
        clear_target();
        fetch_snapshot(); /* retries profile_open() when it failed before */
        return;
    }
    if (k == REPORT && receipt) {
        ask(STATUS, CANCEL, 0, "本次核验 · 本地资料", verdict, "关闭");
        askfield(exact == COOKIE_VIEW ? "清单" : exact ? "来源" : "引擎分组", scope);
        askfield("核验对象", portion);
        askfield("分类计数 · ? 为未知 · 可用方向键浏览", result);
        pick_editor(NULL);
        return;
    }
    if (k == BACK) {
        if (category < 0 || exact == COOKIE_VIEW) {
            vault_open(NULL);
            return;
        }
        if (category == TABLE_VIEW) {
            category = 3;
            skip = parent_skip;
            table_of = -1;
            dirty = 1;
            return;
        }
        category = -1;
        skip = 0;
    } else if (k == JAR && !*scope) {
        STR(scope, "普通浏览器 · 所有 Cookie");
        exact = COOKIE_VIEW;
        category = 0;
        skip = own = 0;
        clear_target();
        fetch_snapshot();
    } else if (k == RELOAD) {
        clear_target();
        fetch_snapshot();
    } else if (k == PREV)
        skip = MAX(0, skip - page_rows);
    else if (k == NEXT)
        skip += page_rows;
    else if (k == PERMS) {
        category = 88;
        skip = 0;
    } else if (k == RESET || k == EXCEPTION || k == BLOCK || k == ALLOW || k == ONCE) {
        if (exact && category == 88)
            popup_for_site(scope,
                           k == RESET              ? 0
                           : k == BLOCK            ? -1
                           : k == ONCE             ? 2
                           : k == ALLOW            ? 1
                           : popup_mode(scope) > 0 ? 0
                                                   : 1,
                           bound());
    } else if (k >= AUDIO_AUTO && k <= AUDIO_NO && category == 88 && exact) {
        if (set_rule(scope, 0, k == AUDIO_YES ? 1 : k == AUDIO_NO ? -1 : 0))
            toast("已保存自动播放策略 · 重新载入后生效");
        else
            toast("无法保存规则 · 请检查规则数、来源与空间");
    } else if (k == BUDGET && category == PERM_VIEW && exact == 1) {
        char used[48], quota[48], free[48], info[128], vol[128];
        describe(used, sizeof used, origin_usage);
        describe(quota, sizeof quota, origin_quota);
        describe(free, sizeof free, hw.fs_max - hw.fs_alloc);
        FMT(info, "已用 %s　/　配额 %s", used, quota);
        FMT(vol, "可用 %s　·　剩余 %u 个条目", free, (unsigned)(hw.fs_limit - hw.fs_entries));
        ask(STATUS, CANCEL, 0, "存储估算与防自动回收",
            protect < 0 ? "当前未取得引擎答复。普通窗口仍默认保存。估算可能缺失或取整；请单独备份重要资料。"
            : protect   ? "引擎报告已获准避免自动回收。不能防止手动清理、写入失败或磁盘损坏。"
                        : "引擎未授予防自动回收，普通窗口仍默认保存。配额为估算，不等于已预留空间。",
            "关闭");
        askfield("来源", scope);
        askfield("引擎估算 · 非精确磁盘字节", info);
        askfield("个人卷 · 所有网站、应用与文档共用", vol);
        pick_editor(NULL);
    } else if (k == RESTRICT && exact && category < 0)
        confirm(6, -1, -1);
    else if (k == RESTORE && exact && category == 88 && limited(scope) == 1) {
        if (set_rule(scope, 1, 0))
            toast("已恢复普通访问 · 不会还原已清除的资料");
        else
            toast("访问限制未能撤销");
    } else if (k == OPEN_PAGE) {
        if (exact && valid_url(scope, 0)) {
            if (limited(scope))
                browser_window(1, scope);
            else
                web_open(scope, 1);
        }
    } else if (k == ERASE) {
        if (category >= PERM_VIEW)
            return;
        if (exact) {
            if (category == 0 || category == 6)
                return;
            confirm(category < 0 ? 3 : 2, category, -1);
        } else
            confirm(4, -1, -1);
    } else if (k >= DROP && k < DROP + NDATA && !exact)
        confirm(5, k - DROP, -1);
    else if (k >= CLASS && k < CLASS + 7 && exact) {
        category = k - CLASS;
        skip = 0;
    } else if (k >= DETAIL && k < DETAIL + (int)rows->len && exact) {
        Entry *r = rows->pdata[k - DETAIL];
        if (category == 3 && r->group == 3 && r->tables && r->tables->len) {
            parent_skip = skip;
            table_of = k - DETAIL;
            category = TABLE_VIEW;
            skip = 0;
        } else if (category == r->group)
            entry_info(r);
    } else if (k >= TABLE_INFO && category == TABLE_VIEW) {
        Entry *owner = table_owner();
        if (!owner || k - TABLE_INFO >= owner->tables->len)
            return;
        Entry *t = owner->tables->pdata[k - TABLE_INFO];
        char text[96], size[48];
        describe(size, sizeof size, t->bytes);
        FMT(text, "%d 条 · %s · 不包含索引和日志", t->n, size);
        ask(STATUS, CANCEL, 0, "IndexedDB · 只读表信息", text, "关闭");
        askfield("来源", scope);
        char *visible = print_name(owner->key);
        askfield("数据库", visible);
        g_free(visible);
        key_field(t->key);
        pick_editor(NULL);
    } else if (k >= ITEM && k < ITEM + (int)rows->len && exact) {
        Entry *r = rows->pdata[k - ITEM];
        if (category == r->group)
            confirm(1, r->group, k - ITEM);
    } else if (k >= LIST && k < LIST + (int)places->len && !*scope) {
        Place *p = places->pdata[k - LIST];
        STR(scope, p->label);
        exact = p->origin;
        category = -1;
        skip = own = 0;
        clear_target();
        fetch_snapshot();
    }
    dirty = 1;
}
static void listing(int x, int y, int w, int a, const char *text, const char *detail, const char *actname,
                    int danger) {
    if (a && hit(x, y, w, 40))
        rect(x, y, w, 40, 7, SOFT, 1);
    int right = actname ? 69 : 5;
    int col = detail && *detail ? MIN(w * 42 / 100, measure(detail, 12, 0) + 14) : 0;
    label(text, x + 8, y + 20, w - right - col - 14, 14, 0, INK, -1);
    if (col)
        label(detail, x + w - col - right, y + 20, col - 5, 12, 0, DIM, 1);
    if (actname)
        label(actname, x + w - 68, y + 20, 58, 13, 1, danger ? DANGER : ACCENT, 1);
    rect(x + 8, y + 39, w - 16, 1, 0, LINE, .6);
    if (a)
        add_hit(S_VAULT, a, x, y, w, 40);
}
static void describe(char *buf, size_t n, gint64 bytes) {
    if (bytes < 0)
        g_strlcpy(buf, "未报告", n);
    else
        fmt_size(buf, n, bytes);
}
void vault_paint(int x, int y, int w, int h) {
    char b[2080], d[152], sz[48];
    int top = y;
    page_rows = CLAMP((h - 136) / 41, 5, 8);
    /* Keep the seven-class overview off the action strip on low displays. */
    if (exact && category < 0 && h >= 410 && page_rows < 7)
        page_rows = 7;
    if (*scope)
        button(S_VAULT, BACK, category < 0 ? "全部" : "返回", x, y, 60, 31, 0);
    Entry *parent = category == TABLE_VIEW ? table_owner() : NULL;
    if (category == TABLE_VIEW) {
        if (!parent)
            return;
        char *name = print_name(parent->key);
        FMT(b, "IndexedDB  /  %s", name);
        g_free(name);
        if (!g_utf8_validate(b, -1, NULL))
            STR(b, "IndexedDB");
    } else if (category == 88)
        STR(b, "来源权限");
    else if (exact == COOKIE_VIEW)
        FMT(b, "所有 Cookie · %d 项", count(0));
    else if (category >= 0)
        FMT(b, "%s · %d 项", classes[category], count(category));
    else if (*scope)
        STR(b, scope);
    else
        STR(b, "普通网页 · 所有来源与分组");
    label(b, x + (*scope ? 72 : 0), y + 16, w - (*scope ? 149 : 81), 15, 1, INK, -1);
    button(S_VAULT, RELOAD, "刷新", x + w - 68, y, 68, 31, 0);
    y += 42;
    int show = !parent && !working && receipt;
    rect(x, y, w, 32, 7, TINT, 1);
    label(parent ? "对象存储 · 磁盘估算可能稍晚于页面。只读，最小删除范围为整库。" : status, x + 9, y + 16,
          w - 18 - (show ? 87 : 0), 13, 0, ACCENT, -1);
    if (show) {
        label("核验详情", x + w - 88, y + 16, 76, 13, 1, ACCENT, 1);
        add_hit(S_VAULT, REPORT, x, y, w, 32);
    }
    y += 40;
    if (!store_manager) {
        const char *why = profile_failure();
        FMT(d, "原因：%s", *why ? why : "未报告");
        label(d, x, y + 10, w, 12, 0, DANGER, -1);
        int bw = MIN(220, w);
        button(S_VAULT, REPAIR, "尝试修复网页资料", x, y + 30, bw, 34, 1);
        label("复查校验并让 SQLite 回滚；仍损坏的文件改名备份到 Documents/Backup，不删除。", x, y + 78,
              w, 12, 0, DIM, -1);
        return;
    }
    if (!places || working)
        return;
    int sy = y;
    int num = 0;
    if (parent)
        num = parent->tables->len;
    else if (!*scope)
        num = places->len;
    else if (category == 88) {
        int mode = popup_mode(scope);
        Tab *t = bound();
        int once = t && t->allow_once;
        listing(x, y, w, 0, scope, "", NULL, 0);
        y += 42;
        listing(x, y, w, EXCEPTION, "自动弹窗",
                once        ? "本标签一次 · 重载失效"
                : mode > 0  ? "允许 · 直到撤销"
                : mode < 0  ? "阻止 · 直到撤销"
                : cfg.block ? "默认阻止"
                            : "默认允许",
                mode > 0 ? "撤销" : "允许", 0);
        y += 45;
        int q = (w + 5) / 4;
        button(S_VAULT, RESET, "恢复默认", x, y, q - 5, 32, !mode && !once);
        if (t)
            button(S_VAULT, ONCE, "允许一次", x + q, y, q - 5, 32, once);
        button(S_VAULT, ALLOW, "始终允许", x + 2 * q, y, q - 5, 32, mode == 1 && !once);
        button(S_VAULT, BLOCK, "阻止", x + 3 * q, y, q - 5, 32, mode < 0 && !once);
        y += 42;
        int sound = site_audio(scope), gate = limited(scope);
        label("自动播放", x + 8, y + 16, 95, 14, 0, INK, -1);
        int ww = (w - 104) / 3;
        button(S_VAULT, AUDIO_AUTO, "引擎默认", x + 104, y, ww - 5, 32, sound == 0);
        button(S_VAULT, AUDIO_YES, "允许有声", x + 104 + ww, y, ww - 5, 32, sound == 1);
        button(S_VAULT, AUDIO_NO, "禁止自动", x + 104 + 2 * ww, y, ww - 5, 32, sound < 0);
        y += 39;
        listing(x, y, w, 0, "摄像头、麦克风、定位、通知", "系统拒绝 · 不能授权", NULL, 0);
        y += 41;
        listing(x, y, w, BUDGET, "防自动回收（引擎）",
                protect < 0 ? "未报告"
                : protect   ? "已获准"
                            : "未获准",
                "用量详情", 0);
        y += 41;
        listing(x, y, w, gate == 1 ? RESTORE : 0, "普通访问与存储",
                gate == 2 ? "规则损坏 · 已暂停"
                : gate    ? "仅限隐私 · 临时"
                          : "普通窗口默认保存",
                gate == 1 ? "撤销" : NULL, 0);
        y += 41;
        label("自动播放需重载，直到恢复默认。隐私窗口不继承。撤权不清除资料。", x + 7, y + 17, w - 12, 12, 0,
              DIM, -1);
        return;
    } else if (exact)
        num = category < 0 ? 7 : count(category);
    else
        num = __builtin_popcount(types());
    skip = CLAMP(skip, 0, (MAX(0, num - 1) / page_rows) * page_rows);
    if (skip % page_rows)
        skip -= skip % page_rows;
    int end = MIN(skip + page_rows, num);
    int can_remove = !hw.fs_health && !partial && !errors && store_manager;
    if (!num)
        label(errors || partial ? "清单未完整读取" : "未列出记录", x, y + 42, w, 15, 0, DIM, 0);
    int j = 0;
    for (int i = skip; i < end; i++, y += 41) {
        if (!*scope) {
            Place *p = places->pdata[i];
            if (p->origin)
                STR(d, limited(p->label) ? "普通访问受限" : "来源 · 独立端口");
            else
                FMT(d, "分组 · %d 类", __builtin_popcount(webkit_website_data_get_types(p->record)));
            listing(x, y, w, LIST + i, p->label, d, "查看", 0);
        } else if (parent) {
            Entry *r = parent->tables->pdata[i];
            describe(sz, sizeof sz, r->bytes);
            FMT(d, "%d 条 · %s", r->n, sz);
            char *name = print_name(r->key);
            listing(x, y, w, TABLE_INFO + i, name, d, "详情", 0);
            g_free(name);
        } else if (!exact) {
            int m = types();
            for (int k = 0; k < i; k++)
                m &= m - 1;
            int bit = __builtin_ctz(m);
            uint64_t size = webkit_website_data_get_size(record(), 1u << bit);
            describe(sz, sizeof sz, size ? (gint64)size : -1);
            listing(x, y, w, can_remove ? DROP + bit : 0, kinds[bit], sz, can_remove ? "清除此类" : "只读",
                    can_remove);
        } else if (category < 0) {
            int n = 0, unknown = 0;
            gint64 bytes = 0;
            for (int k = 0; k < rows->len; k++) {
                Entry *r = rows->pdata[k];
                if (r->group != i)
                    continue;
                n++;
                if (r->bytes < 0)
                    unknown = 1;
                else
                    bytes += r->bytes;
            }
            describe(sz, sizeof sz, unknown ? -1 : bytes);
            if (partial || errors) {
                if (n)
                    FMT(d, "列出 %d %s · 待复核", n, i == 3 ? "库" : "项");
                else
                    STR(d, "未完整读取");
            } else if (n || capable[i] > 0)
                FMT(d, "%d %s · %s", n, i == 3 ? "库" : "项", sz);
            else
                STR(d, bound() ? "未开放 / 不可查" : "需打开页面");
            listing(x, y, w, n || capable[i] > 0 ? CLASS + i : 0, classes[i], d,
                    n || capable[i] > 0 ? "明细" : NULL, 0);
        } else {
            Entry *r = NULL;
            int ord = -1;
            for (int k = 0; k < rows->len; k++)
                if (((Entry *)rows->pdata[k])->group == category && ++ord == i) {
                    r = rows->pdata[k];
                    j = k;
                    break;
                }
            if (!r)
                continue;
            describe(sz, sizeof sz, r->bytes);
            if (r->meta)
                FMT(d, "%s · %s", r->meta, sz);
            else if (category == 4 && r->n >= 0)
                FMT(d, "%d 个响应 · %s", r->n, sz);
            else if (category == 6 && !r->n)
                STR(d, "文件夹 · 不展开");
            else
                STR(d, sz);
            int ok = can_remove && capable[category] == 1 && (category == 0 || bound()) &&
                     (category != 6 || r->n == 1);
            char *name = print_name(r->key);
            listing(x, y, w, DETAIL + j, name, d, ok ? "删除…" : "详情", ok);
            g_free(name);
            if (ok)
                add_hit(S_VAULT, ITEM + j, x + w - 82, y, 82, 40);
        }
    }
    y = sy + page_rows * 41 + 8;
    int a = x;
    if (num > page_rows) {
        if (skip)
            button(S_VAULT, PREV, "上页", x, y, 54, 32, 0);
        if (end < num)
            button(S_VAULT, NEXT, "下页", x + 60, y, 54, 32, 0);
        a += 124;
    }
    if (parent) {
        FMT(b, "共 %d 个表 · 返回数据库列表可选择删除", num);
        label(b, a, y + 16, w - (a - x), 13, 0, DIM, -1);
        return;
    }
    if (!*scope) {
        FMT(b, "共 %d 项 · 按条删除请选来源", num);
        label(b, a, y + 16, w - (a - x) - 149, 13, 0, DIM, -1);
        button(S_VAULT, JAR, "所有 Cookie", x + w - 139, y, 139, 32, 0);
    } else if (!exact) {
        if (types() && can_remove)
            button(S_VAULT, ERASE, "清除此组…", x + w - 118, y, 118, 32, 0);
    } else if (category < 0) {
        button(S_VAULT, PERMS, "来源权限", a, y, 103, 32, 0);
        if (can_remove && bound() && !limited(scope) && w - (a - x) >= 382)
            button(S_VAULT, RESTRICT, "清理并限隐私…", x + w - 270, y, 143, 32, 0);
        if (!ambiguous && (!bound() || can_remove))
            button(S_VAULT, bound() ? ERASE : OPEN_PAGE,
                   bound()          ? "清除来源…"
                   : limited(scope) ? "隐私打开"
                                    : "打开此来源",
                   x + w - 119, y, 119, 32, 0);
    } else if (can_remove && category != 0 && category != 6 && num && bound() && capable[category] == 1)
        button(S_VAULT, ERASE, "清除此类…", x + w - 118, y, 118, 32, 0);
    else
        label(!can_remove     ? "当前只能查看，请检查读写状态和清单"
              : category == 0 ? "域 Cookie 可能由其他端口共用"
                              : "未更改任何权限",
              a, y + 16, w - a + x, 13, 0, DIM, -1);
    if (y + 60 < top + h)
        label(category == 3   ? "点库名可查已报告的表；右端删除整库。用量不含索引或日志。"
              : category >= 0 ? "点名称查看详情。仅能删除标有“删除”的条目；不展示内容。"
              : !*scope       ? "分组来自引擎，可能跨端口和子域。按条管理请选来源。"
              : exact         ? "本地删除不影响云端，不会禁止网站重新写入。"
                              : "仅按该组和指定类别提交给引擎，不删除其他分组。",
              x, y + 51, w, 12, 0, DIM, -1);
}

void vault_key(guint sym) {
    if (working || !places)
        return;
    if (sym == GDK_KEY_F5 || sym == GDK_KEY_r)
        vault_act(S_VAULT, RELOAD);
    else if (*scope && sym == GDK_KEY_BackSpace)
        vault_act(S_VAULT, BACK);
    else if (category != PERM_VIEW && (sym == GDK_KEY_Page_Up || sym == GDK_KEY_Page_Down))
        vault_act(S_VAULT, sym == GDK_KEY_Page_Up ? PREV : NEXT);
}
