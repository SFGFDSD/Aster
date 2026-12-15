#include "aster.h"
/* Native task rail and application library. All layouts share ONE inventory:
 * pinned items without a window can never disappear into a window-only menu. */
typedef struct {
    int art, action, key, win;
    const char *name;
} Shortcut;
static int task_page, task_pages, shelf_page, shelf_pages, highlight;
static int pinset(Shortcut *v) {
    int count = 0, used[NWINDOW] = {0};
    const int pinned[] = {WEB, FILES, NOTES, BOARD, STATUS, PHOTO};
    for (int i = 0; i < COUNT(pinned); i++) {
        int k = pinned[i];
        if ((cfg.hide[2] >> k) & 1)
            continue;
        used[k] = 1;
        int id = windows[k].live ? k : -1;
        v[count++] = (Shortcut){k, id < 0 ? LAUNCH : TASK, k, id, names[k]};
    }
    for (int k = 0; k < APPCAP; k++)
        if (sites[k].enabled && (sites[k].place & 4)) {
            int id = web_app_running(k);
            if (inner(id))
                used[id] = 1;
            v[count++] =
                (Shortcut){SITE_ART(k), id < 0 ? SITE_RUN : TASK, id < 0 ? k : id, id, sites[k].name};
        }
    for (int k = 0; k < NWINDOW; k++)
        if (!used[k] && windows[k].live) {
            Win *w = windows + k;
            v[count++] = (Shortcut){w->app >= 0 ? SITE_ART(w->app) : w->kind, TASK, k, k, w->title};
        }
    return count;
}
static int is_site(Shortcut p) {
    return p.art >= ICON_N && p.art < ICON_N + APPCAP;
}
static void subtitle(Shortcut p, char buf[128]) {
    const char *s = "系统工具";
    if (is_site(p)) {
        const char *url = sites[p.art - ICON_N].uri;
        GUri *g = g_uri_parse(url, G_URI_FLAGS_NONE, NULL);
        const char *host = g ? g_uri_get_host(g) : NULL;
        g_strlcpy(buf, host && *host ? host : "本地网页", 128);
        if (g)
            g_uri_unref(g);
        return;
    }
    if (p.art == WEB)
        s = "网页与搜索";
    if (p.art == BOARD)
        s = "本地网页";
    if (p.art == MOVIE)
        s = "本机视频";
    if (p.art == BTV)
        s = "bilibili.com";
    if (p.art == FILES)
        s = "文档与下载";
    if (p.art == NOTES)
        s = "纯文本编辑器";
    if (p.art == STATUS)
        s = "桌面与偏好";
    g_strlcpy(buf, s, 128);
}
static void star(int x, int y, int w, int h, int n) {
    int hot = hit(x, y, w, h) || menu == 1;
    if (hot)
        rect(x, y, w, h, MIN(10, ROUND), TINT, 1);
    logo(x + w / 2, y + h / 2, n, ACCENT);
    add_hit(STARTER, 0, x, y, w, h);
}
static void glass(int x, int y, int w, int h, int r) {
    if (r)
        rect(x - 2, y + 3, w + 4, h + 2, r + 1, 0, .20);
    rect(x, y, w, h, r, PANEL, cfg.opacity * .01);
    if (r)
        border(x, y, w, h, r, LINE, .94);
    add_hit(RAISE, 0, x, y, w, h);
}
static void task(Shortcut p, int x, int y, int w, int h, int sz, int vertical, int labels) {
    int active = p.win >= 0 && p.win == front();
    if (active || hit(x, y, w, h))
        rect(x, y, w, h, MIN(10, ROUND), active ? TINT : SOFT, 1);
    int name = labels && w > 74, show = vertical && name && w >= 139 && h >= 46;
    if (name)
        sz = MIN(sz, w < 94 ? 24 : 31);
    sz = MIN(sz, MIN(h - 6, w - 6));
    int sx = name ? x + (w < 94 ? 4 : 9) : x + (w - sz) / 2;
    icon(p.art, sx, y + (h - sz) / 2, sz);
    if (name) {
        int a = sx + sz + (w < 94 ? 5 : 8);
        label(p.name, a, y + h / 2 - (show ? 9 : 0), x + w - a - 4, 13, active, active ? ACCENT : INK, -1);
        if (show) {
            char host[128];
            subtitle(p, host);
            label(host, a, y + h / 2 + 10, x + w - a - 6, 11, 0, DIM, -1);
        }
    }
    if (p.win >= 0) {
        int n = active ? (vertical ? h - 16 : w - 16) : windows[p.win].visible ? 14 : 6;
        if (vertical)
            rect(x - 2, y + (h - n) / 2, 3, n, 2, active ? ACCENT : DIM, 1);
        else
            rect(x + (w - n) / 2, y + (cfg.top ? -2 : h - 1), n, 3, 2, active ? ACCENT : DIM, 1);
    }
    add_hit(p.action, p.key, x, y, w, h);
}
/* A second page also contains pinned shortcuts with no live window. */
void task_scroll(int delta) {
    task_page = (task_page + (delta > 0 ? 1 : -1) + task_pages) % MAX(1, task_pages);
    dirty = 1;
}
static void strip(const Shortcut *v, int n, int x, int y, int w, int h, int vertical, int target, int size,
                  int labels) {
    int gap = cfg.tight ? 2 : 5, extent = vertical ? h : w;
    int min = vertical ? (cfg.tight ? 42 : 50) : (labels ? 78 : 43);
    int count = MAX(1, extent / min);
    if (count < n) {
        count = MAX(1, (extent - 45) / min);
        task_pages = (n + count - 1) / count;
        task_page = CLAMP(task_page, 0, task_pages - 1);
        extent -= 45;
        int a = vertical ? x : x + extent + 2, b = vertical ? y + extent + 2 : y;
        char page[24];
        FMT(page, "%d/%d", task_page + 1, task_pages);
        int q = vertical ? w : 42;
        rect(a, b, q, vertical ? 38 : h, 8, hit(a, b, q, vertical ? 38 : h) ? TINT : SOFT, 1);
        label(page, a, b + (vertical ? 19 : h / 2), q, 12, 0, ACCENT, 0);
        add_hit(TASK_PAGE, 1, a, b, q, vertical ? 38 : h);
    } else {
        task_page = 0;
        task_pages = 1;
    }
    int step = MIN(target, extent / MAX(1, MIN(n, count)));
    int first = task_page * count;
    for (int i = 0; i < count && first + i < n; i++) {
        task(v[first + i], x + (vertical ? 0 : step * i), y + (vertical ? step * i : 0),
             vertical ? w : step - gap, vertical ? step - gap : h, size, vertical, labels);
    }
}
static void statusbar(int x, int y, int w, int h, int hoverpeek) {
    char tm[72];
    int mid = y + h / 2, mini = h < 43;
    int edge = x + w - (mini ? 115 : 134);
    if (w > 234)
        label(caps ? "ABC" : "abc", x + 5, mid, 40, 12, 1, caps ? ACCENT : DIM, 0);
    glyph(14, edge - 62, mid, DIM);
    dot(edge - 55, mid - 5, 3, hw.ip ? 0x48cb89 : DANGER, 1);
    glyph(hw.pcm && hw.volume ? 12 : 13, edge - 24, mid, INK);
    add_hit(FAST, 0, x, y, edge - x, h);
    display_clock(tm, sizeof tm);
    label(tm, edge, mid - (mini ? 0 : 9), mini ? 95 : 112, 13, 1, INK, 0);
    if (!mini) {
        FMT(tm, "%04d / %02d / %02d", date.tm_year + 1900, date.tm_mon + 1, date.tm_mday);
        label(tm, edge, mid + 10, 112, 11, 0, DIM, 0);
    }
    add_hit(CALENDAR, 0, edge, y, x + w - edge - 18, h);
    rect(x + w - 11, y + 8, 3, h - 16, 1, hoverpeek ? ACCENT : LINE, 1);
    add_hit(DESKSHOW, 0, x + w - 18, y, 18, h);
}
void paint_rail(int hoverpeek) {
    Shortcut v[NWINDOW + APPCAP + 6];
    int n = pinset(v);
    layer = -1;
    int w = MW(), h = MH(), k = cfg.rail, g = cfg.tight, wide = k == 5 || k == 7;
    if (SIDE_RAIL) {
        int r = RAIL_WIDTH, origin = RIGHT_RAIL ? w - r : 0;
        glass(origin, 0, r, h, 0);
        rect(origin + (RIGHT_RAIL ? 0 : r - 1), 0, 1, h, 0, LINE, 1);
        star(origin + (r - 46) / 2, 7, 46, 45, 31);
        rect(origin + 12, 58, r - 24, 1, 0, LINE, 1);
        if (wide)
            label("常用与运行中", origin + 13, 79, r - 21, 12, 0, DIM, -1);
        int start = wide ? 99 : 71;
        strip(v, n, origin + 7, start, r - 14, h - start - 158, 1, wide ? (g ? 49 : 61) : (g ? 46 : 58), g ? 29 : 36,
              wide && cfg.labels);
        rect(origin + 10, h - 149, r - 20, 1, 0, LINE, 1);
        int a = origin + (r - 38) / 2;
        if (wide) {
            tool(SWITCHER, 0, 8, origin + 9, h - 132, 36, 0);
            tool(DESKSHOW, 0, 2, a, h - 132, 36, 0);
            tool(LAUNCH, STATUS, 24, origin + r - 45, h - 132, 36, 0);
            button(FAST, 0, hw.ip ? "网络与声音" : "离线与声音", origin + 9, h - 86, r - 18, 31, 0);
            char text[48];
            display_clock(text, sizeof text);
            label(text, origin + 3, h - 28, r - 6, 14, 1, INK, 0);
            add_hit(CALENDAR, 0, origin, h - 50, r, 49);
        } else {
            tool(SWITCHER, 0, 8, a, h - 146, 38, 0);
            tool(DESKSHOW, 0, 2, a, h - 108, 38, 0);
            tool(FAST, 0, hw.volume ? 12 : 13, a, h - 70, 38, 0);
            char tm[24];
            FMT(tm, "%02d:%02d", date.tm_hour, date.tm_min);
            label(tm, origin + 1, h - 17, r - 2, 12, 1, INK, 0);
            add_hit(CALENDAR, 0, origin, h - 33, r, 33);
        }
    } else if (k == 0) {
        glass(0, 0, w, 36, 0);
        star(7, 1, 42, 34, 26);
        rect(55, 7, 1, 22, 0, LINE, 1);
        label("桌面", 67, 18, 40, 13, 0, INK, 0);
        add_hit(DESKSHOW, 0, 61, 0, 53, 36);
        if (front() >= 0)
            label(windows[front()].title, 125, 18, w - 442, 13, 0, DIM, -1);
        tool(SWITCHER, 0, 8, w - 284, 2, 32, 0);
        statusbar(w - 238, 0, 238, 36, hoverpeek);
        int z = g ? 50 : 60, span = MIN(w - 30, MAX(1, n) * z + 20), cx = (w - span) / 2;
        if (n) {
            glass(cx, h - 68, span, 61, MIN(19, ROUND));
            strip(v, n, cx + 10, h - 63, span - 20, 50, 0, z, g ? 36 : 44, 0);
        }
    } else if (k == 4) {
        int y = h - 67, r = MIN(18, ROUND), z = cfg.labels ? (g ? 100 : 116) : (g ? 46 : 57);
        int tray = 236, avail = MIN(w - tray - 151, MAX(n, 1) * z + 18), x = (w - tray - avail - 125) / 2;
        glass(x, y, 101, 59, r);
        star(x + 5, y + 5, 48, 49, 36);
        tool(SWITCHER, 0, 8, x + 56, y + 10, 39, 0);
        if (n) {
            glass(x + 112, y, avail, 59, r);
            strip(v, n, x + 121, y + 6, avail - 18, 46, 0, z, 39, cfg.labels);
        }
        int bx = x + 125 + avail;
        glass(bx, y, tray, 59, r);
        statusbar(bx + 4, y, tray - 5, 59, hoverpeek);
    } else {
        int y = cfg.top ? 0 : h - BAR;
        glass(0, y, w, BAR, 0);
        rect(0, y + (cfg.top ? 53 : 0), w, 1, 0, LINE, 1);
        star(9, y + 5, 49, 44, cfg.top ? 31 : 28);
        rect(66, y + 13, 1, 28, 0, LINE, 1);
        int edge = w - 262;
        strip(v, n, 79, y + 5, edge - 130, 44, 0, cfg.labels ? (g ? 98 : 115) : (g ? 43 : 55), g ? 26 : 31,
              cfg.labels);
        tool(SWITCHER, 0, 8, edge - 45, y + 8, 38, 0);
        rect(edge, y + 13, 1, 28, 0, LINE, 1);
        statusbar(edge + 1, y, w - edge - 1, BAR, hoverpeek);
    }
}
static int catalog(Shortcut *cards, int *web, const char *query) {
    static const int ids[] = {WEB, FILES, NOTES, STATUS, BOARD, PHOTO, MOVIE, BTV, TRASH, HELPICON};
    static const char *alias[] = {"browser web",
                                  "files explorer",
                                  "notes editor notepad text",
                                  "settings preferences",
                                  "board tasks",
                                  "photos pictures",
                                  "movie video",
                                  "bilibili",
                                  "trash recycle bin",
                                  "help shortcuts keyboard"};
    int count = 0;
    for (int k = 0; k < APPCAP; k++) {
        if (!sites[k].enabled || !(sites[k].place & 2))
            continue;
        Shortcut p = {SITE_ART(k), SITE_RUN, k, web_app_running(k), sites[k].name};
        char host[128];
        subtitle(p, host);
        if (*query && !strcasestr(p.name, query) && !strcasestr(host, query))
            continue;
        cards[count++] = p;
    }
    *web = count;
    for (int j = 0; j < COUNT(ids); j++) {
        int k = ids[j];
        if (k != STATUS && (cfg.hide[0] >> k & 1))
            continue;
        if (*query && !strcasestr(names[k], query) && !strcasestr(alias[j], query))
            continue;
        cards[count++] = (Shortcut){k, LAUNCH, k, k < 6 && windows[k].live ? k : -1, names[k]};
    }
    return count;
}
static int page_limit(void) {
    return ((int[]){10, 10, 7, 8, 9, 8})[cfg.launcher];
}
void shelf_scroll(int n) {
    shelf_page = (shelf_page + (n > 0 ? 1 : -1) + shelf_pages) % MAX(1, shelf_pages);
    highlight = -1;
    dirty = 1;
}
void shelf_first(void) {
    shelf_page = 0;
    highlight = -1;
}
void shelf_key(guint sym, Editor *filter) {
    Shortcut cards[APPCAP + 10];
    int web, count = catalog(cards, &web, filter->value);
    if (sym == GDK_KEY_Return) {
        int i = highlight >= 0 ? highlight : *filter->value && count ? shelf_page * page_limit() : -1;
        dismiss();
        if (i >= 0 && i < count)
            act(-1, cards[i].action, cards[i].key);
        else
            files_act(-1, F_GLOBAL, 0);
        return;
    }
    if (sym == GDK_KEY_Tab)
        sym = shift ? GDK_KEY_Up : GDK_KEY_Down;
    if (sym == GDK_KEY_Up || sym == GDK_KEY_Down) {
        if (count) {
            highlight = highlight < 0 ? (sym == GDK_KEY_Up ? count - 1 : 0)
                                      : (highlight + count + (sym == GDK_KEY_Up ? -1 : 1)) % count;
            shelf_page = highlight / page_limit();
            dirty = 1;
        }
        return;
    }
    if (sym == GDK_KEY_Page_Down || sym == GDK_KEY_Page_Up) {
        shelf_scroll(sym == GDK_KEY_Page_Down ? 1 : -1);
        return;
    }
    edit_key(filter, sym, ctrl, 0);
    shelf_first();
}
static void cell(Shortcut p, int x, int y, int w, int h, int sz, int layout, int hi) {
    int on = hit(x, y, w, h) || hi;
    if (on || layout == 3 || layout == 4)
        rect(x, y, w, h, MIN(11, ROUND), on ? TINT : SOFT, 1);
    if (hi)
        border(x, y, w, h, MIN(11, ROUND), ACCENT, .8);
    if (layout == 0 || layout == 4) {
        icon(p.art, x + (w - sz) / 2, y + (h - sz - 20) / 2, sz);
        label(p.name, x + 4, y + (h + sz) / 2 + 2, w - 8, 13, 0, on ? ACCENT : INK, 0);
    } else {
        icon(p.art, x + 9, y + (h - sz) / 2, sz);
        int a = x + sz + 18, extent = w - sz - 26;
        char host[128];
        subtitle(p, host);
        if (layout == 1) {
            label(p.name, a, y + h / 2, extent / 2, 14, 1, INK, -1);
            label(host, a + extent / 2, y + h / 2, extent / 2 - 10, 12, 0, DIM, 1);
            rect(x + 6, y + h - 1, w - 12, 1, 0, LINE, .65);
        } else {
            label(p.name, a, y + h / 2 - 10, extent, 14, 1, INK, -1);
            label(host, a, y + h / 2 + 11, extent, 12, 0, DIM, -1);
        }
    }
    if (p.win >= 0)
        dot(x + w - 10, y + 9, 3, ACCENT, 1);
    add_hit(p.action, p.key, x, y, w, h);
}
void paint_shelf(int x, int y, Editor *filter) {
    Shortcut apps[APPCAP + 10];
    int web, count = catalog(apps, &web, filter->value);
    int kind = cfg.launcher, cap = page_limit();
    shelf_pages = MAX(1, (count + cap - 1) / cap);
    shelf_page = CLAMP(shelf_page, 0, shelf_pages - 1);
    int start = shelf_page * cap, n = MIN(cap, count - start);
    logo(x + 35, y + 33, 25, ACCENT);
    label(shelf_name(), x + 61, y + 33, 115, 19, 1, INK, -1);
    button(S_CHECK, 6, "管理网页应用", x + 369, y + 16, 137, 33, 0);
    edit_field(filter, x + 22, y + 65, 484, 39, SEARCH, 0, "搜索应用或网站，回车打开 · 无匹配时查文件");
    int l = x + 22, t = y + 119;
    if (!n)
        label("没有匹配的应用 · 按回车搜索文件", l, t + 113, 484, 15, 0, DIM, 0);
    if (kind == 0) {
        for (int i = 0; i < n; i++)
            cell(apps[start + i], l + i % 2 * 245, t + i / 2 * 65, 239, 60, 40, 2, highlight == i + start);
    } else if (kind == 1) {
        int m = MIN(n, MAX(0, web - start));
        if (!*filter->value) {
            label(m ? "网页应用" : "将常用网页放到这里", l, t + 14, 302, 14, 1, m ? ACCENT : INK, -1);
            if (!m) {
                rect(l, t + 36, 484, 57, MIN(12, ROUND), SOFT, 1);
                glyph(3, l + 25, t + 64, ACCENT);
                label("在浏览器里选择“添加为应用”，即可从启动台直达。", l + 47, t + 64, 428, 13, 0, INK, -1);
                add_hit(LAUNCH, WEB, l, t + 36, 484, 57);
                label("系统工具", l, t + 121, 230, 14, 1, INK, -1);
            }
        } else
            label("搜索结果", l, t + 15, 250, 14, 1, INK, -1);
        int offset = !m && !*filter->value ? 140 : 35;
        for (int i = 0; i < n; i++) {
            int dx = l + i % 5 * 97, dy = t + offset + i / 5 * (offset == 140 ? 87 : 126);
            cell(apps[start + i], dx, dy, 95, offset == 140 ? 84 : 111, offset == 140 ? 39 : 48,
                 i < m ? 4 : 0, highlight == i + start);
        }
    } else if (kind == 2) {
        for (int i = 0; i < n; i++) {
            char no[16];
            FMT(no, "%02d", start + i + 1);
            label(no, l, t + 24 + i * 46, 29, 12, 0, DIM, -1);
            cell(apps[start + i], l + 37, t + i * 46, 447, 46, 31, 1, highlight == i + start);
        }
    } else if (kind == 3) {
        int cx = x + 264, cy = t + 165;
        cairo_arc(cr, cx, cy, 72, 0, M_PI * 2);
        color(LINE, 1);
        cairo_set_line_width(cr, 1);
        cairo_stroke(cr);
        logo(cx, cy, 47, ACCENT);
        for (int i = 0; i < n; i++) {
            double a = -M_PI_2 + i * (2 * M_PI) / n;
            cell(apps[start + i], cx + (int)(cos(a) * 186) - 50, cy + (int)(sin(a) * 124) - 40, 100, 80, 45,
                 0, highlight == i + start);
        }
    } else if (kind == 4) {
        for (int i = 0; i < n; i++)
            cell(apps[start + i], l + i % 3 * 163, t + i / 3 * 109, 157, 102, 49, 4, highlight == i + start);
    } else {
        rect(x + 262, t + 4, 1, 308, 0, LINE, 1);
        for (int i = 0; i < n; i++)
            cell(apps[start + i], l + i / 4 * 246, t + i % 4 * 81, 233, 74, 38, 2, highlight == i + start);
    }
    if (shelf_pages > 1) {
        char b[80];
        FMT(b, "%d / %d   ·   %d 个入口", shelf_page + 1, shelf_pages, count);
        label(b, l, y + 458, 273, 13, 0, DIM, -1);
        button(SHELF_PAGE, -1, "上一页", x + 357, y + 443, 72, 30, 0);
        button(SHELF_PAGE, 1, "下一页", x + 435, y + 443, 71, 30, 0);
    } else if (n)
        label("上下键选择 · 回车打开", l, y + 456, 480, 12, 0, DIM, -1);
    rect(l, y + 479, 484, 1, 0, LINE, 1);
    button(LAUNCH, STATUS, "设置", l, y + 488, 74, 32, 0);
    button(POWER, 1, "重启", x + 338, y + 488, 74, 32, 0);
    button(POWER, 0, "关机", x + 424, y + 488, 78, 32, 0);
}
