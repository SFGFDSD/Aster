#include "web.h"
/* Native browser records have independent files. Private windows never enter
 * history, recently closed, permission exceptions, or crash recovery. */
Record books[BOOK_N], past[HIST_N], recent[RECENT_N], session[MAXTABS];
int nbooks, npast, nrecent, nsession, npins;
Record pins[MAXTABS], links[4];
Download downloads[DOWNLOAD_N];
static int histchange, sessionchange, serial = 1, filereq, reqwin;
static int booking = -1;
static uint64_t nextsave;
/* The entire origin list is one independently checked record. A leading
 * '-' is an explicit deny; one-shot grants never enter this file. */
static char grants[24][256];
static int rules_locked;
static int lastseen;
/* A malformed file must not be replaced by a fresh list on the next close. */
static int blocked;
static int listbit(Record *array) {
    return array == books ? 1 : array == past ? 2 : array == pins ? 4 : 8;
}
static int invalid(Record *list) {
    blocked |= listbit(list);
    toast("浏览资料异常 · 保留原件，已暂停对应清单的写入");
    return 0;
}
static void clear_tail(char *s, size_t n) {
    size_t i = strnlen(s, n);
    if (i < n)
        memset(s + i, 0, n - i);
}
static int readlist(const char *path, Record *array, int max) {
    struct stat st;
    if (stat(path, &st))
        return errno == ENOENT ? 0 : invalid(array);
    if (st.st_size < 4 || st.st_size > max * sizeof(Record) + 4 || (st.st_size - 4) % sizeof(Record) ||
        !read_checked(path, array, st.st_size - 4)) {
        return invalid(array);
    }
    int n = (st.st_size - 4) / sizeof(Record);
    for (int j = 0; j < n; j++) {
        Record *r = array + j;
        r->uri[sizeof r->uri - 1] = r->folder[sizeof r->folder - 1] = r->title[sizeof r->title - 1] = 0;
        if (!valid_url(r->uri, 1) || !g_utf8_validate(r->title, -1, NULL) ||
            !g_utf8_validate(r->folder, -1, NULL) || r->id < 0 || r->id > 2000000000)
            return invalid(array);
        serial = MAX(serial, r->id + 1);
    }
    return n;
}
static int putlist(const char *path, Record *array, int count) {
    if (blocked & listbit(array)) {
        toast("原清单未通过校验 · 未覆盖，请先备份");
        return 0;
    }
    for (int i = 0; i < count; i++) {
        clear_tail(array[i].title, sizeof array[i].title);
        clear_tail(array[i].folder, sizeof array[i].folder);
        clear_tail(array[i].uri, sizeof array[i].uri);
    }
    if (!save_checked(path, array, count * sizeof(Record))) {
        toast("浏览资料未保存 · 请检查个人卷");
        return 0;
    }
    return 1;
}
static int savebook(void) {
    return putlist(CFG "/Bookmarks", books, nbooks);
}
int book_index(const char *s) {
    for (int i = 0; i < nbooks; i++)
        if (EQ(books[i].uri, s))
            return i;
    return -1;
}
static int set_local(Record *r) {
    if (!g_str_has_prefix(r->uri, "file://" DOCS "/")) {
        r->oid = 0;
        return 1;
    }
    char *p = g_filename_from_uri(r->uri, NULL, NULL);
    struct stat st;
    int ok = p && !stat(p, &st) && S_ISREG(st.st_mode);
    if (ok)
        r->oid = st.st_ino;
    g_free(p);
    return ok;
}
int fix_record(Record *r) {
    if (!r->oid)
        return valid_url(r->uri, 1);
    Record c = *r;
    if (set_local(&c) && c.oid == r->oid)
        return 1;
    char path[512];
    find_id(r->oid, path, sizeof path);
    if (*path) {
        char *u = g_filename_to_uri(path, NULL, NULL);
        if (u && valid_url(u, 1)) {
            STR(r->uri, u);
            g_free(u);
            return 1;
        }
        g_free(u);
    }
    toast("文件已失效 · 请编辑地址，重新定位原文件");
    return 0;
}
void library_load(void) {
    nbooks = readlist(CFG "/Bookmarks", books, BOOK_N);
    npast = readlist(CFG "/History", past, HIST_N);
    nsession = readlist(CFG "/Session", session, MAXTABS);
    npins = readlist(CFG "/Pins", pins, MAXTABS);
    if (read_checked(CFG "/Links", links, sizeof links))
        for (int i = 0; i < 4; i++) {
            Record *r = links + i;
            r->title[sizeof r->title - 1] = r->uri[sizeof r->uri - 1] = 0;
            if (!valid_url(r->uri, 0) || !g_utf8_validate(r->title, -1, NULL))
                *r = (Record){};
        }
    if (!read_checked(CFG "/Popups", grants, sizeof grants) && !access(CFG "/Popups", F_OK))
        rules_locked = 1;
    for (int i = 0; i < COUNT(grants); i++) {
        grants[i][255] = 0;
        clear_tail(grants[i], sizeof grants[i]);
        if (*grants[i] && !valid_url(grants[i] + (grants[i][0] == '-'), 0))
            rules_locked = 1;
    }
    if (rules_locked) {
        memset(grants, 0, sizeof grants);
        toast("弹窗规则未通过校验 · 暂停自动弹窗并保留原件");
    }
}
static void from_tab(Record *r, Tab *t) {
    *r = (Record){.stamp = time(NULL), .id = serial++, .kind = t->pinned};
    STR(r->uri, t->uri);
    STR(r->title, t->title[0] ? t->title : t->uri);
    const char *bad;
    if (!g_utf8_validate(r->title, -1, &bad))
        r->title[bad - r->title] = 0;
    g_strdelimit(r->title, "\n\r\t", ' ');
    set_local(r);
}
static void remove_pin(int k) {
    if (k < 0 || k >= npins)
        return;
    Record old = pins[k];
    memmove(pins + k, pins + k + 1, (--npins - k) * sizeof *pins);
    if (!putlist(CFG "/Pins", pins, npins)) {
        memmove(pins + k + 1, pins + k, (npins - k) * sizeof *pins);
        pins[k] = old;
        npins++;
        return;
    }
    for (int j = 0; j < MAXTABS; j++)
        if (tabs[j].seq && tabs[j].pinned == old.id)
            tabs[j].pinned = 0;
    toast("已取消固定");
}
void toggle_pin(Tab *t) {
    if (t && t->pinned) {
        for (int i = 0; i < npins; i++)
            if (t->pinned == pins[i].id) {
                remove_pin(i);
                return;
            }
        t->pinned = 0;
        return;
    }
    if (!t || t->priv || t->posted || !browser(t->owner) || t->home || t->error || t->loading ||
        !valid_url(t->uri, 1) || strlen(t->uri) >= sizeof pins[0].uri) {
        toast("只能固定载入完成的普通页面");
        return;
    }
    for (int i = 0; i < npins; i++) {
        if (pins[i].id == t->pinned) {
            remove_pin(i);
            return;
        }
        if (!t->pinned && EQ(pins[i].uri, t->uri)) {
            t->pinned = pins[i].id;
            return;
        }
    }
    if (npins >= MAXTABS) {
        toast("固定入口已满");
        return;
    }
    Record r;
    from_tab(&r, t);
    r.kind = 1;
    pins[npins++] = r;
    if (!putlist(CFG "/Pins", pins, npins)) {
        npins--;
        return;
    }
    t->pinned = r.id;
    toast("已固定 · 可从浏览器菜单按需恢复");
}
void remember(Tab *t, int closed) {
    if (!t || t->priv || t->posted || t->home || t->error || !browser(t->owner) ||
        strlen(t->uri) >= sizeof past[0].uri || !valid_url(t->uri, 1))
        return;
    sessionchange = 1;
    if (!closed && !cfg.history)
        return;
    Record *r = closed ? recent : past;
    int *n = closed ? &nrecent : &npast;
    if (!*n || !EQ(t->uri, r[0].uri)) {
        *n = MIN(*n + 1, closed ? RECENT_N : HIST_N);
        memmove(r + 1, r, (*n - 1) * sizeof *r);
    }
    from_tab(r, t);
    if (!closed)
        histchange = 1;
}
void library_visit(void) {
    lastseen = 1;
}
void last_session(int id) {
    if (lastseen || !browser(id) || windows[id].private)
        return;
    lastseen = 1;
    if (cfg.restore && nsession) {
        chrome[id].panel = 5;
        pick_editor(NULL);
        toast("选择需要恢复的页面，未选中的页面不会自动加载");
    }
}
int library_save(int force) {
    if (!force && hw.uptime < nextsave)
        return 0;
    nextsave = hw.uptime + 4100;
    if (histchange) {
        if (putlist(CFG "/History", past, npast))
            histchange = 0;
    }
    if ((sessionchange || (force && cfg.restore)) && lastseen) {
        Record *list = g_new0(Record, MAXTABS);
        int n = 0;
        for (int i = 0; i < NWINDOW; i++)
            if (browser(i) && windows[i].live && !windows[i].private) {
                Chrome *c = chrome + i;
                for (int j = 0; j < c->count && n < MAXTABS; j++) {
                    Tab *t = tabs + c->order[j];
                    if (t->home || t->posted || t->error || !valid_url(t->uri, 1) ||
                        strlen(t->uri) >= sizeof list[0].uri || !cfg.restore)
                        continue;
                    from_tab(list + n, t);
                    list[n++].kind = t->pinned;
                }
            }
        /* A disabled restore list would publish the same 4-byte CRC record
         * for every periodic save. Skip only a validated, already empty file.
         * Never avoid clearing a previously populated list or bypass a lock. */
        if (!n && !(blocked & listbit(session)) && read_checked(CFG "/Session", list, 0))
            sessionchange = 0;
        else
            sessionchange = !putlist(CFG "/Session", list, n);
        g_free(list);
    }
    return !histchange && (!lastseen || !sessionchange);
}
static void sortbooks(int k) {
    Record *copy = g_memdup2(books, sizeof books);
    for (int i = 0; i < nbooks; i++)
        for (int j = i + 1; j < nbooks; j++) {
            int v = k ? (books[i].stamp < books[j].stamp) : g_utf8_collate(books[i].folder, books[j].folder);
            if (!v && !k)
                v = g_utf8_collate(books[i].title, books[j].title);
            if (v > 0) {
                Record tmp = books[i];
                books[i] = books[j];
                books[j] = tmp;
            }
        }
    if (!savebook())
        memcpy(books, copy, sizeof books);
    g_free(copy);
}
static void export_marks(void) {
    GString *s = g_string_new("# Aster Bookmarks 1\n");
    for (int i = 0; i < nbooks; i++) {
        Record *b = books + i;
        g_string_append_printf(s, "%s\t%s\t%s\n", b->uri, b->title, b->folder);
    }
    char file[310];
    FMT(file, OUTBOX "/Bookmarks-%ld.tsv", time(NULL));
    if (!access(file, F_OK))
        toast("同名文件已存在，请稍后重试");
    else if (store(file, s->str, s->len)) {
        files_refresh();
        toast("已导出到发件箱 · Aster TSV");
    } else
        toast("导出失败");
    g_string_free(s, TRUE);
}
static void import_marks(const char *p) {
    FILE *f = fopen(p, "r");
    if (!f) {
        toast("无法打开收藏文件");
        return;
    }
    int old = nbooks;
    char buf[2550];
    while (nbooks < BOOK_N && fgets(buf, sizeof buf, f)) {
        if (!strchr(buf, '\n') && !feof(f)) {
            while (!feof(f) && fgetc(f) != '\n')
                ;
            continue;
        }
        g_strchomp(buf);
        if (!*buf || *buf == '#')
            continue;
        char **s = g_strsplit(buf, "\t", 3);
        int n = g_strv_length(s);
        if (n && g_utf8_validate(buf, -1, NULL) && valid_url(s[0], 1) && strlen(s[0]) < sizeof books->uri &&
            book_index(s[0]) < 0 && g_utf8_validate(s[0], -1, NULL)) {
            Record t = {.id = serial++, .stamp = time(NULL)};
            STR(t.uri, s[0]);
            STR(t.title, n > 1 ? s[1] : s[0]);
            if (n > 2)
                STR(t.folder, s[2]);
            if (strlen(n > 1 ? s[1] : s[0]) < sizeof t.title &&
                (!(n > 2) || (strlen(s[2]) < sizeof t.folder && !strpbrk(s[2], "\r\t\n"))) && set_local(&t) &&
                g_utf8_validate(t.title, -1, NULL) && g_utf8_validate(t.folder, -1, NULL))
                books[nbooks++] = t;
        }
        g_strfreev(s);
    }
    fclose(f);
    if (!savebook()) {
        nbooks = old;
        return;
    }
    char s[95];
    FMT(s, "新增 %d 条收藏 · 自动跳过无效与重复地址", nbooks - old);
    toast(s);
}
int popup_exception(Tab *t) {
    if (!t || t->priv)
        return -1;
    int k = app_of(t);
    if (k >= 0)
        return (sites[k].place & APP_POPUP) && same_origin(t->uri, sites[k].uri) ? k : -1;
    int i = popup_index(t->uri);
    return i >= 0 && grants[i][0] != '-' ? i : -1;
}
int popup_policy(Tab *t) {
    if (!t || t->priv || !HTTP(t->uri) || t->error || t->home)
        return 0;
    if (!browser(t->owner))
        return popup_exception(t) >= 0;
    if (rules_locked)
        return 0;
    if (t->allow_once)
        return 1;
    int rule = popup_mode(t->uri);
    return rule ? rule > 0 : !cfg.block;
}
int popup_consume(Tab *t) {
    if (!popup_policy(t))
        return 0;
    if (t->allow_once) {
        t->allow_once = 0;
        popup_apply();
        if (diagnostics)
            fprintf(stderr, "[rules] used one automatic popup\n");
    }
    return 1;
}
void popup_apply(void) {
    for (int j = 0; j < MAXTABS; j++)
        if (tabs[j].view)
            webkit_settings_set_javascript_can_open_windows_automatically(
                webkit_web_view_get_settings(tabs[j].view), popup_policy(tabs + j));
}
static int commit_grant(int i, const char *value) {
    if (rules_locked) {
        toast("弹窗规则未通过校验 · 已保留原文件");
        return 0;
    }
    char old[sizeof grants[0]];
    memcpy(old, grants[i], sizeof old);
    memset(grants[i], 0, sizeof grants[i]);
    STR(grants[i], value);
    if (!save_checked(CFG "/Popups", grants, sizeof grants)) {
        memcpy(grants[i], old, sizeof old);
        toast("未能保存弹窗权限 · 已还原");
        return 0;
    }
    return 1;
}
const char *popup_list(int i) {
    if (i < 0 || i >= COUNT(grants) || !*grants[i])
        return NULL;
    return grants[i] + (grants[i][0] == '-');
}
int popup_index(const char *s) {
    for (int i = 0; i < COUNT(grants); i++)
        if (same_origin(s, popup_list(i)))
            return i;
    return -1;
}
int popup_mode(const char *s) {
    if (rules_locked)
        return -1;
    int i = popup_index(s);
    return i < 0 ? 0 : grants[i][0] == '-' ? -1 : 1;
}
/* mode: -1 always block, 0 follow global, 1 always allow, 2 one
 * automatic popup in this exact live document. Never grant in private. */
