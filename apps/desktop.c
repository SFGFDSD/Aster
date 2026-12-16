#include "aster.h"
/* Aster · Night passage. Native compositor with explicit focus, capture, and layers. */
Win windows[NWINDOW];
int order[NWINDOW], dirty = 1, page_dirty, menu, focus, mx, my, buttons, fullpage = -1, ctrl, shift, alt,
                    caps, diagnostics, layer, ax, ay, dragging;
Info hw;
struct tm date;
Editor *editing;
Dialog dlg;
char *names[] = {"浏览器", "文件", "便笺", "照片",   "设置",   "星板", "放映室", "哔哩哔哩", "电源",
                 "文本",   "收藏", "网页", "回收站", "压缩包", "桌面", "音频",   "应用",     "快捷键"};
GdkModifierType modifiers;
guint last_time;
cairo_t *cr;
cairo_surface_t *wallpaper;
static cairo_surface_t *screen, *background;
static char notice[380];
static uint64_t until, redraw;
static int over = -1, peek, showdesk, snap, hoverpeek;
static uint64_t peeksince;
static Box startbox, snapbox;
Region down;
static Region regions[3072];
static int nregions, overlay;
/* The shell is a direct compositor, not a GtkWindow. Keep the launcher button
 * in the same hit/focus model as the pointer, without a second WebKit view.
 * Focus is transient: cancelling it must not discard the editor's selection. */
static int star_focus;
static const char star_name[] = "启动台与搜索";
static Editor filter;
static int date_min = -1, lastbtn, heldweb = -1, deskkeys;
static int key_target(void) {
    return deskkeys && !menu && !dlg.action ? DESK : front();
}
void toast(const char *s) {
    STR(notice, s);
    until = hw.uptime + 2650;
    dirty = 1;
}
void pick_editor(Editor *e) {
    editing = e;
    dirty = 1;
}
void add_hit(int a, int k, int x, int y, int w, int h) {
    if (nregions < COUNT(regions) && w > 0 && h > 0)
        regions[nregions++] = (Region){.b = {x, y, w, h}, .id = layer, .a = a, .k = k};
}
void edit_hit(Editor *e, int a, int k, Box b, int origin, int size) {
    int old = nregions;
    add_hit(a, k, b.x, b.y, b.w, b.h);
    if (nregions > old) {
        regions[old].editor = e;
        regions[old].origin = origin;
        regions[old].size = size;
    }
}
static Region target(void) {
    for (int j = nregions - 1; j >= ((menu || dlg.action) ? overlay : 0); j--) {
        Region q = regions[j];
        if (hit(q.b.x, q.b.y, q.b.w, q.b.h))
            return q;
    }
    return (Region){.id = -1};
}
void button(int a, int k, const char *s, int x, int y, int w, int h, int on) {
    btn(s, x, y, w, h, on);
    add_hit(a, k, x, y, w, h);
}
void tool(int a, int k, int ic, int x, int y, int s, int on) {
    if (on || hit(x, y, s, s))
        rect(x, y, s, s, 7, on ? TINT : INK, on ? 1 : .07);
    glyph(ic, x + s / 2, y + s / 2, on ? ACCENT : INK);
    add_hit(a, k, x, y, s, s);
}
void edit_field(Editor *e, int x, int y, int w, int h, int a, int k, const char *hint) {
    int on = editing == e;
    rect(x, y, w, h, 7, SOFT, 1);
    border(x, y, w, h, 7, on ? ACCENT : LINE, on ? .95 : .7);
    if (!*e->value && hint)
        label(hint, x + 12, y + h / 2, w - 20, 13, 0, DIM, -1);
    if (on)
        edit_draw(e, x + 11, y + h / 2, w - 20, 14);
    else if (*e->value)
        label(e->value, x + 11, y + h / 2, w - 20, 14, 0, INK, -1);
    edit_hit(e, a, k, (Box){x, y, w, h}, x + 11, 14);
}
/* Keep just the selected source (also used on the new-tab card) and one
 * native-size backdrop. No logical size enters the wallpaper transform. */
static int paper_id = -1, cached_fit = -1, cached_w, cached_h;
static char paper_path[512];
static unsigned paper_generation;
static const char *paper_for_output(int width, int height) {
    if (cfg.wall == 6)
        return cfg.custom;
    if (cfg.wall)
        return wallfiles[cfg.wall];
    double sx = width / 1280., sy = height / 800.;
    double level = cfg.fit ? MIN(sx, sy) : MAX(sx, sy);
    if (level <= 1 || hw.ram_free < 88)
        return MEDIA "/Inlet-1x.png";
    if (level <= 2 || hw.ram_free < 152)
        return MEDIA "/Inlet-2x.png";
    return wallfiles[0];
}
/* Only these two read-only, hash-checked layers have native caches. Decode
 * the matching PNG on a short read. Never consider sidecars for user files. */
static cairo_surface_t *native_layer(const char *file) {
    int level = EQ(file, MEDIA "/Inlet-1x.png") ? 1 : EQ(file, MEDIA "/Inlet-2x.png") ? 2 : 0;
    if (!level)
        return NULL;
    char path[96];
    FMT(path, MEDIA "/Inlet-%dx.bgrx", level);
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return NULL;
    int w = 1280 * level, h = 800 * level;
    size_t count = (size_t)w * h * 4, got = 0;
    struct stat st;
    cairo_surface_t *im = NULL;
    if (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size == (off_t)count) {
        im = cairo_image_surface_create(CAIRO_FORMAT_RGB24, w, h);
        if (!cairo_surface_status(im) && cairo_image_surface_get_stride(im) == w * 4) {
            cairo_surface_flush(im);
            unsigned char *p = cairo_image_surface_get_data(im);
            while (got < count) {
                ssize_t n = read(fd, p + got, MIN(count - got, 65536u));
                if (n < 0 && errno == EINTR)
                    continue;
                if (n <= 0)
                    break;
                got += n;
            }
        }
    }
    close(fd);
    if (got != count)
        g_clear_pointer(&im, cairo_surface_destroy);
    else {
        cairo_surface_mark_dirty(im);
        fprintf(stderr, "[wall] native cache=%dx%d bytes=%zu\n", w, h, got);
    }
    return im;
}
static cairo_surface_t *paper_read(const char *file, int personal) {
    cairo_surface_t *s = personal ? load_image(file, 2048) : native_layer(file);
    if (!personal && !s)
        s = cairo_image_surface_create_from_png(file);
    if (s && cairo_surface_status(s))
        g_clear_pointer(&s, cairo_surface_destroy);
    return s;
}
/* No references to the desktop, settings or GTK here. All transforms are
 * defined in native pixels, independent of the logical density. */
