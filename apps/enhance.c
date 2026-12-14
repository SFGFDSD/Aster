#include "web.h"
/* Ordinary HTTP(S) tabs only. The application restore world, board bridge,
 * media player, file views and unprivileged right-click world stay separate. */
#define OPTIONS_FILE CFG "/WebOptions"
#define RULE_DIR "/system/browse"
#define DARK_WORLD "Aster.Reader.1"
#define FORMAT 1
#define SLOTS 32
#define UA_BYTES 384

typedef struct {
    char origin[512];
    int8_t force[3]; /* -1 = pause, 0 = global, +1 = run */
    uint8_t reserved;
} Override;
typedef struct {
    int version, agent, theme, dark, ads, reading;
    char custom[UA_BYTES + 1];
    Override site[SLOTS];
} Options;
static const Options defaults = {.version = FORMAT};
static Options opt;
static Override *temporary[NWINDOW];
static int broken, started, last_dark = -1;
static char *reader, *native_ua;
static const char *allow_web[] = {"https://*/*", "http://*/*", NULL};
static const char *filter_ids[] = {"network", "cosmetic"};
static WebKitUserContentFilter *compiled[2];
static int outstanding, filter_error;
static int list_offset = -1;
static struct {
    char scope[512];
    int seq, nav;
} target;
static const char *const agents[] = {
    NULL,
    "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/143.0.0.0 Safari/537.36",
    "Mozilla/5.0 (Linux; Android 10; K) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/143.0.0.0 Mobile Safari/537.36",
};
static const char *agent(void) {
    return opt.agent == 3 ? opt.custom : agents[opt.agent];
}
static int allowed_ua(const char *p) {
    size_t n = strnlen(p, UA_BYTES + 1);
    if (!n || n > UA_BYTES || p[0] == ' ' || p[n - 1] == ' ')
        return 0;
    for (size_t i = 0; i < n; i++)
        if ((unsigned char)p[i] < 32 || (unsigned char)p[i] > 126)
            return 0;
    return 1;
}
static int good(const Options *p) {
    if (p->version != FORMAT || (unsigned)p->agent > 3 || (unsigned)p->theme > 2 || (unsigned)p->dark > 2 ||
        (unsigned)p->ads > 2 || (unsigned)p->reading > 1 ||
        ((p->agent == 3 || *p->custom) && !allowed_ua(p->custom)))
        return 0;
    for (int i = 0; i < SLOTS; i++) {
        const Override *r = p->site + i;
        char name[512];
        if (!*r->origin)
            continue;
        if (!memchr(r->origin, 0, sizeof r->origin) || !valid_url(r->origin, 0) ||
            !origin_of(r->origin, name) || !EQ(r->origin, name))
            return 0;
        for (int j = 0; j < 3; j++)
            if (r->force[j] < -1 || r->force[j] > 1)
                return 0;
        for (int j = 0; j < i; j++)
            if (same_origin(p->site[j].origin, name))
                return 0;
    }
    return 1;
}
static int persist(const Options *after) {
    Options check;
    if (broken || hw.fs_health) {
        toast(broken ? "网页偏好校验失败 · 未覆盖原文件" : "个人卷只读 · 无法保存网页偏好");
        return 0;
    }
    if (!good(after) || !save_checked(OPTIONS_FILE, after, sizeof *after) ||
        !read_checked(OPTIONS_FILE, &check, sizeof check) || memcmp(&check, after, sizeof check)) {
        toast("网页偏好未通过写入复核 · 本次不切换");
        return 0;
    }
    opt = *after;
    dirty = 1;
    return 1;
}
static Override *find(Override *rules, const char *uri) {
    if (rules)
        for (int i = 0; i < SLOTS; i++)
            if (rules[i].origin[0] && same_origin(rules[i].origin, uri))
                return rules + i;
    return NULL;
}
static int wants_dark(void) {
    return opt.theme ? opt.theme == 2 : !cfg.light;
}
/* Native preference is global to this GTK display. Per-origin choices change
 * only our optional modules; never flip another tab's matchMedia result. */