void popup_for_site(const char *s, int mode, Tab *t) {
    if (!s || !valid_url(s, 0) || strlen(s) + (mode < 0) >= sizeof grants[0] || rules_locked) {
        toast("来源或规则无效 · 没有更改权限");
        return;
    }
    if (mode == 2) {
        if (!t || !t->view || t->priv || !browser(t->owner) || t->error || t->home || t->loading ||
            !same_origin(t->uri, s)) {
            toast("只允许已载入的普通标签临时授权");
            return;
        }
        t->allow_once = 1;
    } else {
        int i = popup_index(s);
        if (i < 0 && mode) {
            for (i = 0; i < COUNT(grants) && *grants[i]; i++)
                ;
            if (i >= COUNT(grants)) {
                toast("弹窗规则已满，请先撤销其他来源");
                return;
            }
        }
        char rule[256] = {0};
        if (mode)
            FMT(rule, "%s%s", mode < 0 ? "-" : "", s);
        if (i >= 0 && !commit_grant(i, rule))
            return;
        /* A persistent choice supersedes temporary exceptions on this origin. */
        for (int j = 0; j < MAXTABS; j++)
            if (tabs[j].seq && same_origin(tabs[j].uri, s))
                tabs[j].allow_once = 0;
    }
    popup_apply();
    dirty = 1;
    if (diagnostics)
        fprintf(stderr, "[rules] automatic popup=%d\n", mode);
    toast(mode == 2   ? "本标签允许下一次自动弹窗 · 重载时失效"
          : mode == 1 ? "已允许此来源自动弹窗"
          : mode < 0  ? "已阻止此来源自动弹窗"
                      : "已恢复弹窗默认设置");
}
void grant_popup(int id) {
    Tab *t = view_for(id);
    if (!t || !HTTP(t->uri) || t->priv || !valid_url(t->uri, 0) || t->loading || t->error) {
        toast("请在已载入的非私密网页中授权");
        return;
    }
    int i = popup_exception(t);
    if (app_of(t) >= 0) {
        int k = app_of(t);
        if (same_origin(t->uri, sites[k].uri))
            app_popup(k, i < 0);
        return;
    }
    GUri *u = g_uri_parse(t->uri, G_URI_FLAGS_SCHEME_NORMALIZE, NULL);
    if (!u)
        return;
    char *s = g_uri_join(G_URI_FLAGS_SCHEME_NORMALIZE, g_uri_get_scheme(u), NULL, g_uri_get_host(u),
                         g_uri_get_port(u), "", NULL, NULL);
    if (s && g_str_has_suffix(s, "/"))
        s[strlen(s) - 1] = 0;
    popup_for_site(s, i >= 0 || t->allow_once ? 0 : 1, t);
    g_uri_unref(u);
    g_free(s);
}
void popup_settings(int a, int k) {
    if (a == S_PERM) {
        popup(STATUS, 383);
        entry(S_PERM_DEL, -1, "位置、摄像头、麦克风等敏感权限均拒绝");
        int total = 0;
        for (int i = 0; i < COUNT(grants); i++)
            if (*grants[i])
                total++;
        if (!total) {
            entry(S_PERM_DEL, -1, "没有弹窗例外 · 查看设置方法");
            return;
        }
        int off = 0;
        k = CLAMP(k, 0, ((total - 1) / 10) * 10);
        for (int i = 0; i < COUNT(grants); i++)
            if (*grants[i]) {
                if (off >= k && off < k + 10) {
                    char b[280];
                    FMT(b, "%s · 撤销…    %.255s", grants[i][0] == '-' ? "阻止" : "允许", popup_list(i));
                    entry(S_PERM_DEL, i, b);
                }
                off++;
            }
        if (k > 0)
            entry(S_PERM, k - 10, "上一页");
        if (total > k + 10)
            entry(S_PERM, k + 10, "下一页");
        return;
    }
    if (k < 0) {
        ask(STATUS, CANCEL, 0, "按来源管理弹窗",
            "在“网站资料”或地址栏本站入口单独授权。隐私窗口不继承这些规则。", "知道了");
        return;
    }
    if (k >= COUNT(grants) || !*grants[k])
        return;
    if (a == S_PERM_DEL) {
        ask(STATUS, S_PERM_OK, k, "撤销这个来源的弹窗例外？",
            cfg.block ? "其余来源不受影响。" : "当前未全局拦截弹窗，建议同时打开拦截。", "撤销例外");
        askfield("协议、主机与端口（点击复制）", popup_list(k));
        pick_editor(NULL);
        return;
    }
    if (a == S_PERM_OK) {
        char origin[256];
        STR(origin, popup_list(k));
        popup_for_site(origin, 0, NULL);
    }
}
static int request_seq, request_nav;
static char recipient[1024];
static int is_upload(int op) {
    return op == PICK_ONE || op == PICK_MANY;
}
const char *request_origin(void) {
    return recipient;
}
/* Describe the top-level page by its location, never a site-chosen title.
 * Exclude credentials, query strings, fragments and text direction controls. */
