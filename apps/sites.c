#include "web.h"
#include <zlib.h>
/* Separate registration, window lifetime and web storage. Local registrations
 * reference an object, not a potentially reused pathname. */
_Static_assert(sizeof(Site) == 2680, "disk record");
Site sites[APPCAP];
static unsigned serial = 100;
static int locked;
static struct {
    Site all[APPCAP];
    unsigned serial;
} registry;
static int indexof(const char *uri) {
    for (int i = 0; i < APPCAP; i++)
        if (sites[i].enabled && EQ(sites[i].uri, uri))
            return i;
    return -1;
}
int site_count(void) {
    int n = 0;
    for (int i = 0; i < APPCAP; i++)
        n += !!sites[i].enabled;
    return n;
}
void site_load(void) {
    if (!read_checked(CFG "/Sites", &registry, sizeof registry)) {
        if (!access(CFG "/Sites", F_OK)) {
            locked = 1;
            toast("清单校验失败 · 已停止登记以保护应用数据");
        }
        return;
    }
    serial = MAX(100, registry.serial);
    for (int i = 0; i < APPCAP; i++) {
        Site v = registry.all[i];
        v.name[sizeof v.name - 1] = v.uri[sizeof v.uri - 1] = v.root[sizeof v.root - 1] = 0;
        if (!v.enabled)
            continue;
        int ok = v.id > 100 && v.id <= serial && v.glyph >= 0 && v.glyph < ICON_N && valid_url(v.uri, 1) &&
                 g_utf8_validate(v.name, -1, NULL) && *v.name;
        if (!HTTP(v.uri))
            ok = ok && v.object && g_str_has_prefix(v.uri, "file://" DOCS "/");
        else
            ok = ok && !v.object;
        for (int j = 0; ok && j < i; j++)
            if (sites[j].enabled && sites[j].id == v.id)
                ok = 0;
        if (!ok) {
            locked = 1;
            memset(sites, 0, sizeof sites);
            toast("应用清单异常 · 已停止登记以保留原数据");
            return;
        }
        sites[i] = v;
        favicon_load(i);
    }
}
static int writereg(void) {
    if (locked) {
        toast("应用清单只读 · 请先恢复");
        return 0;
    }
    if (serial == registry.serial && !memcmp(registry.all, sites, sizeof sites))
        return 1;
    typeof(registry) *next = g_new0(typeof(registry), 1);
    memcpy(next->all, sites, sizeof sites);
    next->serial = serial;
    int ok = save_checked(CFG "/Sites", next, sizeof *next);
    if (ok)
        registry = *next;
    else
        toast("应用清单未保存 · 检查磁盘容量");
    g_free(next);
    return ok;
}
static int next_site_id(void) {
    while (serial < INT32_MAX) {
        serial++;
        char p[512], q[512];
        FMT(p, CFG "/State-%u", serial);
        FMT(q, CFG "/Source-%u", serial);
        char db[128], badge[128];
        FMT(badge, DOCS AS_ICON_PREFIX "%u", serial);
        FMT(db, DOCS AS_INDEX_PREFIX "%u", serial);
        if (access(p, F_OK) && errno == ENOENT && access(q, F_OK) && errno == ENOENT && access(badge, F_OK) &&
            errno == ENOENT && access(db, F_OK) && errno == ENOENT)
            return serial;
    }
    return 0;
}
void site_save(void) {
    writereg();
}
void app_popup(int slot, int grant) {
    if (slot < 0 || slot >= APPCAP || !sites[slot].enabled || !HTTP(sites[slot].uri))
        return;
    Site *s = sites + slot;
    int prev = s->place;
    s->place = grant ? prev | APP_POPUP : prev & ~APP_POPUP;
    if (!writereg()) {
        s->place = prev;
        toast("应用权限未保存 · 已还原");
        return;
    }
    popup_apply();
    toast(grant ? "只允许此应用弹窗 · 不改变浏览器权限" : "已撤销此应用的弹窗许可");
}
void save_site_windows(void) {
    int any = 0;
    for (int i = 0; i < NWINDOW; i++) {
        Win *w = windows + i;
        if (w->live && w->app >= 0) {
            sites[w->app].saved = (Box){w->x, w->y, w->w, w->h};
            any = 1;
        }
    }
    if (any)
        site_save();
}
int web_app_running(int k) {
    for (int i = 0; i < NWINDOW; i++)
        if (windows[i].live && windows[i].app == k)
            return i;
    return -1;
}
void site_uri(int k, char *s) {
    snprintf(s, 512, CFG "/State-%d", sites[k].id);
}
/* Authorization binds the entry and, for a directory grant, the parent.
 * Direct children of common landing folders can never grant that folder. */
