#include "aster.h"
/* Aster window manager. The root buffer, z-order, decorations, popovers,
 * keyboard focus, damage and the native applications all live here. */
Win windows[NWINDOW];
int order[NWINDOW] = {WEB, FILES, NOTES, PHOTO, STATUS, BOARD};
int dirty = 1, page_dirty, menu, mode, focus, mx, my, buttons, fullpage;
char *names[] = {"浏览器", "文件", "便笺", "照片", "系统设置", "星板", "视频", "B 站视频", "电源"};
Info hw;
cairo_t *cr;
cairo_surface_t *wallpaper;
GdkModifierType modifiers;
guint last_time;
static cairo_surface_t *screen, *background;
static int dragging = -1, dx, dy, held = -1, over = -1, barhover = -1, hand = -1;
static const int dock[] = {WEB, FILES, NOTES, BOARD, MOVIE, PHOTO, BTV, STATUS};
static int dockleft, docktop;
static char notice[300], clipboard[32768];
static uint64_t until, previous;
static int have_ui, minute = -1;
static struct tm date;
static int ctrl, shift, alt, caps;
static void frame(void);
static const char *weekday[] = {"日", "一", "二", "三", "四", "五", "六"};
void toast(const char *s) {
    g_strlcpy(notice, s, sizeof notice);
    until = hw.uptime + 2600;
    dirty = 1;
}
static int is_ctrl(void) {
    return ctrl != 0;
}
void edit_set(Editor *ed, const char *s, int all) {
    g_strlcpy(ed->value, s, sizeof ed->value);
    ed->cursor = strlen(ed->value);
    ed->select = all;
    ed->offset = 0;
}
static void insert(Editor *ed, const char *s) {
    int n = strlen(s);
    if (n + strlen(ed->value) >= sizeof ed->value)
        return;
    char *p = ed->value + ed->cursor;
    memmove(p + n, p, strlen(p) + 1);
    memcpy(p, s, n);
    ed->cursor += n;
}
int edit_key(Editor *ed, guint sym, int ct, int multiline) {
    char *b = ed->value;
    int end = strlen(b), p = CLAMP(ed->cursor, 0, end);
    if (ct) {
        if (sym == 'a' || sym == 'A') {
            ed->cursor = end;
            ed->select = 1;
            return 0;
        }
        if (sym == 'c' || sym == 'C' || sym == 'x' || sym == 'X') {
            if (ed->select) {
                g_strlcpy(clipboard, b, sizeof clipboard);
                if (sym == 'x' || sym == 'X') {
                    edit_set(ed, "", 0);
                    return 1;
                }
            }
            return 0;
        }
        if (sym == 'v' || sym == 'V') {
            if (ed->select)
                edit_set(ed, "", 0);
            if (!multiline) {
                char *nl = strchr(clipboard, '\n');
                if (nl)
                    *nl = 0;
            }
            insert(ed, clipboard);
            return 1;
        }
        return 0;
    }
    if (sym == GDK_KEY_Left || sym == GDK_KEY_Right || sym == GDK_KEY_Home || sym == GDK_KEY_End) {
        if (sym == GDK_KEY_Home || (ed->select && sym == GDK_KEY_Left))
            p = 0;
        else if (sym == GDK_KEY_End || ed->select)
            p = end;
        else if (sym == GDK_KEY_Left && p)
            p = g_utf8_prev_char(b + p) - b;
        else if (sym == GDK_KEY_Right && p < end)
            p = g_utf8_next_char(b + p) - b;
        ed->cursor = p;
        ed->select = 0;
        return 0;
    }
    int back = sym == GDK_KEY_BackSpace, del = sym == GDK_KEY_Delete;
    gunichar ch = gdk_keyval_to_unicode(sym);
    if (multiline && sym == GDK_KEY_Return)
        ch = '\n';
    if (!back && !del && !(multiline && ch == '\n') && (ch < 32 || ch == 127))
        return 0;
    if (ed->select) {
        edit_set(ed, "", 0);
        if (back || del)
            return 1;
    }
    if (back && p) {
        int k = g_utf8_prev_char(b + p) - b;
        memmove(b + k, b + p, end - p + 1);
        ed->cursor = k;
        return 1;
    }
    if (del && p < end) {
        char *next = g_utf8_next_char(b + p);
        memmove(b + p, next, strlen(next) + 1);
        return 1;
    }
    if (back || del)
        return 0;
    char encoded[8] = {0};
    g_unichar_to_utf8(ch, encoded);
    insert(ed, encoded);
    return 1;
}
void edit_draw(Editor *ed, int x, int y, int w, int size) {
    int pos = CLAMP(ed->cursor, 0, (int)strlen(ed->value));
    char save = ed->value[pos];
    ed->value[pos] = 0;
    int width = measure(ed->value, size, 0);
    ed->value[pos] = save;
    int total = measure(ed->value, size, 0);
    int k = ed->select ? 0 : MAX(0, width - w + 5);
    cairo_save(cr);
    path(x - 1, y - size, w + 3, 2 * size, 0);
    cairo_clip(cr);
    if (ed->select && total)
        rect(x, y - size / 2 - 4, MIN(total + 3, w), size + 8, 3, 0xd9d8ff, 1);
    label(ed->value, x - k, y, MAX(total + 5, w), size, 0, INK, -1);
    if (!ed->select || !total)
        rect(x + width - k, y - size / 2 - 3, 2, size + 6, 1, ACCENT, 1);
    cairo_restore(cr);
}
int front(void) {
    for (int j = NWINDOW - 1; j >= 0; j--)
        if (windows[order[j]].visible)
            return order[j];
    return -1;
}
static void bounds(Win *w, int x, int y, int width, int height) {
    w->x = x;
    w->y = y;
    w->w = width;
    w->h = height;
}
static void setup(void) {
    int W = MW(), H = MH();
    int ww = MIN(W - 36, 1042), wh = MIN(H - 133, 686);
    bounds(windows + WEB, (W - ww) / 2, 44, ww, wh);
    ww = MIN(W - 65, 752);
    wh = MIN(H - 156, 466);
    bounds(windows + FILES, (W - ww) / 2 - 24, (H - wh) / 2 - 19, ww, wh);
    ww = MIN(W - 75, 604);
    wh = MIN(H - 154, 479);
    bounds(windows + NOTES, (W - ww) / 2 + 34, (H - wh) / 2 - 10, ww, wh);
    ww = MIN(W - 30, 832);
    wh = MIN(H - 135, 566);
    bounds(windows + PHOTO, (W - ww) / 2, (H - wh) / 2 - 20, ww, wh);
    bounds(windows + STATUS, W - 410, 47, 392, 430);
    ww = MIN(W - 38, 794);
    wh = MIN(H - 142, 510);
    bounds(windows + BOARD, (W - ww) / 2, (H - wh) / 2 - 17, ww, wh);
    dockleft = (W - (COUNT(dock) * 62 + 26)) / 2;
    docktop = H - 87;
}
void fullscreen(int enable) {
    if (fullpage == enable)
        return;
    fullpage = enable;
    focus = 0;
    menu = 0;
    web_size();
    dirty = 1;
}
void max_win(int id) {
    if (id < 0 || id == STATUS)
        return;
    Win *w = &windows[id];
    if (!w->full) {
        w->saved = (Box){w->x, w->y, w->w, w->h};
        bounds(w, 0, BAR, MW(), MH() - BAR);
        w->full = 1;
    } else {
        Box b = w->saved;
        bounds(w, b.x, b.y, b.w, b.h);
        w->full = 0;
    }
    if (id == WEB || id == BOARD)
        web_size();
    dirty = 1;
}
void show(int id) {
    if (id < 0 || id >= NWINDOW)
        return;
    if (fullpage && id != WEB)
        fullscreen(0);
    for (int i = 0; i < NWINDOW; i++)
        if (order[i] == id) {
            memmove(order + i, order + i + 1, (NWINDOW - i - 1) * sizeof(int));
            break;
        }
    order[NWINDOW - 1] = id;
    windows[id].visible = 1;
    if (id == FILES)
        files_refresh();
    if (id == WEB)
        web_size();
    if (id == BOARD)
        board_start();
    focus = id == NOTES ? 3 : 0;
    dirty = 1;
    menu = 0;
}
static void minimise(int id) {
    if (id < 0)
        return;
    if (id == WEB)
        fullscreen(0);
    windows[id].visible = 0;
    focus = 0;
    menu = 0;
    dirty = 1;
}
void close_win(int id) {
    if (id < 0)
        return;
    minimise(id);
    if (id == WEB && tab->view) {
        while (tabcount > 1)
            web_close(tabno);
        web_close(tabno);
    }
}
void launch(int id) {
    menu = 0;
    focus = 0;
    if (id == BTV)
        web_open(BILI, 0);
    else if (id == MOVIE)
        web_open(FILM, 0);
    else if (id == EXIT)
        menu = 3;
    else
        show(id);
    dirty = 1;
}
static void shadow(Win *w) {
    int x = w->x, y = w->y, W = w->w, H = w->h;
    for (int i = 16; i >= 2; i -= 3) {
        double a = (18 - i) * .004;
        rect(x - i, y - i + 7, W + 2 * i, H + 2 * i, 17 + i, 0x0f112f, a);
    }
    rect(x - 1, y + 3, W + 2, H + 2, 16, 0x15203c, .18);
}
static void controls(Win *w, int id) {
    int x = w->x, y = w->y;
    unsigned colors[] = {0xf46970, 0xffba53, 0x49bf94};
    for (int i = 0; i < 3; i++) {
        int a = x + 20 + i * 21, b = y + 23;
        if (id == STATUS && i == 2)
            continue;
        int hv = hit(a - 9, b - 9, 18, 18);
        dot(a, b, 6.45, front() == id || hv ? colors[i] : 0xbcc2d2, 1);
        if (hv) {
            cairo_save(cr);
            cairo_translate(cr, a, b);
            cairo_scale(cr, .51, .51);
            glyph(i, 0, 0, 0x572b46);
            cairo_restore(cr);
        }
    }
}
static void window(int id) {
    Win *w = windows + id;
    if (!w->visible)
        return;
    if (!w->full)
        shadow(w);
    int r = w->full ? 0 : 16;
    cairo_save(cr);
    path(w->x, w->y, w->w, w->h, r);
    cairo_clip(cr);
    color(WHITE, 1);
    cairo_paint(cr);
    switch (id) {
        case WEB: paint_web(w); break;
        case FILES: paint_files(w); break;
        case NOTES: paint_notes(w); break;
        case PHOTO: paint_photo(w); break;
        case STATUS: paint_status(w); break;
        case BOARD: paint_board(w); break;
    }
    controls(w, id);
    cairo_restore(cr);
    if (r)
        border(w->x, w->y, w->w, w->h, r, WHITE, .56);
}
static void backdrop(void) {
    int W = MW(), H = MH();
    cairo_set_source_surface(cr, background, 0, 0);
    cairo_paint(cr);
    char b[96];
    int x = W / 15, y = H / 5 + 4;
    snprintf(b, sizeof b, "%02d:%02d", date.tm_hour, date.tm_min);
    label(b, x - 4, y + 2, 395, 82, 0, 0x45467e, -1);
    label(b, x - 5, y, 395, 82, 0, WHITE, -1);
    snprintf(b, sizeof b, "%d 月 %d 日    星期%s", date.tm_mon + 1, date.tm_mday, weekday[date.tm_wday]);
    label(b, x + 4, y + 72, 290, 19, 0, WHITE, -1);
    const int ids[] = {FILES, MOVIE};
    const char *title[] = {"个人文档", "Orbit.mp4"};
    for (int i = 0; i < 2; i++) {
        int px = W - 106, py = 61 + i * 100;
        if (hit(px, py, 88, 88)) {
            rect(px, py, 88, 88, 13, WHITE, .15);
            border(px, py, 88, 88, 13, WHITE, .24);
        }
        icon(ids[i], px + 20, py + 5, 48);
        int width = measure(title[i], 13, 1) + 17;
        rect(px + (88 - width) / 2, py + 58, width, 22, 8, 0x221f49, .46);
        label(title[i], px, py + 69, 88, 13, 1, WHITE, 0);
    }
}
static void topbar(void) {
    int W = MW(), id = front();
    rect(0, 0, W, BAR, 0, 0x151933, .55);
    rect(0, BAR - 1, W, 1, 0, WHITE, .105);
    if (hit(8, 3, 99, 28) || menu == 1)
        rect(8, 3, 99, 28, 8, WHITE, .14);
    logo(27, 17, 22, WHITE);
    label("Aster", 46, 17, 61, 16, 1, WHITE, -1);
    label(id < 0 ? "桌面" : names[id], 119, 17, 83, 14, 1, WHITE, -1);
    const char *l[] = {"应用", "窗口", "帮助"};
    for (int i = 0; i < 3; i++) {
        int x = 211 + 57 * i;
        if (hit(x, 3, 52, 28))
            rect(x, 3, 52, 28, 8, WHITE, .12);
        label(l[i], x, 17, 52, 14, 0, 0xe5e7ff, 0);
    }
    if (hit(W - 298, 3, 83, 28) || id == STATUS)
        rect(W - 298, 3, 83, 28, 7, WHITE, .12);
    glyph(hw.volume ? 12 : 13, W - 276, 17, WHITE);
    glyph(14, W - 237, 16, WHITE);
    dot(W - 230, 22, 3.1, hw.ip ? 0x72f1d5 : 0xffb075, 1);
    char z[90];
    snprintf(z, sizeof z, "%d月%d日  周%s   %02d:%02d", date.tm_mon + 1, date.tm_mday, weekday[date.tm_wday],
             date.tm_hour, date.tm_min);
    label(z, W - 218, 17, 172, 13, 0, WHITE, 0);
    glyph(15, W - 26, 17, WHITE);
}
static int dockvisible(void) {
    int id = front();
    return id < 0 || (!windows[id].full && !fullpage);
}
static void paint_dock(void) {
    int n = COUNT(dock), w = n * 62 + 26, x = dockleft, y = docktop;
    rect(x - 4, y + 4, w + 8, 76, 26, 0x0a1025, .18);
    rect(x, y, w, 72, 23, 0x151932, .7);
    rect(x + 1, y + 1, w - 2, 70, 22, 0xbac5ff, .14);
    border(x, y, w, 72, 23, WHITE, .37);
    for (int i = 0; i < n; i++) {
        int id = dock[i], cx = x + 43 + 62 * i;
        int hot = i == over;
        if (id == STATUS)
            rect(cx - 31, y + 17, 1, 39, 0, WHITE, .18);
        if (hot) {
            int t = measure(names[id], 13, 1) + 28;
            rect(cx - t / 2, y - 43, t, 28, 9, 0x161935, .9);
            border(cx - t / 2, y - 43, t, 28, 9, WHITE, .23);
            label(names[id], cx - t / 2, y - 29, t, 13, 1, WHITE, 0);
        }
        int sz = hot ? 54 : 46;
        icon(id, cx - sz / 2, y + 34 - sz / 2 - (hot ? 4 : 0), sz);
        if (id < NWINDOW && windows[id].visible)
            dot(cx, y + 63, 2.25, WHITE, 1);
    }
}
static const char *help[] = {"Ctrl B     星板",      "F1          浏览器",   "F2          个人文档",
                             "F3          新建文档", "F4          本地视频", "F8          B 站视频",
                             "Ctrl M    视频原尺寸", "F9          媒体日志", "F11        全屏浏览",
                             "Alt Tab    切换窗口",  "Esc         返回"};