static int raster(cairo_surface_t *dest, cairo_surface_t *src, int fit, const char *label, int reload,
                  gint64 start) {
    int width = cairo_image_surface_get_width(dest), height = cairo_image_surface_get_height(dest);
    cairo_t *b = cairo_create(dest);
    cairo_set_source_rgb(b, 0x10 / 255., 0x22 / 255., 0x34 / 255.);
    cairo_paint(b);
    if (src) {
        int iw = cairo_image_surface_get_width(src), ih = cairo_image_surface_get_height(src);
        double sx = (double)width / iw, sy = (double)height / ih;
        double f = fit ? MIN(sx, sy) : MAX(sx, sy);
        int w = MAX(1, (int)lround(iw * f)), h = MAX(1, (int)lround(ih * f));
        cairo_translate(b, (width - w) / 2, (height - h) / 2);
        cairo_rectangle(b, 0, 0, w, h);
        cairo_clip(b);
        cairo_scale(b, (double)w / iw, (double)h / ih);
        cairo_set_source_surface(b, src, 0, 0);
        cairo_pattern_set_extend(cairo_get_source(b), CAIRO_EXTEND_PAD);
        /* The two native layers have already been low-pass filtered. Avoid
         * a second wide convolution for small non-integral window changes. */
        int native = EQ(label, "Inlet-1x.png") || EQ(label, "Inlet-2x.png");
        cairo_pattern_set_filter(cairo_get_source(b),
                                 native && f >= .5 ? CAIRO_FILTER_BILINEAR : CAIRO_FILTER_GOOD);
        cairo_paint(b);
        fprintf(stderr, "[wall] %s decoded=%dx%d projection=%dx%d native=%dx%d fit=%d read=%d ms=%ld\n",
                label, iw, ih, w, h, width, height, fit, reload,
                (long)((g_get_monotonic_time() - start) / 1000));
    }
    int ok = !cairo_status(b) && !cairo_surface_status(dest) && src;
    cairo_destroy(b);
    return ok;
}
static void project_wall(int force) {
    int width = hw.width, height = hw.height;
    const char *file = paper_for_output(width, height);
    int reload = !wallpaper || cfg.wall != paper_id || !EQ(file, paper_path) || (force && cfg.wall == 6);
    if (!reload && cfg.fit == cached_fit && cached_w == width && cached_h == height)
        return;
    gint64 start = g_get_monotonic_time();
    if (reload) {
        g_clear_pointer(&wallpaper, cairo_surface_destroy);
        wallpaper = paper_read(file, cfg.wall == 6);
        if (!wallpaper) {
            cfg.wall = 0;
            file = MEDIA "/Inlet-1x.png";
            wallpaper = paper_read(file, 0);
            toast("已回退到内置壁纸");
        }
        paper_id = cfg.wall;
        STR(paper_path, file);
    }
    cached_fit = cfg.fit;
    cached_w = width;
    cached_h = height;
    paper_generation++;
    raster(background, wallpaper, cfg.fit, cfg.wall == 6 ? "custom" : base(file), reload, start);
    dirty = 1;
}
void update_wall(void) {
    project_wall(1);
    dirty = 1;
}
int front(void) {
    for (int i = NWINDOW - 1; i >= 0; i--)
        if (windows[order[i]].visible)
            return order[i];
    return -1;
}
static void geometry(int i, Box b) {
    Win *w = &windows[i];
    int wmin = kind(i) == STATUS ? 670 : kind(i) == NOTES ? 380 : kind(i) == FILES ? 530 : 340;
    w->w = CLAMP(b.w, MIN(wmin, AVW), AVW);
    w->h = CLAMP(b.h, kind(i) == STATUS ? MIN(557, AVH) : 266, AVH);
    w->x = CLAMP(b.x, HOME_X, HOME_X + AVW - w->w);
    w->y = CLAMP(b.y, HOME_Y, HOME_Y + AVH - w->h);
    dirty = 1;
}
/* Track which half/quarter owns a snapped window. Odd widths use all pixels. */
static Box dock_box(int dock) {
    int right = dock & 2, bottom = dock & 8;
    int x = HOME_X + (right ? AVW / 2 : 0);
    int y = bottom ? AVH / 2 : 0;
    return (Box){x, HOME_Y + y, right ? HOME_X + AVW - x : AVW / 2, (dock & 4) ? AVH / 2 : AVH - y};
}
static void reflow(int reload) {
    if (!screen || !cr)
        return;
    display_resize(hw.width, hw.height);
    cairo_identity_matrix(cr);
    cairo_scale(cr, (double)hw.width / MW(), (double)hw.height / MH());
    mx = CLAMP(hw.x * MW() / hw.width, 0, MW() - 1);
    my = CLAMP(hw.y * MH() / hw.height, 0, MH() - 1);
    for (int i = 0; i < NWINDOW; i++) {
        Win *w = windows + i;
        if (!w->live)
            continue;
        Box b = w->full   ? (Box){HOME_X, HOME_Y, AVW, AVH}
                : w->dock ? dock_box(w->dock)
                          : (Box){w->x, w->y, w->w, w->h};
        geometry(i, b);
        if (webwin(i))
            web_size(i);
    }
    if (reload >= 0)
        project_wall(reload && cfg.wall == 6);
    dirty = 1;
}
void set_scale(void) {
    reflow(1);
}
void fullscreen(int en) {
    int before = fullpage;
    fullpage = en && webwin(front()) ? front() : -1;
    if (before >= 0)
        web_size(before);
    if (fullpage >= 0)
        web_size(fullpage);
    dirty = 1;
}
void max_win(int i) {
    if (!inner(i))
        return;
    Win *w = &windows[i];
    if (w->full) {
        geometry(i, w->saved);
        w->full = 0;
    } else {
        w->saved = (Box){w->x, w->y, w->w, w->h};
        geometry(i, (Box){HOME_X, HOME_Y, AVW, AVH});
        w->full = 1;
    }
    if (webwin(i))
        web_size(i);
}
void active_win(int id) {
    if (!inner(id))
        return;
    if (fullpage >= 0 && fullpage != id)
        fullscreen(0);
    Win *w = &windows[id];
    if (!w->live)
        return;
    for (int i = 0; i < NWINDOW; i++)
        if (order[i] == id) {
            memmove(order + i, order + i + 1, (NWINDOW - i - 1) * sizeof(int));
            break;
        }
    order[NWINDOW - 1] = id;
    w->visible = 1;
    deskkeys = showdesk = 0;
    menu = peek = 0;
    pick_editor(NULL);
    if (webwin(id)) {
        web_size(id);
        web_focus(id);
    }
    dirty = 1;
}
static void initwin(int i, int k, int app) {
    Win *w = windows + i;
    *w = (Win){.live = 1, .kind = k, .app = app, .selected = -1};
    STR(w->title, app >= 0 ? sites[app].name : names[k]);
    int width[] = {1096, 912, 638, 788, 862, 736}, height[] = {664, 582, 509, 556, 610, 571};
    int off = i > 5 ? (i % 3 + 1) * 23 : 0;
    Box b = {HOME_X + (AVW - width[k]) / 2 + off, HOME_Y + (AVH - height[k]) / 2 + off, width[k], height[k]};
    if (app >= 0 && sites[app].saved.w)
        b = sites[app].saved;
    geometry(i, b);
    active_win(i);
}
int newwin(int k, int app) {
    int i = app < 0 && !windows[k].live ? k : 6;
    while (i < NWINDOW && windows[i].live)
        i++;
    if (i >= NWINDOW) {
        toast("请先关闭不用的窗口");
        return -1;
    }
    initwin(i, k, app);
    return i;
}
void show(int id) {
    if (windows[id].live)
        active_win(id);
    else
        initwin(id, id, -1);
}
static void minimise(int id) {
    if (!inner(id))
        return;
    if (fullpage == id)
        fullscreen(0);
    windows[id].visible = 0;
    pick_editor(NULL);
    menu = 0;
    dirty = 1;
}
void close_win(int id) {
    if (!inner(id) || !windows[id].live || site_defer(id))
        return;
    Win *w = windows + id;
    if (w->kind == NOTES && !note_close())
        return;
    if (id == STATUS)
        look_abort();
    if (heldweb == id)
        heldweb = -1;
    if (down.id == id) {
        down.a = 0;
        snap = dragging = 0;
    }
    if (w->app >= 0 && sites[w->app].enabled) {
        sites[w->app].saved = (Box){w->x, w->y, w->w, w->h};
        site_save();
    }
    minimise(id);
    if (webwin(id))
        web_close(id);
    if (filewin(id))
        files_close(id);
    w->live = 0;
    w->app = -1;
    w->kind = -1;
    w->selected = -1;
    dirty = 1;
}
void launch(int k) {
    menu = 0;
    dirty = 1;
    switch (k) {
        case WEB:
            deskkeys = 0;
            web_open(NULL, 0);
            break;
        case FILES:
            if (windows[FILES].live)
                active_win(FILES);
            else
                files_new(-1);
            break;
        case NOTES:
            if (windows[NOTES].live)
                active_win(NOTES);
            else
                note_open(NULL);
            break;
        case PHOTO: photo_open(cfg.wall == 6 ? cfg.custom : wallfiles[cfg.wall]); break;
        case STATUS: settings(0); break;
        case BOARD: web_show(BOARD); break;
        case MOVIE: web_open(FILM, 1); break;
        case BTV: web_open(BILI, 1); break;
        case EXIT: act(-1, POWER, 0); break;
        case TRASH: files_open(BIN, 1); break;
        case HELPICON: menu = 5; break;
    }
}
static int nmenu, pmx, pmy, pmw, pmid;
static struct {
    char text[96];
    int a, k;
} items[25];
void position_popup(int x, int y) {
    pmx = x - 5;
    pmy = y + 2;
}
void popup(int id, int width) {
    menu = 9;
    pmid = id;
    position_popup(mx, my);
    pmw = width;
    nmenu = 0;
    dirty = 1;
}
void entry(int a, int k, const char *text) {
    if (nmenu >= COUNT(items))
        return;
    items[nmenu].a = a;
    items[nmenu].k = k;
    STR(items[nmenu].text, text);
    nmenu++;
}
void separator(void) {
    entry(0, 0, "");
}
void dismiss(void) {
    star_focus = 0;
    dlg.action = 0;
    menu = 0;
    pick_editor(NULL);
    dirty = 1;
}
void ask(int id, int a, int k, const char *title, const char *note, const char *ok) {
    dismiss();
    memset(&dlg, 0, sizeof dlg);
    dlg.id = id;
    dlg.action = a;
    dlg.k = k;
    STR(dlg.title, title);
    STR(dlg.note, note);
    STR(dlg.ok, ok);
}
void askfield(const char *desc, const char *val) {
    if (dlg.n >= 3)
        return;
    STR(dlg.field[dlg.n], desc);
    edit_set(dlg.inputs + dlg.n, val, 1);
    dlg.n++;
    pick_editor(dlg.inputs);
}
static void plate(int x, int y, int w, int h) {
    rect(x - 4, y + 5, w + 8, h + 6, 14, 0, .25);
    rect(x, y, w, h, MIN(12, ROUND), PANEL, 1);
    border(x, y, w, h, MIN(12, ROUND), LINE, 1);
}
static void panel(void) {
    layer = -1;
    if (dlg.action) {
        rect(0, 0, MW(), MH(), 0, 0, .42);
        int add = dlg.action == SITE_OK ? site_extra() : 0;
        int extra = dlg.action == S_VAULT_OK ? 66 : 0;
        int y = MH() / 2 - 91 - dlg.n * 34 - add / 2 - extra / 2, x = MW() / 2 - 256;
        plate(x, y, 512, 182 + dlg.n * 68 + add + extra);
        label(dlg.title, x + 24, y + 32, 460, 18, 1, INK, -1);
        dialog_note(dlg.note, x + 24, y + (extra ? 99 : 70), extra ? 5 : 2);
        y += extra;
        for (int i = 0; i < dlg.n; i++) {
            int a = y + 100 + i * 68;
            label(dlg.field[i], x + 24, a, 440, 12, 1, DIM, -1);
            edit_field(dlg.inputs + i, x + 24, a + 14, 464, 36, EDIT_DLG, i, NULL);
        }
        if (add)
            site_dialog(x, y + dlg.n * 68 + 99);
        int b = y + dlg.n * 68 + 121 + add;
        if (dlg.action == W_LOCAL)
            button(W_ONLY, 0, "仅此页", x + 24, b, 124, 38, 0);
        button(CANCEL, 0, "取消", x + 247, b, 92, 38, 0);
        button(OK, 0, dlg.ok, x + 350, b, 138, 38, extra ? 2 : 1);
        return;
    }
    if (menu == 9) {
        int h = 12;
        int rowh = MIN(31, (MH() - 26) / MAX(nmenu, 1));
        for (int j = 0; j < nmenu; j++)
            h += items[j].a ? rowh : 9;
        int x = CLAMP(pmx, 4, MW() - pmw - 5), y = CLAMP(pmy, 5, MH() - h - 5);
        plate(x, y, pmw, h);
        layer = pmid;
        y += 6;
        for (int j = 0; j < nmenu; j++) {
            if (!items[j].a) {
                rect(x + 13, y + 4, pmw - 26, 1, 0, LINE, 1);
                y += 9;
                continue;
            }
            int on = hit(x + 6, y, pmw - 12, rowh);
            if (on)
                rect(x + 6, y, pmw - 12, rowh, 6, TINT, 1);
            label(items[j].text, x + 17, y + rowh / 2, pmw - 34, 13, 0, on ? ACCENT : INK, -1);
            add_hit(items[j].a, items[j].k, x + 6, y, pmw - 12, rowh);
            y += rowh;
        }
        return;
    }
    int at_top = cfg.top || cfg.rail == 0;
    int b = at_top ? HOME_Y + 9 : HOME_Y + AVH - 9;
    if (menu == 1) {
        int x = SIDE_RAIL ? (RIGHT_RAIL ? HOME_X + AVW - 537 : HOME_X + 9) : cfg.rail == 4 ? 24 : 12;
        int y = SIDE_RAIL ? 11 : at_top ? b : b - 532;
        x = CLAMP(x, 4, MW() - 532);
        y = CLAMP(y, 4, MH() - 536);
        plate(x, y, 528, 532);
        paint_shelf(x, y, &filter);
        return;
    }
    if (menu == 2) {
        int x = SIDE_RAIL ? (RIGHT_RAIL ? HOME_X + AVW - 350 : HOME_X + 10) : MW() - 353, y = at_top ? b : b - 384;
        plate(x, y, 340, 384);
        paint_calendar(x, y);
    }
    if (menu == 3) {
        int x = SIDE_RAIL ? (RIGHT_RAIL ? HOME_X + AVW - 362 : HOME_X + 10) : MW() - 365, y = at_top ? b : b - 266;
        plate(x, y, 352, 266);
        paint_quick(x, y);
    }
    if (menu == 5) {
        int x = (MW() - 520) / 2, y = (MH() - 490) / 2;
        plate(x, y, 520, 490);
        label("键盘速查", x + 26, y + 35, 300, 21, 1, INK, -1);
        const char *s[] = {"F1   浏览器         F2   文件            F3   便笺",
                           "F4   放映室         F5   刷新            F6   设置",
                           "F7   照片             F8   哔哩哔哩      F9   媒体诊断",
                           "F10   帮助          F11   全屏           F12   显示桌面",
                           "左键拖选文字    ·    Shift + 方向键   扩展选区",
                           "Alt + Tab    切换窗口           Alt + F4    关闭",
                           "Ctrl + T   新标签          Ctrl + Shift + T   恢复标签",
                           "Ctrl + D    收藏           Ctrl + Shift + A    添加为应用",
                           "Ctrl + Shift + N   新文件夹       Ctrl + F2   重命名",
                           "Ctrl + C / X / V   复制、剪切、粘贴     Ctrl + S   保存",
                           "Ctrl + Alt + D   显示与主机     Ctrl + Alt + 0   恢复分辨率",
                           "Ctrl + Esc   启动台     Ctrl + Alt + S   聚焦星标    Esc   取消"};
        for (int i = 0; i < COUNT(s); i++)
            label(s[i], x + 27, y + 78 + 29 * i, 464, 14, 0, i % 2 ? DIM : INK, -1);
        button(CANCEL, 0, "知道了", x + 383, y + 425, 110, 39, 1);
    }
}
static void winbar(int i) {
    Win *w = windows + i;
    int x = w->x, y = w->y, b = x + w->w;
    if (!browser(i)) {
        int k = w->app < 0 ? w->kind : SITE_ART(w->app);
        icon(k, x + 14, y + 11, 21);
        label(w->title, x + 45, y + 22, w->w - 258, 14, 1, front() == i ? INK : DIM, -1);
        if (w->app >= 0) {
            label("网页应用", b - 246, y + 22, 77, 11, 0, DIM, 1);
            tool(W_APPMENU, 0, 8, b - 166, y + 5, 32, 0);
        }
    }
    for (int j = 0; j < 3; j++) {
        int u = b - 127 + 40 * j;
        int h = hit(u, y + 4, 39, 34);
        if (h)
            rect(u, y + 4, 39, 34, 7, j == 2 ? DANGER : SOFT, 1);
        glyph(j == 0 ? 1 : j == 1 ? 2 : 0, u + 19, y + 21, h && j == 2 ? WHITE : INK);
        if (j == 1 && w->full)
            border(u + 16, y + 12, 10, 11, 1, INK, .62);
        add_hit(j == 2 ? CLOSE : j == 1 ? MAXI : MINI, 0, u, y + 4, 39, 34);
    }
}
/* A full desktop redraw need not re-lay out an entire stack of opaque
 * windows. Skip only when even the shadow (12 px, 5 px down), resize zones
 * and antialiasing fit inside the solid middle of the foreground window.
 * Raising, moving and resizing always rebuild the hit map. This does not
 * suspend tasks, web processes, file operations or a partially visible view. */
