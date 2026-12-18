#include "web.h"
#include <sqlite3.h>
#include <stdarg.h>
#include <sys/statfs.h>
#include <time.h>
/* One browser profile, distinct from both installed apps and private contexts.
 * Do not give WebKit a temporary store if admission failed. SQLite owns WAL,
 * schema and recovery. This preflight runs before starting its network process. */
#define PRIMARY PROFILE "/Data"
#define IDBS PRIMARY "/IndexedDB"
#define DOM PRIMARY "/LocalStorage"
#define NETWORK PROFILE "/Cookies.sqlite"
#define CACHE PROFILE "/Cache"
/* Separate HTTP revalidation metadata from site data. Even a no-store
 * navigation can create a small WebKitCache/SubResources entry. They must
 * neither consume one persistent Prism slot per URL nor slow every fsync.
 * This is an ephemeral HTTP cache ONLY. Keep HSTS and CacheStorage where
 * 2.54.3 normally puts them. Do not erase or truncate an existing profile. */
#define HTTP_CACHE "/tmp/AsterHTTP"
static WebKitWebsiteDataManager *main_store; /* borrowed from long-lived regular context */
static int stopping, low, reported;
static guint pending;
static guint64 since, last_sync;
/* Last admission failure, kept for the settings page and the repair button.
 * Only paths relative to the profile and SQLite result codes are retained:
 * never cookie values, URLs or page contents. */
static char failure[200];
static int failures;
static void why(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(failure, sizeof failure, fmt, ap);
    va_end(ap);
    failures++;
    if (diagnostics)
        fprintf(stderr, "[profile] refuse: %s\n", failure);
}
/* quick_check checks page structure, not key order. SQLite still needs
 * a named collation to prepare it. This read-only connection never sorts,
 * seeks, changes or reindexes an IDB key. Only WebKit interprets those. */
int profile_bytes(void *unused, int n, const void *s, int m, const void *t) {
    int c = n && m ? memcmp(s, t, MIN(n, m)) : 0;
    return c ? c : n - m;
}
static int verify_db(sqlite3 *db) {
    sqlite3_stmt *s = NULL;
    sqlite3_create_collation(db, "IDBKEY", SQLITE_UTF8, NULL, profile_bytes);
    sqlite3_db_config(db, SQLITE_DBCONFIG_TRUSTED_SCHEMA, 0, NULL);
    int ok = sqlite3_prepare_v2(db, "PRAGMA quick_check(1)", -1, &s, NULL) == SQLITE_OK &&
             sqlite3_step(s) == SQLITE_ROW && sqlite3_column_type(s, 0) == SQLITE_TEXT &&
             !strcmp((const char *)sqlite3_column_text(s, 0), "ok");
    sqlite3_finalize(s);
    return ok;
}
static const char *rel(const char *path) {
    return g_str_has_prefix(path, PROFILE "/") ? path + sizeof(PROFILE) : path;
}
static int database(const char *path) {
    sqlite3 *db = NULL;
    int rc = sqlite3_open_v2(path, &db, SQLITE_OPEN_READONLY | SQLITE_OPEN_NOMUTEX, NULL);
    int ok = rc == SQLITE_OK && verify_db(db);
    if (ok) {
        sqlite3_close(db);
        return 1;
    }
    int e = db ? sqlite3_errcode(db) : rc;
    char first[96] = "";
    if (db && sqlite3_errmsg(db))
        snprintf(first, sizeof first, "%s", sqlite3_errmsg(db));
    sqlite3_close(db);
    /* A hard power cut during a libsoup cookie transaction can leave a hot
     * rollback journal (Cookies.sqlite-journal). SQLite must roll that back
     * before the database can be read, and a read-only connection cannot
     * write the recovery, so it would fail forever with "attempt to write a
     * readonly database" and every boot would refuse ordinary pages. Reopen
     * read-write (never create, never import, never repair tables ourselves):
     * SQLite applies its own documented crash recovery, then quick_check
     * still has to pass or admission is refused. */
    db = NULL;
    rc = sqlite3_open_v2(path, &db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_NOMUTEX, NULL);
    ok = rc == SQLITE_OK && verify_db(db);
    if (ok) {
        if (diagnostics)
            fprintf(stderr, "[profile] recovered journal %s\n", path);
        sqlite3_close(db);
        return 1;
    }
    if (db) {
        e = sqlite3_errcode(db);
        if (sqlite3_errmsg(db))
            snprintf(first, sizeof first, "%s", sqlite3_errmsg(db));
    }
    sqlite3_close(db);
    why("%s: %s (%d)", rel(path), first, e);
    return 0;
}
/* One scan may be invalidated by its own recovery: SQLite deletes a hot
 * journal (and a stale -wal) while this directory's entries are still being
 * read from the buffered listing. stat() on the just-removed name then fails
 * with ENOENT even though the profile is fine. A missing entry is therefore
 * skipped, not an error; everything else still refuses. */
