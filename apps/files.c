#include "aster.h"
/* No parallel virtual file inventory. Even the desktop is a view over a
 * directory, augmented only by launch targets and a persistent layout. */
typedef struct {
    char path[512];
    uint64_t oid;
    int64_t size;
    time_t mtime;
    int dir, ic, cmd, selected, cell;
    Box box;
} Item;
typedef struct {
    char path[512], history[32][512], branch[512];
    int len, pos, view, skip, side, anchor, global, sort, rev, offset, depth, show, cols, err;
    Box area;
    Editor *field;
    char query[152];
    GArray *list;
    char goto_path[72][512];
    int links;
    DIR *reader;
    GPtrArray *scanq;
    unsigned next;
    char scan[512];
    GHashTable *keep;
    uint64_t root_id;
} Folder;
static Folder folders[NWINDOW + 1];
static int loaded, chooser = -1, choose_id = -1;
static int multi(int id) {
    return id == choose_id && chooser == PICK_MANY;
}
static int web_choice(int id) {
    return id == choose_id && (chooser == PICK_ONE || chooser == PICK_MANY);
}
static void select_all(Folder *, int);
static int selected(Folder *);
static uint64_t clicktime, clickitem;
static int clickwin = -1;
static struct {
    uint64_t oid;
    int cell;
} positions[384];
static char fav[8][512], clipdir[512], op_path[512], oldname[512];
static int opfolder, cut, ctx;
static GPtrArray *clip;
static uint64_t clip_id[4400], press_id;
static char thumbq[512];
static struct {
    char p[512];
    int64_t stamp;
    cairo_surface_t *s;
} thumbs[48];
static int nextthumb;
static int is_dir(const char *p) {
    struct stat st;
    return stat(p, &st) == 0 && S_ISDIR(st.st_mode);
}
static int under(const char *p, const char *root) {
    int n = strlen(root);
    return g_str_has_prefix(p, root) && (!p[n] || p[n] == '/');
}
int portable_component(const char *s) {
    if (!s || !*s || strlen(s) > 255 || strpbrk(s, "/\\:<>|*?\"") || !g_utf8_validate(s, -1, NULL))
        return 0;
    for (const unsigned char *q = (const unsigned char *)s; *q; q++)
        if (*q < 32)
            return 0;
    if (strchr(". ", s[strlen(s) - 1]))
        return 0;
    int n = strcspn(s, ".");
    if (n == 3 && (!strncasecmp(s, "CON", 3) || !strncasecmp(s, "PRN", 3) || !strncasecmp(s, "AUX", 3) ||
                   !strncasecmp(s, "NUL", 3)))
        return 0;
    return !(n == 4 && s[3] >= '0' && s[3] <= '9' &&
             (!strncasecmp(s, "COM", 3) || !strncasecmp(s, "LPT", 3)));
}
static int legal(const char *s) {
    return portable_component(s);
}
static int join(char *r, const char *p, const char *q) {
    return snprintf(r, 512, "%s/%s", p, q) < 480;
}
static void parentof(char *out, const char *s) {
    g_strlcpy(out, s, 512);
    char *p = strrchr(out, '/');
    if (p)
        *p = 0;
    if (!under(out, DOCS) && !under(out, MEDIA))
        g_strlcpy(out, DOCS, 512);
}
static Item *item(Folder *f, int n) {
    return f->list && n >= 0 && n < (int)f->list->len ? &g_array_index(f->list, Item, n) : NULL;
}
static int total(Folder *f) {
    return f->list ? f->list->len : 0;
}
static const char *ext(const char *s) {
    const char *x = strrchr(base(s), '.');
    return x ? x + 1 : "";
}
static int format(const char *p) {
    const char *e = ext(p);
#define E(a) !strcasecmp(e, a)
    if (E("png") || E("jpg") || E("jpeg") || E("bmp") || E("gif") || E("webp"))
        return PHOTO;
    if (E("webm") || E("mp4") || E("ogv"))
        return MOVIE;
    if (E("mp3") || E("wav") || E("ogg") || E("flac") || E("aac"))
        return AUDIO;
    if (E("html") || E("htm"))
        return WEB;
    if (E("alink"))
        return DESKICON;
    if (E("url") || E("svg") || E("pdf") || E("xml"))
        return WORLD;
    if (E("zip"))
        return ZIP;
    if (E("txt") || E("md") || E("csv") || E("tsv") || E("log") || E("js") || E("json") || E("css") ||
        E("yaml") || E("c") || E("py") || E("cpp") || E("h"))
        return NOTES;
    return TEXT;
#undef E
}
static const char *type(Item *i) {
    return i->dir              ? "文件夹"
           : i->ic == DESKICON ? "快捷方式"
           : i->ic == WEB      ? "网页文档"
           : i->ic == PHOTO    ? "图片"
           : i->ic == ZIP      ? "ZIP 压缩包"
           : i->ic == MOVIE    ? "视频"
           : i->ic == AUDIO    ? "音频"
           : i->ic == WORLD    ? "网页资源"
           : i->ic == TEXT     ? "数据"
                               : "文本";
}
static const char *place(const char *s) {
    return EQ(s, DOCS)      ? "个人文档"
           : EQ(s, DESKTOP) ? "桌面"
           : EQ(s, DL)      ? "下载"
           : EQ(s, BIN)     ? "回收站"
           : EQ(s, INBOX)   ? "收件箱"
           : EQ(s, OUTBOX)  ? "发件箱"
           : EQ(s, MEDIA)   ? "系统媒体"
           : EQ(s, APPDIR)  ? "应用副本"
                            : base(s);
}
static int64_t logical(const char *p, int depth, uint64_t *space) {
    int fd = open(p, O_RDONLY);
    if (fd < 0)
        return -1;
    Usage u;
    int ok = syscall(AS_DISKUSE, fd, &u) == 0;
    close(fd);
    if (!ok)
        return -1;
    if (space)
        *space += u.allocated;
    return u.logical;
}
static int natural(const char *a, const char *b) {
    while (*a && *b) {
        if (g_ascii_isdigit(*a) && g_ascii_isdigit(*b)) {
            while (*a == '0')
                a++;
            while (*b == '0')
                b++;
            int i = 0, j = 0;
            while (g_ascii_isdigit(a[i]))
                i++;
            while (g_ascii_isdigit(b[j]))
                j++;
            if (i != j)
                return i - j;
            int c = memcmp(a, b, i);
            if (c)
                return c;
            a += i;
            b += i;
            continue;
        }
        int v = g_ascii_tolower(*a) - g_ascii_tolower(*b);
        if (v)
            return v;
        a++;
        b++;
    }
    return (unsigned char)*a - (unsigned char)*b;
}
static int sort_items(gconstpointer A, gconstpointer B, gpointer data) {
    Folder *f = data;
    const Item *a = A, *b = B;
    if (a->dir != b->dir)
        return b->dir - a->dir;
    int k = 0;
    if (f->sort == 1)
        k = (a->mtime > b->mtime) - (a->mtime < b->mtime);
    if (f->sort == 2)
        k = strcasecmp(ext(a->path), ext(b->path));
    if (f->sort == 3)
        k = (a->size > b->size) - (a->size < b->size);
    if (!k)
        k = natural(base(a->path), base(b->path));
    if (!k)
        k = strcmp(a->path, b->path);
    return f->rev ? -k : k;
}
static int locate(Folder *, uint64_t);
/* Read bounded batches between desktop ticks. No sort or list mutation during
 * a captured drag. An old selection is a set of logical IDs, never indices. */