static const char *winmenu[] = {"最小化", "最大化 / 还原", "切换窗口", "关闭窗口"};
static const int launcher[] = {WEB, FILES, NOTES, BOARD, MOVIE, BTV, PHOTO, STATUS, EXIT};
static void panel(void) {
    int W = MW(), H = MH();
    if (!menu)
        return;
    if (menu == 2) {
        web_popup();
        return;
    }
    if (menu == 3 || menu == 4) {
        int x = (W - 360) / 2, y = (H - 170) / 2;
        rect(0, 0, W, H, 0, 0x0d1334, .3);
        rect(x, y, 360, 170, 19, WHITE, 1);
        label(menu == 4 ? "要重新启动 Aster 吗？" : "要关闭 Aster 吗？", x + 25, y + 36, 310, 19, 1, INK, 0);
        label("请先保存打开的文档。", x + 23, y + 76, 314, 14, 0, DIM, 0);
        btn("取消", x + 23, y + 110, 148, 38, 0);
        btn(menu == 4 ? "重新启动" : "关机", x + 189, y + 110, 148, 38, 2);
        return;
    }
    int x = menu == 5   ? 312
            : menu == 6 ? 255
                        : 12,
        y = 39,
        number = menu == 1   ? COUNT(launcher)
                 : menu == 5 ? COUNT(help)
                             : COUNT(winmenu),
        h = number * 39 + 16;
    rect(x - 2, y + 3, 228, h + 4, 16, INK, .18);
    rect(x, y, 224, h, 15, 0xfdfdff, .995);
    for (int i = 0; i < number; i++) {
        int a = y + 8 + i * 39;
        if (hit(x + 6, a, 212, 39) && menu != 5)
            rect(x + 6, a, 212, 39, 9, 0xe7e6fd, 1);
        if (menu == 1) {
            icon(launcher[i], x + 18, a + 7, 25);
            label(names[launcher[i]], x + 56, a + 19, 150, 14, 0, INK, -1);
        } else
            label(menu == 5 ? help[i] : winmenu[i], x + 23, a + 19, 192, 14, 0, INK, -1);
    }
}
static void cycle(void) {
    int id = front();
    if (id < 0)
        return;
    for (int j = 0; j < NWINDOW; j++)
        if (windows[order[j]].visible) {
            show(order[j]);
            break;
        }
}
static void click_menu(void) {
    int m = menu;
    menu = 0;
    dirty = 1;
    if (m == 2) {
        web_menu_click();
        return;
    }
    if (m == 3 || m == 4) {
        if (hit(MW() / 2 + 9, MH() / 2 + 25, 148, 38)) {
            sync();
            syscall(AS_POWER, m == 4);
        }
        return;
    }
    int j = (my - 47) / 39;
    if (m == 1 && hit(12, 47, 224, COUNT(launcher) * 39))
        launch(launcher[j]);
    if (m == 6 && hit(255, 47, 224, COUNT(winmenu) * 39)) {
        int id = front();
        if (j == 0)
            minimise(id);
        if (j == 1)
            max_win(id);
        if (j == 2)
            cycle();
        if (j == 3)
            close_win(id);
    }
}
static void present(cairo_surface_t *s, int x, int y, int w, int h) {
    cairo_surface_flush(s);
    syscall(AS_PRESENT, cairo_image_surface_get_data(s), cairo_image_surface_get_stride(s) / 4, x, y, w, h);
}
static void frame(void) {
    int page = page_dirty;
    page_dirty = 0;
    if (!dirty && page == (1 << BOARD) && front() == BOARD && !menu && !notice[0] && board.ready &&
        !board.error) {
        Win *w = windows + BOARD;
        if (web_present(&board, w->x + 1, w->y + 46))
            return;
    }
    if (!dirty && page == 1 && front() == WEB && !menu && !notice[0] && tab->ready && !tab->error &&
        tab->w == fw() && tab->h == fh()) {
        if (web_present(tab, fx(), fy()))
            return;
    }
    if (!dirty && !page)
        return;
    dirty = 0;
    if (fullpage) {
        paint_web(windows + WEB);
    } else {
        backdrop();
        for (int j = 0; j < NWINDOW; j++)
            window(order[j]);
        topbar();
        if (dockvisible())
            paint_dock();
    }
    panel();
    if (*notice) {
        int l = MIN(measure(notice, 14, 1) + 44, MW() - 40), y = MH() - (dockvisible() ? 145 : 66);
        rect((MW() - l) / 2, y, l, 40, 13, 0x171d37, .95);
        border((MW() - l) / 2, y, l, 40, 13, WHITE, .2);
        label(notice, (MW() - l) / 2 + 14, y + 20, l - 28, 14, 1, WHITE, 0);
    }
    present(screen, 0, 0, MW(), MH());
}
static int getover(void) {
    if (!dockvisible() || fullpage || !hit(dockleft + 12, docktop, COUNT(dock) * 62, 73))
        return -1;
    return (mx - dockleft - 12) / 62;
}
static void input(Event *e) {
    int old = buttons;
    mx = e->x;
    my = e->y;
    buttons = e->buttons;
    int pressed = (buttons & 1) && !(old & 1);
    int release = !(buttons & 1) && (old & 1);
    int hover = getover(), bar = my < BAR ? mx / 42 : -1;
    if (hover != over || bar != barhover) {
        over = hover;
        barhover = bar;
        dirty = 1;
    }
    if (release)
        dragging = -1;
    if (pressed && menu) {
        click_menu();
        return;
    }
    if (menu) {
        if (my / 18 != hand)
            dirty = 1;
        hand = my / 18;
        return;
    }
    if (dragging >= 0 && (buttons & 1)) {
        Win *w = &windows[dragging];
        w->x = CLAMP(mx - dx, 0, MW() - w->w);
        w->y = CLAMP(my - dy, BAR, MAX(BAR, MH() - w->h));
        dirty = 1;
        return;
    }
    if (fullpage) {
        web_mouse(mx, my, e);
        return;
    }
    if (over >= 0) {
        if (pressed) {
            int id = dock[over];
            if (id < NWINDOW && front() == id)
                minimise(id);
            else
                launch(id);
        }
        return;
    }
    if (my < BAR) {
        if (pressed) {
            if (mx < 107 || inside(mx, my, 208, 0, 58, BAR))
                menu = 1;
            else if (mx >= MW() - 50)
                menu = 3;
            else if (mx >= MW() - 304) {
                if (front() == STATUS)
                    minimise(STATUS);
                else
                    show(STATUS);
            } else if (mx > 322)
                menu = 5;
            else
                menu = 6;
            dirty = 1;
        }
        return;
    }
    if (held >= 0 && release) {
        int id = held;
        held = -1;
        if (id == WEB) {
            web_mouse(mx - windows[WEB].x, my - windows[WEB].y, e);
            return;
        }
    }
    for (int j = NWINDOW - 1; j >= 0; j--) {
        int id = order[j];
        Win *w = windows + id;
        if (!w->visible || !hit(w->x, w->y, w->w, w->h))
            continue;
        int x = mx - w->x, y = my - w->y;
        if (pressed) {
            if (front() != id)
                show(id);
            held = id;
            dirty = 1;
            if (y < 38 && y >= 7 && x >= 10 && x < 73) {
                int k = (x - 10) / 21;
                if (k == 0)
                    close_win(id);
                if (k == 1)
                    minimise(id);
                if (k == 2)
                    max_win(id);
                held = -1;
                return;
            }
            int drag_area = id == WEB ? x > 89 + MIN(210, (w->w - 196) / MAX(1, tabcount)) * tabcount + 36
                                      : x < w->w - 148;
            if (y < 40 && drag_area) {
                if (hw.uptime - previous < 320)
                    max_win(id);
                else if (!w->full)
                    dragging = id, dx = x, dy = y;
                previous = hw.uptime;
                held = -1;
                return;
            }
        }
        if (id == WEB) {
            if (front() == WEB)
                web_mouse(x, y, e);
        } else if (id == BOARD) {
            if (front() == BOARD)
                board_mouse(x, y, e);
        } else {
            app_mouse(id, x, y, e);
            if (id == FILES && my / 20 != hand)
                dirty = 1;
            hand = my / 20;
        }
        return;
    }
    if (pressed) {
        if (hit(MW() - 106, 61, 88, 88))
            launch(FILES);
        else if (hit(MW() - 106, 161, 88, 88))
            launch(MOVIE);
        else
            focus = 0, dirty = 1;
    }
}
static void keyboard(Event *e) {
    int code = e->code, on = e->down;
    if (code == 29 || code == 157)
        ctrl = on;
    if (code == 42 || code == 54)
        shift = on;
    if (code == 56 || code == 184)
        alt = on;
    if (code == 58 && on)
        caps = !caps;
    modifiers = (ctrl ? GDK_CONTROL_MASK : 0) | (shift ? GDK_SHIFT_MASK : 0) | (alt ? GDK_MOD1_MASK : 0);
    last_time = e->ms;
    guint sym = aster_symbol(code, shift, caps);
    int id = front();
    if (!on) {
        if ((id == WEB || id == BOARD) && !focus && !menu && sym)
            web_key(sym, code, 0);
        return;
    }
    if (sym == GDK_KEY_Escape) {
        if (menu)
            menu = 0;
        else if (focus == 1) {
            focus = 0;
            edit_set(&address, strcmp(tab->uri, START) ? tab->uri : "", 0);
        } else if (fullpage) {
            web_key(sym, code, 1);
            fullscreen(0);
        } else if (id == WEB)
            web_key(sym, code, 1);
        else
            minimise(id);
        dirty = 1;
        return;
    }
    if (alt && code == 15) {
        cycle();
        return;
    }
    if (alt && code == 62) {
        close_win(id);
        return;
    }
    if (menu == 3 || menu == 4) {
        if (sym == GDK_KEY_Return) {
            sync();
            syscall(AS_POWER, menu == 4);
        }
        return;
    }
    if (code >= 59 && code <= 68) {
        switch (code) {
            case 59: show(WEB); break;
            case 60: show(FILES); break;
            case 61: note_open(NULL); break;
            case 62: launch(MOVIE); break;
            case 63:
                if (id == WEB)
                    web_refresh();
                else if (id == BOARD)
                    board_start();
                else
                    files_refresh();
                break;
            case 64: show(STATUS); break;
            case 65: launch(PHOTO); break;
            case 66: launch(BTV); break;
            case 67:
                diagnostics = !diagnostics;
                toast(diagnostics ? "媒体日志已开启 · COM1" : "媒体日志已关闭");
                break;
            case 68:
                menu = 5;
                dirty = 1;
                break;
        }
        return;
    }
    if (code == 87 && id == WEB) {
        fullscreen(!fullpage);
        return;
    }
    if (code == 88) {
        if (fullpage)
            fullscreen(0);
        menu = 0;
        focus = 0;
        for (int i = 0; i < NWINDOW; i++)
            windows[i].visible = 0;
        dirty = 1;
        return;
    }
    if (ctrl && code == 48) {
        show(BOARD);
        return;
    }
    if (id == BOARD && sym) {
        web_key(sym, code, on);
        return;
    }
    if (ctrl && code == 38) {
        show(WEB);
        if (fullpage)
            fullscreen(0);
        web_shortcut(9);
        return;
    }
    if (id == WEB) {
        if (ctrl) {
            switch (code) {
                case 20: web_open(START, 1); return;
                case 17: web_close(tabno); return;
                case 19: web_refresh(); return;
                case 32: web_shortcut(4); return;
                case 50: web_shortcut(10); return;
                case 12: web_shortcut(6); return;
                case 13: web_shortcut(7); return;
                case 11: web_shortcut(8); return;
                case 15:
                    for (int i = 1; i <= MAXTABS; i++)
                        if (tabs[(tabno + i) % MAXTABS].view) {
                            web_select((tabno + i) % MAXTABS);
                            break;
                        }
                    return;
            }
        }
        if (alt && (code == 203 || code == 205)) {
            web_shortcut(code == 205);
            return;
        }
        if (focus == 1) {
            if (sym == GDK_KEY_Return) {
                if (*address.value)
                    web_go(address.value);
                else
                    web_go(START);
            } else {
                edit_key(&address, sym, is_ctrl(), 0);
                dirty = 1;
            }
            return;
        }
        if (sym)
            web_key(sym, code, on);
        return;
    }
    if (id >= 0 && sym)
        app_key(id, sym, ctrl);
}
static gboolean run(gpointer unused) {
    syscall(AS_INFO, &hw);
    if (*notice && hw.uptime >= until)
        *notice = 0, dirty = 1;
    time_t now = time(NULL);
    if (now / 60 != minute) {
        localtime_r(&now, &date);
        minute = now / 60;
        dirty = 1;
    }
    static int last_sec;
    if (front() == STATUS && last_sec != now) {
        dirty = 1;
        last_sec = now;
    }
    Event e;
    for (int i = 0; i < 100 && syscall(AS_EVENT, &e) > 0; i++) {
        if (e.type == 2)
            keyboard(&e);
        else
            input(&e);
        if (diagnostics && e.type == 3)
            fprintf(stderr, "[pointer %lu ms] (%d,%d) %s\n", e.ms, e.x, e.y, e.buttons ? "down" : "up");
    }
    /* Native files, photos and notes don't need a running browser. Draw a
     * loading surface before paying the cost of starting the helpers. */
    if (!have_ui && (windows[WEB].visible || windows[BOARD].visible)) {
        int want_address = focus == 1;
        frame();
        have_ui = 1;
        web_init();
        if (windows[BOARD].visible)
            board_start();
        if (want_address)
            web_shortcut(9);
    }
    if (have_ui)
        web_tick();
    frame();
    return G_SOURCE_CONTINUE;
}
int main(int argc, char **argv) {
    if (syscall(AS_INFO, &hw) != 0 || hw.width < 800 || hw.height < 600) {
        fprintf(stderr, "Aster desktop requires the native display ABI\n");
        return 1;
    }
    setbuf(stdout, NULL);
    setbuf(stderr, NULL);
    mx = hw.x;
    my = hw.y;
    setup();
    FILE *pref = fopen(DOCS "/.volume", "r");
    if (pref) {
        int n;
        if (fscanf(pref, "%d", &n) == 1 && n >= 0 && n <= 100)
            syscall(AS_VOLUME, n);
        fclose(pref);
    }
    int child = display_start(MW(), MH());
    if (child < 0) {
        perror("Aster display");
        return 1;
    }
    fprintf(stderr, "[Aster] local display pid=%d, shared Cairo surfaces\n", child);
    wallpaper = cairo_image_surface_create_from_png(MEDIA "/Tide.png");
    background = cairo_image_surface_create(CAIRO_FORMAT_RGB24, MW(), MH());
    cr = cairo_create(background);
    if (cairo_surface_status(wallpaper)) {
        color(0x26305d, 1);
        cairo_paint(cr);
    } else
        picture(wallpaper, 0, 0, MW(), MH(), 1);
    cairo_destroy(cr);
    screen = cairo_image_surface_create(CAIRO_FORMAT_RGB24, MW(), MH());
    cr = cairo_create(screen);
    g_set_prgname("aster");
    g_set_application_name("Aster");
    if (!gtk_init_check(&argc, &argv)) {
        usleep(300000);
        if (!gtk_init_check(&argc, &argv))
            return 2;
    }
    run(NULL);
    fprintf(stderr, "[Aster] desktop ready %dx%d\n", MW(), MH());
    g_timeout_add(14, run, NULL);
    gtk_main();
    return 0;
}