static void describe_recipient(Tab *t) {
    char *name = g_filename_from_uri(t->uri, NULL, NULL);
    if (name) {
        FMT(recipient, "交给本地网页  /  %s", base(name));
        g_free(name);
    } else {
        GUri *u = valid_url(t->uri, 0) ? g_uri_parse(t->uri, G_URI_FLAGS_NONE, NULL) : NULL;
        if (u && g_uri_get_host(u)) {
            char *origin = g_uri_join(G_URI_FLAGS_NONE, g_uri_get_scheme(u), NULL, g_uri_get_host(u),
                                      g_uri_get_port(u), "", NULL, NULL);
            FMT(recipient, "交给顶层站点  /  %s", origin);
            g_free(origin);
        } else
            STR(recipient, "来源无法确认 · 建议取消");
        if (u)
            g_uri_unref(u);
    }
    const char *bad;
    if (!g_utf8_validate(recipient, -1, &bad))
        recipient[bad - recipient] = 0;
    for (char *p = recipient; *p; p = g_utf8_next_char(p)) {
        gunichar c = g_utf8_get_char(p);
        if (g_unichar_iscntrl(c) || g_unichar_type(c) == G_UNICODE_FORMAT)
            memset(p, '?', g_utf8_next_char(p) - p);
    }
}
void file_request(int id, int op) {
    Tab *t = view_for(id);
    if (!t || !files_choose(op)) {
        toast("请先完成当前文件选择");
        if (is_upload(op))
            upload_result(NULL);
        return;
    }
    filereq = op;
    reqwin = id;
    request_seq = t->seq;
    request_nav = t->nav;
    if (is_upload(op)) {
        describe_recipient(t);
        if (diagnostics && !t->priv)
            fprintf(stderr, "[picker] open win=%d multiple=%d\n", id, op == PICK_MANY);
    }
}
static int same_request(void) {
    Tab *t = view_for(reqwin);
    return t && t->seq == request_seq && t->nav == request_nav;
}
void web_abort_upload(void) {
    if (is_upload(filereq)) {
        filereq = 0;
        *recipient = 0;
        files_drop_request();
    }
    upload_result(NULL);
    toast("请求页面已关闭、切换或重新载入 · 选择已取消");
}
void web_file_batch(const char **paths) {
    if (filereq != PICK_MANY || !same_request()) {
        web_abort_upload();
        return;
    }
    filereq = 0;
    *recipient = 0;
    files_drop_request();
    active_win(reqwin);
    upload_result(paths);
}
void web_file_result(const char *p) {
    int op = filereq;
    filereq = 0;
    *recipient = 0;
    if (!op || !same_request()) {
        if (is_upload(op))
            upload_result(NULL);
        toast("请求页面已关闭或切换 · 选择已取消");
        return;
    }
    active_win(reqwin);
    if (is_upload(op)) {
        /* A batch never falls through the historical single-path route. */
        const char *one[] = {p, NULL};
        upload_result(p && op == PICK_ONE ? one : NULL);
        return;
    }
    if (!p)
        return;
    if (op == 4)
        import_marks(p);
    if (op == 5) {
        char *u = g_filename_to_uri(p, NULL, NULL);
        if (valid_url(u, 1))
            new_tab(reqwin, u);
        else
            toast("不允许打开此路径");
        g_free(u);
    }
}
void library_act(int id, int a, int k) {
    Chrome *c = inner(id) ? &chrome[id] : NULL;
    Tab *t = view_for(id);
    dirty = 1;
    switch (a) {
        case W_PANEL:
            if (!c)
                return;
            c->panel = k;
            c->find = c->page = 0;
            edit_set(&c->query, "", 0);
            pick_editor(NULL);
            return;
        case W_UNPIN: remove_pin(k); break;
        case W_CUSTOM:
            if (k >= 0 && k < 4) {
                ask(id, W_CUSTOMOK, k, "自定义常用入口",
                    "输入 HTTP 或 HTTPS 地址。清空网址可以恢复该项的默认入口。", "保存入口");
                askfield("显示名称", links[k].title);
                askfield("网址", links[k].uri);
            }
            break;
        case W_CUSTOMOK:
            if (k >= 0 && k < 4) {
                Record prev = links[k], r = {};
                if (*ARG(1)) {
                    if (!*ARG(0) || strlen(ARG(0)) >= sizeof r.title || strlen(ARG(1)) >= sizeof r.uri ||
                        !valid_url(ARG(1), 0)) {
                        toast("名称或网址无效");
                        break;
                    }
                    STR(r.title, ARG(0));
                    STR(r.uri, ARG(1));
                }
                links[k] = r;
                if (!save_checked(CFG "/Links", links, sizeof links)) {
                    links[k] = prev;
                    toast("常用入口保存失败");
                }
            }
            break;
        case W_STAR:
        case W_ADD: {
            if (a == W_STAR) {
                if (!t || t->home || !valid_url(t->uri, 1)) {
                    toast("先打开要收藏的网页");
                    return;
                }
                k = book_index(t->uri);
            }
            if (k >= nbooks)
                return;
            if (k < 0 && nbooks == BOOK_N) {
                toast("收藏已满");
                return;
            }
            if (k < 0 && !t)
                return;
            const char *title = k < 0 ? (*t->title ? t->title : t->uri) : books[k].title;
            const char *url = k < 0 ? t->uri : books[k].uri;
            if (strlen(url) >= sizeof books->uri) {
                toast("网址过长");
                return;
            }
            booking = k;
            ask(id, W_APPLY, 0, k < 0 ? "加入收藏" : "编辑收藏",
                "同一文件夹的收藏可以按名称排序。留空放在根目录。", "保存收藏");
            askfield("名称", title);
            askfield("网址", url);
            askfield("文件夹（输入新名称可创建）", k < 0 ? "" : books[k].folder);
            break;
        }
        case W_APPLY: {
            int j = booking < 0 ? nbooks : booking;
            if (j >= BOOK_N || j > nbooks)
                return;
            Record b = books[j];
            int duplicate = book_index(ARG(1));
            if (!*ARG(0) || strlen(ARG(0)) >= sizeof b.title || strlen(ARG(1)) >= sizeof b.uri ||
                strlen(ARG(2)) >= sizeof b.folder || !valid_url(ARG(1), 1) || strpbrk(ARG(0), "\t\r\n") ||
                strpbrk(ARG(2), "\t\r\n") || (duplicate >= 0 && j != duplicate)) {
                toast("检查名称、网址格式、长度或重复地址");
                break;
            }
            if (booking < 0)
                b = (Record){.id = serial++, .stamp = time(NULL)};
            STR(b.title, ARG(0));
            STR(b.uri, ARG(1));
            STR(b.folder, ARG(2));
            if (!set_local(&b)) {
                toast("本地文件不存在");
                break;
            }
            Record old = books[j];
            books[j] = b;
            if (booking < 0)
                nbooks++;
            if (!savebook()) {
                books[j] = old;
                if (booking < 0)
                    nbooks--;
                break;
            }
            toast("已保存到收藏");
            break;
        }
        case W_DEL:
            if (k >= 0 && k < nbooks)
                ask(id, W_DODEL, k, "删除这条收藏？", books[k].title, "删除收藏");
            break;
        case W_DODEL:
            if (k >= 0 && k < nbooks) {
                Record b = books[k];
                memmove(books + k, books + k + 1, (--nbooks - k) * sizeof *books);
                if (!savebook()) {
                    memmove(books + k + 1, books + k, (nbooks - k) * sizeof *books);
                    books[k] = b;
                    nbooks++;
                }
            }
            break;
        case W_CLEAR:
            popup(id, 218);
            entry(W_CLEAROK, 1, "清除最近一小时历史");
            entry(W_CLEAROK, 24, "清除最近一天历史");
            entry(W_CLEAROK, 0, "清除全部浏览历史");
            break;
        case W_CLEAROK: {
            int n = 0;
            time_t lim = time(NULL) - 3600 * k;
            for (int i = 0; i < npast; i++)
                if (k && past[i].stamp < lim)
                    past[n++] = past[i];
            npast = n;
            nrecent = 0;
            histchange = 1;
            nextsave = 0;
            library_save(0);
            if (!histchange)
                toast("已清理历史 · 收藏和应用未受影响");
            break;
        }
        case W_EXPORT: export_marks(); break;
        case W_IMPORT: file_request(id, 4); break;
        case W_REORDER: sortbooks(k); break;
        case W_SELECTED:
            if (c) {
                c->page = 0;
                pick_editor(&c->query);
            }
            break;
        case W_RESTORE:
            if (nrecent) {
                Record r = recent[0];
                if (fix_record(&r) && new_tab(id, r.uri) >= 0) {
                    nrecent--;
                    memmove(recent, recent + 1, nrecent * sizeof *recent);
                }
            } else
                toast("没有可恢复的标签页");
            break;
        case W_ENTRY:
            if (k < 0 || k >= nbooks)
                break;
            if (fix_record(books + k))
                web_go(t, books[k].uri);
            break;
        case W_OPEN: {
            if (!c || k < 0)
                return;
            Record *r = c->panel == 1 && k < nbooks     ? books + k
                        : c->panel == 2 && k < npast    ? past + k
                        : c->panel == 4 && k < nrecent  ? recent + k
                        : c->panel == 5 && k < nsession ? session + k
                        : c->panel == 6 && k < npins    ? pins + k
                                                        : NULL;
            if (!r)
                break;
            if (fix_record(r)) {
                int pin = c->panel == 6 ? r->id : c->panel == 5 ? r->kind : 0;
                if (pin) {
                    for (int i = 0; i < MAXTABS; i++)
                        if (tabs[i].seq && tabs[i].pinned == pin) {
                            active_win(tabs[i].owner);
                            web_select(tabs[i].owner, i);
                            return;
                        }
                }
                int b = new_tab(id, r->uri);
                if (b >= 0 && pin && !tabs[b].priv)
                    for (int i = 0; i < npins; i++)
                        if (pins[i].id == pin)
                            tabs[b].pinned = pin;
            }
            break;
        }
        case W_CANCEL:
            if (k >= 0 && k < DOWNLOAD_N && downloads[k].job) {
                downloads[k].state = 4;
                webkit_download_cancel(downloads[k].job);
            }
            break;
        case W_DOWNLOAD:
            if (k >= 0 && k < DOWNLOAD_N) {
                Download *d = downloads + k;
                if (d->state == 2) {
                    struct stat st;
                    if (!stat(d->path, &st) && d->oid == st.st_ino)
                        open_path(d->path, 0);
                    else {
                        char current[512];
                        find_id(d->oid, current, sizeof current);
                        if (*current) {
                            STR(d->path, current);
                            open_path(current, 0);
                        } else
                            toast("原下载文件已移动或删除");
                    }
                } else if (!d->job && valid_url(d->uri, 0)) {
                    WebKitWebContext *ctx = t && t->view ? webkit_web_view_get_context(t->view) : NULL;
                    if (ctx && ctx == d->origin) {
                        char *u = g_strdup(d->uri);
                        WebKitDownload *job = webkit_web_context_download_uri(ctx, u);
                        if (job)
                            g_object_unref(job);
                        else
                            toast("没有发起下载 · 请返回原站重试");
                        g_free(u);
                    } else
                        toast("请在原浏览会话内重试，不会跨窗口传递站点资料");
                } else
                    toast("临时链接无法重试，请回到原站");
            }
            break;
        case W_FOLDER:
            if (k >= 0 && k < DOWNLOAD_N) {
                char current[512];
                find_id(downloads[k].oid, current, sizeof current);
                if (!*current) {
                    toast("找不到原下载文件");
                    break;
                }
                STR(downloads[k].path, current);
                char *dir = g_path_get_dirname(current);
                files_open(dir, 1);
                g_free(dir);
            } else
                files_open(cfg.download ? DESKTOP : DL, 1);
            break;
        default: break;
    }
}
/* Downloads go into volatile scratch; never display a partial file bearing
 * the requested name. Recheck quota at completion, then publish once. */
