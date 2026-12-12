#include "aster.h"
/* The files UI and the editor operate on real descriptors. No hard-coded
 * document inventory: after a reboot only committed PrismFS records appear. */
static Editor name = {.value = "Untitled", .cursor = 8, .select = 1}, body;
static int changed, firstline, confirmation;
static char opened[512], file_path[512], photo_path[512];
static cairo_surface_t *photo;
typedef struct {
    char name[240];
    long bytes;
    int kind;
} Item;
static Item items[96];
static int total, folder, skip;
static int compare_items(const void *a, const void *b) {
    return strcasecmp(((Item *)a)->name, ((Item *)b)->name);
}
void files_refresh(void) {
    total = 0;
    confirmation = -1;
    DIR *d = opendir(folder ? MEDIA : DOCS);
    if (!d)
        return;
    struct dirent *e;
    while ((e = readdir(d)) && total < COUNT(items)) {
        if (e->d_name[0] == '.' || e->d_type == DT_DIR || strlen(e->d_name) >= sizeof items[0].name)
            continue;
        if (folder && strcmp(e->d_name, "Orbit.mp4") && strcmp(e->d_name, "Tide.png"))
            continue;
        Item *i = items + total++;
        g_strlcpy(i->name, e->d_name, sizeof i->name);
        struct stat st = {};
        fstatat(dirfd(d), i->name, &st, 0);
        i->bytes = st.st_size;
        char *ext = strrchr(i->name, '.');
        i->kind = !ext                                                                                ? TEXT
                  : !strcasecmp(ext, ".mp4") || !strcasecmp(ext, ".webm") || !strcasecmp(ext, ".mp3") ? MOVIE
                  : !strcasecmp(ext, ".png")                                                          ? PHOTO
                  : !strcasecmp(ext, ".url") || !strcasecmp(ext, ".html")                             ? WORLD
                                                                                                      : TEXT;
    }
    closedir(d);
    qsort(items, total, sizeof(Item), compare_items);
    skip = CLAMP(skip, 0, MAX(0, total - 1));
    dirty = 1;
}
static void select_folder(int n) {
    folder = n;
    skip = 0;
    files_refresh();
}
void note_open(const char *file) {
    if (changed && !note_save())
        return;
    char data[sizeof body.value] = {0}, base[256] = "Untitled";
    opened[0] = 0;
    if (file) {
        FILE *f = fopen(file, "rb");
        if (!f) {
            toast("无法读取文件");
            return;
        }
        int n = fread(data, 1, sizeof data - 1, f);
        int over = fgetc(f) != EOF;
        fclose(f);
        if (over || !g_utf8_validate(data, n, NULL)) {
            toast("编辑器支持 32 KiB 以内的 UTF-8 文本");
            return;
        }
        g_strlcpy(opened, file, sizeof opened);
        g_strlcpy(base, strrchr(file, '/') + 1, sizeof base);
        char *ext = strrchr(base, '.');
        if (ext && !strcasecmp(ext, ".txt"))
            *ext = 0;
    } else {
        for (int k = 2; k < 512; k++) {
            char q[512];
            snprintf(q, sizeof q, DOCS "/%s.txt", base);
            if (access(q, F_OK) != 0)
                break;
            snprintf(base, sizeof base, "Untitled %d", k);
        }
    }
    edit_set(&name, base, !file);
    edit_set(&body, data, 0);
    changed = 0;
    firstline = 0;
    show(NOTES);
    focus = file ? 3 : 2;
    dirty = 1;
}
int note_save(void) {
    char file[512];
    if (!name.value[0] || name.value[0] == '.' || strchr(name.value, '/') || strlen(name.value) > 160) {
        toast("请输入有效的文件名");
        return 0;
    }
    snprintf(file, sizeof file, DOCS "/%.160s.txt", name.value);
    if (strcmp(file, opened) && !access(file, F_OK)) {
        toast("文件名已存在，请修改名称");
        focus = 2;
        return 0;
    }
    if (!store(file, body.value, strlen(body.value))) {
        toast("文档未保存，请检查磁盘空间");
        return 0;
    }
    g_strlcpy(opened, file, sizeof opened);
    changed = 0;
    files_refresh();
    toast("已保存到个人文档");
    return 1;
}
/* Temporary writes are never visible to the file browser. Prism checks
 * capacity before the rename; fsync publishes the alternate bank header. */