static void scan_stop(Folder *f) {
    if (f->reader)
        closedir(f->reader);
    f->reader = NULL;
    if (f->scanq)
        g_ptr_array_unref(f->scanq);
    f->scanq = NULL;
    if (f->keep)
        g_hash_table_unref(f->keep);
    f->keep = NULL;
}
static void more(Folder *f, int id) {
    if (!f->scanq)
        return;
    uint64_t anchor = 0;
    Item *cur = item(f, f->anchor);
    if (cur)
        anchor = cur->oid;
    int before = total(f);
    for (int budget = 70; budget > 0; budget--) {
        if (!f->reader) {
            if (f->next >= f->scanq->len) {
                scan_stop(f);
                break;
            }
            STR(f->scan, (char *)f->scanq->pdata[f->next++]);
            f->reader = opendir(f->scan);
            if (!f->reader) {
                f->err = 1;
                continue;
            }
        }
        errno = 0;
        struct dirent *e = readdir(f->reader);
        if (!e) {
            if (errno)
                f->err = 1;
            closedir(f->reader);
            f->reader = NULL;
            continue;
        }
        const char *nm = e->d_name;
        if (EQ(nm, ".") || EQ(nm, "..") || (!cfg.hidden && nm[0] == '.') || !g_utf8_validate(nm, -1, NULL))
            continue;
        Item i = {.cell = -1};
        if (!join(i.path, f->scan, nm) || EQ(i.path, CFG))
            continue;
        struct stat st;
        if (stat(i.path, &st) < 0) {
            f->err = 1;
            continue;
        }
        i.dir = S_ISDIR(st.st_mode);
        if (*f->query && i.dir && !EQ(i.path, BIN) && f->scanq->len < 4097)
            g_ptr_array_add(f->scanq, g_strdup(i.path));
        if (*f->query && !strcasestr(nm, f->query))
            continue;
        i.size = i.dir ? -2 : st.st_size;
        i.oid = st.st_ino;
        i.mtime = st.st_mtime;
        i.ic = i.dir ? (EQ(i.path, BIN) ? TRASH : FILES) : format(i.path);
        i.selected = f->keep && g_hash_table_contains(f->keep, (void *)(uintptr_t)i.oid);
        if (f->sort == 3 && i.dir)
            i.size = logical(i.path, 0, NULL);
        g_array_append_val(f->list, i);
    }
    if (before != total(f) && id != DESK) {
        g_array_sort_with_data(f->list, sort_items, f);
        f->anchor = anchor ? locate(f, anchor) : -1;
    }
    dirty = 1;
}
static void init_folder(int id) {
    Folder *f = folders + id;
    memset(f, 0, sizeof *f);
    f->field = g_new0(Editor, 1);
    f->list = g_array_new(FALSE, FALSE, sizeof(Item));
    f->anchor = -1;
    f->view = cfg.view;
    f->sort = cfg.sort;
    f->rev = cfg.reverse;
}
static int locate(Folder *f, uint64_t id) {
    for (int i = 0; i < total(f); i++)
        if (item(f, i)->oid == id)
            return i;
    return -1;
}
static int pos_get(uint64_t oid) {
    for (int i = 0; i < COUNT(positions); i++)
        if (positions[i].oid == oid)
            return positions[i].cell;
    return -1;
}
static void pos_set(uint64_t oid, int cell) {
    for (int i = 0; i < COUNT(positions); i++)
        if (positions[i].oid == oid || !positions[i].oid) {
            positions[i].oid = oid;
            positions[i].cell = cell;
            break;
        }
}
static void refresh(int id) {
    Folder *f = folders + id;
    if (!f->list || !*f->path)
        return;
    if (id != DESK && f->root_id) {
        struct stat st;
        if (stat(f->path, &st) || st.st_ino != f->root_id) {
            char moved[512];
            find_id(f->root_id, moved, sizeof moved);
            if (*moved) {
                STR(f->path, moved);
                STR(f->history[f->pos], moved);
            } else {
                STR(f->path, DOCS);
                f->root_id = 0;
                toast("原目录不可用 · 已返回文档");
            }
        }
    }
    /* Never silently shrink an in-progress upload on refresh. A removal,
     * rename or new sort order requires a fresh, explicit selection. */
    if (multi(id) && selected(f)) {
        select_all(f, 0);
        toast("列表已刷新 · 本次未提交，请重新选择");
    }
    GArray *old = f->list;
    f->list = g_array_new(FALSE, FALSE, sizeof(Item));
    f->err = 0;
    if (id == DESK) {
        for (int i = 0; i < 6 + APPCAP; i++) {
            int s = i - 6;
            if (s >= 0 && (!sites[s].enabled || !(sites[s].place & 1)))
                continue;
            if (s < 0 && (cfg.hide[1] >> i & 1))
                continue;
            Item a = {.cmd = i + 1,
                      .ic = s < 0 ? i : SITE_ART(s),
                      .oid = (1ULL << 40) + (s < 0 ? i : 100 + sites[s].id),
                      .cell = -1};
            STR(a.path, s < 0 ? names[i] : sites[s].name);
            g_array_append_val(f->list, a);
        }
    }
    scan_stop(f);
    f->next = 0;
    f->keep = g_hash_table_new(g_direct_hash, g_direct_equal);
    for (int i = 0; i < (int)old->len; i++) {
        Item *o = &g_array_index(old, Item, i);
        if (o->selected) {
            g_hash_table_add(f->keep, (void *)(uintptr_t)o->oid);
            if (o->cmd) {
                int j = locate(f, o->oid);
                if (j >= 0)
                    item(f, j)->selected = 1;
            }
        }
    }
    g_array_free(old, TRUE);
    f->scanq = g_ptr_array_new_with_free_func(g_free);
    g_ptr_array_add(f->scanq, g_strdup(f->global ? DOCS : f->path));
    more(f, id);
    if (id != DESK)
        FMT(windows[id].title, "文件    /    %s%s", place(f->path),
            multi(id)         ? "    ·    网页多选"
            : choose_id == id ? "    ·    选择模式"
                              : "");
    f->anchor = -1;
    dirty = 1;
}
void files_refresh(void) {
    if (!loaded)
        return;
    for (int i = 0; i <= NWINDOW; i++)
        if (filewin(i))
            refresh(i);
}
void files_init(void) {
    loaded = 1;
    read_checked(CFG "/Positions", positions, sizeof positions);
    read_checked(CFG "/Favorites", fav, sizeof fav);
    init_folder(DESK);
    STR(folders[DESK].path, DESKTOP);
    refresh(DESK);
}
void files_close(int i) {
    Folder *f = folders + i;
    scan_stop(f);
    if (choose_id == i) {
        int op = chooser;
        choose_id = chooser = -1;
        if (op == PICK_ONE || op >= 4)
            web_file_result(NULL);
    }
    if (editing == f->field)
        pick_editor(NULL);
    if (f->list)
        g_array_free(f->list, TRUE);
    g_free(f->field);
    memset(f, 0, sizeof *f);
}
static void nav(int id, const char *name, int push) {
    if (!inner(id) || !filewin(id))
        return;
    Folder *f = folders + id;
    char path[512];
    gchar *canon = g_canonicalize_filename(name, NULL);
    g_strlcpy(path, canon, sizeof path);
    g_free(canon);
    if (strlen(name) >= 480 || (!under(path, DOCS) && !under(path, MEDIA)) || under(path, CFG) ||
        !is_dir(path)) {
        toast("目录不存在或不是可浏览的位置");
        return;
    }
    if (push) {
        if (f->pos >= 31) {
            memmove(f->history, f->history + 1, sizeof f->history[0] * 31);
            f->pos = 30;
        }
        if (f->len)
            f->pos++;
        STR(f->history[f->pos], path);
        f->len = f->pos + 1;
    }
    struct stat st;
    f->root_id = !stat(path, &st) ? st.st_ino : 0;
    if (multi(id))
        select_all(f, 0);
    STR(f->path, path);
    *f->branch = 0;
    *f->query = 0;
    f->global = f->show = f->skip = f->offset = 0;
    pick_editor(NULL);
    refresh(id);
}
void files_open(const char *s, int nw) {
    int i = front();
    if (nw || kind(i) != FILES) {
        i = newwin(FILES, -1);
        if (i < 0)
            return;
        init_folder(i);
    }
    nav(i, s, 1);
}
void files_new(int src) {
    files_open(inner(src) && filewin(src) ? folders[src].path : DOCS, 1);
}
int files_choose(int k) {
    if (choose_id >= 0) {
        active_win(choose_id);
        return 0;
    }
    int i = newwin(FILES, -1);
    if (i < 0)
        return 0;
    init_folder(i);
    choose_id = i;
    chooser = k;
    nav(i, DOCS, 1);
    return 1;
}
void files_drop_request(void) {
    int id = choose_id;
    if (!inner(id) || !web_choice(id))
        return;
    choose_id = chooser = -1; /* do not call back through files_close */
    close_win(id);
}
int files_cancel_selection(int id) {
    if (!web_choice(id) || editing || !inner(id))
        return 0;
    close_win(id);
    return 1;
}
void file_info(const char *p) {
    struct stat s;
    char text[300], timebuf[80];
    if (stat(p, &s)) {
        toast("文件已失效");
        return;
    }
    uint64_t occ = 0;
    int64_t n = logical(p, 0, &occ);
    display_time(timebuf, sizeof timebuf, s.st_mtime, 1);
    struct tm local;
    localtime_r(&s.st_mtime, &local);
    strftime(timebuf, sizeof timebuf, "%Y-%m-%d %H:%M:%S", &local);
    FMT(text, "%ld B   /   占盘 %lu B   ·   %s", n, occ, timebuf);
    ask(-1, CANCEL, 0, base(p), n < 0 ? "目录不完整，无法计算大小" : text, "关闭");
    askfield("位置（点击复制路径）", p);
    pick_editor(NULL);
}
/* Shortcuts are ordinary checked records, not links in the VFS. They can
 * neither enter directory walks nor silently execute an imported path. */