int project_folder(const char *p) {
    return g_str_has_prefix(p, DOCS "/") && !PREFIX(p, BIN) && !PREFIX(p, CFG) && !strstr(p, "/.") &&
           !EQ(p, INBOX) && !EQ(p, OUTBOX) && !EQ(p, DL) && !EQ(p, DESKTOP) && !EQ(p, APPDIR);
}
int local_html(const char *p) {
    const char *ext = strrchr(p, '.');
    return ext && (!strcasecmp(ext, ".html") || !strcasecmp(ext, ".htm"));
}
static int local_id(Site *s) {
    if (!g_str_has_prefix(s->uri, "file:///")) {
        s->object = s->parent = 0;
        *s->root = 0;
        s->place &= 7;
        return valid_url(s->uri, 0);
    }
    char *p = g_filename_from_uri(s->uri, NULL, NULL);
    struct stat st;
    int ok = p && local_html(p) && !strstr(p, "/.") && valid_url(s->uri, 1) &&
             g_str_has_prefix(p, DOCS "/") && !stat(p, &st) && S_ISREG(st.st_mode);
    if (ok) {
        s->object = st.st_ino;
        char *parent = g_path_get_dirname(p);
        if (STR(s->root, parent) >= sizeof s->root || stat(parent, &st) || !S_ISDIR(st.st_mode))
            ok = 0;
        else {
            s->parent = st.st_ino;
            if (!project_folder(parent))
                s->place |= SINGLE;
        }
        g_free(parent);
    }
    g_free(p);
    return ok;
}
static int resolve_site(int k) {
    Site *s = sites + k;
    if (!s->object)
        return valid_url(s->uri, 0);
    Site now = *s;
    if (local_id(&now) && s->object == now.object &&
        (!s->parent || s->parent == now.parent || (s->place & SINGLE)))
        return 1;
    char path[512];
    find_id(s->object, path, sizeof path);
    if (!*path)
        return 0;
    char *u = g_filename_to_uri(path, NULL, NULL);
    if (!u)
        return 0;
    STR(now.uri, u);
    g_free(u);
    if (!local_id(&now) || now.object != s->object ||
        (s->parent && s->parent != now.parent && !(s->place & SINGLE)))
        return 0;
    *s = now;
    int ok = writereg();
    if (ok)
        toast("已跟随本地源文件的新位置");
    return 1;
}
void run_site(int k) {
    if (k < 0 || k >= APPCAP || !sites[k].enabled)
        return;
    if (site_cleaning(sites[k].id)) {
        toast("正在清理此应用，请稍候");
        return;
    }
    int win = web_app_running(k);
    if (win >= 0) {
        active_win(win);
        return;
    }
    if (!resolve_site(k)) {
        ask(-1, SITE_EDIT, k, "请重新确认本地作品",
            "入口的身份、HTML 扩展名或授权目录已改变。请检查后重新定位。", "重新定位");
        return;
    }
    new_site_window(k);
}
/* A library update publishes a NEW version directory. No write to the source
 * and no in-place merge. Switch the registry only after every file and its
 * original time have been committed. Interrupted updates keep the old app. */