static int examine(const char *path, int level) {
    if (level > 18) {
        why("%s: too deep", rel(path));
        return 0;
    }
    DIR *d = opendir(path);
    if (!d) {
        why("%s: cannot open (%d)", rel(path), errno);
        return 0;
    }
    int ok = 1;
    while (ok) {
        errno = 0;
        struct dirent *e = readdir(d);
        if (!e) {
            ok = !errno;
            if (!ok)
                why("%s: listing failed (%d)", rel(path), errno);
            break;
        }
        const char *s = e->d_name;
        if (EQ(s, ".") || EQ(s, ".."))
            continue;
        char p[512];
        struct stat st;
        if (FMT(p, "%s/%s", path, s) >= sizeof p) {
            why("%s: path too long", rel(path));
            ok = 0;
            break;
        }
        if (stat(p, &st)) {
            if (errno == ENOENT)
                continue; /* removed by our own SQLite recovery moments ago */
            why("%s: stat failed (%d)", rel(p), errno);
            ok = 0;
            break;
        }
        if (S_ISDIR(st.st_mode))
            ok = examine(p, level + 1);
        else if (!S_ISREG(st.st_mode)) {
            why("%s: not a regular file", rel(p));
            ok = 0;
        } else if (EQ(p, NETWORK) || EQ(s, "IndexedDB.sqlite3") || g_str_has_suffix(s, ".localstorage"))
            ok = database(p); /* a zero-length file is a valid empty SQLite db */
    }
    closedir(d);
    return ok;
}
static int scarce(void) {
    return hw.fs_limit - hw.fs_entries < 20 || hw.fs_max - hw.fs_alloc < (2 << 20);
}
int profile_ready(void) {
    if (hw.fs_health) {
        toast("个人卷只读 · 普通浏览已暂停，请备份；隐私窗口仍可用");
        return 0;
    }
    if (scarce()) {
        toast("网页存储不足 · 请留出 2 MiB 和 20 个条目后重试");
        return 0;
    }
    return 1;
}
WebKitWebContext *profile_open(void) {
    if (!profile_ready())
        return NULL;
    const char *dirs[] = {PROFILE, PRIMARY, IDBS, DOM, CACHE, HTTP_CACHE};
    for (int i = 0; i < COUNT(dirs); i++) {
        struct stat st;
        if ((mkdir(dirs[i], 0700) && errno != EEXIST) || stat(dirs[i], &st) || !S_ISDIR(st.st_mode)) {
            why("%s: directory unavailable (%d)", rel(dirs[i]), errno);
            goto failed;
        }
    }
    if (!examine(PROFILE, 0))
        goto failed;
    if (!commit()) {
        why("commit failed");
        goto failed;
    }
    WebKitWebsiteDataManager *m = webkit_website_data_manager_new(
        "base-data-directory", PRIMARY, "base-cache-directory", CACHE, "indexeddb-directory", IDBS,
        "disk-cache-directory", HTTP_CACHE, "local-storage-directory", DOM, "origin-storage-ratio",
        64. / 1024., NULL);
    if (!m || webkit_website_data_manager_is_ephemeral(m) ||
        g_strcmp0(webkit_website_data_manager_get_base_data_directory(m), PRIMARY) ||
        g_strcmp0(webkit_website_data_manager_get_disk_cache_directory(m), HTTP_CACHE) ||
        g_strcmp0(webkit_website_data_manager_get_hsts_cache_directory(m), CACHE) ||
        g_strcmp0(webkit_website_data_manager_get_dom_cache_directory(m), CACHE "/CacheStorage") ||
        g_strcmp0(webkit_website_data_manager_get_indexeddb_directory(m), IDBS) ||
        g_strcmp0(webkit_website_data_manager_get_local_storage_directory(m), DOM)) {
        g_clear_object(&m);
        goto failed;
    }
    webkit_website_data_manager_set_persistent_credential_storage_enabled(m, FALSE);
    WebKitCookieManager *cookies = webkit_website_data_manager_get_cookie_manager(m);
    webkit_cookie_manager_set_persistent_storage(cookies, NETWORK, WEBKIT_COOKIE_PERSISTENT_STORAGE_SQLITE);
    webkit_cookie_manager_set_accept_policy(cookies, WEBKIT_COOKIE_POLICY_ACCEPT_NO_THIRD_PARTY);
    WebKitWebContext *c = webkit_web_context_new_with_website_data_manager(m);
    if (c)
        main_store = m;
    g_object_unref(m);
    if (!c)
        goto failed;
    if (diagnostics)
        fprintf(stderr, "[profile] checked ordinary / persistent, cookie=sqlite http-cache=volatile\n");
    return c;
failed:
    toast("网页资料未通过校验 · 已暂停打开，不会替换为空库；可在 设置 → 网站资料 查看原因并尝试修复");
    return NULL;
}
const char *profile_failure(void) {
    return failure;
}
static int move_aside(const char *path, const char *dir, int *moved) {
    const char *relpath = rel(path);
    char name[200];
    size_t n = 0;
    for (const char *s = relpath; *s && n + 1 < sizeof name; s++)
        name[n++] = *s == '/' ? '_' : *s;
    name[n] = 0;
    char dest[512];
    if (FMT(dest, "%s/%s", dir, name) >= (int)sizeof dest)
        return 0;
    int ok = rename(path, dest) == 0;
    if (ok && moved)
        (*moved)++;
    return ok;
}
/* A genuinely corrupt SQLite file cannot be rolled back by SQLite itself.
 * Keep the original bytes in a normal user folder and let the engine create a
 * fresh file on the next visit. Nothing is deleted, nothing is fabricated. */