typedef struct {
    char tag[8];
    uint64_t oid;
    char path[512];
} Alias;
static uint64_t confirm_alias;
static void visit_alias(const char *p) {
    Alias a = {};
    if (!read_checked(p, &a, sizeof a) || memcmp(a.tag, "ASTLINK1", 8) || a.path[511] || !a.oid) {
        toast("无效快捷方式");
        return;
    }
    char target[512];
    find_id(a.oid, target, sizeof target);
    if (!*target || format(target) == DESKICON) {
        toast("找不到快捷方式的目标");
        return;
    }
    confirm_alias = a.oid;
    STR(op_path, target);
    ask(DESK, F_DEFLINK, 0, "打开本机快捷方式？",
        "快捷方式不包含原文件。请核对实际目标，取消不会删除任何内容。", "打开目标");
    askfield("当前目标（只读）", target);
    pick_editor(NULL);
}
void open_path(const char *p, int editor) {
    if (is_dir(p)) {
        files_open(p, 0);
        return;
    }
    int k = format(p);
    if (editor == 1 || (editor == 0 && (k == NOTES || (k == WEB && cfg.openhtml)))) {
        note_open(p);
        return;
    }
    if (editor == 2) {
        web_local(p, 0);
        return;
    }
    if (k == DESKICON) {
        visit_alias(p);
        return;
    }
    if (k == PHOTO) {
        photo_open(p);
        return;
    }
    if (k == ZIP) {
        zip_start(p, NULL, 1);
        return;
    }
    if (!strcasecmp(ext(p), "url")) {
        FILE *fp = fopen(p, "r");
        char url[4096];
        if (fp) {
            while (fgets(url, sizeof url, fp)) {
                g_strstrip(url);
                char *u = g_str_has_prefix(url, "URL=") ? url + 4 : url;
                if (g_str_has_prefix(u, "https://") || g_str_has_prefix(u, "http://")) {
                    fclose(fp);
                    web_open(u, 1);
                    return;
                }
            }
            fclose(fp);
        }
        toast("无效的网址文件");
        return;
    }
    if (k == TEXT) {
        note_open(p);
        return;
    }
    web_local(p, 0);
}
static void open_i(int id, int i) {
    Folder *f = folders + id;
    Item *t = item(f, i);
    if (!t)
        return;
    char p[512];
    STR(p, t->path);
    if (t->cmd) {
        int j = t->cmd - 1;
        if (j >= 6)
            run_site(j - 6);
        else
            launch(j);
        return;
    }
    if (t->dir) {
        if (id == DESK)
            files_open(p, 1);
        else
            nav(id, p, 1);
        return;
    }
    if (multi(id))
        return; /* the only handoff is the all-or-nothing confirmation below */
    if (id == choose_id) {
        if (chooser == PICK_ONE && (selected(f) > 1 || !upload_path(p))) {
            toast("此网页只接收一份可读的普通文件");
            return;
        }
        int op = chooser;
        choose_id = chooser = -1;
        close_win(id);
        if (op == 1) {
            cairo_surface_t *s = load_image(p, 120);
            if (!s) {
                toast("请选择支持的图片");
                return;
            }
            cairo_surface_destroy(s);
            cfg.wall = 6;
            STR(cfg.custom, p);
            save_settings();
            update_wall();
        }
        if (op == PICK_ONE || op >= 4)
            web_file_result(p);
        if (op == 3) {
            char *u = g_filename_to_uri(p, NULL, NULL);
            if (u) {
                web_install(u, base(p));
                g_free(u);
            }
        }
        return;
    }
    open_path(p, 0);
}
static int find_rec(const char *root, uint64_t oid, char *dest, int max, int depth) {
    if (depth >= 64)
        return 0;
    DIR *d = opendir(root);
    if (!d)
        return 0;
    struct dirent *e;
    int ok = 0;
    while (!ok && (e = readdir(d))) {
        if (EQ(e->d_name, ".") || EQ(e->d_name, ".."))
            continue;
        char path[512];
        if (!join(path, root, e->d_name) || EQ(path, CFG))
            continue;
        struct stat s;
        if (stat(path, &s))
            continue;
        if (s.st_ino == oid) {
            g_strlcpy(dest, path, max);
            ok = 1;
        } else if (S_ISDIR(s.st_mode) && !EQ(path, BIN))
            ok = find_rec(path, oid, dest, max, depth + 1);
    }
    closedir(d);
    return ok;
}
void find_id(uint64_t oid, char *out, int max) {
    out[0] = 0;
    find_rec(DOCS, oid, out, max, 0);
}
static char *displayname(Item *t, char *buf) {
    const char *s = t->cmd ? t->path : base(t->path);
    g_strlcpy(buf, s, 260);
    if (!cfg.show_ext && !t->dir && !t->cmd) {
        char *e = strrchr(buf, '.');
        if (e && e != buf)
            *e = 0;
    }
    return buf;
}
static void iconitem(Item *t, int x, int y, int z) {
    if (cfg.thumb && t->ic == PHOTO && !t->cmd) {
        for (int i = 0; i < COUNT(thumbs); i++)
            if (thumbs[i].stamp == t->mtime && EQ(thumbs[i].p, t->path)) {
                cairo_surface_t *s = thumbs[i].s;
                if (!s)
                    break;
                int w = cairo_image_surface_get_width(s), h = cairo_image_surface_get_height(s);
                double scale = (double)z / MAX(w, h);
                picture(s, x + (z - w * scale) / 2, y + (z - h * scale) / 2, w * scale, h * scale, 1);
                return;
            }
        if (!thumbq[0]) {
            int seen = 0;
            for (int i = 0; i < COUNT(thumbs); i++)
                if (EQ(thumbs[i].p, t->path) && thumbs[i].stamp == t->mtime)
                    seen = 1;
            if (!seen)
                STR(thumbq, t->path);
        }
    }
    icon(t->ic, x, y, z);
    if (t->ic == DESKICON && !t->cmd) {
        int b = MAX(11, z * 2 / 5);
        rect(x, y + z - b, b, b, 2, PANEL, 1);
        line(x + 3, y + z - 3, x + b - 3, y + z - b + 3, 1.6, ACCENT, 1);
        line(x + b - 3, y + z - b + 3, x + b - 3, y + z - b + 7, 1.6, ACCENT, 1);
        line(x + b - 3, y + z - b + 3, x + b - 7, y + z - b + 3, 1.6, ACCENT, 1);
    }
}
static void targetbox(Folder *f, Item *t, int i, Box b) {
    Box v = f->area;
    int a = MAX(v.x, b.x), z = MAX(v.y, b.y);
    t->box = (Box){a, z, MIN(b.x + b.w, v.x + v.w) - a, MIN(b.y + b.h, v.y + v.h) - z};
    add_hit(F_ITEM, i, a, z, t->box.w, t->box.h);
}
static void desktop(void) {
    Folder *f = folders + DESK;
    int cw = 84 + cfg.grid * 12, ch = 82 + cfg.grid * 11, rows = MAX(1, (AVH - 20) / ch),
        cols = MAX(1, (MW() - 18) / cw), slots = cols * rows;
    f->area = (Box){0, HOME_Y, MW(), AVH};
    f->cols = rows;
    add_hit(F_BG, 0, 0, HOME_Y, MW(), AVH);
    if (cfg.clock) {
        char s[88];
        int x = MW() - 295, y = HOME_Y + 55;
        display_time(s, sizeof s, time(NULL), 0);
        label(s, x + 2, y + 2, 253, 36, 1, 0x121822, 1);
        label(s, x, y, 253, 36, 1, WHITE, 1);
        FMT(s, "%d 月 %d 日    /    星期%s", date.tm_mon + 1, date.tm_mday,
            ((char *[]){"日", "一", "二", "三", "四", "五", "六"})[date.tm_wday]);
        label(s, x + 1, y + 38, 249, 14, 1, 0x101723, 1);
        label(s, x, y + 37, 249, 14, 1, WHITE, 1);
    }
    int used[256] = {};
    for (int i = 0; i < total(f); i++) {
        Item *t = item(f, i);
        t->box = (Box){};
        int q = pos_get(t->oid);
        t->cell = q >= 0 && q < slots && !used[q] ? q : -1;
        if (t->cell >= 0)
            used[q] = 1;
    }
    int idx = 0;
    for (int i = 0; i < total(f); i++) {
        Item *t = item(f, i);
        if (t->cell < 0) {
            while (idx < slots && used[idx])
                idx++;
            if (idx >= slots)
                continue;
            used[idx] = 1;
            t->cell = idx++;
        }
        int a = 12 + cw * (t->cell / rows), b = HOME_Y + 16 + ch * (t->cell % rows);
        int w = cw - 8;
        targetbox(f, t, i, (Box){a, b, w, ch - 9});
        if (t->selected || hit(a, b, w, ch - 9)) {
            rect(a, b, w, ch - 9, 10, t->selected ? ACCENT : WHITE, t->selected ? .23 : .14);
            border(a, b, w, ch - 9, 10, t->selected ? ACCENT : WHITE, .49);
        }
        int z = 42 + cfg.grid * 3;
        iconitem(t, a + (w - z) / 2, b + 6, z);
        char text[260];
        displayname(t, text);
        int size = 13;
        /* Give a short, wide Latin name a chance to fit before ellipsizing. */
        if (t->cmd >= 7 && !cfg.scale)
            while (size > 11 && measure(text, size, 1) > w - 8)
                size--;
        int tw = MIN(w, measure(text, size, 1) + 18);
        rect(a + (w - tw) / 2, b + z + 10, tw, 22, 6, 0x03121e, .69);
        label(text, a + 4, b + z + 21, w - 8, size, 1, WHITE, 0);
    }
    if (total(f) > slots)
        label("更多项目请打开文件 → 桌面", MW() - 303, HOME_Y + AVH - 38, 270, 13, 1, WHITE, 1);
}
static void location(Folder *f, const char *p, int x, int y, int w, int h) {
    if (f->links >= 72)
        return;
    STR(f->goto_path[f->links], p);
    add_hit(F_GO, f->links++, x, y, w, h);
}
static void sideitem(Folder *f, const char *p, int ic, int x, int y, int indent) {
    int on = EQ(f->path, p) && !f->global;
    if (on || hit(x, y, 152, 32))
        rect(x, y, 152, 32, 6, on ? TINT : SOFT, 1);
    icon(ic, x + 11 + indent, y + 7, 18);
    label(place(p), x + 38 + indent, y + 16, 107 - indent, 13, on, on ? ACCENT : INK, -1);
    location(f, p, x, y, 152, 32);
}
static int selected(Folder *f) {
    int n = 0;
    for (int i = 0; i < total(f); i++)
        n += item(f, i)->selected;
    return n;
}
static int single(Folder *f) {
    for (int i = 0; i < total(f); i++)
        if (item(f, i)->selected)
            return i;
    return -1;
}
static void select_all(Folder *f, int n) {
    for (int i = 0; i < total(f); i++)
        item(f, i)->selected = n;
    dirty = 1;
}
/* Item order is the actual sorted list, not the click order. Copy strings
 * before closing the picker. Do NOT use paths(): ordinary file jobs are
 * allowed to fold subtrees; a web chooser must not do that. */