static struct {
    int pending, slot, revision;
    Site next, source;
    char file[512];
} copy;
static void receipt(int id, char *p) {
    snprintf(p, 512, CFG "/Source-%d", id);
}
static int copy_source(int k, Site *out) {
    char path[512], src[512];
    receipt(sites[k].id, path);
    if (!read_checked(path, out, sizeof *out) || out->uri[sizeof(out->uri) - 1] || !out->object)
        return 0;
    uint64_t oid = out->object, parent = out->parent;
    find_id(oid, src, sizeof src);
    if (!*src)
        return 0;
    char *u = g_filename_to_uri(src, NULL, NULL);
    if (!u)
        return 0;
    STR(out->uri, u);
    g_free(u);
    return local_id(out) && oid == out->object && ((out->place & SINGLE) || parent == out->parent);
}
static void copy_project(int k, Site next, Site source, int update) {
    if (copy.pending || zip_busy()) {
        toast("有复制任务正在进行");
        return;
    }
    if (web_app_running(k) >= 0) {
        toast("请先关闭待更新的网页应用");
        return;
    }
    if (!source.object || PREFIX(source.root, APPDIR)) {
        toast("请从应用库外的 HTML 作品复制");
        return;
    }
    char *p = g_filename_from_uri(source.uri, NULL, NULL);
    if (!p)
        return;
    int folder = !(source.place & SINGLE);
    if (mkdir(APPDIR, 0755) && errno != EEXIST) {
        g_free(p);
        toast("无法建立应用库");
        return;
    }
    char dir[240];
    int n = 0;
    do {
        FMT(dir, APPDIR "/%d-%ld-%d", next.id, (long)time(NULL), n++);
    } while (!access(dir, F_OK) && n < 4096);
    if (!access(dir, F_OK) || FMT(copy.file, "%s/%s", dir, base(p)) >= 480) {
        g_free(p);
        toast("应用库路径冲突或过长");
        return;
    }
    copy.slot = k;
    copy.next = next;
    copy.source = source;
    copy.revision = update;
    copy.pending = 1;
    GPtrArray *files = g_ptr_array_new_with_free_func(g_free);
    g_ptr_array_add(files, g_strdup(folder ? source.root : p));
    g_free(p);
    zip_start(dir, files, 3);
}
void site_copied(int ok) {
    if (!copy.pending)
        return;
    copy.pending = 0;
    if (!ok)
        return;
    int k = copy.slot;
    Site old = sites[k], v = copy.next;
    char *u = g_filename_to_uri(copy.file, NULL, NULL);
    if (!u) {
        toast("请检查应用库");
        return;
    }
    STR(v.uri, u);
    g_free(u);
    v.place |= MANAGED;
    char p[512];
    receipt(v.id, p);
    if (!local_id(&v) || !save_checked(p, &copy.source, sizeof copy.source)) {
        toast("副本已保留在 Applications · 注册未完成");
        return;
    }
    sites[k] = v;
    if (!writereg()) {
        sites[k] = old;
        return;
    }
    favicon_changed(k, &old, 0);
    files_refresh();
    toast(copy.revision ? "已切换到新副本 · 上一版仍在 Applications" : "独立副本已添加 · 原作保持不变");
}
static const int glyphs[] = {APPICON, WORLD, STAR, MOVIE, PHOTO, NOTES, BOARD, AUDIO, WEB, FILES};
static int art(int glyph) {
    for (int i = 0; i < COUNT(glyphs); i++)
        if (glyphs[i] == glyph)
            return i;
    return 0;
}
static Site pending_switch;
static int pending_icon, pending_place, local_choice, scope, can_folder;
static char uri_edit[2050];
int site_extra(void) {
    return local_choice ? 140 : 98;
}
void site_dialog(int x, int y) {
    int i = art(pending_icon);
    for (int j = 0; j < COUNT(glyphs); j++) {
        int z = x + 24 + (j ? 86 + (j - 1) * 42 : 0), w = j ? 38 : 81;
        if (i == j || hit(z, y, w, 38))
            rect(z, y, w, 38, 7, i == j ? TINT : SOFT, 1);
        if (i == j)
            border(z, y, w, 38, 7, ACCENT, .8);
        if (!j) {
            favicon_draw(dlg.k, z + 6, y + 5, 28, 1);
            label("自动", z + 36, y + 19, 40, 13, 1, i == 0 ? ACCENT : INK, 0);
        } else
            icon(glyphs[j], z + 5, y + 5, 28);
        add_hit(SITE_GLYPH, j, z, y, w, 38);
    }
    const char *n[] = {"桌面", "启动器", "任务栏"};
    for (int j = 0; j < 3; j++)
        button(SITE_GLYPH, 10 + j, n[j], x + 24 + j * 155, y + 46, 147, 32, pending_place >> j & 1);
    if (local_choice) {
        button(SITE_GLYPH, 20, "仅此 HTML", x + 24, y + 88, 147, 32, scope == 0);
        if (can_folder)
            button(SITE_GLYPH, 21, "引用作品目录", x + 179, y + 88, 147, 32, scope == 1);
        if (!sites[dlg.k].enabled)
            button(SITE_GLYPH, 22, can_folder ? "复制目录到库" : "复制单页到库", x + 334, y + 88, 147, 32,
                   scope == 2);
    }
}
static void modify(int k, const char *url, const char *title) {
    Site s = sites[k];
    pending_icon = s.enabled ? s.glyph : APPICON;
    pending_place = s.enabled ? s.place : 3;
    STR(uri_edit, url);
    char from[280];
    local_choice = !HTTP(url);
    can_folder = scope = 0;
    if (!local_choice) {
        GUri *u = g_uri_parse(url, G_URI_FLAGS_NONE, NULL);
        const char *host = u ? g_uri_get_host(u) : NULL;
        int port = u ? g_uri_get_port(u) : -1;
        FMT(from, "%s   ·   %s", g_str_has_prefix(url, "https:") ? "HTTPS" : "未加密 HTTP",
            host ? host : "?");
        if (port >= 0) {
            char suffix[20];
            FMT(suffix, ":%d", port);
            g_strlcat(from, suffix, sizeof from);
        }
        if (u)
            g_uri_unref(u);
    } else {
        char *p = g_filename_from_uri(url, NULL, NULL);
        char *dir = p ? g_path_get_dirname(p) : NULL;
        can_folder = dir && project_folder(dir);
        scope = can_folder && !(s.place & SINGLE);
        STR(from, can_folder ? "授权目录含下层资源（不含隐藏项）。请仅添加信任的作品。"
                             : "公共目录只授权此页。相对资源请先放入单独的作品目录。");
        g_free(p);
        g_free(dir);
    }
    ask(-1, SITE_OK, k, s.enabled ? "编辑网页应用" : "添加为应用", from, s.enabled ? "更新应用" : "添加应用");
    char initial[100];
    STR(initial, title && *title ? title : "新应用");
    const char *invalid;
    if (!g_utf8_validate(initial, -1, &invalid))
        initial[invalid - initial] = 0;
    askfield("应用名称  ·  数据库与快照留在本机，请勿输入敏感信息", initial);
    char *file = local_choice ? g_filename_from_uri(uri_edit, NULL, NULL) : NULL;
    askfield(local_choice ? "入口路径 · 下面选择授权范围" : "起始地址 · 仅限同源", file ? file : uri_edit);
    favicon_offer(k, uri_edit);
    g_free(file);
}
/* Compare names, types, sizes and modification times without reading large
 * media on the UI thread. A change with identical metadata needs a manual update. */
