#include "aster.h"
#include <webp/decode.h>
#include <zlib.h>
/* Native, byte-preserving UTF-8 editor. Invalid UTF-8/NUL/too-large
 * streams are opened as read-only bytes, never written from a prefix. */
static Editor title, body;
static int draft_ok, draft_blocked;
static int edited, hexmode, zoom = 15, scroll, cur_y, cur_x, top_y, body_height, offset_x;
static char opened[512], proposed[512], query[200];
static uint64_t original_id, nextdraft;
static uint32_t original_crc;
static PangoLayout *page;
static uint64_t edge_due;
static int page_height;
static cairo_surface_t *photo;
static char photo_path[512];
static int zoomimg;
static Editor *undo[20], *redo[20];
static int un, rn;
static void wipe(Editor **array, int *len) {
    while (*len)
        g_free(array[--*len]);
}
static void push(Editor **array, int *len) {
    if (*len == 20) {
        g_free(array[0]);
        memmove(array, array + 1, 19 * sizeof *array);
        (*len)--;
    }
    array[(*len)++] = g_memdup2(&body, sizeof body);
}
static void change(void) {
    draft_ok = 0;
    edited = 1;
    nextdraft = hw.uptime + 1800;
    dirty = 1;
}
static void set_origin(const char *name) {
    struct stat s;
    original_id = name && stat(name, &s) == 0 ? s.st_ino : 0;
    original_crc = crc32(0, (uint8_t *)body.value, strlen(body.value));
    STR(opened, name ? name : "");
    edit_set(&title, name ? base(name) : "Note.txt", name == NULL);
}
static void reset(void) {
    scroll = hexmode = edited = nextdraft = draft_ok = 0;
    wipe(undo, &un);
    wipe(redo, &rn);
    edit_set(&body, "", 0);
    set_origin(NULL);
}
typedef struct {
    char name[512], path[512], text[65536];
    uint64_t oid;
    uint32_t crc;
} Backup;
static int draft(int load) {
    if (draft_blocked)
        return 0;
    Backup *b = g_new0(Backup, 1);
    int ok = 0;
    if (load) {
        ok = read_checked(CFG "/Draft", b, sizeof *b) && !b->path[511] && !b->name[511] && !b->text[65535] &&
             g_utf8_validate(b->text, -1, NULL) && g_utf8_validate(b->name, -1, NULL) &&
             g_utf8_validate(b->path, -1, NULL);
        if (ok) {
            STR(opened, b->path);
            edit_set(&body, b->text, 0);
            edit_set(&title, b->name, 0);
            original_crc = b->crc;
            original_id = b->oid;
            edited = 1;
            toast("已恢复便笺草稿 · 请核对内容后保存");
        }
    } else {
        STR(b->name, title.value);
        STR(b->path, opened);
        STR(b->text, body.value);
        b->oid = original_id;
        b->crc = original_crc;
        ok = save_checked(CFG "/Draft", b, sizeof *b);
    }
    g_free(b);
    draft_ok = ok;
    dirty = 1;
    return ok;
}
void note_tick(void) {
    if (down.a == N_BODY && dragging && (buttons & 1) && editing == &body && !dlg.action && !menu &&
        (my < top_y || my >= top_y + body_height) && hw.uptime >= edge_due)
        note_pointer(1, 0);
    if (edited && !hexmode && nextdraft && hw.uptime >= nextdraft) {
        nextdraft = 0;
        if (!draft(0))
            toast("草稿保存失败 · 请先备份内容");
    }
}
static int allowed(const char *path) {
    if (!g_str_has_prefix(path, DOCS "/") || g_str_has_prefix(path, CFG "/") ||
        g_str_has_prefix(path, BIN "/") || strlen(path) > 479 || strchr(path, '\\') || strchr(path, '\n') ||
        strlen(base(path)) > 255 || !*base(path))
        return 0;
    gchar *norm = g_canonicalize_filename(path, NULL);
    int ok = EQ(norm, path);
    g_free(norm);
    return ok;
}
static int writefile(const char *path, int overwrite) {
    char dest[512];
    STR(dest, path);
    if (!allowed(dest) || !portable_component(base(dest))) {
        toast("仅能写入个人卷 · 路径或文件名无效");
        return 0;
    }
    if (hexmode)
        return 0;
    struct stat s;
    int exists = !stat(dest, &s), unchanged = 0;
    if (!overwrite) {
        int is_src = EQ(dest, opened);
        int conflict = exists && !is_src;
        if (is_src) {
            conflict = !exists || original_id != s.st_ino || s.st_size >= sizeof body.value;
            if (!conflict) {
                char *bytes = NULL;
                gsize n;
                conflict = !g_file_get_contents(dest, &bytes, &n, NULL) ||
                           crc32(0, (uint8_t *)bytes, n) != original_crc;
                /* Undo and a replacement by identical text do not modify
                 * the file. Do not rewrite it (or its parent) just for Save. */
                unchanged = !conflict && n == strlen(body.value) && !memcmp(bytes, body.value, n);
                g_free(bytes);
            }
        }
        if (conflict) {
            STR(proposed, dest);
            ask(NOTES, N_CONFIRM, 1, "目标已存在或发生变化", dest, "仍然保存");
            return 0;
        }
    }
    if (hw.fs_health || !(unchanged ? commit() : store(dest, body.value, strlen(body.value)))) {
        int reason = errno;
        toast(hw.fs_health || reason == EROFS             ? "个人卷只读 · 请先备份"
              : reason == EIO                             ? "写入状态不确定 · 已停写，请关机核验"
              : (!exists && hw.fs_entries >= hw.fs_limit) ? "条目已满 · 保留窗口，清理回收站后重试"
              : reason == ENOSPC                          ? "个人卷空间不足 · 请清理空间后重试"
                                                          : "未能保存 · 检查文件名、空间和目标目录");
        return 0;
    }
    set_origin(dest);
    edited = nextdraft = 0;
    int cleared = draft_blocked ? 0 : (unlink(CFG "/Draft") ? errno == ENOENT : commit());
    files_refresh();
    toast(!cleared    ? "正文已核对 · 旧草稿未能清理"
          : unchanged ? "内容未变 · 保留修改时间"
                      : "已保存到个人卷");
    return 1;
}
int note_save(void) {
    if (!windows[NOTES].live || hexmode)
        return 1;
    if (*opened && original_id) {
        struct stat s;
        if (stat(opened, &s) || s.st_ino != original_id) {
            char moved[512];
            find_id(original_id, moved, sizeof moved);
            if (*moved) {
                if (EQ(title.value, base(opened)))
                    edit_set(&title, base(moved), 0);
                STR(opened, moved);
            }
        }
    }
    if (!*title.value || strchr(title.value, '/') || strlen(title.value) > 255 || EQ(title.value, ".") ||
        EQ(title.value, "..")) {
        toast("请输入有效的文件名");
        return 0;
    }
    char dest[512];
    int n = *opened ? (int)(base(opened) - opened) : 0;
    if (FMT(dest, "%.*s%s%s", n, opened, *opened ? "" : DOCS "/", title.value) >= 480) {
        toast("路径过长");
        return 0;
    }
    if (EQ(dest, opened) && !edited)
        return 1;
    return writefile(dest, 0);
}
int note_pending(void) {
    return windows[NOTES].live && edited;
}
int note_close(void) {
    if (!windows[NOTES].live || !edited)
        return 1;
    if (note_save())
        return 1;
    if (!dlg.action) {
        if (draft(0))
            ask(NOTES, N_CANCEL, 0, "文档尚未保存", "保留草稿并关闭，或按取消继续编辑。", "保留草稿");
        else
            toast("保存失败 · 窗口已保留，请先复制内容或清理空间");
    }
    return 0;
}
void note_open(const char *path) {
    if (!path && windows[NOTES].live) {
        active_win(NOTES);
        pick_editor(&body);
        return;
    }
    if (!path && hw.fs_health) {
        toast("个人卷已停写 · 暂不能新建便笺");
        return;
    }
    if (!note_close())
        return;
    // An unrelated file opened first after an interruption must not silently
    // take over the sole draft slot. Reopen a pending draft before other edits.
    if (!hw.fs_health && !windows[NOTES].live && !draft_blocked && !access(CFG "/Draft", F_OK)) {
        reset();
        if (draft(1)) {
            show(NOTES);
            pick_editor(&body);
            toast(path ? "已先恢复未保存的草稿 · 核对保存后请重新打开文件"
                       : "已恢复便笺草稿 · 请核对内容后保存");
            return;
        }
        char backup[132];
        FMT(backup, CFG "/Draft-invalid-%ld", (long)time(NULL));
        draft_blocked =
            !(access(backup, F_OK) && errno == ENOENT && !rename(CFG "/Draft", backup) && commit());
        toast(draft_blocked ? "异常草稿已保护 · 暂停自动草稿" : "草稿损坏 · 已保留副本");
    }
    uint8_t *bytes = NULL;
    int n = 0;
    struct stat s = {};
    if (path) {
        int fd = open(path, O_RDONLY);
        if (fd < 0 || fstat(fd, &s) || !S_ISREG(s.st_mode)) {
            if (fd >= 0)
                close(fd);
            toast("文件不可读");
            return;
        }
        bytes = g_malloc(65536);
        int want = MIN(s.st_size, 65535);
        while (n < want) {
            int r = read(fd, bytes + n, want - n);
            if (r <= 0)
                break;
            n += r;
        }
        close(fd);
        if (n != want) {
            g_free(bytes);
            toast("读入不完整，不打开编辑");
            return;
        }
        bytes[n] = 0;
    }
    reset();
    if (path) {
        if (s.st_size >= sizeof body.value || memchr(bytes, 0, n) ||
            !g_utf8_validate((char *)bytes, n, NULL)) {
            hexmode = 1;
            GString *s1 = g_string_new("OFFSET    00 01 02 03   04 05 06 07\n\n");
            /* Eight bytes fit the normal window even with the larger type option. */
            for (int i = 0; i < MIN(n, 12288); i += 8) {
                g_string_append_printf(s1, "%06X    ", i);
                for (int j = 0; j < 8 && j + i < n; j++)
                    g_string_append_printf(s1, j == 4 ? "  %02X " : "%02X ", bytes[i + j]);
                g_string_append_c(s1, '\n');
            }
            edit_set(&body, s1->str, 0);
            g_string_free(s1, TRUE);
        } else
            edit_set(&body, (char *)bytes, 0);
        g_free(bytes);
        set_origin(path);
        edit_move(&body, 0, 0);
    }
    show(NOTES);
    pick_editor(path || edited ? &body : &title);
    dirty = 1;
}
int note_readonly(void) {
    return hexmode || hw.fs_health;
}
/* Use the laid-out document, including soft wraps, zoom and vertical scroll.
 * Capture continues outside the body. Right clicks preserve a prior range. */