int store(const char *dest, const void *bytes, size_t size) {
    const char *tmp = "/tmp/.aster-save";
    int fd = open(tmp, O_CREAT | O_WRONLY | O_TRUNC, 0600);
    if (fd < 0)
        return 0;
    size_t left = size;
    const char *buf = bytes;
    while (left) {
        ssize_t n = write(fd, buf, left);
        if (n <= 0)
            break;
        left -= n;
        buf += n;
    }
    int ok = !left && rename(tmp, dest) == 0 && fsync(fd) == 0;
    close(fd);
    if (!ok)
        unlink(tmp);
    return ok;
}
static void open_item(int index) {
    if (index < 0 || index >= total)
        return;
    Item *i = &items[index];
    snprintf(file_path, sizeof file_path, "%s/%s", folder ? MEDIA : DOCS, i->name);
    if (folder && i->kind == MOVIE) {
        launch(MOVIE);
        return;
    }
    if (i->kind == MOVIE || i->kind == WORLD) {
        if (g_str_has_suffix(i->name, ".url")) {
            FILE *f = fopen(file_path, "r");
            if (f) {
                char b[4096];
                if (fgets(b, sizeof b, f) &&
                    (g_str_has_prefix(b, "http://") || g_str_has_prefix(b, "https://")))
                    web_open(b, 0);
                fclose(f);
            }
            return;
        }
        char *uri = g_filename_to_uri(file_path, NULL, NULL);
        if (uri) {
            web_open(uri, 0);
            g_free(uri);
        }
        return;
    }
    if (i->kind == PHOTO) {
        if (photo && photo != wallpaper)
            cairo_surface_destroy(photo);
        photo = NULL;
        if (folder)
            photo = wallpaper;
        else
            photo = cairo_image_surface_create_from_png(file_path);
        if (cairo_surface_status(photo)) {
            cairo_surface_destroy(photo);
            photo = NULL;
            toast("图片解码失败");
            return;
        }
        g_strlcpy(photo_path, i->name, sizeof photo_path);
        show(PHOTO);
        return;
    }
    if (i->kind == TEXT) {
        if (g_str_has_suffix(i->name, ".txt"))
            note_open(file_path);
        else {
            char *uri = g_filename_to_uri(file_path, NULL, NULL);
            if (uri) {
                web_open(uri, 0);
                g_free(uri);
            }
        }
    }
}
static void sidebar_item(int x, int y, int id, const char *s, int on) {
    if (on || hit(x, y, 152, 38))
        rect(x, y, 152, 38, 10, on ? 0xe1e0fb : 0xe7e9f4, 1);
    icon(id, x + 10, y + 8, 22);
    label(s, x + 42, y + 19, 99, 14, on, on ? ACCENT : INK, -1);
}
void paint_files(Win *w) {
    int x = w->x, y = w->y, W = w->w, H = w->h;
    rect(x, y, 176, H, 0, 0xf1f2fa, 1);
    rect(x + 176, y, 1, H, 0, LINE, 1);
    label("位置", x + 24, y + 74, 96, 12, 1, DIM, -1);
    sidebar_item(x + 12, y + 95, FILES, "个人文档", !folder);
    sidebar_item(x + 12, y + 138, PHOTO, "媒体库", folder);
    int by = y + H - 61;
    label("文档磁盘", x + 22, by, 132, 13, 1, INK, -1);
    rect(x + 22, by + 16, 131, 5, 3, 0xdddfee, 1);
    rect(x + 22, by + 16, MAX(2, hw.fs_used * 131 / MAX(1, hw.fs_max)), 5, 3, ACCENT, 1);
    char buf[96];
    snprintf(buf, sizeof buf, "%u KiB / %u MiB", (hw.fs_used + 1023) / 1024, (hw.fs_max + 524288) / 1048576);
    label(buf, x + 22, by + 36, 136, 11, 0, DIM, -1);
    int a = x + 202, b = W - 228;
    label(folder ? "媒体库" : "个人文档", a, y + 32, b - 142, 20, 1, INK, -1);
    btn("＋  新建文档", x + W - 137, y + 17, 113, 32, 1);
    label("文件名", a, y + 78, 130, 12, 0, DIM, -1);
    label("大小", a + b - 158, y + 78, 78, 12, 0, DIM, 1);
    rect(a, y + 95, b, 1, 0, LINE, 1);
    if (!total) {
        int cx = a + b / 2, cy = y + H / 2;
        icon(FILES, cx - 30, cy - 61, 60);
        label("还没有文档", a, cy + 27, b, 17, 1, INK, 0);
        label("新建一份笔记，或在浏览器中下载文件。", a, cy + 59, b, 13, 0, DIM, 0);
    }
    int slots = (H - 137) / 57;
    for (int i = 0; i < slots && i + skip < total; i++) {
        Item *item = items + i + skip;
        int top = y + 99 + 57 * i;
        int on = hit(a - 9, top, b + 18, 56);
        if (on)
            rect(a - 9, top, b + 18, 56, 9, SOFT, 1);
        icon(item->kind, a + 3, top + 11, 34);
        label(item->name, a + 50, top + 28, b - 230, 14, 1, INK, -1);
        if (item->bytes < 1024)
            snprintf(buf, sizeof buf, "%ld B", item->bytes);
        else
            snprintf(buf, sizeof buf, "%ld KiB", (item->bytes + 1023) / 1024);
        label(buf, a + b - 179, top + 28, 99, 12, 0, DIM, 1);
        if (!folder) {
            if (confirmation == i + skip)
                btn("删除", a + b - 54, top + 13, 56, 30, 2);
            else
                glyph(22, a + b - 19, top + 28, on ? 0xd9516c : 0xbabfd1);
        } else
            glyph(item->kind == MOVIE ? 5 : 7, a + b - 18, top + 28, DIM);
        rect(a, top + 56, b, 1, 0, LINE, .7);
    }
    snprintf(buf, sizeof buf, "%d 个项目  ·  %s", total, folder ? "系统媒体 / 只读" : "保存在本机");
    label(buf, a, y + H - 20, b, 12, 0, DIM, -1);
    if (total > slots) {
        rect(x + W - 11, y + 98, 4, slots * 57, 2, SOFT, 1);
        rect(x + W - 11, y + 98 + skip * slots * 57 / total, 4, slots * slots * 57 / total, 2, 0xabaeca, 1);
    }
}
static int lines[32769];
static int numlines, cp;
static void wrap(int width) {
    int pos = 0, used = 0;
    numlines = 0;
    lines[numlines++] = 0;
    cp = 0;
    while (body.value[pos] && numlines < 32766) {
        const char *s = body.value + pos;
        int next = pos + (g_utf8_next_char(s) - s);
        gunichar ch = g_utf8_get_char(s);
        int n = ch < 128 ? 10 : 16;
        if (ch == '\n' || used + n > width) {
            if (ch == '\n')
                pos = next;
            lines[numlines++] = pos;
            used = 0;
        } else {
            pos = next;
            used += n;
        }
        if (pos <= body.cursor)
            cp = numlines - 1;
    }
    lines[numlines] = pos;
}
static int bodywidth(char *start, int n) {
    char c = start[n];
    start[n] = 0;
    int width = measure(start, 16, 0);
    start[n] = c;
    return width;
}
void paint_notes(Win *w) {
    int x = w->x, y = w->y, W = w->w, H = w->h;
    int a = x + 34;
    label("便笺", x + 92, y + 23, 70, 14, 1, DIM, -1);
    btn("保存", x + W - 101, y + 12, 79, 32, 1);
    if (focus == 2)
        rect(a - 9, y + 58, W - 50, 46, 10, SOFT, 1);
    if (focus == 2)
        edit_draw(&name, a, y + 81, W - 79, 22);
    else
        label(name.value, a, y + 81, W - 79, 22, 1, INK, -1);
    rect(a, y + 112, W - 68, 1, 0, LINE, 1);
    int visible = (H - 170) / 25;
    wrap(W - 75);
    if (cp < firstline)
        firstline = cp;
    if (cp >= firstline + visible)
        firstline = cp - visible + 1;
    cairo_save(cr);
    path(a - 1, y + 115, W - 62, H - 148, 0);
    cairo_clip(cr);
    for (int j = firstline; j < numlines && j < firstline + visible; j++) {
        int n = lines[j + 1] - lines[j], mid = y + 138 + 25 * (j - firstline);
        char *start = body.value + lines[j];
        if (n && start[n - 1] == '\n')
            n--;
        char c = start[n];
        start[n] = 0;
        int tw = measure(start, 16, 0);
        if (body.select && focus == 3)
            rect(a - 1, mid - 11, tw + 3, 22, 2, 0xdcd9ff, 1);
        label(start, a, mid, W - 70, 16, 0, INK, -1);
        start[n] = c;
        if (focus == 3 && !body.select && j == cp)
            rect(a + bodywidth(start, CLAMP(body.cursor - lines[j], 0, n)), mid - 10, 2, 20, 0, ACCENT, 1);
    }
    cairo_restore(cr);
    if (!body.value[0])
        label("写下想法…", a + 4, y + 138, W - 64, 16, 0, 0xb0b4c8, -1);
    char buf[100];
    snprintf(buf, sizeof buf, "%ld 字符   ·   %s", g_utf8_strlen(body.value, -1),
             changed ? "尚未保存" : "UTF-8");
    label(buf, a, y + H - 20, W - 190, 12, 0, DIM, -1);
    label("Ctrl S  保存", x + W - 146, y + H - 20, 110, 12, 0, DIM, 1);
}
void paint_photo(Win *w) {
    int x = w->x, y = w->y, W = w->w, H = w->h;
    cairo_surface_t *im = photo ? photo : wallpaper;
    label(photo_path[0] ? photo_path : "远潮  ·  Tide.png", x + 100, y + 23, W - 200, 14, 1, INK, 0);
    rect(x, y + 46, W, H - 46, 0, 0x131829, 1);
    int iw = cairo_image_surface_get_width(im), ih = cairo_image_surface_get_height(im);
    double f = MIN((W - 2.) / iw, (H - 47.) / ih);
    int a = iw * f, b = ih * f;
    picture(im, x + (W - a) / 2, y + 46 + (H - 46 - b) / 2, a, b, 1);
}
static void row(int x, int y, int width, const char *left, const char *right) {
    label(left, x, y, 120, 14, 0, DIM, -1);
    label(right, x + 105, y, width - 105, 14, 1, INK, 1);
}
void paint_status(Win *w) {
    int x = w->x, y = w->y, W = w->w;
    char buf[160];
    label("系统与声音", x + 102, y + 25, W - 204, 15, 1, INK, 0);
    int a = x + 26, b = W - 52;
    rect(a, y + 59, b, 81, 16, 0x28294e, 1);
    logo(a + 43, y + 99, 43, 0xc2bcff);
    label("Aster", a + 81, y + 87, b - 106, 22, 1, WHITE, -1);
    snprintf(buf, sizeof buf, "x86-64  ·  WebKitGTK %d.%d.%d", webkit_get_major_version(),
             webkit_get_minor_version(), webkit_get_micro_version());
    label(buf, a + 81, y + 115, b - 100, 13, 0, 0xc6c9eb, -1);
    uint8_t *ip = (void *)&hw.ip;
    snprintf(buf, sizeof buf, "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
    row(a, y + 171, b, "以太网", hw.ip ? buf : "未连接");
    snprintf(buf, sizeof buf, "↓ %u   ↑ %u", hw.rx, hw.tx);
    row(a, y + 205, b, "收发包", buf);
    snprintf(buf, sizeof buf, "%d / %d MiB", hw.ram_total - hw.ram_free, hw.ram_total);
    row(a, y + 239, b, "内存已用", buf);
    rect(a, y + 259, b, 5, 3, LINE, 1);
    rect(a, y + 259, b * (hw.ram_total - hw.ram_free) / MAX(hw.ram_total, 1), 5, 3, ACCENT, 1);
    snprintf(buf, sizeof buf, "AC’97  ·  %d%%", hw.volume);
    row(a, y + 296, b, "声音输出", hw.pcm ? buf : "未识别声卡");
    glyph(hw.volume ? 12 : 13, a + 10, y + 334, ACCENT);
    int q = a + 39, h = (b - 50) * hw.volume / 100;
    rect(q, y + 331, b - 50, 6, 3, LINE, 1);
    rect(q, y + 331, h, 6, 3, ACCENT, 1);
    dot(q + h, y + 334, 9, ACCENT, 1);
    dot(q + h, y + 334, 3, WHITE, 1);
    btn("重启", a, y + 370, (b - 12) / 2, 38, 0);
    btn("关机", a + (b + 12) / 2, y + 370, (b - 12) / 2, 38, 0);
}
void app_mouse(int id, int x, int y, Event *e) {
    Win *w = windows + id;
    int W = w->w, H = w->h;
    if (id == STATUS && e->type == 3 && !(buttons & 1) && y > 312 && y < 355) {
        char data[8];
        int len = snprintf(data, sizeof data, "%d", hw.volume);
        store(DOCS "/.volume", data, len);
    }
    if (id == STATUS && y > 312 && y < 355 && (buttons & 1)) {
        int v = x < 55 ? (hw.volume ? 0 : 70) : CLAMP((x - 65) * 100 / (W - 102), 0, 100);
        syscall(AS_VOLUME, v);
        hw.volume = v;
        dirty = 1;
        return;
    }
    if (id == FILES && e->delta) {
        int limit = MAX(0, total - (H - 137) / 57);
        skip = CLAMP(skip + e->delta, 0, limit);
        dirty = 1;
        return;
    }
    if (!(e->type == 3 && (buttons & 1)))
        return;
    if (id == FILES) {
        if (x < 176) {
            if (y >= 95 && y <= 133)
                select_folder(0);
            else if (y >= 138 && y <= 176)
                select_folder(1);
            return;
        }
        if (inside(x, y, W - 137, 17, 113, 32)) {
            note_open(NULL);
            return;
        }
        if (y >= 99 && y < 99 + 57 * ((H - 137) / 57)) {
            int idx = skip + (y - 99) / 57;
            if (idx >= total)
                return;
            if (!folder && x > W - 84) {
                if (confirmation == idx) {
                    char path[512];
                    snprintf(path, sizeof path, DOCS "/%s", items[idx].name);
                    int rc = unlink(path);
                    sync();
                    files_refresh();
                    toast(rc < 0 ? "不能删除此文件" : "文件已删除");
                } else
                    confirmation = idx, dirty = 1;
            } else
                open_item(idx);
        }
    } else if (id == NOTES) {
        if (inside(x, y, W - 101, 12, 79, 32)) {
            note_save();
            return;
        }
        if (y >= 55 && y < 110) {
            focus = 2;
            name.select = 1;
            name.cursor = strlen(name.value);
        } else if (y >= 112) {
            focus = 3;
            body.select = 0;
            wrap(W - 75);
            int line = CLAMP(firstline + (y - 126) / 25, 0, numlines - 1);
            int off = lines[line];
            while (off < lines[line + 1] && body.value[off] && body.value[off] != '\n' &&
                   bodywidth(body.value + lines[line], off - lines[line]) < x - 39)
                off = g_utf8_next_char(body.value + off) - body.value;
            body.cursor = off;
        }
        dirty = 1;
    } else if (id == STATUS && y >= 370 && y <= 410) {
        menu = x < W / 2 ? 4 : 3;
        dirty = 1;
    }
}
void app_key(int id, guint sym, int ctrl) {
    if (id == NOTES) {
        if (ctrl && (sym == 's' || sym == 'S')) {
            note_save();
            return;
        }
        if (sym == GDK_KEY_Tab || (focus == 2 && sym == GDK_KEY_Return)) {
            focus = focus == 2 ? 3 : 2;
            dirty = 1;
            return;
        }
        if (focus != 2)
            focus = 3;
        Editor *ed = focus == 2 ? &name : &body;
        if (ed == &body && (sym == GDK_KEY_Up || sym == GDK_KEY_Down)) {
            wrap(windows[NOTES].w - 75);
            int k = CLAMP(cp + (sym == GDK_KEY_Up ? -1 : 1), 0, numlines - 1);
            int amount = g_utf8_strlen(body.value + lines[cp], body.cursor - lines[cp]);
            ed->cursor = lines[k];
            while (amount-- && ed->cursor < lines[k + 1] && body.value[ed->cursor] != '\n')
                ed->cursor = g_utf8_next_char(body.value + ed->cursor) - body.value;
            ed->select = 0;
            dirty = 1;
            return;
        }
        if (edit_key(ed, sym, ctrl, ed == &body))
            changed = 1;
        dirty = 1;
    }
    if (id == FILES && ctrl && (sym == 'n' || sym == 'N'))
        note_open(NULL);
}