static int choice(Tab *t, const char *uri, int module) {
    Override *r = find(t->priv ? temporary[t->owner] : opt.site, uri);
    if (r && r->force[module])
        return r->force[module] < 0 ? 0 : module == 1 ? 2 : 1;
    if (module == 0)
        return opt.dark == 2 || (opt.dark == 1 && wants_dark());
    return module == 1 ? opt.ads : opt.reading;
}
static void update_all(void) {
    for (int i = 0; i < MAXTABS; i++) {
        Tab *t = tabs + i;
        if (t->seq && t->view && !t->home && browser(t->owner))
            addon_sync(t, webkit_web_view_get_uri(t->view), 1);
    }
    dirty = 1;
}
void addon_theme(void) {
    if (!started || last_dark == wants_dark())
        return;
    last_dark = wants_dark();
    g_object_set(gtk_settings_get_default(), "gtk-application-prefer-dark-theme", last_dark, NULL);
    if (diagnostics)
        fprintf(stderr, "[web-options] prefers-dark=%d\n", last_dark);
    update_all();
}
static void loaded(GObject *store, GAsyncResult *res, gpointer n) {
    int i = GPOINTER_TO_INT(n);
    GError *err = NULL;
    WebKitUserContentFilter *f =
        webkit_user_content_filter_store_load_finish(WEBKIT_USER_CONTENT_FILTER_STORE(store), res, &err);
    if (f && EQ(webkit_user_content_filter_get_identifier(f), filter_ids[i])) {
        compiled[i] = f;
    } else {
        if (f)
            webkit_user_content_filter_unref(f);
        fprintf(stderr, "[web-options] unavailable %s: %s\n", filter_ids[i], err ? err->message : "ID");
        filter_error = 1;
    }
    g_clear_error(&err);
    if (!--outstanding) {
        fprintf(stderr, "[web-options] native filters %d/%d\n", !!compiled[0], !!compiled[1]);
        if (started)
            update_all();
    }
}
static void warm(void) {
    if (compiled[0] || outstanding || filter_error)
        return;
    WebKitUserContentFilterStore *store = webkit_user_content_filter_store_new(RULE_DIR);
    outstanding = COUNT(compiled);
    for (int i = 0; i < COUNT(compiled); i++)
        webkit_user_content_filter_store_load(store, filter_ids[i], NULL, loaded, GINT_TO_POINTER(i));
    g_object_unref(store);
}
static int have_filters(int mode) {
    return !mode || (compiled[0] && (mode == 1 || compiled[1]));
}
static gboolean stop_wait(gpointer data) {
    *(int *)data = 1;
    return G_SOURCE_REMOVE;
}
void addon_boot(void) {
    if (access(OPTIONS_FILE, F_OK)) {
        broken = errno != ENOENT;
        opt = defaults;
    } else if (!read_checked(OPTIONS_FILE, &opt, sizeof opt) || !good(&opt)) {
        broken = 1;
        opt = defaults;
    }
    WebKitSettings *base = webkit_settings_new();
    native_ua = g_strdup(webkit_settings_get_user_agent(base));
    g_object_unref(base);
    char *api = NULL;
    gsize len = 0;
    if (g_file_get_contents(RULE_DIR "/darkreader.js", &api, &len, NULL) && len < 512 * 1024) {
        char *sha = g_compute_checksum_for_data(G_CHECKSUM_SHA256, (const guchar *)api, len);
        if (EQ(sha, "6bc5cb7bc3dd4014902a73898cfad95e07474755d64abbfe9e7bac02c2f59937")) {
            /* Standard unmodified npm API inside an isolated WebKit world. No
             * credential or file proxy. The page's own CORS rules still apply. */
            reader = g_strconcat("(()=>{if(!/^https?:$/.test(location.protocol)||self!==top||"
                                 "document.contentType!=='text/html')return false;"
                                 "if(!globalThis.DarkReader){\n",
                                 api,
                                 "\n}const dr=globalThis.DarkReader;"
                                 "dr.setFetchMethod(async s=>{const u=new URL(s,document.baseURI);"
                                 "if(!/^https?:$/.test(u.protocol)||u.username||u.password)throw TypeError();"
                                 "const res=await fetch(u,{mode:'cors',credentials:'omit',redirect:'error',"
                                 "referrerPolicy:'no-referrer'});if(!res.ok)throw TypeError();return res;});"
                                 "if(!dr.isEnabled())dr.enable({brightness:100,contrast:100,sepia:0});"
                                 "return dr.isEnabled()})()",
                                 NULL);
        }
        g_free(sha);
    }
    g_free(api);
    /* No delay or compilation on a fresh boot. A profile that already enables
     * filtering acquires the verified binary pair before its first navigation. */
    int need = opt.ads;
    for (int i = 0; i < SLOTS; i++)
        need |= *opt.site[i].origin && opt.site[i].force[1] > 0;
    if (need) {
        warm();
        int timeout = 0;
        guint timer = g_timeout_add_seconds(5, stop_wait, &timeout);
        while (outstanding && !timeout)
            g_main_context_iteration(NULL, TRUE);
        if (!timeout)
            g_source_remove(timer);
        if (outstanding || filter_error)
            toast("内置规则尚未就绪 · 请到网页增强检查");
    }
    started = 1;
    addon_theme();
    fprintf(stderr, "[web-options] enabled reader-api=%d ua=%d scheme=%d dynamic=%d filter=%d text=%d\n",
            !!reader, opt.agent, opt.theme, opt.dark, opt.ads, opt.reading);
}
static void read_result(GObject *view, GAsyncResult *result, gpointer unused) {
    GError *err = NULL;
    JSCValue *v = webkit_web_view_evaluate_javascript_finish(WEBKIT_WEB_VIEW(view), result, &err);
    if (diagnostics && !v)
        fprintf(stderr, "[web-options] reader evaluation did not finish\n");
    g_clear_error(&err);
    g_clear_object(&v);
}
void addon_sync(Tab *t, const char *uri, int live) {
    if (!t || !t->view || t == &board || !browser(t->owner))
        return;
    WebKitUserContentManager *m = webkit_web_view_get_user_content_manager(t->view);
    WebKitSettings *s = webkit_web_view_get_settings(t->view);
    int web = uri && HTTP(uri);
    const char *ua = web ? agent() : NULL;
    if (t->identity != (web ? opt.agent : 0) || (ua && g_strcmp0(webkit_settings_get_user_agent(s), ua))) {
        webkit_settings_set_user_agent(s, ua);
        t->identity = web ? opt.agent : 0;
    }
    int mode = web ? choice(t, uri, 1) : 0;
    if (mode && !have_filters(mode)) {
        warm();
        mode = compiled[0] ? 1 : 0;
    }
    if (mode != t->content_mode) {
        for (int i = 0; i < COUNT(compiled); i++) {
            if (i < mode && i >= t->content_mode)
                webkit_user_content_manager_add_filter(m, compiled[i]);
            if (i >= mode && i < t->content_mode)
                webkit_user_content_manager_remove_filter_by_id(m, filter_ids[i]);
        }
        t->content_mode = mode;
    }
    int use = web && reader && choice(t, uri, 0);
    if (use != !!t->reading_script) {
        if (use) {
            t->reading_script = webkit_user_script_new_for_world(reader, WEBKIT_USER_CONTENT_INJECT_TOP_FRAME,
                                                                 WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START,
                                                                 DARK_WORLD, allow_web, NULL);
            webkit_user_content_manager_add_script(m, t->reading_script);
        } else {
            webkit_user_content_manager_remove_script(m, t->reading_script);
            g_clear_pointer(&t->reading_script, webkit_user_script_unref);
        }
        if (live && web && !t->error && t->has_document)
            webkit_web_view_evaluate_javascript(
                t->view,
                use ? reader
                    : "(()=>{const r=globalThis.DarkReader;if(r?.isEnabled())r.disable();return true})()",
                -1, DARK_WORLD, NULL, NULL, read_result, NULL);
    }
    if (web && choice(t, uri, 2)) {
        if (!t->reading_sheet) {
            const char *css =
                "article p,main p,article li,main li,article blockquote {"
                "font-size: max(18px,1rem) !important; line-height:1.85 !important;"
                "letter-spacing:.025em !important; text-align:start !important;}"
                "article p, main p {max-width:42em !important; margin-block:0.85em !important;}";
            t->reading_sheet = webkit_user_style_sheet_new(css, WEBKIT_USER_CONTENT_INJECT_TOP_FRAME,
                                                           WEBKIT_USER_STYLE_LEVEL_USER, allow_web, NULL);
            webkit_user_content_manager_add_style_sheet(m, t->reading_sheet);
        }
    } else if (t->reading_sheet) {
        webkit_user_content_manager_remove_style_sheet(m, t->reading_sheet);
        g_clear_pointer(&t->reading_sheet, webkit_user_style_sheet_unref);
    }
    if (diagnostics && !t->priv && web)
        fprintf(stderr, "[addon] slot=%d live=%d ua=%d reader=%d filter=%d text=%d\n", t->seq, live,
                t->identity, !!t->reading_script, t->content_mode, !!t->reading_sheet);
}
void addon_release(Tab *t) {
    g_clear_pointer(&t->video_sheet, webkit_user_style_sheet_unref);
    g_clear_pointer(&t->reading_sheet, webkit_user_style_sheet_unref);
    g_clear_pointer(&t->reading_script, webkit_user_script_unref);
    g_clear_pointer(&t->restore_script, webkit_user_script_unref);
    if (target.seq == t->seq)
        target = (typeof(target)){};
}
void addon_close(int id) {
    if (inner(id))
        g_clear_pointer(&temporary[id], g_free);
}
static int eligible(Tab *t) {
    return t && t->view && browser(t->owner) && !t->home && !t->error && !t->loading && t->has_document &&
           valid_url(t->uri, 0) && same_origin(t->uri, webkit_web_view_get_uri(t->view));
}
void addon_menu(Tab *t) {
    separator();
    if (eligible(t) && origin_of(t->uri, target.scope)) {
        target.seq = t->seq;
        target.nav = t->nav;
        warm();
        entry(W_ADDON, 0, choice(t, t->uri, 0) ? "本站暂停 Dark Reader" : "本站开启 Dark Reader");
        entry(W_ADDON, 1, choice(t, t->uri, 1) ? "本站暂停广告过滤" : "本站开启广告过滤");
        entry(W_ADDON, 2, choice(t, t->uri, 2) ? "本站暂停阅读排版" : "本站开启阅读排版");
        if (find(t->priv ? temporary[t->owner] : opt.site, t->uri))
            entry(W_ADDON, 3, "本站恢复全局设置");
    }
    entry(S_CHECK, 10, "网页增强与 UA…");
}
void addon_choose(Tab *t, int module) {
    if ((unsigned)module > 3 || !eligible(t) || target.seq != t->seq || target.nav != t->nav ||
        !same_origin(t->uri, target.scope)) {
        toast("页面已变化 · 请重新选择");
        return;
    }
    Options next = opt;
    if (t->priv && !temporary[t->owner])
        temporary[t->owner] = g_new0(Override, SLOTS);
    Override *table = t->priv ? temporary[t->owner] : next.site;
    Override *rule = find(table, t->uri);
    int on = module != 3 && !choice(t, t->uri, module);
    if (on && ((module == 0 && !reader) || (module == 1 && !have_filters(2)))) {
        toast(outstanding ? "正在读取过滤规则 · 稍后再试" : "组件不可用 · 请检查网页增强");
        return;
    }
    if (!rule) {
        int j;
        for (j = 0; j < SLOTS && table[j].origin[0]; j++)
            ;
        if (j == SLOTS) {
            toast("本站设置已满 · 请先还原一项");
            return;
        }
        rule = table + j;
        STR(rule->origin, target.scope);
    }
    if (module == 3)
        memset(rule, 0, sizeof *rule);
    else
        rule->force[module] = on ? 1 : -1;
    if (!t->priv && !persist(&next))
        return;
    update_all();
    toast(t->priv                      ? "仅本隐私窗口 · 过滤变化请保存表单后按 F5"
          : module == 1 || module == 3 ? "已更新本站设置 · 保存输入后按 F5 可重新载入资源"
                                       : "已更新本站设置 · 其他网站不变");
}