static int obscured(int id, int above) {
    if (id == above || above < 0 || cfg.opacity < 100)
        return 0;
    const Win *w = windows + id, *top = windows + above;
    int edge = (top->full ? 0 : ROUND) + 14;
    return w->x >= top->x + edge && w->x + w->w <= top->x + top->w - edge && w->y >= top->y + 10 &&
           w->y + w->h <= top->y + top->h - 19;
}
static void render_win(int id, int above) {
    Win *w = windows + id;
    if (!w->visible || obscured(id, above))
        return;
    layer = id;
    int x = w->x, y = w->y, b = x + w->w, h = w->h, W = w->w;
    int r = w->full ? 0 : ROUND;
    if (!w->full && !cfg.reduce)
        window_shadow(x, y, W, h, r, cfg.opacity);
    cairo_save(cr);
    path(x, y, W, h, r);
    cairo_clip(cr);
    rect(x, y, W, h, 0, BG, cfg.opacity * .01);
    rect(x, y, W, CAPTION, 0, PANEL, cfg.opacity * .01);
    add_hit(RAISE, 0, x, y, W, h);
    add_hit(MOVE, 0, x, y, W, CAPTION);
    switch (w->kind) {
        case FILES: paint_files(id); break;
        case NOTES: paint_notes(w); break;
        case PHOTO: paint_photo(w); break;
        case STATUS: paint_settings(w); break;
        default: paint_web(id); break;
    }
    winbar(id);
    cairo_restore(cr);
    border(x, y, W, h, r, id == front() ? ACCENT : LINE, id == front() ? .37 : .6);
    if (!w->full) {
        add_hit(RESIZE, 1, x - 4, y + 9, 8, h - 18);
        add_hit(RESIZE, 2, b - 4, y + 9, 8, h - 18);
        add_hit(RESIZE, 4, x + 8, y - 4, W - 16, 8);
        add_hit(RESIZE, 8, x + 8, y + h - 4, W - 16, 8);
        for (int j = 0; j < 4; j++)
            add_hit(RESIZE, ((j & 1) ? 2 : 1) | ((j & 2) ? 8 : 4), (j & 1) ? b - 10 : x - 4,
                    (j & 2) ? y + h - 10 : y - 4, 14, 14);
    }
}
void facet(int x, int y, int n) {
    cairo_move_to(cr, x, y + n);
    cairo_line_to(cr, x + n, y);
    cairo_line_to(cr, x + 2 * n, y);
    cairo_line_to(cr, x, y + 2 * n);
    cairo_close_path(cr);
    color(ACCENT, .94);
    cairo_fill(cr);
}
/* Hover labels are painted by the compositor, never as web content. */
static uint64_t hint_at;
static int tip;
static const char *hint(Region q) {
    switch (q.a) {
        case STARTER: return star_name;
        case SWITCHER: return "切换运行中的窗口";
        case TASK_PAGE: return "下一组应用 · 也可用滚轮翻页";
        case FAST: return "声音、网络与快捷控制";
        case TASK: return inner(q.k) ? windows[q.k].title : NULL;
        case LAUNCH: return q.k >= 0 && q.k < ICON_N ? names[q.k] : NULL;
        case SITE_RUN: return q.k >= 0 && q.k < APPCAP ? sites[q.k].name : NULL;
        case MINI: return "最小化";
        case MAXI: return "最大化 / 还原";
        case CLOSE: return "关闭窗口   Alt + F4";
        case W_X: return "关闭标签   Ctrl + W";
        case W_NEW: return "新标签页   Ctrl + T";
        case W_BACK: return "后退   Alt + ←";
        case W_FWD: return "前进   Alt + →";
        case W_LOAD: return "刷新 / 停止   F5";
        case W_SEC: return "页面来源与权限";
        case W_MENU: return "浏览器菜单";
        case W_APPMENU: return "应用菜单";
        case W_STAR: return "添加或编辑收藏   Ctrl + D";
        case W_HOME: return "起始页";
        case W_PANEL: return q.k == 1 ? "管理收藏   Ctrl + Shift + O" : q.k == 3 ? "下载   Ctrl + J" : NULL;
        case F_VIEW: return q.k == 0 ? "详细列表" : q.k == 1 ? "图标视图" : "逐级分栏";
        case F_UP: return "上一级   Backspace";
        case F_SEARCH: return "在此目录搜索   Ctrl + F";
        case F_MORE: return "更多文件操作";
        case F_SEP: return "拖动调节列宽 · Esc 取消";
        case F_HDR: return "单击排序 · 拖动交换列";
        case F_REFRESH: return "刷新   F5";
        case F_BACK: return q.k < 0 ? "后退   Alt + ←" : "前进   Alt + →";
        case N_FIND: return "查找   Ctrl + F";
        case N_UNDO: return "撤销   Ctrl + Z";
        case N_REDO: return "重做   Ctrl + Y";
        case N_ZOOM: return q.k > 0 ? "放大" : q.k < 0 ? "缩小" : "适应窗口";
        default: return NULL;
    }
}
static void paint_hint(void) {
    if ((!tip && !star_focus) || menu || dlg.action || fullpage >= 0 || buttons)
        return;
    Region q = target();
    if (star_focus) {
        int i = nregions - 1;
        while (i >= 0 && regions[i].a != STARTER)
            i--;
        if (i < 0)
            return;
        q = regions[i];
        border(q.b.x + 1, q.b.y + 1, q.b.w - 2, q.b.h - 2, MIN(9, ROUND), ACCENT, 1);
        border(q.b.x + 3, q.b.y + 3, q.b.w - 6, q.b.h - 6, MIN(8, ROUND), ACCENT, .72);
    } else if (*notice || hoverpeek || (editing && q.a != STARTER))
        return;
    const char *s = hint(q);
    char description[132];
    if (q.a == STARTER) {
        FMT(description, "%s  ·  %s", s, star_focus ? "回车打开   Esc 返回" : "Ctrl + Esc");
        s = description;
    }
    if (!s || !*s)
        return;
    int w = MIN(measure(s, 13, 0) + 24, 340), x = CLAMP(q.b.x + (q.b.w - w) / 2, 3, MW() - w - 3),
        y = q.b.y > MH() - 88 ? q.b.y - 38 : q.b.y + q.b.h + 5;
    rect(x, y, w, 31, 6, BG, 1);
    border(x, y, w, 31, 6, LINE, 1);
    label(s, x + 10, y + 15, w - 20, 13, 0, INK, 0);
}
static void frame(void) {
    if (dirty && web_prefer_reply())
        return;
    int page = page_dirty, id = front();
    page_dirty = 0;
    if (!dirty && !page)
        return;
    if (!dirty && !tip && !star_focus && webwin(id) && page == (1 << id) && !menu && !dlg.action &&
        !*notice && !peek && !dragging && !files_jobs()) {
        Tab *t = view_for(id);
        Box b = web_pixels(wb(id));
        if (!web_overlay(id) && t && t->ready && !t->error && !t->home && b.w == t->w && b.h == t->h &&
            web_present(t, b.x, b.y))
            return;
    }
    dirty = 0;
    nregions = 0;
    if (fullpage >= 0) {
        layer = fullpage;
        paint_web(fullpage);
    } else {
        cairo_save(cr);
        cairo_identity_matrix(cr);
        cairo_set_source_surface(cr, background, 0, 0);
        cairo_paint(cr);
        cairo_restore(cr);
        layer = DESK;
        paint_files(DESK);
        if (!peek)
            for (int i = 0; i < NWINDOW; i++)
                render_win(order[i], id);
        paint_rail(hoverpeek);
        if (snap) {
            rect(snapbox.x + 7, snapbox.y + 7, snapbox.w - 14, snapbox.h - 14, ROUND, ACCENT, .15);
            border(snapbox.x + 7, snapbox.y + 7, snapbox.w - 14, snapbox.h - 14, ROUND, ACCENT, .9);
            facet(snapbox.x + 7, snapbox.y + 7, 20);
        }
        job_ui();
    }
    overlay = nregions;
    paint_hint();
    panel();
    if (*notice) {
        int w = MIN(measure(notice, 14, 1) + 44, MW() - 50), y = HOME_Y + AVH - 59;
        rect((MW() - w) / 2, y, w, 40, 8, 0x07141b, .97);
        label(notice, (MW() - w) / 2 + 12, y + 20, w - 24, 14, 1, WHITE, 0);
    }
    cairo_surface_flush(screen);
    syscall(AS_PRESENT, cairo_image_surface_get_data(screen), cairo_image_surface_get_stride(screen) / 4, 0,
            0, hw.width, hw.height);
    style_presented();
}
static void peek_desktop(void) {
    deskkeys = 0;
    if (fullpage >= 0)
        fullscreen(0);
    for (int i = 0; i < NWINDOW; i++) {
        Win *w = windows + i;
        if (!showdesk)
            w->shown = w->visible;
        if (w->live)
            w->visible = showdesk ? w->shown : 0;
    }
    showdesk = !showdesk;
    pick_editor(NULL);
    dirty = 1;
}
static void key_to_field(guint, int);
static int dialog_readonly(void) {
    return dlg.action == S_VAULT_OK || dlg.action == CANCEL || dlg.action == S_VOLUMEINFO ||
           dlg.action == S_PERM_OK || dlg.action == F_DEFLINK || dlg.action == W_LOCAL ||
           dlg.action == SITE_SWITCH || dlg.action == SITE_UPDATE_OK || dlg.action == SITE_REMOVE ||
           dlg.action == S_SNAP_OK || dlg.action == W_APPDATA;
}
void act(int id, int a, int k) {
    int m = menu;
    if (a != EDIT_DLG && a != SEARCH)
        menu = 0;
    dirty = 1;
    if (a >= W0) {
        web_act(id, a, k);
        return;
    }
    if (a >= S0) {
        settings_mouse(a, k);
        return;
    }
    if (a >= N0) {
        note_act(a, k);
        return;
    }
    if (a >= F0) {
        files_act(id, a, k);
        return;
    }
    if (a >= SITE_RUN && a <= SITE_SWITCH) {
        site_action(a, k);
        return;
    }
    switch (a) {
        case STARTER:
            if (m != 1) {
                menu = 1;
                shelf_first();
                edit_set(&filter, "", 0);
                pick_editor(&filter);
            }
            break;
        case TASK_PAGE: task_scroll(k); break;
        case SHELF_PAGE:
            menu = 1;
            shelf_scroll(k);
            break;
        case SWITCHER:
            popup(-1, 270);
            for (int i = NWINDOW - 1; i >= 0; i--) {
                int j = order[i];
                if (windows[j].live)
                    entry(RETURNTO, j, windows[j].title);
            }
            if (!nmenu)
                entry(STARTER, 0, "没有打开的窗口 · 前往启动台");
            break;
        case RETURNTO: active_win(k); break;
        case DESKGRID: clear_grid(); break;
        case SEARCH: pick_editor(&filter); break;
        case LAUNCH: launch(k); break;
        case TASK:
            if (front() == k)
                minimise(k);
            else
                active_win(k);
            break;
        case MINI: minimise(id); break;
        case MAXI: max_win(id); break;
        case CLOSE: close_win(id); break;
        case CALENDAR:
            if (m != 2)
                menu = 2;
            break;
        case FAST:
            if (m != 3)
                menu = 3;
            break;
        case DESKSHOW: peek_desktop(); break;
        case POWER:
            ask(-1, POWERNOW, k, k ? "重新启动 Aster？" : "关闭 Aster？",
                files_jobs() ? "仍有文件任务在进行。请先完成或取消。"
                             : "系统将保存文档和设置，再关闭所有窗口。",
                k ? "重新启动" : "确认关机");
            break;
        case POWERNOW:
            if (files_jobs() || downloads_busy()) {
                toast("请先等下载与文件任务结束");
                return;
            }
            look_abort();
            if (vault_pending()) {
                toast("请等网站资料核验完成");
                return;
            }
            if (!note_close() || site_shutdown(k) || profile_power(k))
                return;
            /* fall through */
        case COMMIT_POWER:
            if (files_jobs() || downloads_busy() || note_pending()) {
                toast("任务已变化，请确认后重试");
                return;
            }
            save_site_windows();
            int browser_ok = web_save();
            save_settings();
            if (!hw.fs_health && !browser_ok) {
                ask(-1, SHCMD, k, "浏览资料未保存 · 已暂停关机",
                    "清理空间后可以重试，继续将放弃本次未保存的历史与会话。", "继续关机");
                break;
            }
            if (!hw.fs_health && !settings_published()) {
                ask(-1, SHCMD, k, "偏好未保存 · 已暂停关机",
                    "可取消，清理空间并重试。继续将放弃尚未写入的偏好。", "继续关机");
                break;
            }
            if (syscall(AS_POWER, k, 0) < 0)
                ask(-1, SHCMD, k, "存储异常 · 已停止关机", "无法提交改动。强制关机会丢失未写入的数据。",
                    "强制关机");
            break;
        case SITE_FORCE: site_discard(id); break;
        case SHCMD:
            if (files_jobs() || downloads_busy()) {
                toast("请等传输结束后重试");
                break;
            }
            syscall(AS_POWER, k, 1);
            break;
        case TEXT_CMD: {
            /* Same edit path as Ctrl+C/X/V/A: undo, draft and search handlers
             * still apply. Do not dispatch to a newly focused document. */
            if (editing && front() == id) {
                int saved = ctrl;
                ctrl = 1;
                key_to_field(k, 0);
                ctrl = saved;
            }
            break;
        }
        case OK: {
            int op = dlg.action, win = dlg.id, n = dlg.k;
            dismiss();
            if (op)
                act(win, op, n);
            break;
        }
        case EDIT_DLG:
            if (dialog_readonly() &&
                (dlg.action == S_VAULT_OK || (dlg.id == STATUS && dlg.action == CANCEL))) {
                /* Viewing a name or a quota must not put it onto a possibly
                 * shared clipboard. Only explicit Ctrl+C copies selections. */
                if (editing != dlg.inputs + k) {
                    dlg.cur = k;
                    pick_editor(dlg.inputs + k);
                    edit_all(editing);
                }
                break;
            }
            if (dialog_readonly()) {
                copy_text(ARG(k));
                toast("已复制");
                break;
            }
            dlg.cur = k;
            pick_editor(dlg.inputs + k);
            break;
        case CANCEL: dismiss(); break;
    }
}
static void move_window(void) {
    Win *w = windows + down.id;
    w->dock = 0;
    Box b = startbox;
    int dx = mx - ax, dy = my - ay;
    if (down.a == MOVE) {
        if (w->full) {
            int off = (ax - b.x) * w->saved.w / b.w;
            b = w->saved;
            b.x = ax - off;
            b.y = ay - 15;
            w->full = 0;
            startbox = b;
        }
        b.x += dx;
        b.y += dy;
        snap = 0;
        if (cfg.snap) {
            int l = mx<HOME_X + 11, r = mx> HOME_X + AVW - 12, t = my < HOME_Y + 10, bot = my >= HOME_Y + AVH - 11;
            if (l || r) {
                snap = 2;
                snapbox = dock_box((r ? 2 : 1) | (t ? 4 : bot ? 8 : 0));
            } else if (t) {
                snap = 1;
                snapbox = (Box){HOME_X, HOME_Y, AVW, AVH};
            }
        }
    } else {
        int k = down.k;
        if (k & 1)
            b.x += dx, b.w -= dx;
        if (k & 2)
            b.w += dx;
        if (k & 4)
            b.y += dy, b.h -= dy;
        if (k & 8)
            b.h += dy;
    }
    geometry(down.id, b);
}
static void text_commands(int ro) {
    entry(TEXT_CMD, 'c', "复制    Ctrl + C");
    if (!ro) {
        entry(TEXT_CMD, 'x', "剪切    Ctrl + X");
        entry(TEXT_CMD, 'v', "粘贴    Ctrl + V");
    }
    entry(TEXT_CMD, 'a', "全选    Ctrl + A");
}
static void right(Region q) {
    int i = q.id;
    if (q.editor && !menu && inner(i)) {
        if (editing != q.editor || !edit_selected(q.editor))
            edit_move(q.editor, edit_point(q, mx), 0);
        pick_editor(q.editor);
        popup(i, 224);
        text_commands(0);
        if (q.a == W_ADDRESS) {
            separator();
            entry(W_ADDRESS, 0, "选中地址    Ctrl + L");
            entry(W_COPYURL, 0, "复制当前网址");
            entry(W_CLIP, 0, "粘贴并转到");
        }
        return;
    }
    if (q.a == TASK) {
        popup(q.k, 218);
        int app = windows[q.k].app;
        if (app >= 0)
            entry(SITE_PIN, app, sites[app].place & 4 ? "取消固定" : "固定到任务栏");
        else if (kind(q.k) >= 0 && kind(q.k) <= BOARD)
            entry(S_HIDE, 20 + kind(q.k), cfg.hide[2] >> kind(q.k) & 1 ? "固定到任务栏" : "取消固定");
        entry(MINI, 0, "最小化");
        entry(MAXI, 0, "最大化 / 还原");
        entry(CLOSE, 0, "关闭窗口");
        return;
    }
    if (q.a == LAUNCH && q.k <= BOARD) {
        popup(-1, 220);
        entry(LAUNCH, q.k, "打开");
        entry(S_HIDE, 20 + q.k, cfg.hide[2] >> q.k & 1 ? "固定到任务栏" : "取消固定");
        return;
    }
    if (q.a == SITE_RUN) {
        popup(-1, 210);
        entry(SITE_EDIT, q.k, "编辑应用");
        entry(SITE_PIN, q.k, "切换任务栏固定");
        entry(SITE_DEL, q.k, "移除应用…");
        return;
    }
    if (q.a == MOVE) {
        popup(i, 185);
        entry(MINI, 0, "最小化");
        entry(MAXI, 0, "最大化 / 还原");
        entry(CLOSE, 0, "关闭窗口");
        return;
    }
    if (filewin(i))
        file_rbutton(i, q.a, q.k);
    else if (webwin(i))
        web_context(i, q.a, q.k);
    else if (kind(i) == NOTES) {
        popup(i, 212);
        if (q.a == N_BODY) {
            note_pointer(0, 1);
            text_commands(note_readonly());
            separator();
        }
        if (!note_readonly()) {
            entry(N_SAVE, 0, "保存    Ctrl + S");
            entry(N_AS, 0, "另存为…");
        }
        entry(N_FIND, 0, note_readonly() ? "查找" : "查找 / 替换");
        if (!note_readonly())
            entry(N_UNDO, 0, "撤销");
        if (note_pending()) {
            separator();
            entry(N_ABANDON, 0, "放弃未保存的更改…");
        }
    } else {
        popup(-1, 183);
        entry(LAUNCH, STATUS, "系统设置");
        entry(LAUNCH, HELPICON, "键盘速查");
        entry(POWER, 0, "关机…");
    }
}
static uint64_t prevclick;
static int prevwin, field_anchor;
static struct {
    uint64_t ms;
    int id, a, k, x, y;
    Editor *editor;
} tap;
static int second_press(Region r, uint64_t ms) {
    int same = !shift && !ctrl && !alt && tap.ms && ms >= tap.ms && ms - tap.ms < 430 && r.id == tap.id &&
               r.a == tap.a && r.k == tap.k && r.editor == tap.editor && abs(mx - tap.x) <= 4 &&
               abs(my - tap.y) <= 4;
    tap = (typeof(tap)){same || shift || ctrl ? 0 : ms, r.id, r.a, r.k, mx, my, r.editor};
    return same;
}
static void start_field(Region q) {
    Editor *e = q.editor;
    int prior = editing == e;
    int pos = edit_point(q, mx);
    field_anchor = shift && prior ? e->anchor : pos;
    if (!prior)
        e->offset = 0;
    if (q.a == EDIT_DLG)
        dlg.cur = q.k;
    if (q.a == W_ADDRESS && !prior) {
        /* First click selects the URL. A drag always starts at the hit glyph. */
        web_act(q.id, W_ADDRESS, 0);
        return;
    }
    pick_editor(e);
    edit_move(e, pos, shift && prior);
}
static void input(Event *e) {
    if (tip) {
        dirty = 1;
        tip = 0;
    }
    hint_at = hw.uptime + 600;
    int old = buttons;
    mx = e->x * MW() / hw.width;
    my = e->y * MH() / hw.height;
    buttons = e->buttons;
    Region q = target();
    int i = q.id, press = buttons & ~old, up = old & ~buttons;
    if (star_focus && (press || e->delta)) {
        star_focus = 0;
        dirty = 1;
    }
    if (diagnostics && e->type == 3)
        fprintf(stderr, "[input] %d,%d btn=%d win=%d a=%d k=%d\n", mx, my, buttons, i, q.a, q.k);
    if (!menu && !dlg.action && q.a == DESKSHOW && cfg.peek && !buttons) {
        if (!hoverpeek)
            peeksince = hw.uptime;
        hoverpeek = 1;
    } else if (hoverpeek) {
        hoverpeek = peek = 0;
        dirty = 1;
    }
    if (press) {
        web_cancel_context();
        if (press != 1 || (!q.editor && q.a != N_BODY))
            tap.ms = 0;
    }
    if (heldweb >= 0) {
        web_mouse(heldweb, e);
        if (!buttons)
            heldweb = -1;
        return;
    }
    if (e->delta) {
        int n = e->delta * (cfg.invert ? -1 : 1) * cfg.scroll;
        if (dlg.action)
            return;
        if (menu == 1) {
            shelf_scroll(n);
            dirty = 1;
            return;
        }
        if (menu)
            return;
        if (i < 0 && (q.a == TASK_PAGE || q.a == TASK || q.a == SITE_RUN || q.a == LAUNCH)) {
            task_scroll(n);
            return;
        }
        if (q.a == W_PAGE) {
            Event ev = *e;
            ev.delta = n > 0 ? 1 : -1;
            for (int k = 0; k < MIN(8, abs(n)); k++)
                web_mouse(i, &ev);
            return;
        }
        if (i == STATUS)
            settings_wheel(n);
        else if (filewin(i))
            files_pointer(i, 3, n, q.k);
        else if (webwin(i))
            web_scroll(i, n);
        else if (kind(i) == NOTES)
            note_act(N_BODY, n);
        else if (kind(i) == PHOTO)
            note_act(N_ZOOM, -n);
        return;
    }
    if (press) {
        if (!q.a) {
            if (menu)
                dismiss();
            return;
        }
        if (!dlg.action && !menu) {
            if (i == DESK) {
                deskkeys = 1;
                pick_editor(NULL);
            } else if (inner(i)) {
                deskkeys = 0;
                if (i != front())
                    active_win(i);
            }
        }
        down = q;
        ax = mx;
        ay = my;
        dragging = 0;
        lastbtn = press;
        if (inner(i))
            startbox = (Box){windows[i].x, windows[i].y, windows[i].w, windows[i].h};
        /* The content rectangle owns the entire gesture, including button 3
         * and the matching release outside the view. WebKit asks for a browser
         * menu only if the document did not consume contextmenu. */
        if (q.a == W_PAGE) {
            /* WebKit reports its own damage. A click inside an already
             * active view does not invalidate the whole desktop. */
            if (editing)
                pick_editor(NULL);
            heldweb = i;
            down.a = 0;
            web_mouse(i, e);
            return;
        }
        if (press & 2) {
            if (!dlg.action)
                right(q);
            down.a = 0;
            return;
        }
        if (press & 4) {
            if (q.a == W_TAB)
                act(i, W_X, q.k);
            down.a = 0;
            return;
        }
        if (q.editor) {
            int twice = second_press(q, e->ms);
            start_field(q);
            if (twice)
                edit_all(q.editor);
            return;
        }
        if (q.a == N_BODY) {
            note_pointer(shift, 0);
            if (second_press(q, e->ms))
                note_double();
            return;
        }
        if (q.a >= F_BG && q.a <= F_VSCROLL)
            files_pointer(i, 0, q.a, q.k);
        if (q.a == S_VOLUME || q.a == S_SPEED)
            settings_mouse(q.a, q.k);
        return;
    }
    if ((buttons & 1 || up & 1) && down.a && lastbtn == 1) {
        int a = down.a, id = down.id, k = down.k;
        if (abs(mx - ax) >= 4 || abs(my - ay) >= 4)
            dragging = 1;
        if (dragging)
            tap.ms = 0;
        if (dragging && (a == MOVE || a == RESIZE))
            move_window();
        if (down.editor) {
            if (dragging && editing == down.editor) {
                edit_move(editing, field_anchor, 0);
                edit_move(editing, edit_point(down, mx), 1);
            } else if ((up & 1) && !dragging && a == EDIT_DLG && dialog_readonly())
                act(id, a, k);
        } else if (a == N_BODY) {
            if (dragging && front() == id)
                note_pointer(1, 0);
        } else if (a >= F_BG && a <= F_VSCROLL)
            files_pointer(id, up & 1 ? 2 : 1, q.id == id ? q.a : 0, q.k);
        else if (a == S_VOLUME || a == S_SPEED)
            settings_mouse(a, k);
        else if (up & 1) {
            if (dragging && (a == MOVE || a == RESIZE)) {
                if (snap) {
                    windows[id].saved = startbox;
                    geometry(id, snapbox);
                    windows[id].full = snap == 1;
                    windows[id].dock = snap == 1 ? 0
                                                 : (snapbox.x > HOME_X ? 2 : 1) | (snapbox.y > HOME_Y ? 8
                                                                                   : snapbox.h < AVH  ? 4
                                                                                                      : 0);
                }
                if (webwin(id))
                    web_size(id);
                snap = 0;
            } else if (dragging && a == W_TAB && q.a == W_TAB && q.id == id)
                web_act(id, W_ORDER, q.k);
            else if (a == MOVE && id == q.id) {
                if (prevwin == id && hw.uptime - prevclick < 370) {
                    max_win(id);
                    prevwin = -1;
                } else {
                    prevwin = id;
                    prevclick = hw.uptime;
                }
            } else if (!dragging && q.a == a && q.k == k && q.id == id)
                act(id, a, k);
        }
        if (up & 1) {
            down.a = dragging = 0;
            dirty = 1;
        }
        return;
    }
    if (q.a == W_PAGE)
        web_mouse(i, e);
    int code = q.a * 701 + q.k + 32768 * i;
    if (code != over) {
        over = code;
        dirty = 1;
    }
}
static void cycle(void) {
    int f = front(), j = -1;
    for (int k = NWINDOW - 1; k >= 0; k--) {
        int i = order[k];
        if (i != f && windows[i].live) {
            j = i;
            if (windows[i].visible)
                break;
        }
    }
    if (j >= 0)
        active_win(j);
}
static void key_to_field(guint sym, int code) {
    int id = key_target();
    /* Plain web keystrokes cause WebKit damage later. Repainting the entire
  * desktop here for every character used to starve the keyboard IPC queue. */
    if (webwin(id) && !editing && !dlg.action && !menu) {
        web_key(id, sym, code, 1);
        return;
    }
    dirty = 1;
    if (dlg.action) {
        if (sym == GDK_KEY_Return)
            act(-1, OK, 0);
        else if ((sym == GDK_KEY_Tab || sym == GDK_KEY_ISO_Left_Tab) && dlg.n) {
            int k = editing ? (dlg.cur + (shift ? dlg.n - 1 : 1)) % dlg.n : 0;
            dlg.cur = k;
            pick_editor(dlg.inputs + k);
            edit_all(editing);
        } else if (editing &&
                   (!dialog_readonly() || sym == GDK_KEY_Left || sym == GDK_KEY_Right ||
                    sym == GDK_KEY_Home || sym == GDK_KEY_End ||
                    (ctrl && (gdk_keyval_to_lower(sym) == 'a' || gdk_keyval_to_lower(sym) == 'c'))))
            edit_key(editing, sym, ctrl, 0);
        return;
    }
    if (menu == 1) {
        shelf_key(sym, &filter);
        return;
    }
    if (menu)
        return;
    if (kind(id) == NOTES)
        note_key(sym);
    else if (kind(id) == STATUS)
        settings_key(sym);
    else if (webwin(id))
        web_key(id, sym, code, 1);
    else if (filewin(id) || id < 0)
        files_key(id < 0 ? DESK : id, sym);
}
const char *launcher_search(void) {
    return filter.value;
}
static void keyboard(Event *e) {
    if (tip) {
        tip = 0;
        dirty = 1;
    }
    hint_at = 0;
    int code = e->code, on = e->down;
    last_time = e->ms;
    /* Track the two sides independently. Modifier release belongs to the
     * keyboard, not to the window that currently has focus. */
    static unsigned char held[256];
    if ((unsigned)code >= COUNT(held))
        return;
    if (code == 58 && on && !held[code]) {
        caps = !caps;
        dirty = 1;
    }
    held[code] = !!on;
    ctrl = held[29] || held[157];
    shift = held[42] || held[54];
    alt = held[56] || held[184];
    modifiers = (ctrl ? GDK_CONTROL_MASK : 0) | (shift ? GDK_SHIFT_MASK : 0) | (alt ? GDK_MOD1_MASK : 0) |
                (caps ? GDK_LOCK_MASK : 0);
    guint sym = aster_symbol(code, shift, caps);
    int id = key_target();
    if (!on) {
        if (!menu && !dlg.action && webwin(id) && !editing && sym)
            web_key(id, sym, code, 0);
        return;
    }
    /* On an integrated pointer, the last guest coordinate can remain on
     * the peek strip indefinitely after the host pointer has left. Keyboard
     * input must reveal the window it targets. Do not un-minimize F12. */
    if (hoverpeek || peek) {
        peek = hoverpeek = 0;
        dirty = 1;
        if (diagnostics)
            fprintf(stderr, "[shell] keyboard ended pointer preview\n");
    }
    web_cancel_context();
    tap.ms = 0;
    /* PS/2 S, independent of Caps Lock. Explicit focus never types into
     * the previously focused field. Ctrl+Esc remains the direct shortcut. */
    if (ctrl && alt && !shift && code == 31 && !menu && !dlg.action && !buttons && !down.a && fullpage < 0) {
        peek = hoverpeek = 0;
        star_focus = dirty = 1;
        if (diagnostics)
            fprintf(stderr, "[shell] star focused\n");
        return;
    }
    if (star_focus) {
        if (menu || dlg.action || fullpage >= 0) {
            star_focus = 0;
            dirty = 1;
        } else if (sym == GDK_KEY_Escape && !ctrl) {
            star_focus = 0;
            dirty = 1;
            if (diagnostics)
                fprintf(stderr, "[shell] star cancelled\n");
            return;
        } else if (!ctrl && !alt &&
                   (sym == GDK_KEY_Return || sym == GDK_KEY_KP_Enter || sym == GDK_KEY_space)) {
            star_focus = 0;
            if (diagnostics)
                fprintf(stderr, "[shell] star activated\n");
            act(-1, STARTER, 0);
            return;
        } else if (!(ctrl && !alt && !shift && sym == GDK_KEY_Escape))
            return;
    }
    if (ctrl && !alt && !shift && sym == GDK_KEY_Escape && !dlg.action && !down.a) {
        if (menu == 1)
            dismiss();
        else {
            dismiss();
            if (fullpage >= 0)
                fullscreen(0);
            act(-1, STARTER, 0);
        }
        return;
    }
    if (sym == GDK_KEY_Escape) {
        if (menu == 9 && !dlg.action) {
            menu = 0;
            dirty = 1;
            return;
        }
        if (files_jobs() && !dlg.action && !menu) {
            zip_cancel();
            files_pointer(DESK, 4, 0, 0);
            return;
        }
        if (menu || dlg.action) {
            dismiss();
            return;
        }
        if (down.a) {
            if (filewin(down.id))
                files_pointer(down.id, 4, 0, 0);
            down.a = dragging = snap = 0;
            dirty = 1;
            return;
        }
        if (id == STATUS && look_dirty()) {
            look_abort();
            return;
        }
        if (files_cancel_selection(id))
            return;
        if (filewin(id) && !editing)
            files_pointer(id, 4, 0, 0);
        if (fullpage >= 0) {
            web_key(id, sym, code, 1);
            fullscreen(0);
            return;
        }
        if (webwin(id)) {
            web_key(id, sym, code, 1);
            return;
        }
        pick_editor(NULL);
        return;
    }
    if (alt && ctrl && code == 11) {
        /* Even an open dialog should not prevent recovery or lose its input. */
        host_action(S_RESOLUTION, 1);
        return;
    }
    if (dlg.action) {
        key_to_field(sym, code);
        return;
    }
    if (alt && ctrl && code == 32) {
        dismiss();
        settings(8); /* Ctrl+Alt+D */
        return;
    }
    if (alt && code == 15) {
        dismiss();
        cycle();
        return;
    }
    if (alt && code == 62) {
        dismiss();
        close_win(id == DESK ? front() : id);
        return;
    }
    if (code >= 59 && code <= 68) {
        dismiss();
        switch (code) {
            case 59: launch(WEB); break;
            case 60:
                if (ctrl && (id < 0 || filewin(id)))
                    files_act(id < 0 ? DESK : id, F_RENAME, 0);
                else
                    launch(FILES);
                break;
            case 61: note_open(NULL); break;
            case 62: launch(MOVIE); break;
            case 63:
                if (webwin(id))
                    web_act(id, W_RELOAD, 0);
                else
                    files_refresh();
                break;
            case 64: launch(STATUS); break;
            case 65: launch(PHOTO); break;
            case 66: launch(BTV); break;
            case 67:
                diagnostics = !diagnostics;
                toast(diagnostics ? "诊断输出已开启" : "诊断输出已关闭");
                break;
            case 68: menu = 5; break;
        }
        return;
    }
    if (code == 88) {
        dismiss();
        peek_desktop();
        return;
    }
    if (code == 87 && webwin(id)) {
        fullscreen(fullpage < 0);
        return;
    }
    if (!menu && !editing && !ctrl && !alt && sym == GDK_KEY_slash && (id == DESK || id < 0)) {
        act(-1, STARTER, 0);
        return;
    }
    if (ctrl && code == 48 && !webwin(id)) {
        dismiss();
        launch(BOARD);
        return;
    }
    if (ctrl && code == 38 && !filewin(id) && !webwin(id)) {
        launch(WEB);
        web_act(front(), W_ADDRESS, 0);
        return;
    }
    if (sym)
        key_to_field(sym, code);
}
/* A resize has a prepare phase and a short commit, not a black interval
 * during bitmap decode. Use a single worker, even during rapid WM drags.
 * UI thread owns the job and the reference to any old immutable pixels.
 * The worker owns a separate Cairo object and never enters GTK or changes
 * live state. A newer hint, changed source or gesture defers the commit. */