void note_pointer(int extend, int context) {
    pick_editor(&body);
    if (!page || (context && edit_selected(&body)))
        return;
    int y = my - top_y;
    if (extend && !context && (y < 0 || y >= body_height) && hw.uptime >= edge_due) {
        int total = MAX(0, page_height - body_height + 4);
        scroll = CLAMP(scroll + (y < 0 ? -1 : 1) * (zoom + 7), 0, total);
        edge_due = hw.uptime + 65;
    }
    y = CLAMP(y, 0, body_height - 1) + scroll;
    int p = edit_index(page, mx - windows[NOTES].x - 23, y);
    edit_move(&body, p, extend);
    offset_x = 0;
}
void note_double(void) {
    if (editing != &body || !page)
        return;
    if (cfg.note_all) {
        edit_all(&body);
        return;
    }
    int i = 0;
    /* Choose the grapheme under the pointer, not the adjacent caret stop. */
    if (pango_layout_xy_to_index(page, (mx - windows[NOTES].x - 23) * PANGO_SCALE,
                                 (my - top_y + scroll) * PANGO_SCALE, &i, NULL))
        edit_move(&body, i, 0);
    edit_segment(&body);
}
void note_act(int a, int k) {
    dirty = 1;
    if (a == N_ZOOM && kind(front()) == PHOTO) {
        zoomimg = k ? CLAMP(zoomimg + k, -6, 10) : 0;
        return;
    }
    if (a == N_WALL) {
        look_picture(photo_path);
        return;
    }
    if (a == N_NAME) {
        pick_editor(&title);
        edit_all(&title);
        return;
    }
    if (a == N_BODY) {
        pick_editor(&body);
        if (k)
            scroll = MAX(0, scroll + k * 75);
        else
            note_pointer(shift, 0);
        return;
    }
    if (a == N_ZOOM) {
        zoom = CLAMP(zoom + k, 11, 25);
        return;
    }
    if (a == N_ABANDON && note_pending()) {
        /* Only the explicit context-menu action may discard in-memory edits.
         * Retain any earlier on-disk draft, even if a new write failed. */
        ask(NOTES, N_CANCEL, 0, "放弃未保存的更改？",
            "当前窗口将关闭，未保存的内容会丢失。不会删除原文件或旧草稿。", "放弃并关闭");
        return;
    }
    if (hw.fs_health && (a == N_NAME || a == N_SAVE || a == N_AS || a == N_NEW || a == N_CONFIRM ||
                         a == N_UNDO || a == N_REDO)) {
        toast("个人卷只读 · 仅能查找和复制");
        return;
    }
    if (a == N_CANCEL) {
        edited = 0;
        close_win(NOTES);
        return;
    }
    if (a == N_NEW) {
        if (note_close()) {
            reset();
            pick_editor(&title);
        }
        return;
    }
    if (a == N_FIND) {
        int ro = hexmode || hw.fs_health;
        ask(NOTES, N_REPLACE, 0, ro ? "在预览中查找" : "查找与替换",
            hexmode ? "输入可见的十六进制字节或偏移量。"
            : ro    ? "只读 · 从光标向后查找。"
                    : "从光标向后查找，替换栏为空时只查找。",
            "下一个");
        askfield("查找", query);
        if (!ro)
            askfield("替换为（仅替换一处）", "");
        return;
    }
    if (a == N_REPLACE) {
        STR(query, ARG(0));
        if (!*query)
            return;
        char *match = strstr(body.value + body.cursor, query);
        if (!match)
            match = strstr(body.value, query);
        if (!match) {
            toast("未找到匹配项");
            return;
        }
        int off = match - body.value, n = strlen(query), m = strlen(ARG(1));
        if (m && !hexmode && !hw.fs_health) {
            if (strlen(body.value) + m - n >= sizeof body.value) {
                toast("替换后将超出 65,535 字节 · 原文未变");
                return;
            }
            push(undo, &un);
            wipe(redo, &rn);
            memmove(match + m, match + n, strlen(match + n) + 1);
            memcpy(match, ARG(1), m);
            n = m;
            change();
        }
        edit_move(&body, off, 0);
        edit_move(&body, off + n, 1);
        offset_x = 1;
        pick_editor(&body);
        return;
    }
    if (hexmode) {
        toast("原始字节预览只读");
        return;
    }
    if (a == N_SAVE) {
        note_save();
        return;
    }
    if (a == N_AS) {
        ask(NOTES, N_CONFIRM, 0, "另存为", "输入文件名或个人目录下的完整路径。不会更改原文件。", "另存为");
        askfield("文件路径", *opened ? opened : title.value);
        return;
    }
    if (a == N_CONFIRM) {
        if (k)
            writefile(proposed, 1);
        else {
            char dest[512];
            if (FMT(dest, "%s%s", ARG(0)[0] == '/' ? "" : DOCS "/", ARG(0)) < 480)
                writefile(dest, 0);
            else
                toast("文件名太长");
        }
        return;
    }
    if (a == N_UNDO && un) {
        push(redo, &rn);
        body = *undo[--un];
        g_free(undo[un]);
        change();
        offset_x = 1;
    }
    if (a == N_REDO && rn) {
        push(undo, &un);
        body = *redo[--rn];
        g_free(redo[rn]);
        change();
        offset_x = 1;
    }
}
void note_key(guint sym) {
    if (ctrl) {
        int a = 0;
        switch (gdk_keyval_to_lower(sym)) {
            case 'n': a = N_NEW; break;
            case 's': a = shift ? N_AS : N_SAVE; break;
            case 'z': a = shift ? N_REDO : N_UNDO; break;
            case 'y': a = N_REDO; break;
            case 'f': a = N_FIND; break;
        }
        if (a) {
            note_act(a, 0);
            return;
        }
    }
    if ((hexmode || hw.fs_health) && sym == GDK_KEY_Tab)
        return;
    if (sym == GDK_KEY_Tab || ((sym == GDK_KEY_Return) && editing == &title)) {
        pick_editor(editing == &body ? &title : &body);
        return;
    }
    if (sym == GDK_KEY_Page_Up || sym == GDK_KEY_Page_Down) {
        scroll = MAX(0, scroll + (sym == GDK_KEY_Page_Up ? -1 : 1) * MAX(80, body_height - 32));
        return;
    }
    if (!editing)
        pick_editor(&body);
    if (editing == &body && (sym == GDK_KEY_Up || sym == GDK_KEY_Down) && page) {
        int p = edit_index(page, cur_x, cur_y + (sym == GDK_KEY_Up ? -zoom : zoom * 2));
        edit_move(&body, p, shift);
        offset_x = 1;
        return;
    }
    guint key = gdk_keyval_to_lower(sym);
    if (note_readonly() && !(ctrl && (key == 'a' || key == 'c')) && sym != GDK_KEY_Home &&
        sym != GDK_KEY_End && sym != GDK_KEY_Left && sym != GDK_KEY_Right) {
        if (hw.fs_health && gdk_keyval_to_unicode(sym))
            toast("个人卷只读 · 仅能查找和复制");
        return;
    }
    if (editing == &title) {
        if (edit_key(&title, sym, ctrl, 0))
            change();
        return;
    }
    Editor *old = g_memdup2(&body, sizeof body);
    if (edit_key(&body, sym, ctrl, 1)) {
        Editor *tmp = g_memdup2(&body, sizeof body);
        body = *old;
        push(undo, &un);
        body = *tmp;
        g_free(tmp);
        wipe(redo, &rn);
        change();
    }
    g_free(old);
    offset_x = 1;
}
void paint_notes(Win *w) {
    int x = w->x, y = w->y + CAPTION, W = w->w, b = w->y + w->h;
    int ro = hexmode || hw.fs_health;
    STR(w->title, hexmode ? "原始字节 · 只读" : edited ? "便笺   /   尚未保存" : ro ? "便笺 · 只读" : "便笺");
    int a = x + W - 184;
    if (hw.fs_health)
        button(S_CHECK, 4, "恢复", x + 13, y + 10, 64, 34, 0);
    else
        button(N_NEW, 0, "新建", x + 13, y + 10, 64, 34, 0);
    if (ro) {
        label(title.value, x + 94, y + 27, W - 244, 14, 1, INK, -1);
        tool(N_FIND, 0, 7, x + W - 145, y + 11, 31, 0);
        label(hexmode ? "只读 · HEX" : "只读 · UTF-8", x + W - 105, y + 27, 89, 13, 1, ACCENT, 1);
    } else {
        edit_field(&title, x + 86, y + 10, W - 278, 34, N_NAME, 0, "文件名");
        tool(N_FIND, 0, 7, a, y + 11, 31, 0);
        button(N_AS, 0, "另存为", a + 35, y + 10, 68, 34, 0);
        button(N_SAVE, 0, "保存", a + 109, y + 10, 62, 34, 1);
    }
    top_y = y + 65;
    body_height = b - top_y - 49;
    int width = W - 46;
    rect(x + 13, y + 55, W - 26, b - y - 94, 7, PANEL, 1);
    add_hit(N_BODY, 0, x + 14, y + 55, W - 28, b - y - 96);
    if (!page)
        page = pango_cairo_create_layout(cr);
    type_layout(page);
    PangoFontDescription *font =
        pango_font_description_from_string(hexmode ? "DejaVu Sans Mono" : "DejaVu Sans, WenQuanYi Zen Hei");
    pango_font_description_set_absolute_size(font, (zoom + cfg.scale) * PANGO_SCALE);
    pango_layout_set_font_description(page, font);
    pango_font_description_free(font);
    pango_layout_set_text(page, body.value, -1);
    pango_layout_set_spacing(page, 5 * PANGO_SCALE);
    pango_layout_set_width(page, width * PANGO_SCALE);
    pango_layout_set_wrap(page, PANGO_WRAP_WORD_CHAR);
    int h;
    pango_layout_get_pixel_size(page, NULL, &h);
    page_height = h;
    PangoRectangle caret;
    pango_layout_get_cursor_pos(page, body.cursor, &caret, NULL);
    cur_y = caret.y / PANGO_SCALE;
    cur_x = caret.x / PANGO_SCALE;
    if (offset_x) {
        scroll = CLAMP(scroll, cur_y + zoom + 9 - body_height, cur_y);
        offset_x = 0;
    }
    scroll = CLAMP(scroll, 0, MAX(0, h - body_height + 4));
    CLIP(x + 22, top_y - 3, width + 2, body_height + 4);
    if (!*body.value)
        label("从这里开始写…", x + 25, top_y + 10, width - 10, 14, 0, DIM, -1);
    edit_show(page, &body, x + 23, top_y - scroll);
    if (editing == &body && !edit_selected(&body) && !ro)
        rect(x + 23 + cur_x, top_y + cur_y - scroll, 2, caret.height / PANGO_SCALE, 0, ACCENT, 1);
    ENDCLIP;
    if (h > body_height)
        rect(x + W - 19, top_y + body_height * scroll / h, 3, MAX(14, body_height * body_height / h), 1, DIM,
             .64);
    char s[220];
    if (editing == &body && edit_selected(&body))
        FMT(s, "已选 %ld 个字符    ·    Ctrl + C  复制",
            g_utf8_strlen(body.value + sel_start(&body), sel_end(&body) - sel_start(&body)));
    else if (hexmode)
        STR(s, "只读预览前 12 KiB · 大文件或非 UTF-8");
    else if (hw.fs_health)
        STR(s, "个人卷停写 · 可查找或拖选复制");
    else
        FMT(s, "UTF-8    ·    %lu B    ·    %s", strlen(body.value),
            edited ? (nextdraft  ? "编辑中"
                      : draft_ok ? "草稿已保存"
                                 : "未写入草稿")
                   : "已就绪");
    label(s, x + 17, b - 19, W - 200, 12, 0, DIM, -1);
    if (!ro) {
        tool(N_UNDO, 0, 4, x + W - 172, b - 35, 30, 0);
        tool(N_REDO, 0, 5, x + W - 136, b - 35, 30, 0);
    }
    tool(N_ZOOM, -1, 1, x + W - 93, b - 35, 30, 0);
    tool(N_ZOOM, 1, 3, x + W - 55, b - 35, 30, 0);
}
/* GTK's built-in PNG and JPEG loaders do not need dynamic plugins. */
cairo_surface_t *load_image(const char *path, int limit) {
    struct stat s;
    if (stat(path, &s) || s.st_size < 1 || s.st_size > 64 * 1024 * 1024)
        return NULL;
    GdkPixbuf *b = NULL;
    int x, y;
    if (g_str_has_suffix(path, ".webp") || g_str_has_suffix(path, ".WEBP")) {
        gchar *bytes;
        gsize n;
        if (!g_file_get_contents(path, &bytes, &n, NULL))
            return NULL;
        if (WebPGetInfo((uint8_t *)bytes, n, &x, &y) && (int64_t)x * y <= 16777216) {
            b = gdk_pixbuf_new(GDK_COLORSPACE_RGB, TRUE, 8, x, y);
            if (!b || !WebPDecodeRGBAInto((uint8_t *)bytes, n, gdk_pixbuf_get_pixels(b),
                                          gdk_pixbuf_get_byte_length(b), gdk_pixbuf_get_rowstride(b))) {
                if (b)
                    g_object_unref(b);
                b = NULL;
            }
        }
        g_free(bytes);
    } else if (gdk_pixbuf_get_file_info(path, &x, &y) && x > 0 && y > 0 && (int64_t)x * y <= 32000000) {
        if (MAX(x, y) > limit)
            b = gdk_pixbuf_new_from_file_at_scale(path, limit, limit, TRUE, NULL);
        else
            b = gdk_pixbuf_new_from_file(path, NULL);
    }
    if (!b)
        return NULL;
    x = gdk_pixbuf_get_width(b);
    y = gdk_pixbuf_get_height(b);
    cairo_surface_t *out = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, x, y);
    cairo_t *c = cairo_create(out);
    gdk_cairo_set_source_pixbuf(c, b, 0, 0);
    cairo_paint(c);
    cairo_destroy(c);
    g_object_unref(b);
    return out;
}
void photo_open(const char *s) {
    cairo_surface_t *image = load_image(s, 2880);
    if (!image) {
        toast("图片无法解码，尝试用浏览器打开");
        return;
    }
    if (photo)
        cairo_surface_destroy(photo);
    photo = image;
    zoomimg = 0;
    STR(photo_path, s);
    show(PHOTO);
    FMT(windows[PHOTO].title, "照片    /    %s", base(s));
}
void paint_photo(Win *w) {
    if (!photo)
        return;
    int x = w->x, y = w->y + CAPTION, W = w->w, H = w->h - CAPTION - 54,
        a = cairo_image_surface_get_width(photo), b = cairo_image_surface_get_height(photo);
    double z = MIN((W - 12.) / a, (H - 10.) / b) * pow(1.24, zoomimg);
    CLIP(x, y, W, H);
    rect(x, y, W, H, 0, 0x0b1016, 1);
    picture(photo, x + (W - a * z) / 2, y + (H - b * z) / 2, a * z, b * z, 1);
    ENDCLIP;
    char text[84];
    FMT(text, "%d × %d  ·  %.0f%%", a, b, z * 100);
    label(text, x + 16, y + H + 26, W - 253, 12, 0, DIM, -1);
    int r = x + W - 235;
    tool(N_ZOOM, -1, 1, r, y + H + 10, 32, 0);
    tool(N_ZOOM, 1, 3, r + 34, y + H + 10, 32, 0);
    button(N_ZOOM, 0, "适应", r + 70, y + H + 10, 57, 32, 0);
    button(N_WALL, 0, "设为壁纸", r + 133, y + H + 10, 88, 32, 0);
}