static int repair_scan(const char *path, int level, const char *dir, int *moved) {
    if (level > 18)
        return 0;
    DIR *d = opendir(path);
    if (!d)
        return 0;
    int ok = 1;
    while (ok) {
        errno = 0;
        struct dirent *e = readdir(d);
        if (!e) {
            ok = !errno;
            break;
        }
        const char *s = e->d_name;
        if (EQ(s, ".") || EQ(s, ".."))
            continue;
        char p[512];
        struct stat st;
        if (FMT(p, "%s/%s", path, s) >= (int)sizeof p || stat(p, &st)) {
            if (errno != ENOENT)
                ok = 0;
            continue;
        }
        if (S_ISDIR(st.st_mode)) {
            ok = repair_scan(p, level + 1, dir, moved);
            continue;
        }
        if (!S_ISREG(st.st_mode))
            continue;
        if (!(EQ(p, NETWORK) || EQ(s, "IndexedDB.sqlite3") || g_str_has_suffix(s, ".localstorage")))
            continue;
        if (database(p))
            continue;
        /* Quarantine the file and its WAL/journal companions together. */
        static const char *tails[] = {"", "-wal", "-shm", "-journal"};
        for (int i = 0; i < COUNT(tails); i++) {
            char q[512];
            struct stat qs;
            if (FMT(q, "%s%s", p, tails[i]) >= (int)sizeof q || stat(q, &qs) || !S_ISREG(qs.st_mode))
                continue;
            if (!move_aside(q, dir, moved))
                ok = 0;
        }
    }
    closedir(d);
    return ok;
}
/* User-invoked from 设置 → 网站资料. Returns 1 when the profile already
 * passes, 2 when corrupt files were moved aside and it now passes, 0 with a
 * reason in msg. Idempotent: a second press just re-checks. */