static unsigned sequence;
static const char *quota(guint64 n) {
    if (hw.fs_health)
        return "个人卷只读，请先备份";
    if (hw.fs_entries >= hw.fs_limit)
        return "卷条目用完，请清理回收站";
    if (n > hw.fs_max - hw.fs_alloc)
        return "可分配空间不足";
    if (n > (96ULL << 20))
        return "超过单次下载上限 96 MiB";
    if (hw.ram_free <= 100 || n > ((guint64)hw.ram_free - 100) * 1048576)
        return "可用内存不足";
    return NULL;
}
static gboolean destination(WebKitDownload *d, const char *suggested, Download *p) {
    char *base = g_path_get_basename(suggested);
    if (!portable_component(base) || base[0] == '.' || strchr(base, '\\') || strlen(base) > 180 ||
        !g_utf8_validate(base, -1, NULL) || strpbrk(base, "\n\r")) {
        g_free(base);
        base = g_strdup("Download.bin");
    }
    STR(p->name, base);
    FMT(p->path, "%s/%s", cfg.download ? DESKTOP : DL, base);
    g_free(base);
    WebKitURIResponse *r = webkit_download_get_response(d);
    p->total = r ? webkit_uri_response_get_content_length(r) : 0;
    p->reason = quota(p->total);
    if (p->reason) {
        toast(p->reason);
        webkit_download_cancel(d);
        return TRUE;
    }
    FMT(p->tmp, "/tmp/.as-fetch-%u", ++sequence);
    char *uri = g_filename_to_uri(p->tmp, NULL, NULL);
    webkit_download_set_destination(d, uri);
    g_free(uri);
    toast("开始下载 · Ctrl + J 查看进度");
    return TRUE;
}
static void data_received(WebKitDownload *job, guint64 bytes, Download *p) {
    p->got += bytes;
    if (!p->reason)
        p->reason = quota(p->got);
    if (p->reason) {
        webkit_download_cancel(job);
        return;
    }
    int v = p->total ? MIN(100, 100 * p->got / p->total) : (p->got >> 17);
    if (p->percent != v) {
        p->percent = v;
        dirty = 1;
    }
}
static void failed(WebKitDownload *job, GError *e, Download *p) {
    if (p->state != 4) {
        p->state = 3;
        if (!p->reason)
            p->reason = p->total && p->total != p->got ? "传输未完成" : "传输中断或写入出错";
    }
    fprintf(stderr, "[download] stopped code=%d\n", e->code);
}
static void finished(WebKitDownload *job, Download *p) {
    p->job = NULL;
    struct stat st;
    int ok = p->state == 1 && !p->reason && !stat(p->tmp, &st) && st.st_size == p->got &&
             (!p->total || p->total == p->got);
    if (!ok && !p->reason)
        p->reason = "下载未完成";
    if (ok && (p->reason = quota(p->got)))
        ok = 0;
    if (ok) {
        char name[512];
        STR(name, p->path);
        int n = 1;
        while (!access(p->path, F_OK) && n < 4100) {
            char *folder = g_path_get_dirname(name);
            FMT(p->path, "%s/%d-%s", folder, n++, p->name);
            g_free(folder);
        }
        ok = access(p->path, F_OK) && !rename(p->tmp, p->path);
        if (!ok)
            p->reason = "未能放入目标目录";
        else if (!commit()) {
            p->reason = "提交状态不确定，请先关机核验磁盘";
            ok = 0;
        } else if (stat(p->path, &st)) {
            p->reason = "无法核对已写入的文件";
            ok = 0;
        }
    }
    if (ok) {
        p->oid = st.st_ino;
        STR(p->name, base(p->path));
        p->state = 2;
        files_refresh();
        toast("下载完成 · Ctrl + J 打开文件");
    } else {
        unlink(p->tmp);
        if (p->state != 4)
            p->state = 3;
        toast(p->state == 4 ? "已取消下载" : p->reason ? p->reason : "下载失败");
    }
    if (diagnostics)
        fprintf(stderr, "[download] state=%d received=%lu expected=%lu\n", p->state, (unsigned long)p->got,
                (unsigned long)p->total);
}
int downloads_busy(void) {
    for (int i = 0; i < DOWNLOAD_N; i++)
        if (downloads[i].job)
            return 1;
    return 0;
}
static void on_download(WebKitWebContext *c, WebKitDownload *d, void *v) {
    Download *p = NULL;
    for (int i = 0; i < DOWNLOAD_N; i++)
        if (!downloads[i].state) {
            p = downloads + i;
            break;
        }
    if (!p)
        for (int i = 0; i < DOWNLOAD_N; i++)
            if (!downloads[i].job) {
                p = downloads + i;
                break;
            }
    if (!p) {
        webkit_download_cancel(d);
        return;
    }
    *p = (Download){.job = d, .state = 1, .origin = c};
    const char *method = webkit_uri_request_get_http_method(webkit_download_get_request(d));
    const char *u = webkit_uri_request_get_uri(webkit_download_get_request(d));
    if ((!method || !g_ascii_strcasecmp(method, "GET")) && u && strlen(u) < sizeof p->uri && valid_url(u, 0))
        STR(p->uri, u);
    g_signal_connect(d, "decide-destination", G_CALLBACK(destination), p);
    g_signal_connect(d, "received-data", G_CALLBACK(data_received), p);
    g_signal_connect(d, "failed", G_CALLBACK(failed), p);
    g_signal_connect(d, "finished", G_CALLBACK(finished), p);
}
static void forget_downloads(gpointer unused, GObject *ctx) {
    for (int i = 0; i < DOWNLOAD_N; i++)
        if ((GObject *)downloads[i].origin == ctx) {
            downloads[i].origin = NULL;
            memset(downloads[i].uri, 0, sizeof downloads[i].uri);
        }
    dirty = 1;
}
void downloads_attach(WebKitWebContext *c) {
    g_object_weak_ref(G_OBJECT(c), forget_downloads, NULL);
    g_signal_connect(c, "download-started", G_CALLBACK(on_download), NULL);
}