typedef struct {
    int w, h, fit, id, reload, done, ready;
    unsigned generation;
    gint64 start;
    GThread *worker;
    char path[512];
    cairo_surface_t *owner, *src, *canvas;
} FutureMode;
static FutureMode *next_mode;
static gpointer prepare_mode(gpointer arg) {
    FutureMode *m = arg;
    if (m->reload)
        m->src = paper_read(m->path, 0);
    gint64 read = g_get_monotonic_time();
    if (m->src && !cairo_surface_status(m->src)) {
        m->canvas = cairo_image_surface_create(CAIRO_FORMAT_RGB24, m->w, m->h);
        if (!cairo_surface_status(m->canvas))
            m->ready =
                raster(m->canvas, m->src, m->fit, m->id == 6 ? "custom" : base(m->path), m->reload, m->start);
    }
    fprintf(stderr, "[stage] %dx%d read_ms=%ld paint_ms=%ld ready=%d\n", m->w, m->h,
            (long)((read - m->start) / 1000), (long)((g_get_monotonic_time() - read) / 1000), m->ready);
    g_atomic_int_set(&m->done, 1);
    return NULL;
}
static void release_mode(void) {
    FutureMode *m = next_mode;
    if (m->worker)
        g_thread_join(m->worker);
    g_clear_pointer(&m->canvas, cairo_surface_destroy);
    g_clear_pointer(&m->src, cairo_surface_destroy);
    g_clear_pointer(&m->owner, cairo_surface_destroy);
    g_free(m);
    next_mode = NULL;
}
void desktop_cancel_mode(void) {
    if (next_mode && g_atomic_int_get(&next_mode->done))
        release_mode();
}
static int mode_failed(void) {
    release_mode();
    toast("未能切换显示模式 · 保留原尺寸");
    return 0;
}
/* Returns -1 for deferred, 0 for rejected, 1 for committed. */
int desktop_mode(int w, int h) {
    if (w == hw.width && h == hw.height)
        return 1;
    if (buttons || hw.buttons || dragging || heldweb >= 0 || down.a || web_input_wait())
        return -1;
    FutureMode *m = next_mode;
    if (!m) {
        if (w * h > hw.width * hw.height && hw.ram_free < 56 + (w * h * 22 >> 20)) {
            toast("内存余量不足 · 请关闭不用的窗口再调高分辨率");
            return 0;
        }
        next_mode = m = g_new0(FutureMode, 1);
        m->w = w;
        m->h = h;
        m->fit = cfg.fit;
        m->id = cfg.wall;
        m->generation = paper_generation;
        m->start = g_get_monotonic_time();
        const char *file = paper_for_output(w, h);
        STR(m->path, file);
        m->reload = !wallpaper || cfg.wall != paper_id || !EQ(file, paper_path);
        if (m->reload) {
            if (cfg.wall == 6) /* personal files are opened on the UI thread only */
                return mode_failed();
        } else {
            m->owner = cairo_surface_reference(wallpaper);
            cairo_surface_flush(wallpaper);
            m->src = cairo_image_surface_create_for_data(
                cairo_image_surface_get_data(wallpaper), cairo_image_surface_get_format(wallpaper),
                cairo_image_surface_get_width(wallpaper), cairo_image_surface_get_height(wallpaper),
                cairo_image_surface_get_stride(wallpaper));
        }
        fprintf(stderr, "[stage] preparing %dx%d, keeping %dx%d live\n", w, h, hw.width, hw.height);
        m->worker = g_thread_try_new("wall", prepare_mode, m, NULL);
        return m->worker ? -1 : mode_failed();
    }
    if (!g_atomic_int_get(&m->done))
        return -1;
    if (w != m->w || h != m->h || m->id != cfg.wall || m->fit != cfg.fit ||
        paper_generation != m->generation) {
        fprintf(stderr, "[stage] dropped stale %dx%d\n", m->w, m->h);
        release_mode();
        return -1;
    }
    if (!m->ready || hw.ram_free < 24 + ((w * h * 4) >> 20))
        return mode_failed();
    cairo_surface_t *a = cairo_image_surface_create(CAIRO_FORMAT_RGB24, w, h);
    cairo_t *c = cairo_create(a);
    int ready = !cairo_surface_status(a) && !cairo_status(c);
    if (!ready || syscall(AS_RESOLUTION, w, h)) {
        int again = ready && errno == EAGAIN;
        cairo_destroy(c);
        cairo_surface_destroy(a);
        return again ? -1 : mode_failed();
    }
    cairo_destroy(cr);
    cairo_surface_destroy(screen);
    cairo_surface_destroy(background);
    screen = a;
    cr = c;
    background = g_steal_pointer(&m->canvas);
    if (m->reload) {
        g_clear_pointer(&wallpaper, cairo_surface_destroy);
        wallpaper = g_steal_pointer(&m->src);
        STR(paper_path, m->path);
        paper_id = m->id;
    }
    cached_fit = m->fit;
    cached_w = w;
    cached_h = h;
    paper_generation++;
    release_mode();
    syscall(AS_QUERY, &hw, sizeof hw, ASTER_INFO_VERSION);
    tip = peek = hoverpeek = snap = hint_at = 0;
    over = -1;
    if (menu && !dlg.action)
        dismiss();
    reflow(-1); /* the new native projection has already been committed */
    fprintf(stderr, "[desk] native=%dx%d logical=%dx%d\n", hw.width, hw.height, MW(), MH());
    return 1;
}
static gboolean run(gpointer data) {
    unsigned ip = hw.ip;
    int nic = hw.nic;
    syscall(AS_QUERY, &hw, sizeof hw, ASTER_INFO_VERSION);
    host_poll();
    if (ip != hw.ip || nic != hw.nic)
        dirty = 1;
    time_t now = time(NULL);
    if (now / 60 != date_min) {
        date_min = now / 60;
        localtime_r(&now, &date);
        dirty = 1;
    }
    if (kind(front()) == STATUS && settings_realtime() && hw.uptime > redraw) {
        redraw = hw.uptime + 1500;
        dirty = 1;
    }
    if (*notice && hw.uptime > until) {
        notice[0] = 0;
        dirty = 1;
    }
    if (hoverpeek && !peek && hw.uptime > peeksince + (cfg.reduce ? 180 : 420))
        peek = dirty = 1;
    if (hint_at && hw.uptime >= hint_at) {
        hint_at = 0;
        if (!buttons && !menu && !dlg.action && fullpage < 0 && (!editing || target().a == STARTER) &&
            hint(target()))
            tip = dirty = 1;
    }
    Event e;
    for (int i = 0; i < 90 && !web_input_wait() && syscall(AS_EVENT, &e) > 0; i++) {
        /* A late clipboard response is only valid while nothing else has
         * been initiated. The Cut/Copy chord's own key-up is not a gesture. */
        if (e.type != 2 || e.down)
            web_input_interrupt();
        if (e.type == 2)
            keyboard(&e);
        else
            input(&e);
        if (e.type == 3)
            break;
    }
    files_tick();
    note_tick();
    zip_tick();
    web_tick();
    site_barrier();
    host_resize();
    frame();
    return G_SOURCE_CONTINUE;
}
int main(void) {
    if (syscall(AS_QUERY, &hw, sizeof hw, ASTER_INFO_VERSION) || hw.width < 800 || hw.height < 600)
        return 1;
    setbuf(stdout, NULL);
    mx = hw.x;
    my = hw.y;
    for (int i = 0; i < NWINDOW; i++)
        order[i] = i, windows[i].kind = -1, windows[i].app = -1, windows[i].selected = -1;
    if (display_start(hw.width, hw.height) < 0)
        return 2;
    g_set_prgname("aster");
    g_set_application_name("Aster");
    if (!gtk_init_check(NULL, NULL)) {
        usleep(300000);
        if (!gtk_init_check(NULL, NULL))
            return 2;
    }
    screen = cairo_image_surface_create(CAIRO_FORMAT_RGB24, hw.width, hw.height);
    background = cairo_image_surface_create(CAIRO_FORMAT_RGB24, hw.width, hw.height);
    cr = cairo_create(screen);
    init_settings();
    set_scale();
    site_load();
    web_boot();
    files_init();
    if (hw.fs_health)
        toast(hw.fs_health == 1 ? "使用可读的一代 · 只读保护，先备份再离线恢复"
                                : "个人卷异常，已锁定写入，请从副本恢复");
    run(NULL);
    fprintf(stderr, "[Aster] desktop ready %dx%d · 0.12.1 Inlet\n", MW(), MH());
    g_timeout_add(13, run, NULL);
    gtk_main();
    return 0;
}