/* Enhancement panel. It lives in F6, not in a WebView. Page scripts never
 * get a preferences bridge, and even a site override stores only its origin. */
static int exceptions(int map[SLOTS]) {
    int n = 0;
    for (int i = 0; i < SLOTS; i++)
        if (opt.site[i].origin[0])
            map[n++] = i;
    return n;
}
static void choices(int x, int y, int w, int base, int selected, const char **names, int n) {
    for (int i = 0; i < n; i++) {
        int left = x + i * (w + 6) / n;
        button(S_ADDON, base + i, names[i], left, y, x + (i + 1) * (w + 6) / n - left - 6, 34, i == selected);
    }
}
static void module_badge(int x, int y, int kind, int on) {
    unsigned c = on ? ACCENT : DIM;
    rect(x, y, 36, 36, 11, on ? TINT : SOFT, 1);
    cairo_save(cr);
    cairo_translate(cr, x + 18, y + 18);
    cairo_set_line_width(cr, 1.75);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    color(c, 1);
    if (!kind) {
        cairo_arc(cr, 0, 0, 10, -.15, 4.58);
        cairo_arc_negative(cr, 4.7, -4.7, 8, 3.82, .39);
        cairo_close_path(cr);
        cairo_fill(cr);
        dot(6, -7, 1.65, c, 1);
    } else if (kind == 1) {
        cairo_move_to(cr, 0, -10);
        cairo_line_to(cr, 9, -7);
        cairo_curve_to(cr, 9, 3, 8, 7, 0, 11);
        cairo_curve_to(cr, -8, 7, -9, 3, -9, -7);
        cairo_close_path(cr);
        cairo_move_to(cr, -4, 0);
        cairo_line_to(cr, -1, 3);
        cairo_line_to(cr, 4, -3);
        cairo_stroke(cr);
    } else {
        for (int i = 0; i < 4; i++) {
            cairo_move_to(cr, -9, i * 5 - 7.5);
            cairo_line_to(cr, i == 3 ? 3 : 9, i * 5 - 7.5);
        }
        cairo_stroke(cr);
    }
    cairo_restore(cr);
}
static void saved_sites(int x, int y, int w, int height) {
    int map[SLOTS], n = exceptions(map);
    list_offset = CLAMP(list_offset, 0, MAX(0, (n - 1) / 5 * 5));
    button(S_ADDON, 52, "返回增强", x + w - 102, y - 47, 102, 33, 0);
    label("本站设置优先于全局。隐私窗口的例外只在该窗口内有效。", x, y + 14, w, 13, 0, DIM, -1);
    if (!n)
        label("暂无例外 · 点击网址左侧的图标为本站设置", x, y + height / 2, w, 15, 0, DIM, 0);
    int step = MIN(74, (height - 88) / 5);
    for (int i = 0; i < 5 && i + list_offset < n; i++) {
        int index = map[list_offset + i], top = y + 40 + i * step;
        Override *r = &opt.site[index];
        const char *value[] = {"停用", "全局", "启用"};
        char b[128];
        FMT(b, "暗色 %s    过滤 %s    排版 %s", value[r->force[0] + 1], value[r->force[1] + 1],
            value[r->force[2] + 1]);
        label(r->origin, x + 6, top + 16, w - 110, 14, 1, INK, -1);
        label(b, x + 6, top + 41, w - 110, 12, 0, DIM, -1);
        button(S_ADDON, 100 + index, "还原…", x + w - 94, top + 11, 91, 33, 0);
        rect(x, top + step - 4, w, 1, 0, LINE, .7);
    }
    if (n > 5) {
        char s[56];
        FMT(s, "%d / %d", list_offset / 5 + 1, (n + 4) / 5);
        label(s, x, y + height - 25, 90, 13, 1, DIM, -1);
        if (list_offset)
            button(S_ADDON, 53, "上一页", x + w - 190, y + height - 43, 90, 32, 0);
        if (list_offset + 5 < n)
            button(S_ADDON, 54, "下一页", x + w - 94, y + height - 43, 91, 32, 0);
    }
}
void addon_paint(int x, int y, int w, int height) {
    warm();
    if (list_offset >= 0) {
        saved_sites(x, y, w, height);
        return;
    }
    char label_sites[64];
    int map[SLOTS];
    FMT(label_sites, "例外 · %d", exceptions(map));
    button(S_ADDON, 51, label_sites, x + w - 201, y - 47, 99, 33, 0);
    button(S_ADDON, 50, "还原此页", x + w - 94, y - 47, 94, 33, 0);
    const char *ua[] = {"默认 WebKit", "Chrome 电脑", "Chrome 安卓", "自定义…"};
    const char *color_mode[] = {"跟随系统", "浅色", "深色"};
    const char *dark[] = {"关闭", "随深色", "常开"};
    const char *ads[] = {"关闭", "拦请求", "含隐藏"};
    const char *read[] = {"关闭", "开启"};
    label("浏览器身份  ·  UA", x, y + 12, w - 126, 15, 1, INK, -1);
    label("查看完整 UA", x + w - 139, y + 12, 136, 13, 1, ACCENT, 1);
    add_hit(S_ADDON, 4, x + w - 146, y - 3, 146, 30);
    choices(x, y + 34, w, 0, opt.agent, ua, 4);
    label("只改变身份字符串，内核仍是 WebKit。保存输入后按 F5 重载。", x, y + 88, w, 12, 0, DIM, -1);
    int start = height >= 464 ? 118 : 109;
    label("网页配色", x, y + start + 17, 104, 14, 1, INK, -1);
    choices(x + 108, y + start, w - 108, 10, opt.theme, color_mode, 3);
    int top = y + start + 56;
    int step = MIN(88, (height - start - 96) / 3);
    const char *title[] = {"Dark Reader", "广告过滤", "阅读排版"};
    const char *hint[] = {reader ? "动态暗色  ·  npm 4.9.135" : "脚本校验失败",
                          outstanding    ? "正在载入规则…"
                          : filter_error ? "内置规则不可用"
                                         : "AdGuard 基础 + 中文",
                          "正文行距  ·  Aster"};
    int values[] = {opt.dark, opt.ads, opt.reading};
    for (int i = 0; i < 3; i++) {
        int mid = top + step * i + (step - 7) / 2;
        int controls = i == 2 ? MIN(170, (w - 180) * 2 / 3) : MIN(264, w - 191);
        int indent = w >= 530 ? 59 : 12;
        rect(x, top + step * i, w, step - 7, 12, PANEL, 1);
        if (indent > 12)
            module_badge(x + 12, mid - 18, i, values[i]);
        label(title[i], x + indent, mid - 11, w - controls - indent - 16, 14, 1, INK, -1);
        label(hint[i], x + indent, mid + 13, w - controls - indent - 16, 12, 0, DIM, -1);
        choices(x + w - controls - 11, mid - 17, controls, 20 + 10 * i, values[i],
                !i       ? dark
                : i == 1 ? ads
                         : read,
                i == 2 ? 2 : 3);
    }
    label(broken ? "网页偏好校验失败 · 原文件保留，暂不可修改"
                 : "仅浏览器网络页 · 点击网址左侧图标设置本站例外",
          x, top + 3 * step + 14, w, 12, 0, broken ? DANGER : DIM, -1);
}
void addon_act(int a, int k) {
    pick_editor(NULL);
    Options next = opt;
    int remind = 0;
    if (a == S_UA_OK) {
        const char *s = ARG(0);
        if (!allowed_ua(s)) {
            toast("需要 1–384 个可打印英文字符 · 不含换行或首尾空格");
            return;
        }
        memset(next.custom, 0, sizeof next.custom);
        STR(next.custom, s);
        next.agent = 3;
        remind = 1;
    } else if (a == S_ADDON_RESET) {
        next = defaults;
        list_offset = -1;
        remind = 1;
    } else if (a == S_ADDON_FORGET && (unsigned)k < SLOTS) {
        memset(next.site + k, 0, sizeof *next.site);
        remind = 1;
    } else if (k >= 0 && k < 3) {
        next.agent = k;
        remind = 1;
    } else if (k == 3) {
        ask(STATUS, S_UA_OK, 0, "自定义 User-Agent", "网站可见，勿写个人资料。最多 384 个英文可打印字符。",
            "保存并启用");
        askfield("自定义 UA", *opt.custom ? opt.custom : agent() ? agent() : native_ua);
        return;
    } else if (k == 4) {
        ask(STATUS, CANCEL, 0, "当前 User-Agent", "网页可能另按功能、触控和屏幕宽度判断设备。", "完成");
        askfield("设置值 · 可复制", agent() ? agent() : native_ua);
        pick_editor(NULL);
        return;
    } else if (k >= 10 && k <= 12)
        next.theme = k - 10;
    else if (k >= 20 && k <= 22) {
        if (k > 20 && !reader) {
            toast("Dark Reader 未通过校验");
            return;
        }
        next.dark = k - 20;
    } else if (k >= 30 && k <= 32) {
        if (!have_filters(k - 30)) {
            toast(outstanding ? "请等待规则载入后重试" : "过滤规则读取失败 · 未更改之前的设置");
            return;
        }
        next.ads = k - 30;
        remind = 1;
    } else if (k == 40 || k == 41)
        next.reading = k - 40;
    else if (k == 50) {
        ask(STATUS, S_ADDON_RESET, 0, "还原网页增强？",
            "清除本站例外和自定义身份，恢复跟随系统配色并关闭三个增强项。", "还原");
        return;
    } else if (k >= 51 && k <= 54) {
        list_offset = k == 51 ? 0 : k == 52 ? -1 : list_offset + (k == 53 ? -5 : 5);
        dirty = 1;
        return;
    } else if (k >= 100 && k < 100 + SLOTS) {
        ask(STATUS, S_ADDON_FORGET, k - 100, "恢复本站的全局设置？", opt.site[k - 100].origin, "还原");
        return;
    } else
        return;
    if (!memcmp(&next, &opt, sizeof opt) || !persist(&next))
        return;
    if (diagnostics)
        fprintf(stderr, "[web-options] ua=%d theme=%d dynamic=%d filter=%d text=%d\n", opt.agent, opt.theme,
                opt.dark, opt.ads, opt.reading);
    if (last_dark != wants_dark())
        addon_theme();
    else
        update_all();
    if (remind)
        toast("已保存 · 先保留网页输入，再按 F5 重新请求");
}