static int count_diff(const char *a, const char *b, int depth, int *add, int *changed) {
    DIR *d = depth < 49 ? opendir(a) : NULL;
    if (!d)
        return 0;
    int ok = 1;
    struct dirent *e;
    while (ok && (e = readdir(d))) {
        if (EQ(e->d_name, ".") || EQ(e->d_name, ".."))
            continue;
        char src[512], dst[512];
        struct stat x, y;
        if (FMT(src, "%s/%s", a, e->d_name) >= 480 || FMT(dst, "%s/%s", b, e->d_name) >= 480 ||
            stat(src, &x)) {
            ok = 0;
            break;
        }
        int missing = stat(dst, &y) != 0;
        if (S_ISDIR(x.st_mode))
            ok = count_diff(src, dst, depth + 1, add, changed);
        else if (missing)
            (*add)++;
        else if (!S_ISREG(y.st_mode) || x.st_size != y.st_size || x.st_mtime != y.st_mtime)
            (*changed)++;
    }
    closedir(d);
    return ok;
}
static int free_site(void) {
    int k = 0;
    while (k < APPCAP && sites[k].enabled)
        k++;
    if (k == APPCAP) {
        toast("应用清单已满");
        return -1;
    }
    return k;
}
void web_install(const char *uri, const char *title) {
    if (locked || hw.fs_health) {
        toast("应用清单或个人卷只读 · 请先恢复");
        return;
    }
    if (copy.pending) {
        toast("请等待应用副本完成");
        return;
    }
    if (!valid_url(uri, 1) || strlen(uri) >= sizeof sites[0].uri) {
        toast("需要可访问的网页地址，或本地 HTML 文件");
        return;
    }
    Site file = {};
    STR(file.uri, uri);
    if (!local_id(&file)) {
        toast("本地应用需要个人卷中现有的 HTML 或 HTM 入口");
        return;
    }
    int k = indexof(uri);
    if (k < 0 && file.object)
        for (int i = 0; i < APPCAP; i++)
            if (sites[i].enabled && sites[i].object == file.object) {
                k = i;
                break;
            }
    if (k >= 0) {
        popup(-1, 219);
        entry(SITE_RUN, k, "打开已有应用");
        entry(SITE_EDIT, k, "编辑已有应用…");
        if (file.object)
            entry(SITE_COPY, k, "另建独立副本…");
        return;
    }
    k = free_site();
    if (k >= 0)
        modify(k, uri, title);
}
void site_action(int a, int k) {
    dirty = 1;
    if (a == SITE_GLYPH) {
        if (k >= 20)
            scope = k - 20;
        else if (k < 10)
            pending_icon = glyphs[k];
        else
            pending_place ^= 1 << (k - 10);
        return;
    }
    if (k < 0 || k >= APPCAP)
        return;
    if (copy.pending && copy.slot == k) {
        toast("请等待当前副本完成");
        return;
    }
    Site *s = &sites[k], old = *s;
    if (s->enabled && site_cleaning(s->id)) {
        toast("正在清理此应用，请稍候");
        return;
    }
    int id = web_app_running(k);
    switch (a) {
        case SITE_RUN: run_site(k); return;
        case SITE_EDIT: modify(k, s->uri, s->name); return;
        case SITE_COPY: {
            int i = free_site();
            if (i >= 0) {
                modify(i, s->uri, s->name);
                scope = 2;
            }
            return;
        }
        case SITE_UPDATE:
        case SITE_UPDATE_OK: {
            Site original;
            if (!(s->place & MANAGED) || !copy_source(k, &original)) {
                toast("找不到原项目或身份改变 · 请另建副本");
                return;
            }
            if (id >= 0) {
                toast("请先关闭应用，再从图标或设置更新");
                return;
            }
            if (a == SITE_UPDATE_OK) {
                copy_project(k, *s, original, 1);
                return;
            }
            char msg[204];
            Usage u;
            int fd = open(original.root, O_RDONLY | O_DIRECTORY);
            if (fd < 0 || syscall(AS_DISKUSE, fd, &u)) {
                if (fd >= 0)
                    close(fd);
                toast("无法计算原目录大小");
                return;
            }
            close(fd);
            if (original.place & SINGLE)
                STR(msg, "重新复制原入口。保留应用数据，旧副本留在 Applications。");
            else
                FMT(msg, "复制原目录 %d 个文件 / %lu B · 保留旧副本与应用数据", u.files, u.logical);
            ask(-1, SITE_UPDATE_OK, k, "用原作建立新版本？", msg, "复制并切换");
            char *from = g_filename_from_uri(original.uri, NULL, NULL);
            askfield("来源（点击复制）", from ? from : original.uri);
            g_free(from);
            if (!(original.place & SINGLE)) {
                int add = 0, changed = 0, del = 0, ignore = 0;
                if (count_diff(original.root, s->root, 0, &add, &changed) &&
                    count_diff(s->root, original.root, 0, &del, &ignore))
                    FMT(msg, "新增 %d · 大小或时间改变 %d · 旧版独有 %d", add, changed, del);
                else
                    STR(msg, "无法完成比较 · 将重新复制原作");
                askfield("文件差异（元数据比较，不核对正文）", msg);
            }
            pick_editor(NULL);
            return;
        }
        case SITE_DEL: site_preview(k, id, 1); return;
        case SITE_REMOVE:
            if (!s->enabled || hw.fs_health)
                return;
            *s = (Site){};
            break;
        case SITE_PIN: s->place ^= 4; break;
        case SITE_HIDE: s->place &= ~1; break;
        case SITE_OK: {
            if (!*ARG(0) || strlen(ARG(0)) >= sizeof s->name || !g_utf8_validate(ARG(0), -1, NULL)) {
                toast("请输入更短的应用名称");
                return;
            }
            char *converted = ARG(1)[0] == '/' ? g_filename_to_uri(ARG(1), NULL, NULL) : NULL;
            const char *url = converted ? converted : ARG(1);
            int exists = indexof(url);
            if (!valid_url(url, 1) || strlen(url) >= sizeof s->uri ||
                (scope != 2 && exists >= 0 && exists != k)) {
                g_free(converted);
                toast("地址无效或已注册");
                return;
            }
            Site updated = *s;
            STR(updated.name, ARG(0));
            STR(updated.uri, url);
            g_free(converted);
            updated.glyph = pending_icon;
            updated.place = pending_place & 7;
            if (scope == 0 || !can_folder)
                updated.place |= SINGLE;
            if (!local_id(&updated)) {
                toast("地址或 HTML 无效，请检查路径");
                return;
            }
            if (!EQ(uri_edit, updated.uri)) {
                int oldcopy = scope == 2;
                modify(k, updated.uri, updated.name);
                pending_icon = updated.glyph;
                pending_place = updated.place & 7;
                if (oldcopy && local_choice)
                    scope = 2;
                toast("来源发生变化 · 请核对入口与授权范围后确认");
                return;
            }
            int replace = old.enabled && (old.object != updated.object ||
                                          (updated.object && !(updated.place & SINGLE) && old.parent &&
                                           old.parent != updated.parent) ||
                                          (!updated.object && !same_origin(old.uri, updated.uri)));
            if (!replace)
                updated.place |= old.place & (MANAGED | APP_POPUP);
            if (id >= 0 && (!EQ(updated.uri, s->uri) || ((updated.place ^ old.place) & SINGLE))) {
                toast("请先关闭此应用，再更改入口或授权");
                return;
            }
            if (replace) {
                pending_switch = updated;
                ask(-1, SITE_SWITCH, k, "确认切换到其他来源？",
                    "更换应用身份。原数据库与快照保留在个人卷，新来源不可用。", "切换入口");
                askfield("新来源（点击复制）", updated.uri);
                pick_editor(NULL);
                return;
            }
            if (!s->enabled) {
                if (serial >= INT32_MAX) {
                    toast("应用编号耗尽");
                    return;
                }
                updated.id = next_site_id();
                if (!updated.id) {
                    toast("应用编号已用完");
                    return;
                }
                updated.enabled = 1;
            }
            if (updated.object && scope == 2 && !s->enabled) {
                copy_project(k, updated, updated, 0);
                return;
            }
            *s = updated;
            break;
        }
        case SITE_SWITCH: {
            if (serial >= INT32_MAX || id >= 0 || !old.enabled) {
                toast("切换失败");
                return;
            }
            Site verify = pending_switch;
            if (!local_id(&verify) || verify.object != pending_switch.object ||
                verify.parent != pending_switch.parent) {
                toast("来源已经改变");
                return;
            }
            verify.id = next_site_id();
            if (!verify.id) {
                toast("应用编号已用完");
                return;
            }
            *s = verify;
            break;
        }
        default: return;
    }
    if (!writereg()) {
        *s = old;
        return;
    }
    if (a == SITE_OK || a == SITE_SWITCH || a == SITE_REMOVE)
        favicon_changed(k, &old, a == SITE_OK);
    if (a == SITE_REMOVE) {
        /* Keep the window if the registry failed to commit. After success
         * use the old numeric identity even if its slot is reused. */
        if (id >= 0)
            site_discard(id);
        site_purge(old.id, 1, id >= 0);
        files_refresh();
        return;
    }
    if (a == SITE_OK && id >= 0)
        STR(windows[id].title, s->name);
    files_refresh();
    toast(old.enabled ? "已更新应用入口" : "已添加应用 · 在设置中可管理");
}
/* App-only checkpoint. WebKit match patterns do not have an origin's port
 * semantics. Match the host and check the exact origin (including the port)
 * in the isolated world BEFORE touching storage. Never use document DOM or
 * an exposed native message port. A failed restore must not save an empty
 * snapshot over a good one. */
