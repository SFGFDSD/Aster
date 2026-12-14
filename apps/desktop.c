#include "aster.h"
/* Aster · fold. Native compositor with explicit focus, capture, and layers. */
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
static void project_wall(void);
void update_wall(void) {
    if (wallpaper)
        cairo_surface_destroy(wallpaper);
    wallpaper = load_image(cfg.wall == 6 ? cfg.custom : wallfiles[cfg.wall], 2048);
    if (!wallpaper) {
        cfg.wall = 0;
        wallpaper = load_image(wallfiles[0], 1280);
        toast("已回退到内置壁纸");
    }
    project_wall();
}
static void project_wall(void) {
    cairo_t *prior = cr;
    cr = cairo_create(background);
    rect(0, 0, MW(), MH(), 0, 0x102234, 1);
    if (wallpaper) {
        int iw = cairo_image_surface_get_width(wallpaper), ih = cairo_image_surface_get_height(wallpaper);
        double f =
            cfg.fit ? MIN((double)MW() / iw, (double)MH() / ih) : MAX((double)MW() / iw, (double)MH() / ih);
        int w = iw * f + .5, h = ih * f + .5;
        picture(wallpaper, (MW() - w) / 2, (MH() - h) / 2, w, h, 1);
    }
    cairo_destroy(cr);
    cr = prior;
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
    w->w = CLAMP(b.w, wmin, MW());
    w->h = CLAMP(b.h, kind(i) == STATUS ? MIN(557, AVH) : 266, AVH);
    w->x = CLAMP(b.x, 0, MW() - w->w);
    w->y = CLAMP(b.y, HOME_Y, HOME_Y + AVH - w->h);
    dirty = 1;
}
/* Track which half/quarter owns a snapped window. Odd widths use all pixels. */
static Box dock_box(int dock) {
    int right = dock & 2, bottom = dock & 8;
    int x = right ? MW() / 2 : 0;
    int y = bottom ? AVH / 2 : 0;
    return (Box){x, HOME_Y + y, right ? MW() - x : MW() / 2, (dock & 4) ? AVH / 2 : AVH - y};
}
static void reflow(int reload) {
    if (!screen || !cr)
        return;
    display_resize(MW(), MH());
    cairo_identity_matrix(cr);
    cairo_scale(cr, (double)hw.width / MW(), (double)hw.height / MH());
    mx = CLAMP(hw.x * MW() / hw.width, 0, MW() - 1);
    my = CLAMP(hw.y * MH() / hw.height, 0, MH() - 1);
    for (int i = 0; i < NWINDOW; i++) {
        Win *w = windows + i;
        if (!w->live)
            continue;
        Box b = w->full   ? (Box){0, HOME_Y, MW(), AVH}
                : w->dock ? dock_box(w->dock)
                          : (Box){w->x, w->y, w->w, w->h};
        geometry(i, b);
        if (webwin(i))
            web_size(i);
    }
    if (reload || !wallpaper)
        update_wall();
    else
        project_wall();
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
        geometry(i, (Box){0, HOME_Y, MW(), AVH});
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
    Box b = {(MW() - width[k]) / 2 + off, HOME_Y + (AVH - height[k]) / 2 + off, width[k], height[k]};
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
        int y = MH() / 2 - 91 - dlg.n * 34 - add / 2, x = MW() / 2 - 256;
        plate(x, y, 512, 182 + dlg.n * 68 + add);
        label(dlg.title, x + 24, y + 32, 460, 18, 1, INK, -1);
        label(dlg.note, x + 24, y + 72, 463, 13, 0, DIM, -1);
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
        button(OK, 0, dlg.ok, x + 350, b, 138, 38, 1);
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
    int b = cfg.top ? BAR + 9 : MH() - BAR - 9;
    if (menu == 1) {
        int x = 12, y = cfg.top ? b : b - 532;
        plate(x, y, 528, 532);
        logo(x + 34, y + 33, 27, ACCENT);
        label("Aster", x + 60, y + 33, 112, 21, 1, INK, -1);
        label("应用与文件", x + 180, y + 34, 310, 13, 0, DIM, 1);
        edit_field(&filter, x + 22, y + 66, 484, 40, SEARCH, 0, "搜索应用，按回车查找所有文件…");
        int ids[] = {WEB, FILES, NOTES, STATUS, BOARD, PHOTO, MOVIE, BTV, TRASH, HELPICON};
        static const char *aliases[] = {"browser web",
                                        "files explorer",
                                        "notes editor text notepad",
                                        "settings preferences",
                                        "board tasks",
                                        "photos pictures",
                                        "movie video",
                                        "bilibili",
                                        "trash recycle bin",
                                        "help shortcuts keyboard"};
        int cnt = 0;
        for (int i = 0; i < COUNT(ids) + APPCAP; i++) {
            int s = i - COUNT(ids), k = s >= 0 ? SITE_ART(s) : ids[i];
            if (s < 0 && (cfg.hide[0] >> k & 1) && k != STATUS)
                continue;
            if (s >= 0 && (!sites[s].enabled || !(sites[s].place & 2)))
                continue;
            const char *str = s < 0 ? names[k] : sites[s].name;
            if (filter.value[0] && !strcasestr(str, filter.value) &&
                (s >= 0 || !strcasestr(aliases[i], filter.value)))
                continue;
            int off = cnt++ - focus * 5;
            if (off < 0 || off >= 20)
                continue;
            int a = x + 21 + (off % 5) * 98, z = y + 122 + (off / 5) * 86;
            if (hit(a, z, 92, 80))
                rect(a, z, 92, 80, 10, TINT, 1);
            icon(k, a + 27, z + 8, 38);
            label(str, a + 2, z + 63, 88, 13, 0, INK, 0);
            add_hit(s < 0 ? LAUNCH : SITE_RUN, s < 0 ? k : s, a, z, 92, 80);
        }
        if (focus * 5 >= cnt && focus) {
            focus = MAX(0, (cnt - 1) / 5);
            dirty = 1;
        }
        if (cnt == 0)
            label("按回车在文件中搜索", x + 34, y + 210, 460, 15, 0, DIM, 0);
        rect(x + 22, y + 472, 484, 1, 0, LINE, 1);
        button(LAUNCH, STATUS, "设置", x + 22, y + 485, 74, 32, 0);
        button(POWER, 1, "重启", x + 338, y + 485, 74, 32, 0);
        button(POWER, 0, "关机", x + 424, y + 485, 78, 32, 0);
        return;
    }
    if (menu == 2) {
        int x = MW() - 353, y = cfg.top ? b : b - 384;
        plate(x, y, 340, 384);
        paint_calendar(x, y);
    }
    if (menu == 3) {
        int x = MW() - 365, y = cfg.top ? b : b - 266;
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
                           "Esc   取消    ·    仅在被捕获时用主机键释放鼠标"};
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
    if (id == above || above < 0)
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
        for (int j = 12; j >= 2; j -= 3)
            rect(x - j, y - j + 5, W + 2 * j, h + 2 * j, r + j, 0, .062);
    cairo_save(cr);
    path(x, y, W, h, r);
    cairo_clip(cr);
    rect(x, y, W, h, 0, BG, 1);
    rect(x, y, W, CAPTION, 0, PANEL, 1);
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
static int track(int start, int id, int ic, const char *name, int a, int k, int len) {
    int y = cfg.top ? 0 : MH() - BAR, on = inner(id) && id == front();
    if (hit(start, y + 5, len, 44) || on)
        rect(start, y + 5, len, 44, 8, on ? TINT : SOFT, 1);
    if (len >= 68) {
        int compact = len < 87;
        icon(ic, start + (compact ? 5 : 9), y + (compact ? 14 : 12), compact ? 26 : 30);
        label(name, start + (compact ? 35 : 45), y + 27, len - (compact ? 38 : 49), compact ? 12 : 13, on,
              on ? ACCENT : INK, -1);
    } else
        icon(ic, start + (len - 29) / 2, y + 12, 29);
    if (inner(id)) {
        rect(start + 8, y + (cfg.top ? 0 : 51),
             on                    ? len - 16
             : windows[id].visible ? 21
                                   : 7,
             3, 1, on ? ACCENT : DIM, 1);
        if (!windows[id].visible)
            border(start + 4, y + 6, len - 8, 41, 7, DIM, .36);
        if (on) {
            cairo_move_to(cr, start + 5, y + 7);
            cairo_line_to(cr, start + 14, y + 7);
            cairo_line_to(cr, start + 5, y + 16);
            cairo_close_path(cr);
            color(ACCENT, 1);
            cairo_fill(cr);
        }
    } else
        rect(start + 9, y + 43, 8, 2, 0, DIM, .6);
    add_hit(a, k, start, y, len, 54);
    return start + len + 4;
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
static void rail(void) {
    int y = cfg.top ? 0 : MH() - BAR;
    layer = -1;
    rect(0, y, MW(), BAR, 0, PANEL, 1);
    rect(0, y + (cfg.top ? 53 : 0), MW(), 1, 0, LINE, 1);
    add_hit(RAISE, 0, 0, y, MW(), BAR);
    rect(11, y + 8, 97, 38, 7, menu == 1 || hit(11, y + 8, 97, 38) ? TINT : SOFT, 1);
    facet(11, y + 8, 5);
    logo(33, y + 27, 25, ACCENT);
    label("Aster", 51, y + 27, 55, 15, 1, INK, -1);
    add_hit(STARTER, 0, 10, y + 5, 99, 44);
    int count = 0;
    int pinned[] = {WEB, FILES, NOTES, BOARD, STATUS, PHOTO};
    int used[NWINDOW] = {0};
    for (int j = 0; j < COUNT(pinned); j++)
        if (!(cfg.hide[2] >> pinned[j] & 1)) {
            used[pinned[j]] = 1;
            count++;
        }
    for (int i = 0; i < APPCAP; i++)
        if (sites[i].enabled && (sites[i].place & 4)) {
            int j = web_app_running(i);
            if (j >= 0)
                used[j] = 1;
            count++;
        }
    for (int i = 0; i < NWINDOW; i++)
        if (windows[i].live && !used[i])
            count++;
    int overflow = count * 40 > MW() - 403;
    int width = CLAMP((MW() - 412) / MAX(count, 1) - 5, 36, 109), x = 123;
    int end = MW() - 276 - (overflow ? 46 : 0);
    for (int j = 0; j < COUNT(pinned); j++) {
        int k = pinned[j];
        if (!used[k])
            continue;
        x = track(x, windows[k].live ? k : -1, k, names[k], windows[k].live ? TASK : LAUNCH, k, width);
    }
    for (int i = 0; i < APPCAP; i++)
        if (sites[i].enabled && (sites[i].place & 4)) {
            int j = web_app_running(i);
            if (x + width > end)
                break;
            x = track(x, j, SITE_ART(i), sites[i].name, j >= 0 ? TASK : SITE_RUN, j >= 0 ? j : i, width);
        }
    for (int i = 0; i < NWINDOW; i++)
        if (windows[i].live && !used[i] && x + width <= end) {
            Win *w = &windows[i];
            x = track(x, i, w->app >= 0 ? SITE_ART(w->app) : w->kind, w->title, TASK, i, width);
        }
    if (overflow)
        tool(SWITCHER, 0, 8, end + 2, y + 7, 40, 0);
    x = MW() - 265;
    rect(x, y + 14, 1, 26, 0, LINE, 1);
    label(caps ? "ABC" : "abc", x + 10, y + 27, 35, 13, 1, caps ? ACCENT : DIM, 0);
    glyph(14, x + 66, y + 27, DIM);
    dot(x + 73, y + 21, 3, hw.ip ? 0x42cc93 : DANGER, 1);
    glyph(hw.pcm && hw.volume ? 12 : 13, x + 104, y + 26, INK);
    add_hit(FAST, 0, x + 48, y, 84, 54);
    char tm[72];
    display_time(tm, sizeof tm, time(NULL), 0);
    label(tm, x + 123, y + 18, 118, 14, 1, INK, 0);
    FMT(tm, "%04d / %02d / %02d", date.tm_year + 1900, date.tm_mon + 1, date.tm_mday);
    label(tm, x + 125, y + 36, 114, 11, 0, DIM, 0);
    add_hit(CALENDAR, 0, x + 133, y, 114, 54);
    rect(MW() - 10, y + 9, 3, 36, 1, hoverpeek ? ACCENT : LINE, 1);
    add_hit(DESKSHOW, 0, MW() - 17, y, 17, BAR);
}
/* Hover labels are painted by the compositor, never as web content. */
static uint64_t hint_at;
static int tip;
static const char *hint(Region q) {
    switch (q.a) {
        case STARTER: return "应用与搜索";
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
    if (!tip || menu || dlg.action || fullpage >= 0 || *notice || hoverpeek || buttons || editing)
        return;
    Region q = target();
    const char *s = hint(q);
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
    if (!dirty && !tip && webwin(id) && page == (1 << id) && !menu && !dlg.action && !*notice && !peek &&
        !dragging && !files_jobs()) {
        Tab *t = view_for(id);
        Box b = wb(id);
        if (!web_overlay(id) && t && t->ready && !t->error && !t->home && b.w == t->w && b.h == t->h) {
            if (!density() && web_present(t, b.x, b.y))
                return;
            /* Scale only the changed region, preserving the same coordinate transform
    and bilinear source origin as in the full desktop compositor. */
            if (density() && t->frame && t->update.w > 0 && t->update.h > 0) {
                Box u = t->update;
                int a = MAX(0, u.x - 2), d = MAX(0, u.y - 2), w = MIN(t->w, u.x + u.w + 2) - a,
                    h = MIN(t->h, u.y + u.h + 2) - d;
                if (w > 0 && h > 0) {
                    CLIP(b.x + a, b.y + d, w, h);
                    web_composite(t, b.x, b.y);
                    ENDCLIP;
                    cairo_surface_flush(screen);
                    int x = (b.x + a) * hw.width / MW(), y = (b.y + d) * hw.height / MH();
                    int r = MIN(hw.width, (b.x + a + w) * hw.width / MW() + 1),
                        z = MIN(hw.height, (b.y + d + h) * hw.height / MH() + 1);
                    int stride = cairo_image_surface_get_stride(screen) / 4;
                    syscall(AS_PRESENT, (uint32_t *)cairo_image_surface_get_data(screen) + y * stride + x,
                            stride, x, y, r - x, z - y);
                    return;
                }
            }
        }
    }
    dirty = 0;
    nregions = 0;
    if (fullpage >= 0) {
        layer = fullpage;
        paint_web(fullpage);
    } else {
        cairo_set_source_surface(cr, background, 0, 0);
        cairo_paint(cr);
        layer = DESK;
        paint_files(DESK);
        if (!peek)
            for (int i = 0; i < NWINDOW; i++)
                render_win(order[i], id);
        rail();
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
    return dlg.action == CANCEL || dlg.action == S_VOLUMEINFO || dlg.action == S_PERM_OK ||
           dlg.action == F_DEFLINK || dlg.action == W_LOCAL || dlg.action == SITE_SWITCH ||
           dlg.action == SITE_UPDATE_OK || dlg.action == SITE_REMOVE || dlg.action == S_SNAP_OK ||
           dlg.action == W_APPDATA;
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
                focus = 0;
                edit_set(&filter, "", 0);
                pick_editor(&filter);
            }
            break;
        case SWITCHER:
            popup(-1, 270);
            for (int i = NWINDOW - 1; i >= 0; i--) {
                int j = order[i];
                if (windows[j].live)
                    entry(RETURNTO, j, windows[j].title);
            }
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
            if (!note_close() || site_shutdown(k))
                return;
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
            int l = mx<11, r = mx> MW() - 12, t = my < HOME_Y + 10, bot = my >= HOME_Y + AVH - 11;
            if (l || r) {
                snap = 2;
                snapbox = dock_box((r ? 2 : 1) | (t ? 4 : bot ? 8 : 0));
            } else if (t) {
                snap = 1;
                snapbox = (Box){0, HOME_Y, MW(), AVH};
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
    if (press)
        web_cancel_context();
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
            focus = CLAMP(focus + n, 0, 3);
            dirty = 1;
            return;
        }
        if (menu)
            return;
        if (q.a == W_PAGE) {
            Event ev = *e;
            ev.delta = n > 0 ? 1 : -1;
            for (int k = 0; k < MIN(8, abs(n)); k++)
                web_mouse(i, &ev);
            return;
        }
        if (filewin(i))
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
            start_field(q);
            return;
        }
        if (q.a == N_BODY) {
            note_pointer(shift, 0);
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
                                                 : (snapbox.x ? 2 : 1) | (snapbox.y > HOME_Y ? 8
                                                                          : snapbox.h < AVH  ? 4
                                                                                             : 0);
                }
                if (webwin(id))
                    web_size(id);
                snap = 0;
            } else if (dragging && a == W_TAB && q.a == W_TAB && q.id == id)
                web_act(id, W_ORDER, q.k);
            else if (a == MOVE && id == q.id) {
                if (prevwin == id && hw.uptime - prevclick < 370)
                    max_win(id);
                prevwin = id;
                prevclick = hw.uptime;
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
        else if (sym == GDK_KEY_Tab && dlg.n)
            act(-1, EDIT_DLG, (dlg.cur + 1) % dlg.n);
        else if (editing && (!dialog_readonly() ||
                             (ctrl && (gdk_keyval_to_lower(sym) == 'a' || gdk_keyval_to_lower(sym) == 'c'))))
            edit_key(editing, sym, ctrl, 0);
        return;
    }
    if (menu == 1) {
        if (sym == GDK_KEY_Return) {
            dismiss();
            files_act(-1, F_GLOBAL, 0);
        } else {
            edit_key(&filter, sym, ctrl, 0);
            focus = 0;
        }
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
    web_cancel_context();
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
/* Allocate the next canvas before committing the new scan-out mode. Never
 * destroy live application surfaces to discover that a change is impossible.
 * Returns -1 for deferred, 0 for rejected, 1 for committed. */
int desktop_mode(int w, int h) {
    if (w == hw.width && h == hw.height)
        return 1;
    if (buttons || hw.buttons || dragging || heldweb >= 0 || down.a || web_input_wait())
        return -1;
    if (w * h > hw.width * hw.height && hw.ram_free < 56 + (w * h * 22 >> 20)) {
        toast("内存余量不足 · 请关闭不用的窗口再调高分辨率");
        return 0;
    }
    cairo_surface_t *a = cairo_image_surface_create(CAIRO_FORMAT_RGB24, w, h);
    cairo_surface_t *b = cairo_image_surface_create(CAIRO_FORMAT_RGB24, w, h);
    cairo_t *c = cairo_create(a);
    int ready = !cairo_surface_status(a) && !cairo_surface_status(b) && !cairo_status(c);
    if (!ready || syscall(AS_RESOLUTION, w, h)) {
        int again = ready && errno == EAGAIN;
        cairo_destroy(c);
        cairo_surface_destroy(a);
        cairo_surface_destroy(b);
        if (!again)
            toast("未能切换显示模式 · 保留原尺寸");
        return again ? -1 : 0;
    }
    cairo_destroy(cr);
    cairo_surface_destroy(screen);
    cairo_surface_destroy(background);
    screen = a;
    background = b;
    cr = c;
    syscall(AS_QUERY, &hw, sizeof hw, ASTER_INFO_VERSION);
    tip = peek = hoverpeek = snap = hint_at = 0;
    over = -1;
    if (menu && !dlg.action)
        dismiss();
    reflow(0);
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
    if (kind(front()) == STATUS && hw.uptime > redraw) {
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
        if (!buttons && !menu && !dlg.action && fullpage < 0 && !editing && hint(target()))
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
    if (display_start(MW(), MH()) < 0)
        return 2;
    g_set_prgname("aster");
    g_set_application_name("Aster");
    if (!gtk_init_check(NULL, NULL)) {
        usleep(300000);
        if (!gtk_init_check(NULL, NULL))
            return 2;
    }
    screen = cairo_image_surface_create(CAIRO_FORMAT_RGB24, MW(), MH());
    background = cairo_image_surface_create(CAIRO_FORMAT_RGB24, MW(), MH());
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
    fprintf(stderr, "[Aster] desktop ready %dx%d · 0.10.1 Fold\n", MW(), MH());
    g_timeout_add(13, run, NULL);
    gtk_main();
    return 0;
}
