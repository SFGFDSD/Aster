#include "web.h"
#include <sys/statfs.h>

/* WebKitGTK 4.1, 2.54: use its own SQLite IDB backend, never a page script
 * which enumerates or serialises databases. This port still supports the
 * separate indexeddb-directory property. The default data/cache directories
 * (including raw localStorage, network state and cookies) are fresh RAM-only
 * trees. Only the existing bounded localStorage checkpoint can escape them.
 * Neither a normal browser tab nor a private window calls this constructor. */
typedef struct {
    int id, what, tries;
} Cleanup;
static GSList *retiring;
int site_cleaning(int id) {
    for (GSList *w = retiring; w; w = w->next) {
        Cleanup *job = w->data;
        if (!id || job->id == id)
            return 1;
    }
    return 0;
}
static gboolean reap(gpointer opaque) {
    Cleanup *job = opaque;
    int persistent = job->what != WEB_SCRATCH;
    int ok = !syscall(AS_CLEAN_WEB, (unsigned long)job->id, (unsigned long)job->what);
    if (!ok && errno == EBUSY && ++job->tries < 60)
        return G_SOURCE_CONTINUE;
    if (persistent) {
        retiring = g_slist_remove(retiring, job);
        files_refresh();
        if (job->what == WEB_REMOVE)
            toast(ok ? "应用和数据已移除 · 原文件保留" : "入口已卸载 · 数据清理未完成，请核验个人卷");
        else
            toast(ok ? "已清除此应用的数据 · 原文件保留" : "未能确认清理 · 请关闭应用后重试");
    }
    if (diagnostics)
        fprintf(stderr, "[storage] %s=%d cleanup=%s\n", persistent ? "app" : "temporary", job->id,
                ok ? "complete" : "failed");
    g_free(job);
    return G_SOURCE_REMOVE;
}
static void cleanup(int id, int what, int defer) {
    Cleanup *job = g_new0(Cleanup, 1);
    job->id = id;
    job->what = what;
    if (what != WEB_SCRATCH)
        retiring = g_slist_prepend(retiring, job);
    if (defer || reap(job) == G_SOURCE_CONTINUE)
        g_timeout_add(200, reap, job);
}
static void release_scratch(gpointer id, GObject *unused) {
    cleanup(GPOINTER_TO_INT(id), WEB_SCRATCH, 1);
}
WebKitWebContext *site_context(int k) {
    static int nonce;
    int id = sites[k].id;
    char scratch[96], cache[112], db[128];
    struct stat st;
    struct statfs v;
    FMT(db, DOCS AS_INDEX_PREFIX "%d", id);
    if (hw.fs_health || !sites[k].enabled || id <= 100 || site_cleaning(id) ||
        (!stat(db, &st) ? !S_ISDIR(st.st_mode) : errno != ENOENT) || statfs("/tmp", &v) || !v.f_blocks)
        return NULL;
    do {
        if (nonce == INT32_MAX)
            return NULL;
        FMT(scratch, AS_WEB_TMP "%d", ++nonce);
        if (!mkdir(scratch, 0700))
            break;
        if (errno != EEXIST)
            return NULL;
    } while (1);
    FMT(cache, "%s/cache", scratch);
    /* The pinned engine rounds the general storage volume up to GiB units
     * before applying the origin ratio. Do not opt into quota-based eviction.
     * Space for SQLite pages, indexes, WAL and blobs is also limited by Prism. */
    uint64_t bytes = (uint64_t)v.f_blocks * v.f_bsize;
    double capacity = ((bytes + (1ULL << 30) - 1) >> 30) * 1024.0;
    WebKitWebsiteDataManager *m = webkit_website_data_manager_new(
        "base-data-directory", scratch, "base-cache-directory", cache, "indexeddb-directory", db,
        "origin-storage-ratio", AS_IDB_ORIGIN_MIB / capacity, NULL);
    if (!m || webkit_website_data_manager_is_ephemeral(m) ||
        g_strcmp0(webkit_website_data_manager_get_indexeddb_directory(m), db)) {
        if (m)
            g_object_unref(m);
        cleanup(nonce, WEB_SCRATCH, 0);
        return NULL;
    }
    webkit_website_data_manager_set_persistent_credential_storage_enabled(m, FALSE);
    WebKitWebContext *c = webkit_web_context_new_with_website_data_manager(m);
    g_object_weak_ref(G_OBJECT(m), release_scratch, GINT_TO_POINTER(nonce));
    g_object_unref(m);
    return c;
}

static int usage(int k, Usage *db, uint64_t *local) {
    if (hw.fs_health == 2)
        return 0;
    char path[512];
    struct stat st;
    site_uri(k, path);
    if (stat(path, &st)) {
        if (errno != ENOENT)
            return 0;
        *local = 0;
    } else {
        if (!S_ISREG(st.st_mode))
            return 0;
        *local = st.st_size;
    }
    FMT(path, DOCS AS_INDEX_PREFIX "%d", sites[k].id);
    int fd = open(path, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0) {
        *db = (Usage){};
        return errno == ENOENT;
    }
    int ok = !syscall(AS_DISKUSE, fd, db);
    close(fd);
    return ok;
}
void site_size(int k, char *s, size_t n) {
    Usage db;
    uint64_t local;
    if (site_cleaning(sites[k].id))
        g_strlcpy(s, "清理中…", n);
    else if (!usage(k, &db, &local))
        g_strlcpy(s, "读取失败", n);
    else
        fmt_size(s, n, local + db.logical);
}
void site_preview(int k, int win, int remove) {
    if (k < 0 || k >= APPCAP || !sites[k].enabled)
        return;
    Usage db;
    uint64_t local;
    if (site_cleaning(sites[k].id)) {
        toast("正在清理，请稍候");
        return;
    }
    if (hw.fs_health || !usage(k, &db, &local)) {
        toast("无法管理存储 · 请检查个人卷");
        return;
    }
    int live = win >= 0;
    int empty = !remove && !live && !db.files && !db.folders && !local;
    char title[112], b[192];
    FMT(title, "%s · %s", remove ? "卸载应用" : "管理数据", sites[k].name);
    const char *end;
    if (!g_utf8_validate(title, -1, &end))
        title[end - title] = 0;
    ask(live ? win : STATUS,
        empty    ? CANCEL
        : remove ? SITE_REMOVE
        : live   ? W_APPDATA
                 : S_SNAP_OK,
        live && !remove ? 1 : k, title,
        empty    ? "此应用尚无保存的数据。"
        : remove ? "移除入口和以下数据。保留原文件、应用库副本与收藏。"
        : live   ? "关闭应用并清除以下数据，保留入口和源文件。请先备份。"
                 : "仅清除此应用的以下数据，不删除入口、源文件和收藏。",
        empty    ? "知道了"
        : remove ? "确认卸载"
        : live   ? "清除并关闭"
                 : "清除数据");
    FMT(b, "%lu B · 占盘 %lu B · 含日志和附件", db.logical, db.allocated);
    char caption[132];
    FMT(caption, "IndexedDB · 主来源预算 %u MiB，另受个人卷余量限制", AS_IDB_ORIGIN_MIB);
    askfield(caption, b);
    FMT(b, "%lu B / 256 KiB", local);
    askfield("localStorage · 上次保存的键值快照", b);
    pick_editor(NULL);
}
void site_purge(int id, int remove, int just_closed) {
    if (id > 100 && !site_cleaning(id))
        cleanup(id, remove ? WEB_REMOVE : WEB_DATA, just_closed);
}