typedef struct {
    int seq, number, id, nav, final;
    char *uri;
} Sample;
static int finishing, pending_power;
static void stop_saving(Tab *t, const char *why) {
    if (t->wantsave)
        t->wantsave = -1;
    t->nextdata = hw.uptime + 12000;
    toast(why);
}
static int valid_target(Tab *t, const char *uri) {
    int k = app_of(t);
    return k >= 0 && uri && !t->loading && !t->error && sites[k].enabled &&
           (t->mount[0] ? g_str_has_prefix(uri, t->mount) : same_origin(sites[k].uri, uri));
}
static void snapshot(GObject *o, GAsyncResult *res, gpointer arg) {
    Sample *r = arg;
    int k = r->number;
    Tab *t = view_for(r->id);
    GError *err = NULL;
    JSCValue *v = webkit_web_view_evaluate_javascript_finish(WEBKIT_WEB_VIEW(o), res, &err);
    if (t && t->seq == r->seq && t->view == WEBKIT_WEB_VIEW(o) && app_of(t) == k) {
        t->busy = 0;
        const char *uri = webkit_web_view_get_uri(t->view);
        if (t->nav != r->nav || !valid_target(t, uri) || g_strcmp0(uri, r->uri)) {
            t->nextdata = hw.uptime + 250;
            if (r->final)
                stop_saving(t, "页面正在跳转，请稍后再关闭");
        } else if (!v || !jsc_value_is_string(v)) {
            stop_saving(t, "网页存储不可用或未还原 · 保留上次快照");
            if (diagnostics)
                fprintf(stderr, "[storage] app=%d unavailable, seed=%d\n", sites[k].id, t->seeded);
        } else {
            char *s = jsc_value_to_string(v);
            size_t n = strlen(s);
            int ok = 0;
            if (t->seeded) {
                if (t->restore_script) {
                    webkit_user_content_manager_remove_script(webkit_web_view_get_user_content_manager(t->view),
                                                              t->restore_script);
                    g_clear_pointer(&t->restore_script, webkit_user_script_unref);
                }
                t->seeded = 0;
                if (diagnostics)
                    fprintf(stderr, "[storage] app=%d restore acknowledged\n", sites[k].id);
            }
            if (n >= 2 && n <= SITE_MAX && s[0] == '[' && s[n - 1] == ']') {
                unsigned c = crc32(0, (uint8_t *)s, n);
                if (c == t->state_crc) {
                    char path[512];
                    site_uri(k, path);
                    struct stat st;
                    if (stat(path, &st)) {
                        ok = errno == ENOENT && n == 2 && EQ(s, "[]");
                    } else if (st.st_size == n) {
                        char *prior = g_malloc(n);
                        ok = load_blob(path, prior, n) && !memcmp(prior, s, n);
                        g_free(prior);
                    }
                }

                if (!ok) {
                    char p[512];
                    site_uri(k, p);
                    ok = store(p, s, n);
                    if (!ok)
                        stop_saving(t, "应用存储未能提交 · 请检查个人卷");
                    else {
                        t->state_crc = c;
                        if (diagnostics)
                            fprintf(stderr, "[storage] app=%d saved %lu bytes\n", sites[k].id, n);
                    }
                }
            } else
                stop_saving(t, "应用存储超出 256 KiB 快照上限");
            /* Also publish pending engine files (including the WAL), even
             * if localStorage itself was unchanged. This is NOT a promise to
             * finish application transactions still in flight. */
            if (ok && r->final && t->wantsave > 0) {
                if (commit())
                    t->wantsave = 2;
                else
                    stop_saving(t, "数据库或快照未能提交 · 请检查个人卷");
            }
            g_free(s);
        }
    }
    if (v)
        g_object_unref(v);
    g_clear_error(&err);
    g_free(r->uri);
    g_free(r);
}
static void seed(Tab *t, Site *s) {
    char path[512];
    site_uri(app_of(t), path);
    char *buf = NULL;
    gsize n;
    struct stat st;
    if (stat(path, &st) && errno == ENOENT) {
        t->state_crc = crc32(0, (uint8_t *)"[]", 2);
        return;
    }
    if (stat(path, &st) || st.st_size < 2 || st.st_size > SITE_MAX ||
        !g_file_get_contents(path, &buf, &n, NULL)) {
        t->seeded = -1;
        toast("应用数据异常 · 已保护原件");
        return;
    }
    t->state_crc = crc32(0, (uint8_t *)buf, n);
    char *b64 = g_base64_encode((guchar *)buf, n);
    g_free(buf);
    const char *name = t->mount[0] ? t->mount : s->uri;
    char *address = g_base64_encode((guchar *)name, strlen(name));
    /* The data literals use base64, not page markup or user-controlled JS. */
    char *src = g_strdup_printf(
        "(()=>{try{const dec=x=>new TextDecoder().decode(Uint8Array.from(atob(x),c=>c.charCodeAt(0)));"
        "let u=dec('%s');if(u.startsWith('aster-page:')?!location.href.startsWith(u):location.origin!==new URL(u).origin)return;"
        "let a=JSON.parse(dec('%s'));if(!Array.isArray(a)||!a.every(p=>Array.isArray(p)&&p.length===2&&p.every(s=>typeof s==='string')))return;"
        "if(!localStorage.length)for(const [k,v] of a)localStorage.setItem(k,v);globalThis.__asterLoaded=1;}catch(_){}})()",
        address, b64);
    g_free(address);
    g_free(b64);
    char *target = NULL;
    if (t->mount[0])
        target = g_strconcat(t->mount, "*", NULL);
    else {
        GUri *u = g_uri_parse(s->uri, G_URI_FLAGS_NONE, NULL);
        if (u) {
            const char *host = g_uri_get_host(u);
            if (host)
                target = g_strdup_printf(strchr(host, ':') ? "%s://[%s]/*" : "%s://%s/*", g_uri_get_scheme(u),
                                         host);
            g_uri_unref(u);
        }
    }
    t->seeded = -1;
    if (target) {
        const char *allow[] = {target, NULL};
        WebKitUserScript *script = webkit_user_script_new_for_world(
            src, WEBKIT_USER_CONTENT_INJECT_TOP_FRAME, WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START,
            "AsterState", allow, NULL);
        webkit_user_content_manager_add_script(webkit_web_view_get_user_content_manager(t->view), script);
        t->restore_script = script;
        g_free(target);
        t->seeded = 1;
    }
    g_free(src);
}
void site_data(Tab *t, int load) {
    int k = app_of(t);
    if (k < 0 || !t->view || !sites[k].enabled)
        return;
    if (load) {
        if (!t->started) {
            t->started = 1;
            seed(t, sites + k);
        }
        return;
    }
    const char *uri = webkit_web_view_get_uri(t->view);
    if (t->busy || !valid_target(t, uri))
        return;
    Sample *r = g_new0(Sample, 1);
    r->seq = t->seq;
    r->number = k;
    r->id = t->owner;
    r->uri = g_strdup(uri);
    r->nav = t->nav;
    r->final = t->wantsave == 1;
    t->busy = 1;
    t->nextdata = hw.uptime + 1600;
    /* Bound intermediate work for large websites. Check the encoded size again in C. */
    char *code = g_strdup_printf(
        "(()=>{if(%d&&!globalThis.__asterLoaded)return null;let a=[],n=0;for(let i=0;i<localStorage.length;i++){"
        "let k=localStorage.key(i),v=localStorage.getItem(k);n+=k.length+v.length+8;if(n>262144)return 'overflow';a.push([k,v]);}return JSON.stringify(a)})()",
        !!t->seeded);
    webkit_web_view_evaluate_javascript(t->view, code, -1, "AsterState", NULL, NULL, snapshot, r);
    g_free(code);
}
/* Close and S5 use the same asynchronous barrier. Do not destroy a view
 * out of a WebKit callback or reuse a result from an earlier timer tick. */