int profile_repair(char *msg, size_t n) {
    if (hw.fs_health) {
        snprintf(msg, n, "个人卷只读 · 请先备份并离线恢复");
        return 0;
    }
    if (scarce()) {
        snprintf(msg, n, "网页存储不足 · 请留出 2 MiB 和 20 个条目");
        return 0;
    }
    failures = 0;
    failure[0] = 0;
    const char *dirs[] = {PROFILE, PRIMARY, IDBS, DOM, CACHE, HTTP_CACHE};
    for (int i = 0; i < COUNT(dirs); i++) {
        struct stat st;
        if ((mkdir(dirs[i], 0700) && errno != EEXIST) || stat(dirs[i], &st) || !S_ISDIR(st.st_mode)) {
            snprintf(msg, n, "目录不可用 · %s", rel(dirs[i]));
            return 0;
        }
    }
    if (examine(PROFILE, 0) && commit()) {
        if (diagnostics)
            fprintf(stderr, "[profile] repair: already valid\n");
        snprintf(msg, n, "网页资料已通过校验 · 无需修复");
        return 1;
    }
    char dir[256], stampname[48];
    FMT(stampname, "WebProfile-%ld", (long)time(NULL));
    FMT(dir, DOCS "/Backup/%s", stampname);
    int moved = 0;
    mkdir(DOCS "/Backup", 0700);
    if (mkdir(dir, 0700) && errno != EEXIST) {
        snprintf(msg, n, "无法创建备份目录 · 未更改任何资料");
        return 0;
    }
    repair_scan(PROFILE, 0, dir, &moved);
    failures = 0;
    failure[0] = 0;
    if (!examine(PROFILE, 0) || !commit()) {
        const char *why2 = failure[0] ? failure : "未知原因";
        if (moved)
            snprintf(msg, n, "仍有资料未通过校验 · 已备份 %d 个文件，原因：%s", moved, why2);
        else
            snprintf(msg, n, "未找到可备份的损坏文件 · %s", why2);
        return 0;
    }
    if (diagnostics)
        fprintf(stderr, "[profile] repair: moved=%d backup=%s valid=1\n", moved, dir);
    if (moved)
        snprintf(msg, n, "已备份 %d 个损坏文件到 Documents/Backup/%s · 网页资料已恢复", moved, stampname);
    else
        snprintf(msg, n, "网页资料已恢复");
    return 2;
}
/* Fetch serialises a request through the network store. It is not itself a
 * flush or a promise of JS transaction completion. Give queued SQLite writes a
 * quiet interval, then cross the Prism publish barrier separately. */
static void recalled(GObject *o, GAsyncResult *r, gpointer cookie) {
    GError *err = NULL;
    GList *list = webkit_website_data_manager_fetch_finish(WEBKIT_WEBSITE_DATA_MANAGER(o), r, &err);
    if (pending == GPOINTER_TO_UINT(cookie) && stopping) {
        if (diagnostics)
            fprintf(stderr, "[profile] fence groups=%d error=%d\n", g_list_length(list), !!err);
        if (err)
            stopping = -1;
        else
            stopping = 3;
    }
    g_list_free_full(list, (GDestroyNotify)webkit_website_data_unref);
    g_clear_error(&err);
}
static int power_mode;
int profile_power(int k) {
    if (!main_store)
        return 0;
    if (!stopping) {
        power_mode = k;
        stopping = 1;
        since = stamp();
        pending++;
        toast("正在提交普通网页资料…");
    }
    return 1;
}
void profile_watch(void) {
    if (!main_store)
        return;
    guint64 now = stamp();
    int n = hw.fs_health || scarce();
    if (n && !low)
        toast("网页写入空间不足或只读 · 请导出资料，清理空间后重试");
    low = n;
    if (!stopping) {
        if (!low && now - last_sync >= 6000) {
            last_sync = now;
            if (commit())
                reported = 0;
            else if (!reported) {
                toast("个人卷写入失败 · 请留意尚未保存的网页资料");
                reported = 1;
            }
        }
        return;
    }
    if (stopping == 1 && now - since >= 1150) {
        stopping = 2;
        webkit_website_data_manager_fetch(main_store, WEBKIT_WEBSITE_DATA_ALL, NULL, recalled,
                                          GUINT_TO_POINTER(pending));
    }
    if (dlg.action) {
        stopping = 0;
        return;
    }
    if (stopping < 0 || now - since > 9500 || (stopping == 3 && (low || !commit()))) {
        stopping = 0;
        ask(-1, SHCMD, power_mode, "无法确认网页资料已提交",
            "已暂停关机。先导出重要资料，检查空间和个人卷后重试。继续可能丢失最近的写入。", "仍然关机");
        return;
    }
    if (stopping == 3) {
        stopping = 0;
        act(-1, COMMIT_POWER, power_mode);
    }
}