static void confirm_many(int id) {
    if (!multi(id) || front() != id)
        return;
    Folder *f = folders + id;
    if (f->scanq || f->err) {
        toast("列表尚未完整读取 · 请等待读取结束或按 F5");
        return;
    }
    if (!selected(f)) {
        toast("请先选择要交给网页的文件");
        return;
    }
    GPtrArray *files = g_ptr_array_new_with_free_func(g_free);
    GHashTable *seen = g_hash_table_new(g_str_hash, g_str_equal);
    const char *error = NULL;
    for (int i = 0; i < total(f); i++) {
        Item *t = item(f, i);
        if (!t->selected)
            continue;
        struct stat st;
        if (t->cmd || t->dir) {
            error = "选区包含文件夹 · 请只选择普通文件";
            break;
        }
        if (stat(t->path, &st) || !S_ISREG(st.st_mode) || st.st_ino != t->oid || st.st_size != t->size ||
            st.st_mtime != t->mtime) {
            error = "文件已经移走或更改 · 未提交任何文件，请按 F5 重选";
            break;
        }
        if (!upload_path(t->path) || !g_hash_table_add(seen, t->path)) {
            error = "存在不允许、重复或不可读的文件 · 本次未提交";
            break;
        }
        g_ptr_array_add(files, g_strdup(t->path));
    }
    g_hash_table_unref(seen);
    if (error) {
        if (diagnostics && public_upload())
            fprintf(stderr, "[picker] refused batch\n");
        toast(error);
    } else {
        g_ptr_array_add(files, NULL);
        web_file_batch((const char **)files->pdata);
    }
    g_ptr_array_unref(files);
}
static void drawlist(int id, Folder *f, int x, int y, int w, int h) {
    static char *head[] = {"名称", "修改日期", "类型", "大小"};
    int widths = 0;
    for (int a = 0; a < 4; a++)
        widths += cfg.cw[a];
    int height = 36, columns = f->view == 1 ? MAX(1, w / 112) : 1,
        scroll = f->view == 0 && widths > w ? 16 : 0;
    if (f->view == 1)
        height = 96;
    if (f->view == 2) {
        int sw = MIN(176, w / 3);
        rect(x + sw, y, 1, h, 0, LINE, 1);
        char from[512];
        parentof(from, f->path);
        label("上一级", x + 7, y + 13, sw - 14, 12, 1, DIM, -1);
        DIR *d = opendir(from);
        int n = 0;
        if (d) {
            struct dirent *e;
            while ((e = readdir(d)) && n < (h - 30) / 35) {
                if (*e->d_name == '.')
                    continue;
                char p[512];
                if (!join(p, from, e->d_name) || !is_dir(p))
                    continue;
                int b = y + 31 + n++ * 35;
                if (EQ(f->path, p))
                    rect(x + 3, b, sw - 8, 31, 6, TINT, 1);
                label(place(p), x + 9, b + 16, sw - 30, 13, 0, INK, -1);
                glyph(5, x + sw - 18, b + 15, DIM);
                location(f, p, x, b, sw, 32);
            }
            closedir(d);
        }
        x += sw + 7;
        w -= sw + 7;
    }
    f->offset = CLAMP(f->offset, 0, MAX(0, widths - w));
    if (!f->view) {
        CLIP(x, y, w, 31);
        int a = x - f->offset;
        for (int i = 0; i < 4; i++) {
            int k = cfg.co[i], n = cfg.cw[k];
            label(head[k], a + 9, y + 15, n - 22, 12, 1, k == f->sort ? ACCENT : DIM, -1);
            if (k == f->sort)
                label(f->rev ? "−" : "+", a + n - 29, y + 15, 20, 13, 1, ACCENT, 0);
            int l = MAX(x, a);
            if (l < MIN(x + w, a + n))
                add_hit(F_HDR, i, l, y, MIN(x + w, a + n) - l, 30);
            a += n;
        }
        /* The compositor hits in reverse order. Keep the whole handle above BOTH
         * column headers, including the exact boundary and after a horizontal pan. */
        a = x - f->offset;
        for (int i = 0; i < 4; i++) {
            a += cfg.cw[cfg.co[i]];
            if (a <= x || a >= x + w)
                continue;
            int left = MAX(x, a - 5), width = MIN(x + w, a + 5) - left;
            int hot = down.id == id && down.a == F_SEP && down.k == i;
            int lit = hot || (!buttons && front() == id && hit(left, y, width, 30));
            rect(a - 1, y + (lit ? 3 : 7), lit ? 2 : 1, lit ? 24 : 17, 0, lit ? ACCENT : LINE, 1);
            add_hit(F_SEP, i, left, y, width, 30);
        }
        ENDCLIP;
        rect(x, y + 30, w, 1, 0, LINE, 1);
        if (scroll) {
            int a = x + f->offset * w / widths;
            rect(x, y + h - 12, w, 7, 3, SOFT, 1);
            rect(a, y + h - 12, MAX(28, w * w / widths), 7, 3, DIM, .76);
            add_hit(F_SCROLL, 0, x, y + h - 16, w, 16);
        }
        y += 32;
        h -= 32 + scroll;
    }
    int rows = (total(f) + columns - 1) / columns, visible = MAX(1, h / height);
    f->skip = CLAMP(f->skip, 0, MAX(0, rows - visible));
    f->area = (Box){x, y, w, h};
    f->cols = columns;
    add_hit(F_BG, 0, x, y, w, h);
    CLIP(x, y, w, h);
    for (int i = 0; i < total(f); i++)
        item(f, i)->box = (Box){};
    for (int i = f->skip * columns; i < MIN(total(f), (f->skip + visible + 1) * columns); i++) {
        Item *t = item(f, i);
        int b = y + (i / columns - f->skip) * height + 2;
        int a = x + (f->view == 1 ? (i % columns) * (w / columns) : f->view ? 0 : -f->offset);
        int wid = f->view == 1 ? w / columns - 7 : f->view == 2 ? w - 5 : widths;
        Box cell = {a, b, wid, height - 5};
        targetbox(f, t, i, cell);
        char text[260];
        displayname(t, text);
        if (t->selected || hit(a, b, wid, height - 5))
            rect(a, b, wid, height - 5, 5, t->selected ? TINT : SOFT, 1);
        if (t->selected) {
            int p = MAX(x, a);
            line(p + 2, b + 8, p + 2, b + height - 13, 2, ACCENT, 1);
            line(p + 2, b + 8, p + 6, b + 4, 2, ACCENT, 1);
        }
        if (f->view == 1) {
            iconitem(t, a + (wid - 49) / 2, b + 7, 49);
            label(text, a + 3, b + 74, wid - 6, 13, 0, INK, 0);
            continue;
        }
        if (f->view == 2) {
            icon(t->ic, a + 7, b + 5, 20);
            label(text, a + 36, b + 15, wid - 63, 14, 0, INK, -1);
            if (t->dir)
                glyph(5, a + wid - 15, b + 16, ACCENT);
            continue;
        }
        for (int j = 0; j < 4; j++) {
            int k = cfg.co[j], n = cfg.cw[k];
            char buf[96] = "";
            if (k == 0) {
                icon(t->ic, a + 7, b + 5, 20);
                label(text, a + 36, b + 15, n - 44, 13, 0, t->selected ? ACCENT : INK, -1);
            } else {
                if (k == 1)
                    display_time(buf, sizeof buf, t->mtime, 1);
                if (k == 2)
                    STR(buf, type(t));
                if (k == 3) {
                    if (t->size == -2)
                        STR(buf, "统计中…");
                    else if (t->size < 0)
                        STR(buf, "不完整");
                    else
                        fmt_size(buf, sizeof buf, t->size);
                }
                label(buf, a + 8, b + 15, n - 14, 12, 0, DIM, -1);
            }
            a += n;
        }
    }
    if (!rows) {
        label(f->scanq      ? "正在读取…"
              : f->err      ? "目录不可用"
              : f->query[0] ? "未找到相关项目"
                            : "此文件夹为空",
              x, y + h / 2 - 14, w, 16, 1, DIM, 0);
        label("右键打开操作菜单", x, y + h / 2 + 17, w, 12, 0, DIM, 0);
    }
    ENDCLIP;
    if (rows > visible) {
        int th = MAX(22, h * visible / rows);
        rect(x + w + 2, y + (h - th) * f->skip / MAX(1, rows - visible), 5, th, 3, DIM, .63);
        add_hit(F_VSCROLL, 0, x + w - 3, y, 13, h);
    }
}
void paint_files(int id) {
    if (id == DESK) {
        desktop();
        return;
    }
    Folder *f = folders + id;
    Win *w = windows + id;
    if (!f->list)
        return;
    int x = w->x, y = w->y + CAPTION, W = w->w, H = w->h - CAPTION;
    f->links = 0;
    rect(x, y, 170, H, 0, PANEL, 1);
    label("常用位置", x + 21, y + 23, 124, 12, 1, DIM, -1);
    const char *places[] = {DOCS, DESKTOP, DL, INBOX, OUTBOX, BIN, MEDIA};
    int ic[] = {FILES, DESKICON, FILES, FILES, FILES, TRASH, MOVIE};
    int off = y + 43;
    for (int i = 0; i < 7 && off + 35 < y + H - 61; i++, off += 35)
        sideitem(f, places[i], ic[i], x + 9, off, 0);
    if (off + 85 < y + H) {
        label("快速访问", x + 22, off + 15, 121, 12, 1, DIM, -1);
        off += 37;
        for (int i = 0; i < 8 && off + 32 < y + H - 66; i++)
            if (*fav[i]) {
                sideitem(f, fav[i], STAR, x + 9, off, 0);
                off += 34;
            }
    }
    if (off + 66 < y + H - 69) {
        label("当前目录树", x + 22, off + 13, 130, 12, 1, DIM, -1);
        off += 31;
        int j = 0;
        for (int i = 0; i < total(f) && off + 31 < y + H - 66; i++)
            if (item(f, i)->dir) {
                sideitem(f, item(f, i)->path, FILES, x + 9, off, 12);
                off += 32;
                if (++j == 7)
                    break;
            }
    }
    char b[540], tmp[64];
    fmt_size(tmp, sizeof tmp, hw.fs_max - hw.fs_alloc);
    if (hw.fs_health)
        STR(b, "只读保护 · 查看恢复");
    else
        FMT(b, "可用 %s", tmp);
    if (hw.fs_health != 2) {
        rect(x + 16, y + H - 48, 135, 5, 2, LINE, 1);
        int used = 135LL * hw.fs_alloc / MAX(1, hw.fs_max);
        if (used)
            rect(x + 16, y + H - 48, used, 5, 2, ACCENT, 1);
    }
    label(b, x + 16, y + H - 24, 147, 12, 0, DIM, -1);
    add_hit(S_CHECK, 4, x + 10, y + H - 59, 150, 53);
    int a = x + 181, width = W - 195;
    tool(F_BACK, -1, 4, a, y + 10, 30, 0);
    tool(F_BACK, 1, 5, a + 31, y + 10, 30, 0);
    tool(F_UP, 0, 9, a + 62, y + 10, 30, 0);
    int pp = a + 99, sz = width - 103;
    if (f->show)
        edit_field(f->field, pp, y + 8, sz, 35, f->show == 1 ? F_PATH : F_SEARCH, 0,
                   f->global ? "全局搜索…" : "搜索当前文件夹…");
    else {
        rect(pp, y + 8, sz, 35, 7, SOFT, 1);
        add_hit(F_PATH, 0, pp, y + 8, sz, 35);
        if (*f->query) {
            FMT(b, "%s  /  %s", f->global ? "全局搜索" : "搜索", f->query);
            label(b, pp + 12, y + 25, sz - 57, 13, 1, INK, -1);
            tool(F_REFRESH, 1, 0, pp + sz - 35, y + 8, 34, 0);
        } else {
            char crumbs[16][512];
            int n = 0;
            STR(crumbs[0], f->path);
            while (!EQ(crumbs[n], DOCS) && !EQ(crumbs[n], MEDIA) && n < 15) {
                parentof(crumbs[n + 1], crumbs[n]);
                n++;
            }
            int start = pp + 8;
            for (int j = MIN(n, 2); j >= 0; j--) {
                const char *nm = place(crumbs[j]);
                int l = MIN(measure(nm, 13, 0) + 10, (sz - 20) / MIN(n + 1, 3) - 15);
                if (l < 12)
                    continue;
                label(nm, start, y + 26, l, 13, j == 0, j ? DIM : INK, -1);
                location(f, crumbs[j], start, y + 9, l, 32);
                start += l + 17;
                if (j)
                    glyph(5, start - 12, y + 25, DIM);
            }
        }
    }
    if (web_choice(id)) {
        rect(a, y + 54, width - 161, 31, 6, TINT, 1);
        label(request_origin(), a + 10, y + 69, width - 181, 13, 1, ACCENT, -1);
        tool(F_SEARCH, 0, 7, a + width - 154, y + 54, 31, 0);
    } else {
        if (hw.fs_health)
            button(S_CHECK, 4, "恢复", a, y + 54, 66, 31, 1);
        else
            button(F_NEW, 0, "新建", a, y + 54, 66, 31, 1);
        tool(F_SEARCH, 0, 7, a + 74, y + 54, 31, 0);
        tool(F_REFRESH, 0, 6, a + 109, y + 54, 31, 0);
        tool(F_MORE, 0, 8, a + 144, y + 54, 31, 0);
        if (width > 490)
            button(F_GLOBAL, 1, "全局搜索", a + 188, y + 54, 91, 31, 0);
    }
    for (int i = 0; i < 3; i++) {
        int z = x + W - 127 + i * 37;
        if (f->view == i)
            rect(z, y + 54, 34, 31, 6, TINT, 1);
        if (i == 1)
            glyph(19, z + 17, y + 69, i == f->view ? ACCENT : DIM);
        else
            for (int j = 0; j < 3; j++) {
                int k = i ? z + 10 + j * 7 : z + 9, q = i ? y + 62 : y + 63 + j * 6;
                rect(k, q, i ? 3 : 17, i ? 15 : 2, 1, i == f->view ? ACCENT : DIM, 1);
            }
        add_hit(F_VIEW, i, z, y + 54, 34, 31);
    }
    /* The virtual Documents mount point can still exist when neither root
     * is readable. Its empty backing directory is NOT an empty user volume.
     * Never present a stale search result or a zero count as the user's data. */
    if (hw.fs_health == 2 && (f->global || under(f->path, DOCS))) {
        int mid = y + 96 + (H - 137) / 2;
        label("无法读取个人卷", a, mid - 36, width, 17, 1, DANGER, 0);
        label("已停止写入。目录内容未知，请保留完整副本。", a, mid, width, 13, 0, INK, 0);
        button(S_CHECK, 4, "查看恢复步骤", a + (width - 146) / 2, mid + 24, 146, 34, 1);
        label("存储异常  /  无法统计", a + 6, y + H - 19, width - 15, 12, 1, DANGER, -1);
        return;
    }
    drawlist(id, f, a, y + 96, width - 4, H - 137);
    int sel = selected(f);
    if (multi(id)) {
        int end = a + width - 5, top = y + H - 38;
        FMT(b, "已选 %d 项%s", sel, width > 565 ? "    ·    点选或框选，回车确认" : "");
        if (f->scanq || f->err)
            STR(b, f->scanq ? "正在读取…" : "列表不完整 · 请按 F5");
        label(b, a + 5, top + 16, width - 226, 13, 1, sel ? ACCENT : DIM, -1);
        button(F_PICK, 0, "取消", end - 203, top, 69, 32, 0);
        FMT(b, "确认选择 (%d)", sel);
        if (sel && !f->scanq && !f->err)
            button(F_PICK, 1, b, end - 125, top, 125, 32, 1);
        else {
            rect(end - 125, top, 125, 32, 6, SOFT, .62);
            label(b, end - 125, top + 16, 125, 13, 0, DIM, 0);
        }
        return;
    }
    FMT(b, "%d 项   ·   已选 %d%s", total(f), sel,
        web_choice(id)    ? "   ·   仅单选，打开文件即交给网页"
        : id == choose_id ? "   ·   打开文件以确认选择"
                          : "");
    if (f->scanq)
        FMT(b, "正在读取…  已列出 %d 项   ·   Esc 停止", total(f));
    else if (f->err)
        STR(b, "部分目录无法读取");
    else if (sel == 1) {
        Item *t = item(f, single(f));
        FMT(b, "%s", t->path);
    }
    label(b, a + 6, y + H - 19, width - 15, 12, 0, DIM, -1);
}
static GPtrArray *paths(Folder *f) {
    GPtrArray *a = g_ptr_array_new_with_free_func(g_free);
    for (int i = 0; i < total(f); i++) {
        Item *t = item(f, i);
        if (t->selected && !t->cmd) {
            int skip = 0;
            if (*f->query)
                for (int j = 0; j < total(f); j++) {
                    Item *v = item(f, j);
                    if (v != t && v->dir && v->selected && under(t->path, v->path)) {
                        skip = 1;
                        break;
                    }
                }
            if (!skip)
                g_ptr_array_add(a, g_strdup(t->path));
        }
    }
    return a;
}
static int protected(const char *p) {
    return EQ(p, APPDIR) || EQ(p, DOCS) || EQ(p, BIN) || EQ(p, DL) || EQ(p, INBOX) || EQ(p, OUTBOX) ||
           EQ(p, DESKTOP) || under(p, CFG) || under(p, MEDIA);
}
static int erase(const char *s) {
    if (protected(s))
        return 0;
    if (!is_dir(s))
        return unlink(s) == 0;
    DIR *d = opendir(s);
    if (!d)
        return 0;
    struct dirent *e;
    int ok = 1;
    while (ok && (e = readdir(d))) {
        if (EQ(e->d_name, ".") || EQ(e->d_name, ".."))
            continue;
        char p[512];
        ok = join(p, s, e->d_name) && erase(p);
    }
    closedir(d);
    return ok && !rmdir(s);
}
static int free_name(char *z, const char *s) {
    if (access(s, F_OK)) {
        g_strlcpy(z, s, 512);
        return 1;
    }
    const char *p = strrchr(base(s), '.');
    if (!p || p == base(s))
        p = s + strlen(s);
    for (int i = 2; i <= 4096; i++) {
        if (snprintf(z, 512, "%.*s (%d)%s", (int)(p - s), s, i, p) >= 480)
            return 0;
        if (access(z, F_OK))
            return 1;
    }
    return 0;
}
static void binpath(char *p, uint64_t oid) {
    snprintf(p, 512, CFG "/trash-%lu", oid);
}
static void trash(Folder *f, int hard, int restore) {
    int ok = 0, no = 0;
    for (int i = 0; i < total(f); i++) {
        Item *t = item(f, i);
        if (!t->selected || t->cmd)
            continue;
        const char *s = t->path;
        char meta[512], to[512], q[512];
        binpath(meta, t->oid);
        int done = 0;
        if (protected(s)) {
            no++;
            continue;
        }
        if (restore) {
            char *path = NULL;
            gsize n;
            if (g_file_get_contents(meta, &path, &n, NULL) && n < 480 && under(path, DOCS) &&
                !strstr(path, "/..") && free_name(to, path) && !rename(s, to)) {
                unlink(meta);
                done = 1;
            }
            g_free(path);
        } else if (hard) {
            if (erase(s)) {
                unlink(meta);
                done = 1;
            }
        } else if (join(q, BIN, base(s)) && free_name(to, q) && store(meta, s, strlen(s)) && !rename(s, to))
            done = 1;
        if (done)
            ok++;
        else
            no++;
    }
    char b[160];
    FMT(b, "完成 %d 项   ·   跳过或失败 %d 项", ok, no);
    toast(commit() ? b : "写入失败，请保留旧盘");
    files_refresh();
}
static void copy_sel(Folder *f, int move) {
    if (clip)
        g_ptr_array_unref(clip);
    clip = paths(f);
    cut = move;
    for (unsigned i = 0; i < clip->len; i++) {
        struct stat st;
        clip_id[i] = stat(clip->pdata[i], &st) ? 0 : st.st_ino;
    }
    char b[92];
    FMT(b, "%s  %d 项", move ? "已剪切" : "已复制", clip->len);
    toast(b);
}
static void paste_to(const char *dest, int policy) {
    if (!clip || !clip->len) {
        toast("文件剪贴板为空");
        return;
    }
    if (hw.fs_health || !under(dest, DOCS) || under(dest, CFG) || under(dest, BIN)) {
        toast("请选择可写入的文件夹");
        return;
    }
    if (!policy) {
        STR(clipdir, dest);
        for (int i = 0; i < (int)clip->len; i++) {
            char *s = clip->pdata[i], t[512];
            if (!join(t, dest, base(s)) || under(dest, s)) {
                toast("路径过长或目标在源目录内");
                return;
            }
            if (!access(t, F_OK) && !(cut && EQ(s, t))) {
                popup(ctx, 225);
                entry(F_DROP, 1, "同名：保留两份");
                entry(F_DROP, 2, "同名：跳过");
                entry(F_DROP, 3, "替换同名文件（不合并目录）");
                entry(CANCEL, 0, "取消");
                return;
            }
        }
    }
    int ok = 0, fail = 0;
    GPtrArray *copies = g_ptr_array_new_with_free_func(g_free);
    for (int i = 0; i < (int)clip->len; i++) {
        char *s = clip->pdata[i], t[512], q[512];
        struct stat st;
        if (stat(s, &st) || st.st_ino != clip_id[i]) {
            fail++;
            continue;
        }
        if (!join(q, dest, base(s)) || under(dest, s)) {
            fail++;
            continue;
        }
        int exists = !access(q, F_OK);
        if (cut && EQ(s, q))
            continue;
        if (exists && policy == 1) {
            if (!free_name(t, q)) {
                fail++;
                continue;
            }
        } else if (exists && (policy != 3 || EQ(s, q) || is_dir(q) || is_dir(s) || protected(q))) {
            fail++;
            continue;
        } else
            STR(t, q);
        if (cut) {
            if (protected(s) || rename(s, t))
                fail++;
            else
                ok++;
        } else {
            g_ptr_array_add(copies, g_strdup(s));
            g_ptr_array_add(copies, g_strdup(t));
        }
    }
    if (cut) {
        if (!fail)
            g_ptr_array_set_size(clip, 0);
        if (!commit())
            toast("移动未能提交");
        else {
            char b[88];
            FMT(b, "已移动 %d 项 · 跳过 %d 项", ok, fail);
            toast(b);
        }
        files_refresh();
    }
    if (copies->len) {
        zip_start(NULL, copies, 2);
        zip_skipped(fail);
    } else {
        g_ptr_array_unref(copies);
        if (!cut)
            toast("没有可复制的项目");
    }
}
void file_rbutton(int id, int a, int k) {
    Folder *f = folders + id;
    if (!f->list)
        return;
    ctx = id;
    Item *t = a == F_ITEM ? item(f, k) : NULL;
    if (t && !t->selected) {
        select_all(f, 0);
        t->selected = 1;
        f->anchor = k;
    }
    popup(id, 216);
    if (multi(id)) {
        if (t && t->dir && selected(f) == 1)
            entry(F_OPEN, k, "打开文件夹");
        else if (selected(f))
            entry(F_PICK, 1, "确认选择    Enter");
        entry(F_SELECT, 0, "全选    Ctrl + A");
        entry(F_PICK, 0, "取消选择并返回    Esc");
        return;
    }
    if (t && t->cmd) {
        int z = t->cmd - 1;
        if (z >= 6) {
            entry(SITE_RUN, z - 6, "打开应用");
            entry(SITE_EDIT, z - 6, "编辑名称与位置…");
            entry(SITE_PIN, z - 6, "切换任务栏固定");
            entry(SITE_HIDE, z - 6, "移除桌面入口");
            if (sites[z - 6].place & MANAGED)
                entry(SITE_UPDATE, z - 6, "从原作更新副本…");
            entry(SITE_DEL, z - 6, "卸载应用…");
        } else {
            entry(LAUNCH, z, "打开");
            entry(S_HIDE, 10 + z, "在桌面隐藏");
        }
        return;
    }
    if (t) {
        if (selected(f) == 1) {
            entry(F_OPEN, k, t->dir ? "打开文件夹" : "打开");
            if (t->dir) {
                entry(F_FOLDER, k, "在新窗口打开");
                entry(F_FAV, k, "切换快速访问");
            } else {
                entry(F_EDIT, k, "编辑源文件");
                entry(F_OPENWITH, k, "用浏览器打开");
                if (t->ic == WEB)
                    entry(F_SITE, k, "添加为应用…");
                if (t->ic == PHOTO)
                    entry(F_WALL, k, "设为桌面壁纸");
                if (t->ic == ZIP)
                    entry(F_UNZIP, k, "解压到新文件夹    Ctrl ⇧ U");
            }
            if (*f->query)
                entry(F_SHOW, k, "打开所在目录");
            entry(F_RENAME, k, "重命名      Ctrl + F2");
            if (t->ic != DESKICON && under(t->path, DOCS) && !protected(t->path) && !under(t->path, BIN))
                entry(F_LINK, k, "发送快捷方式到桌面");
            separator();
        }
        entry(F_COPY, 0, "复制           Ctrl + C");
        entry(F_CUT, 0, "剪切           Ctrl + X");
        entry(F_ZIP, 0, "压缩为 ZIP…    Ctrl ⇧ E");
        entry(F_EXPORT, 0, "复制到发件箱");
        if (under(f->path, BIN))
            entry(F_RESTORE, 0, "还原到原位置");
        entry(F_DELETE, under(f->path, BIN), under(f->path, BIN) ? "永久删除…" : "移至回收站…");
        if (selected(f) == 1)
            entry(F_PROP, k, "属性");
    } else {
        entry(F_NEWDIR, 0, "新建文件夹");
        entry(F_TXT, 0, "新建文本或网页…");
        entry(F_PASTE, 0, "粘贴           Ctrl + V");
        entry(F_SELECT, 0, "全选           Ctrl + A");
        entry(F_REFRESH, 0, "刷新           F5");
        separator();
        if (id == DESK) {
            entry(DESKGRID, 0, "重新整理图标");
            entry(S_CHECK, 0, "更换壁纸与外观");
            entry(LAUNCH, STATUS, "系统设置");
        } else {
            entry(F_FOLDER, -1, "新建文件窗口");
            entry(F_FAV, -1, "切换当前目录快速访问");
            entry(F_PATH, 0, "输入路径    Ctrl + L");
            entry(F_SEARCH, 0, "搜索    Ctrl + F");
            entry(F_GLOBAL, 1, "全局搜索");
            entry(S_CHECK, 2, "显示与排序偏好");
        }
        entry(F_POS, 0, "收件箱 / 导入");
        entry(F_POS, 1, "发件箱 / 导出");
        if (EQ(f->path, BIN))
            entry(F_EMPTY, 0, "清空回收站…");
    }
}
static void choose(int id, int show, int global) {
    Folder *f = folders + id;
    f->show = show;
    f->global = global;
    edit_set(f->field, show == 1 ? f->path : f->query, 1);
    pick_editor(f->field);
}
static void request_name(int id, int k, int op) {
    Folder *f = folders + id;
    Item *i = item(f, k);
    opfolder = id;
    STR(op_path, f->path);
    if (i)
        STR(oldname, i->path);
    if (!under(op_path, DOCS) || under(op_path, BIN) ||
        ((op == F_RENAME) && (!i || i->cmd || protected(oldname)))) {
        toast("此项不可修改");
        return;
    }
    if (op == F_RENAME)
        parentof(op_path, oldname);
    ask(id, F_CHANGED, op,
        op == F_NEWDIR ? "新建文件夹"
        : op == F_TXT  ? "新建文件"
        : op == F_ZIP  ? "创建 ZIP"
                       : "重命名",
        op_path, "确定");
    askfield("名称", op == F_NEWDIR ? "新建文件夹"
                     : op == F_TXT  ? "Untitled.txt"
                     : op == F_ZIP  ? "Archive.zip"
                                    : base(oldname));
}
void files_act(int id, int a, int k) {
    if (a == F_GLOBAL && !k) {
        files_open(DOCS, 1);
        id = front();
        if (kind(id) != FILES)
            return;
        Folder *f = folders + id;
        STR(f->query, launcher_search());
        f->global = 1;
        refresh(id);
        return;
    }
    if (!filewin(id))
        return;
    Folder *f = folders + id;
    if (!f->list)
        return;
    ctx = id;
    Item *t = item(f, k);
    dirty = 1;
    if (multi(id) && a != F_PICK && a != F_GO && a != F_BACK && a != F_UP && a != F_SELECT && a != F_OPEN &&
        a != F_PATH && a != F_SEARCH && a != F_GLOBAL && a != F_VIEW && a != F_REFRESH)
        return;
    switch (a) {
        case F_PICK:
            if (!multi(id))
                return;
            if (k)
                confirm_many(id);
            else
                close_win(id);
            return;
        case F_NEW:
            popup(id, 200);
            entry(F_NEWDIR, 0, "文件夹");
            entry(F_TXT, 0, "文本 / HTML…");
            entry(F_FOLDER, -1, "文件窗口");
            break;
        case F_MORE: file_rbutton(id, F_BG, 0); break;
        case F_REFRESH:
            if (k) {
                *f->query = 0;
                f->global = 0;
            }
            f->show = 0;
            pick_editor(NULL);
            refresh(id);
            break;
        case F_VIEW:
            f->view = k;
            f->skip = f->offset = 0;
            cfg.view = k;
            save_settings();
            break;
        case F_POS:
            files_open(k ? OUTBOX : INBOX, 1);
            toast(k ? "关机后用随包的交换工具取出文件" : "从宿主导入请先关机并运行随包的交换工具");
            break;
        case F_FOLDER: files_open(t ? t->path : f->path, 1); break;
        case F_GO: nav(id, f->goto_path[k], 1); break;
        case F_BACK:
            if (f->pos + k >= 0 && f->pos + k < f->len) {
                f->pos += k;
                nav(id, f->history[f->pos], 0);
            }
            break;
        case F_SHOW:
        case F_UP: {
            char q[512];
            parentof(q, a == F_SHOW && t ? t->path : f->path);
            nav(id, q, 1);
            break;
        }
        case F_PATH: choose(id, 1, 0); break;
        case F_SEARCH: choose(id, 2, 0); break;
        case F_GLOBAL: choose(id, 2, 1); break;
        case F_OPEN: open_i(id, k); break;
        case F_OPENWITH:
        case F_EDIT:
            if (t)
                open_path(t->path, a == F_EDIT ? 1 : 2);
            break;
        case F_LINK:
            if (t && !t->cmd) {
                Alias a = {.tag = "ASTLINK1", .oid = t->oid};
                STR(a.path, t->path);
                char raw[512], to[512];
                if (FMT(raw, DESKTOP "/%s.alink", base(t->path)) >= 480 || strlen(base(raw)) > 255 ||
                    !free_name(to, raw) || !save_checked(to, &a, sizeof a))
                    toast("创建快捷方式失败");
                else {
                    files_refresh();
                    toast("已在桌面创建快捷方式");
                }
            }
            break;
        case F_DEFLINK: {
            struct stat st;
            if (stat(op_path, &st) || st.st_ino != confirm_alias || format(op_path) == DESKICON)
                toast("目标身份已改变");
            else
                open_path(op_path, 0);
            break;
        }
        case F_SITE:
            if (t) {
                char *u = g_filename_to_uri(t->path, NULL, NULL);
                if (u)
                    web_install(u, base(t->path));
                g_free(u);
            }
            break;
        case F_WALL:
            if (t) {
                cfg.wall = 6;
                STR(cfg.custom, t->path);
                save_settings();
                update_wall();
            }
            break;
        case F_CUT:
        case F_COPY:
        case F_EXPORT:
            copy_sel(f, a == F_CUT);
            if (a == F_EXPORT)
                paste_to(OUTBOX, 1);
            break;
        case F_PASTE: paste_to(f->path, 0); break;
        case F_DROP: paste_to(clipdir, k); break;
        case F_FAV: {
            const char *p = t ? t->path : f->path;
            int z = 0;
            for (int i = 0; i < 8; i++) {
                if (EQ(p, fav[i])) {
                    z = i;
                    break;
                }
                if (!*fav[i])
                    z = i;
            }
            if (EQ(fav[z], p))
                fav[z][0] = 0;
            else
                STR(fav[z], p);
            toast(save_checked(CFG "/Favorites", fav, sizeof fav) ? "快速访问已更新" : "保存失败");
            break;
        }
        case F_SELECT:
            if (f->scanq) {
                toast("请先等目录读取完成");
                break;
            }
            select_all(f, 1);
            break;
        case F_PROP:
            if (t)
                file_info(t->path);
            break;
        case F_RESTORE: trash(f, 0, 1); break;
        case F_EMPTY:
            if (f->scanq) {
                toast("请先等目录读取完成");
                return;
            }
            select_all(f, 1);
            k = 1; /* fallthrough */
        case F_DELETE:
            if (!selected(f))
                break;
            ask(id, F_CONFIRM, k, k ? "永久删除选中项目？" : "移至回收站？",
                k ? "永久删除后无法还原。" : "可在个人文档的回收站中还原。", k ? "永久删除" : "移至回收站");
            break;
        case F_CONFIRM: trash(f, k, 0); break;
        case F_RENAME:
        case F_NEWDIR:
        case F_TXT:
        case F_ZIP: request_name(id, a == F_RENAME ? single(f) : -1, a); break;
        case F_UNZIP:
            if (t)
                zip_start(t->path, NULL, 1);
            break;
        case F_CHANGED: {
            char path[512], s[512];
            if (!legal(ARG(0)) || !join(path, op_path, ARG(0))) {
                toast("名称不可跨平台交换，或路径过长");
                return;
            }
            if (k == F_ZIP && strcasecmp(ext(path), "zip")) {
                if (strlen(path) > 474) {
                    toast("文件名过长");
                    return;
                }
                g_strlcat(path, ".zip", sizeof path);
            }
            if (!legal(base(path))) {
                toast("名称无效或超过 255 字节");
                return;
            }
            if (!access(path, F_OK)) {
                toast("该名称已经存在");
                return;
            }
            if (k == F_ZIP) {
                zip_start(path, paths(&folders[opfolder]), 0);
                break;
            }
            int ok = k == F_NEWDIR   ? mkdir(path, 0755) == 0
                     : k == F_RENAME ? rename(oldname, path) == 0
                                     : store(path, "", 0);
            if (!ok || !commit()) {
                toast(hw.fs_health                   ? "个人卷只读 · 请先恢复"
                      : hw.fs_entries >= hw.fs_limit ? "条目数已用完 · 清理回收站后重试"
                      : hw.fs_alloc >= hw.fs_max     ? "个人卷空间已满"
                                                     : "操作失败 · 检查路径、可用空间和同名项");
                break;
            }
            if (k == F_RENAME) {
                for (int i = 0; i < NWINDOW; i++)
                    if (kind(i) == FILES && under(folders[i].path, oldname)) {
                        FMT(s, "%s%s", path, folders[i].path + strlen(oldname));
                        STR(folders[i].path, s);
                    }
            }
            files_refresh();
            if (k == F_TXT)
                note_open(path);
            break;
        }
        default: break;
    }
}
void files_key(int id, guint sym) {
    Folder *f = folders + id;
    if (!f->list)
        return;
    if (editing == f->field) {
        if (sym == GDK_KEY_Return) {
            if (f->show == 1)
                nav(id, f->field->value, 1);
            else {
                STR(f->query, f->field->value);
                f->show = f->skip = 0;
                pick_editor(NULL);
                refresh(id);
            }
        } else
            edit_key(f->field, sym, ctrl, 0);
        return;
    }
    if (alt && sym == GDK_KEY_Return) {
        Item *it = item(f, single(f));
        if (it && !it->cmd)
            file_info(it->path);
        return;
    }
    if (ctrl) {
        guint key = gdk_keyval_to_lower(sym);
        if (multi(id) && key != 'a' && key != 'l' && key != 'f')
            return;
        switch (key) {
            case 'a': files_act(id, F_SELECT, 0); break;
            case 'c': copy_sel(f, 0); break;
            case 'x': copy_sel(f, 1); break;
            case 'v': paste_to(f->path, 0); break;
            case 'n':
                if (shift)
                    files_act(id, F_NEWDIR, 0);
                else
                    files_new(id);
                break;
            case 'e':
                if (shift && selected(f))
                    files_act(id, F_ZIP, 0);
                break;
            case 'u':
                if (shift && single(f) >= 0 && item(f, single(f))->ic == ZIP)
                    files_act(id, F_UNZIP, single(f));
                break;
            case 'l':
                if (id != DESK)
                    choose(id, 1, 0);
                break;
            case 'f':
                if (id == DESK)
                    files_open(DOCS, 1);
                if (id != DESK || kind(front()) == FILES)
                    choose(id == DESK ? front() : id, 2, id == DESK || shift);
                break;
        }
        return;
    }
    if (sym == GDK_KEY_Return) {
        int i = single(f);
        if (multi(id) && !(i >= 0 && selected(f) == 1 && item(f, i)->dir))
            confirm_many(id);
        else
            open_i(id, i);
        return;
    }
    if (sym == GDK_KEY_Delete)
        files_act(id, F_DELETE, shift || under(f->path, BIN));
    if (id != DESK) {
        if (sym == GDK_KEY_BackSpace)
            files_act(id, F_UP, 0);
        if (alt && (sym == GDK_KEY_Left || sym == GDK_KEY_Right))
            files_act(id, F_BACK, sym == GDK_KEY_Left ? -1 : 1);
    }
    if (!alt && total(f) &&
        (sym == GDK_KEY_Up || sym == GDK_KEY_Down || sym == GDK_KEY_Left || sym == GDK_KEY_Right)) {
        int i = single(f);
        if (multi(id) && item(f, f->anchor) && item(f, f->anchor)->selected)
            i = f->anchor;
        int step = sym == GDK_KEY_Up || sym == GDK_KEY_Down ? MAX(1, f->cols) : 1;
        if (sym == GDK_KEY_Up || sym == GDK_KEY_Left)
            step = -step;
        i = CLAMP(i + step, 0, total(f) - 1);
        if (!shift)
            select_all(f, 0);
        item(f, i)->selected = 1;
        f->anchor = i;
        if (!item(f, i)->box.w)
            f->skip = MAX(0, i / MAX(1, f->cols) - 1);
    }
}
static int initial, firstcell, boxsel, untoggle;
static uint8_t was[4400];
static Box band;
static uint64_t scroll_t;
static int cross(Box a, Box b) {
    return b.w > 0 && b.h > 0 && a.x + a.w > b.x && a.y + a.h > b.y && b.x + b.w > a.x && b.y + b.h > a.y;
}
static void select_band(Folder *f) {
    Box r = f->area;
    int xx = CLAMP(mx, r.x, r.x + r.w), yy = CLAMP(my, r.y, r.y + r.h), step = f->view == 1 ? 96 : 36;
    int oy = ay - (f->skip - initial) * step;
    band = (Box){MIN(xx, ax), MAX(r.y, MIN(yy, oy)), abs(xx - ax),
                 MIN(r.y + r.h, MAX(yy, oy)) - MAX(r.y, MIN(yy, oy))};
    for (int i = 0; i < total(f); i++) {
        Item *t = item(f, i);
        int on = cross(band, t->box);
        if (f != folders + DESK) {
            int sy = r.y + 2 + (i / MAX(f->cols, 1) - f->skip) * step, xx0 = r.x;
            int iw = r.w;
            if (!f->view) {
                iw = cfg.cw[0] + cfg.cw[1] + cfg.cw[2] + cfg.cw[3];
                xx0 -= f->offset;
            }
            if (f->view == 1) {
                iw = r.w / MAX(1, f->cols) - 7;
                xx0 += i % f->cols * (iw + 7);
            }
            on = cross((Box){MIN(xx, ax), MIN(yy, oy), abs(xx - ax), abs(yy - oy)},
                       (Box){xx0, sy, iw, step - 5});
        }
        t->selected = ctrl ? (was[i] ^ on) : shift ? (was[i] || on) : on;
    }
    boxsel = 1;
    dirty = 1;
}
static void drop_selection(int id, int i) {
    Folder *f = folders + id;
    int dst = -1;
    for (int j = NWINDOW - 1; j >= 0; j--) {
        int k = order[j];
        Win *w = windows + k;
        if (w->visible && hit(w->x, w->y, w->w, w->h)) {
            dst = k;
            break;
        }
    }
    if (dst < 0 && hit(0, HOME_Y, MW(), AVH))
        dst = DESK;
    if (!filewin(dst)) {
        toast("请拖到文件夹或桌面");
        return;
    }
    Folder *g = folders + dst;
    const char *dest = g->path;
    for (int k = 0; k < total(g); k++) {
        Item *t = item(g, k);
        Box b = t->box;
        if (t->dir && hit(b.x, b.y, b.w, b.h)) {
            dest = t->path;
            break;
        }
    }
    if (id == DESK && dst == id && EQ(dest, DESKTOP)) {
        int cw = 84 + cfg.grid * 12, ch = 82 + cfg.grid * 11, rows = f->cols, cols = MAX(1, (MW() - 18) / cw);
        int shiftx = CLAMP((mx - 12) / cw, 0, cols - 1) - firstcell / rows,
            shifty = CLAMP((my - HOME_Y - 16) / ch, 0, rows - 1) - firstcell % rows;
        int use[256] = {};
        for (int j = 0; j < total(f); j++) {
            Item *t = item(f, j);
            if (!t->selected && t->cell >= 0)
                use[t->cell] = 1;
        }
        for (int j = 0; j < total(f); j++) {
            Item *t = item(f, j);
            if (!t->selected || t->cell < 0)
                continue;
            int q = CLAMP(t->cell / rows + shiftx, 0, cols - 1) * rows +
                    CLAMP(t->cell % rows + shifty, 0, rows - 1);
            int z = q;
            for (int h = 1; use[z] && h < rows * cols; h++) {
                if (z >= h && !use[z - h]) {
                    z -= h;
                    break;
                }
                if (z + h < rows * cols && !use[z + h]) {
                    z += h;
                    break;
                }
            }
            pos_set(t->oid, z);
            use[z] = 1;
        }
        if (!save_checked(CFG "/Positions", positions, sizeof positions))
            toast("图标布局未保存");
        return;
    }
    if (EQ(dest, f->path))
        return;
    if (EQ(dest, BIN) && !under(f->path, BIN) && !ctrl) {
        files_act(id, F_DELETE, 0);
        return;
    }
    copy_sel(f, !under(f->path, MEDIA) && !ctrl);
    ctx = id;
    paste_to(dest, 0);
}
void files_pointer(int id, int phase, int a, int k) {
    Folder *f = folders + id;
    if (phase == 4) {
        if (dragging && id == down.id && down.a == F_SEP)
            cfg.cw[cfg.co[down.k]] = initial;
        if (dragging && id == down.id && down.a == F_BG) {
            for (int i = 0; i < total(f); i++)
                item(f, i)->selected = was[i];
        }
        if (!boxsel && !dragging && f->scanq) {
            scan_stop(f);
            f->err = 1;
            toast("已停止读取 · 按 F5 重试");
        }
        boxsel = 0;
        dirty = 1;
        return;
    }
    if (!f->list)
        return;
    int z = down.a, n = down.k;
    Item *t = item(f, n);
    if (phase == 3) {
        if (id != DESK)
            f->skip = MAX(0, f->skip + a);
        dirty = 1;
        return;
    }
    if (phase == 0) {
        untoggle = 0;
        pick_editor(NULL);
        f->show = 0;
        initial = f->skip;
        for (int i = 0; i < total(f); i++)
            was[i] = item(f, i)->selected;
        if (z == F_ITEM && t) {
            press_id = t->oid;
            firstcell = t->cell;
            if (shift && f->anchor >= 0) {
                for (int j = 0; j < total(f); j++)
                    item(f, j)->selected = (j >= MIN(n, f->anchor) && j <= MAX(n, f->anchor));
            } else {
                int toggle = ctrl || (multi(id) && !t->dir);
                if (!toggle && !t->selected)
                    select_all(f, 0);
                untoggle = toggle && t->selected;
                t->selected = 1;
                f->anchor = n;
            }
        }
        if (z == F_BG && !ctrl && !shift)
            select_all(f, 0);
        if (z == F_SEP)
            initial = cfg.cw[cfg.co[n]];
        dirty = 1;
        return;
    }
    if (z == F_BG && dragging)
        select_band(f);
    if (z == F_SEP) {
        cfg.cw[cfg.co[n]] = CLAMP(initial + mx - ax, 65, 1200);
        if (phase == 2)
            save_settings();
    }
    if (z == F_SCROLL) {
        int sum = 0;
        for (int h = 0; h < 4; h++)
            sum += cfg.cw[h];
        f->offset =
            CLAMP((mx - f->area.x) * sum / MAX(1, f->area.w) - f->area.w / 2, 0, MAX(0, sum - f->area.w));
    }
    if (z == F_VSCROLL)
        f->skip = MAX(0, (my - f->area.y) * total(f) / MAX(1, f->cols) / MAX(1, f->area.h));
    if (phase == 2) {
        boxsel = 0;
        if (z == F_ITEM && t && t->oid == press_id) {
            if (dragging) {
                if (!multi(id))
                    drop_selection(id, n);
            } else if (untoggle && a == z && n == k)
                t->selected = 0;
            else if (!ctrl && !shift && a == z && n == k) {
                if (multi(id) && !t->dir) {
                    dirty = 1;
                    return;
                }
                select_all(f, 0);
                t->selected = 1;
                int activate =
                    !cfg.dbl || (clickitem == t->oid && clickwin == id && hw.uptime - clicktime < 470);
                clickitem = t->oid;
                clicktime = hw.uptime;
                clickwin = id;
                if (activate) {
                    clickitem = 0;
                    open_i(id, n);
                }
            }
        }
        if (z == F_HDR) {
            if (dragging && a == F_HDR) {
                int j = cfg.co[n];
                cfg.co[n] = cfg.co[k];
                cfg.co[k] = j;
            } else if (!dragging) {
                int j = cfg.co[n];
                f->rev = j == f->sort ? !f->rev : 0;
                cfg.reverse = f->rev;
                cfg.sort = f->sort = j;
                refresh(id);
            }
            save_settings();
        }
    }
    dirty = 1;
}
void clear_grid(void) {
    memset(positions, 0, sizeof positions);
    save_checked(CFG "/Positions", positions, sizeof positions);
}
void files_tick(void) {
    if (!loaded)
        return;
    if (dragging && down.a == F_BG && kind(down.id) == FILES && hw.uptime > scroll_t) {
        Folder *f = folders + down.id;
        int a = my < f->area.y + 32 ? -1 : my > f->area.y + f->area.h - 32 ? 1 : 0;
        if (a) {
            int h = f->view == 1 ? 96 : 36;
            f->skip = CLAMP(f->skip + a, 0, MAX(0, (total(f) + f->cols - 1) / f->cols - f->area.h / h));
            select_band(f);
        }
        scroll_t = hw.uptime + 130;
    }
    if (dragging || buttons || menu || dlg.action)
        return;
    for (int i = 0; i <= NWINDOW; i++)
        if (filewin(i) && folders[i].scanq) {
            more(folders + i, i);
            return;
        }
    if (thumbq[0]) {
        int i = nextthumb++ % COUNT(thumbs);
        struct stat st;
        if (thumbs[i].s)
            cairo_surface_destroy(thumbs[i].s);
        thumbs[i].s = load_image(thumbq, 90);
        STR(thumbs[i].p, thumbq);
        thumbs[i].stamp = stat(thumbq, &st) ? -1 : st.st_mtime;
        thumbq[0] = 0;
        dirty = 1;
        return;
    }
    for (int i = 0; i < NWINDOW; i++)
        if (windows[i].visible && kind(i) == FILES && folders[i].view == 0) {
            Folder *f = folders + i;
            for (int j = f->skip; j < MIN(total(f), f->skip + 24); j++) {
                Item *t = item(f, j);
                if (t->size == -2) {
                    t->size = logical(t->path, 0, NULL);
                    dirty = 1;
                    return;
                }
            }
        }
}
int files_jobs(void) {
    return zip_busy();
}
void job_ui(void) {
    if (boxsel && dragging) {
        rect(band.x, band.y, band.w, band.h, 0, ACCENT, .16);
        border(band.x, band.y, band.w, band.h, 0, ACCENT, .9);
    }
    if (dragging && down.a == F_ITEM && filewin(down.id)) {
        char b[192];
        int dst = DESK;
        for (int j = NWINDOW - 1; j >= 0; j--) {
            int k = order[j];
            Win *w = windows + k;
            if (w->visible && hit(w->x, w->y, w->w, w->h)) {
                dst = k;
                break;
            }
        }
        if (!filewin(dst) || !hit(0, HOME_Y, MW(), AVH))
            STR(b, "此处不能放置");
        else {
            Folder *g = folders + dst;
            const char *dest = g->path;
            for (int i = 0; i < total(g); i++) {
                Item *t = item(g, i);
                Box c = t->box;
                if (t->dir && hit(c.x, c.y, c.w, c.h)) {
                    dest = t->path;
                    break;
                }
            }
            const char *op = dst == DESK && down.id == DESK && EQ(dest, DESKTOP) ? "排列"
                             : (ctrl || under(folders[down.id].path, MEDIA))     ? "复制"
                                                                                 : "移动";
            FMT(b, "%s %d 项  →  %s", op, selected(folders + down.id), place(dest));
        }
        int x = MIN(mx + 15, MW() - 245), y = MIN(my + 14, MH() - 44);
        rect(x, y, 228, 34, 6, ACCENT, 1);
        label(b, x + 6, y + 17, 215, 14, 1, CONTRAST, 0);
    }
    job_paint();
}