void site_tick(Tab *t) {
    if (t->wantsave == 1 && hw.uptime >= t->deadline)
        t->wantsave = -1;
    if (t->wantsave == -1) {
        if (!dlg.action) {
            int id = t->owner;
            pending_power = 0;
            t->wantsave = 0;
            for (int i = 0; i < MAXTABS; i++)
                tabs[i].wantsave = 0;
            ask(id, SITE_FORCE, 0, "无法确认网页数据已保存",
                "本次网页改动可能丢失。取消可返回应用，导出数据后重试。", "仍然关闭");
        }
        return;
    }
    if (t->wantsave == 2) {
        if (!pending_power && !dlg.action) {
            finishing = 1;
            close_win(t->owner);
            finishing = 0;
        }
        return;
    }
    if (!t->busy && (t->wantsave == 1 || hw.uptime >= t->nextdata))
        site_data(t, 0);
}
int site_defer(int id) {
    Tab *t = view_for(id);
    if (finishing || !t || app_of(t) < 0 || !t->view || t->error || !t->started ||
        (!t->has_document && !t->ready))
        return 0;
    if (!t->wantsave) {
        t->wantsave = 1;
        t->deadline = hw.uptime + 12000;
        site_tick(t);
    }
    return 1;
}
void site_discard(int id) {
    finishing = 1;
    close_win(id);
    finishing = 0;
}
int site_shutdown(int mode) {
    if (site_cleaning(0)) {
        toast("请等应用数据清理完成后再关机");
        return 1;
    }
    if (finishing)
        return 0;
    int waiting = 0;
    pending_power = mode + 1;
    for (int id = 0; id < NWINDOW; id++)
        if (windows[id].live && windows[id].app >= 0)
            waiting += site_defer(id);
    if (!waiting)
        pending_power = 0;
    else
        toast("正在保存网页应用数据…");
    return waiting;
}
void site_barrier(void) {
    if (!pending_power || dlg.action)
        return;
    for (int i = 0; i < MAXTABS; i++)
        if (tabs[i].seq && tabs[i].wantsave && tabs[i].wantsave != 2)
            return;
    int mode = pending_power - 1;
    pending_power = 0;
    for (int i = 0; i < MAXTABS; i++)
        tabs[i].wantsave = 0;
    finishing = 1;
    act(-1, POWERNOW, mode);
    finishing = 0;
}
