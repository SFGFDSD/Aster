#include "web.h"
/* All chrome is painted by Aster, not injected into page documents. */
static const char *titles[] = {"", "我的收藏", "历史记录", "下载", "最近关闭", "上次会话", "固定入口"};
static void open_list(int id, int page) {
    library_act(id, W_PANEL, page);
}
static void home(int id, Box b) {
    Chrome *c = chrome + id;
    int w = MIN(b.w - 46, 772), h = b.h, x = b.x + (b.w - w) / 2, y = b.y + CLAMP((h - 306) / 2, 14, 120);
    if (w < 160)
        return;
    if (h >= 290) {
        int width = MIN(w, 552);
        if (w > 540 && wallpaper && !cfg.compact) {
            int ix = x + w - 185, iy = y;
            CLIP(ix, iy, 185, 80);
            cairo_new_path(cr);
            cairo_move_to(cr, ix + 44, iy);
            cairo_line_to(cr, ix + 185, iy);
            cairo_line_to(cr, ix + 185, iy + 58);
            cairo_line_to(cr, ix + 160, iy + 80);
            cairo_line_to(cr, ix, iy + 80);
            cairo_close_path(cr);
            cairo_clip(cr);
            picture(wallpaper, ix, iy - 18, 185, 116, 1);
            ENDCLIP;
        }
        char s[80];
        FMT(s, "%d 月 %d 日    /    %s", date.tm_mon + 1, date.tm_mday, hw.ip ? "网络已连接" : "离线模式");
        label(s, x + 3, y + 12, width, 13, 0, DIM, -1);
        label(windows[id].private ? "隐私浏览"
              : date.tm_hour < 6  ? "夜深了。"
              : date.tm_hour < 12 ? "早上好。"
              : date.tm_hour < 18 ? "下午好。"
                                  : "晚上好。",
              x + 1, y + 52, width, 33, 1, INK, -1);
        y += 100;
    }
    rect(x, y, w, 54, ROUND, SOFT, 1);
    border(x, y, w, 54, ROUND, editing == &c->address ? ACCENT : LINE, .66);
    glyph(7, x + 26, y + 27, DIM);
    if (editing == &c->address && *c->address.value) {
        int offset = c->address.offset;
        edit_draw(&c->address, x + 48, y + 27, w - 162, 16);
        c->address.offset = offset;
    } else
        label(*c->address.value ? c->address.value : "搜索网页或输入网址", x + 48, y + 27, w - 162, 16, 0,
              INK, -1);
    label(cfg.engine == 0   ? "必应"
          : cfg.engine == 2 ? "百度"
                            : "DuckDuckGo",
          x + w - 115, y + 27, 97, 13, 1, ACCENT, 1);
    edit_hit(&c->address, W_ADDRESS, 0, (Box){x, y, w, 54}, x + 48, 16);
    y += 78;
    if (cfg.quick) {
        int cw = (w - 28) / 4;
        int ico[] = {MOVIE, BTV, STAR, DESKICON};
        char *label0[] = {"放映室", "哔哩哔哩", "收藏", "本地文件"};
        for (int j = 0; j < 4; j++) {
            int z = x + j * (cw + 9);
            rect(z, y, cw, 58, 8, hit(z, y, cw, 58) ? TINT : PANEL, 1);
            icon(*links[j].uri ? WORLD : ico[j], z + (cw < 117 ? (cw - 28) / 2 : 14), y + 14, 29);
            if (cw >= 117)
                label(*links[j].uri ? links[j].title : label0[j], z + 53, y + 28, cw - 59, 14, 1, INK, -1);
            add_hit(W_NEWLINK, j, z, y, cw, 58);
        }
        y += 84;
    }
    if (y + 65 >= b.y + h)
        return;
    if (!cfg.days && nbooks) {
        label("常用收藏", x, y + 13, w - 122, 13, 1, DIM, -1);
        button(W_PANEL, 1, "管理收藏", x + w - 103, y - 4, 103, 30, 0);
        y += 39;
        for (int j = 0; j < MIN(nbooks, w / 160); j++) {
            int z = x + j * 160;
            glyph(11, z + 12, y + 11, ACCENT);
            label(books[j].title, z + 29, y + 12, 120, 13, 0, INK, -1);
            add_hit(W_ENTRY, j, z, y - 5, 156, 32);
        }
        y += 48;
    }
    if (y + 28 >= b.y + h)
        return;
    if (windows[id].private) {
        label("不写入普通历史和会话；下载与主动收藏仍保留。", x, y + 15, w, 13, 0, DIM, -1);
        return;
    }
    int z = x;
    for (int i = 0; !cfg.search && i < APPCAP && z + 130 <= x + w - 152; i++)
        if (sites[i].enabled) {
            icon(SITE_ART(i), z, y + 4, 25);
            label(sites[i].name, z + 32, y + 17, 94, 13, 0, DIM, -1);
            add_hit(SITE_RUN, i, z, y, 130, 34);
            z += 135;
        }
    if (cfg.recent && nrecent)
        button(W_PANEL, 4, "最近关闭", x + w - 102, y, 102, 32, 0);
    else if (cfg.restore && nsession)
        button(W_PANEL, 5, "上次会话", x + w - 102, y, 102, 32, 0);
}
static int match(Record *r, const char *query) {
    return !*query || strcasestr(r->title, query) || strcasestr(r->uri, query) ||
           strcasestr(r->folder, query);
}
static void library(int id, Box b) {
    Chrome *c = chrome + id;
    int page = c->panel, x = b.x + 20, y = b.y + 12, w = b.w - 40;
    int n = page == 1   ? nbooks
            : page == 2 ? npast
            : page == 3 ? DOWNLOAD_N
            : page == 4 ? nrecent
            : page == 6 ? npins
                        : nsession;
    Record *list = page == 1 ? books : page == 2 ? past : page == 4 ? recent : page == 6 ? pins : session;
    rect(b.x, b.y, b.w, b.h, 0, BG, 1);
    label(titles[page], x, y + 19, 120, 21, 1, INK, -1);
    tool(W_CLOSEP, 0, 0, x + w - 34, y, 34, 0);
    if (w > 455 && page != 3)
        edit_field(&c->query, x + 127, y, MIN(w - 297, 365), 35, W_SELECTED, 0, "搜索名称、网址或文件夹");
    if (page <= 3)
        button(page == 1   ? W_MORE
               : page == 2 ? W_CLEAR
                           : W_FOLDER,
               -1,
               page == 1   ? "排序与交换"
               : page == 2 ? "清除历史"
                           : "下载文件夹",
               x + w - 161, y + 1, 111, 33, 0);
    y += 53;
    int vis = MAX(1, (b.h - 115) / 55);
    int picks[BOOK_N], m = 0;
    for (int j = 0; j < n; j++) {
        if (page == 3) {
            if (downloads[j].state)
                picks[m++] = j;
        } else if (match(list + j, c->query.value))
            picks[m++] = j;
    }
    c->page = CLAMP(c->page, 0, MAX(0, m - vis));
    c->item = m ? picks[c->page] : -1;
    if (!m) {
        logo(x + w / 2, y + b.h / 4, 42, ACCENT);
        label("暂无记录", x, y + b.h / 4 + 46, w, 16, 0, DIM, 0);
    }
    for (int j = c->page; j < MIN(m, c->page + vis); j++) {
        int i = picks[j], z = y + (j - c->page) * 55;
        if (hit(x, z, w, 53))
            rect(x, z, w, 53, 6, PANEL, 1);
        rect(x + 5, z + 54, w - 12, 1, 0, LINE, .8);
        if (page == 3) {
            Download *d = downloads + i;
            char msg[174], got[42];
            fmt_size(got, sizeof got, d->got);
            FMT(msg, "%s  ·  %s",
                d->state == 1   ? "下载中"
                : d->state == 2 ? "已完成"
                : d->state == 3 ? "失败"
                                : "已取消",
                got);
            if (d->state == 1 && d->total) {
                char goal[48];
                fmt_size(goal, sizeof goal, d->total);
                FMT(msg, "下载中  %u%%   ·   %s / %s", d->percent, got, goal);
            } else if (d->state == 3 && d->reason)
                FMT(msg, "失败 · %s · %s", d->reason, got);
            label(*d->name ? d->name : "等待服务器响应…", x + 9, z + 15, w - 195, 14, 1, INK, -1);
            label(msg, x + 9, z + 36, w - 195, 12, 0, d->state == 3 ? DANGER : DIM, -1);
            if (d->state == 1 && d->total)
                rect(x + 9, z + 46, (w - 210) * d->percent / 100, 3, 1, ACCENT, 1);
            if (!d->job && d->state != 2 && !*d->uri)
                label("需从原页重新下载", x + w - 175, z + 25, 163, 12, 0, DIM, 1);
            else
                button(d->job ? W_CANCEL : W_DOWNLOAD, i,
                       d->job          ? "取消"
                       : d->state == 2 ? "打开"
                                       : "重试",
                       x + w - 161, z + 9, 70, 33, 0);
            if (d->state == 2)
                button(W_FOLDER, i, "位置", x + w - 83, z + 9, 72, 33, 0);
            continue;
        }
        Record *r = list + i;
        char desc[370];
        if (page == 1 && *r->folder)
            FMT(desc, "%s     /     %s", r->folder, r->title);
        else
            STR(desc, r->title);
        glyph(page == 1 ? 11 : 21, x + 17, z + 25, ACCENT);
        label(desc, x + 40, z + 16, w - 184, 14, 1, INK, -1);
        label(r->uri, x + 40, z + 36, w - 184, 12, 0, DIM, -1);
        add_hit(W_OPEN, i, x, z, page == 1 || page == 6 ? w - 105 : w, 54);
        if (page == 6)
            button(W_UNPIN, i, "取消固定", x + w - 103, z + 10, 102, 31, 0);
        else if (page == 1) {
            button(W_ADD, i, "编辑", x + w - 103, z + 10, 55, 31, 0);
            tool(W_DEL, i, 22, x + w - 42, z + 9, 33, 0);
        } else {
            char timebuf[50];
            display_time(timebuf, sizeof timebuf, r->stamp, 1);
            label(timebuf, x + w - 150, z + 26, 143, 12, 0, DIM, 1);
        }
    }
    char s[120];
    FMT(s, "%d 条%s", m,
        page == 5   ? "    ·    按需恢复；不自动重放表单"
        : page == 3 ? "    ·    文件保留在个人卷，清单只在本次开机有效"
                    : "");
    int bottom = b.y + b.h - 43;
    label(s, x + 4, bottom + 14, w - 130, 12, 0, DIM, -1);
    if (m > vis) {
        tool(W_ORDER, -2, 4, x + w - 81, bottom, 31, 0);
        tool(W_ORDER, -3, 5, x + w - 40, bottom, 31, 0);
    }
}
static void bar(int id, Tab *t) {
    Win *v = windows + id;
    Chrome *c = chrome + id;
    int x = v->x, y = v->y, w = v->w;
    int slots = MAX(1, (w - 231) / 106), n = MIN(slots, c->count), tw = MIN(190, (w - 222) / MAX(1, n));
    int k = x + 39;
    logo(x + 21, y + 21, 19, v->private ? 0xdd8efe : ACCENT);
    int current = 0;
    for (int i = 0; i < c->count; i++)
        if (c->order[i] == v->selected)
            current = i;
    c->first = CLAMP(c->first, current - n + 1, current);
    c->first = CLAMP(c->first, 0, c->count - n);
    for (int i = c->first; i < c->first + n; i++, k += tw) {
        int j = c->order[i];
        Tab *a = tabs + j;
        int on = a == t;
        if (on || hit(k, y + 6, tw - 3, 34))
            rect(k, y + 6, tw - 3, 34, 8, on ? TINT : SOFT, 1);
        if (on)
            rect(k + 10, y + 37, tw - 24, 2, 1, ACCENT, 1);
        tab_badge(a, k + 17, y + 23, on ? ACCENT : DIM);
        label(a->title[0]  ? a->title
              : a->loading ? "载入中…"
                           : "网页",
              k + 32, y + 23, tw - 64, 12, 1, on ? ACCENT : DIM, -1);
        add_hit(W_TAB, j, k, y + 5, tw - 3, 35);
        if (!a->pinned)
            tool(W_X, j, 0, k + tw - 32, y + 10, 26, 0);
    }
    tool(W_NEW, 0, 3, k + 1, y + 7, 30, 0);
    if (c->count > n)
        tool(W_SWITCH, 0, 19, k + 34, y + 7, 30, 0);
    rect(x, y + 42, w, NAV - 42, 0, BG, 1);
    int off = w > 627 ? 4 : 2;
    for (int i = 0; i < off; i++) {
        int a = i == 0 ? W_BACK : i == 1 ? W_FWD : i == 2 ? W_LOAD : W_HOME;
        tool(a, 0,
             i == 0   ? 4
             : i == 1 ? 5
             : i == 2 ? (t->loading ? 0 : 6)
                      : 9,
             x + 9 + i * 33, y + 49, 31, 0);
    }
    int a = x + 13 + off * 33, z = x + w - 113, sz = z - a;
    rect(a, y + 47, sz, 35, 8, SOFT, 1);
    if (editing == &c->address)
        border(a, y + 47, sz, 35, 8, ACCENT, .9);
    glyph(t->secure ? 16 : t->home ? 7 : 23, a + 17, y + 65, t->secure ? ACCENT : DIM);
    add_hit(W_SEC, 0, a, y + 47, 32, 35);
    if (editing == &c->address)
        edit_draw(&c->address, a + 34, y + 65, sz - 70, 14);
    else
        label(*c->address.value ? c->address.value
              : v->private      ? "隐私窗口"
                                : "搜索或输入网址",
              a + 34, y + 65, sz - 70, 14, 0, t->home ? DIM : INK, -1);
    edit_hit(&c->address, W_ADDRESS, 0, (Box){a + 32, y + 47, sz - 65, 35}, a + 34, 14);
    int starred = book_index(t->uri) >= 0;
    glyph(starred ? 11 : 10, z - 18, y + 65, starred ? ACCENT : DIM);
    add_hit(W_STAR, 0, z - 34, y + 47, 34, 35);
    tool(W_PANEL, 1, 19, z + 6, y + 49, 31, c->panel == 1);
    tool(W_PANEL, 3, 20, z + 40, y + 49, 31, c->panel == 3);
    tool(W_MENU, 0, 8, z + 75, y + 49, 31, 0);
    if (cfg.bar) {
        int a = x + 12;
        for (int i = 0; i < nbooks && a < x + w - 110; i++) {
            int n = MIN(138, measure(books[i].title, 12, 0) + 36);
            if (hit(a, y + 88, n, 26))
                rect(a, y + 88, n, 26, 5, TINT, 1);
            glyph(11, a + 13, y + 101, ACCENT);
            label(books[i].title, a + 27, y + 101, n - 31, 12, 0, INK, -1);
            add_hit(W_ENTRY, i, a, y + 88, n, 26);
            a += n + 6;
        }
        if (!nbooks)
            label("Ctrl + D 将网页加入收藏栏", x + 21, y + 101, w - 75, 12, 0, DIM, -1);
    }
    int h = top(id);
    rect(x, y + h - 1, w, 1, 0, LINE, 1);
    if (t->loading)
        rect(x, y + h - 2, MAX(5, w * t->progress / 100), 2, 0, ACCENT, 1);
}
void paint_web(int id) {
    Tab *t = view_for(id);
    if (!t)
        return;
    Box b = wb(id);
    Chrome *c = chrome + id;
    int x = b.x, y = b.y, w = b.w, h = b.h;
    if (browser(id) && fullpage != id)
        bar(id, t);
    CLIP(x, y, w, h);
    rect(x, y, w, h, 0, BG, 1);
    if (c->panel)
        library(id, b);
    else if (t->home)
        home(id, b);
    else if (t->error || !t->ready) {
        logo(x + w / 2, y + h / 2 - 60, 43, ACCENT);
        label(t->error ? "此页未能打开" : "正在打开网页…", x + 13, y + h / 2 - 11, w - 26, 19, 1, INK, 0);
        if (t->error) {
            label(t->failure, x + 20, y + h / 2 + 23, w - 40, 13, 0, DIM, 0);
            button(W_RELOAD, 0, "重新载入", x + w / 2 - 62, y + h / 2 + 59, 124, 37, 1);
        }
    } else {
        web_composite(t);
        add_hit(W_PAGE, 0, x, y, w, h);
    }
    if (c->find) {
        int a = x + w - 352;
        rect(a, y + 8, 342, 53, 8, PANEL, 1);
        border(a, y + 8, 342, 53, 8, LINE, 1);
        edit_field(&c->query, a + 8, y + 17, 209, 34, W_SELECTED, 0, "在页面中查找");
        tool(W_PREV, 0, 4, a + 222, y + 17, 34, 0);
        tool(W_NEXT, 0, 5, a + 260, y + 17, 34, 0);
        tool(W_CLOSEP, 0, 0, a + 300, y + 17, 34, 0);
    }
    if (editing == &c->address && *c->address.value && !edit_selected(&c->address) &&
        !EQ(t->uri, c->address.value) && !c->panel && fullpage != id) {
        int xx = x + MIN(142, w / 4), width = w - (xx - x) - 82, n = 0;
        for (int j = 0; j < nbooks + (windows[id].private ? 0 : npast) && n < 5; j++) {
            Record *r = j < nbooks ? books + j : past + j - nbooks;
            if (!match(r, c->address.value))
                continue;
            int yy = y + (n++) * 35;
            rect(xx, yy, width, 35, 0, hit(xx, yy, width, 35) ? TINT : PANEL, 1);
            glyph(j < nbooks ? 11 : 21, xx + 20, yy + 18, ACCENT);
            label(r->title, xx + 42, yy + 18, width / 3, 12, 1, INK, -1);
            label(r->uri, xx + 45 + width / 3, yy + 18, width * 2 / 3 - 58, 12, 0, DIM, -1);
            add_hit(W_SEARCH, j, xx, yy, width, 35);
        }
    }
    ENDCLIP;
}
static void menu_web(int id, int app) {
    Tab *t = view_for(id);
    popup(id, 238);
    if (app) {
        entry(W_BACK, 0, "后退     Alt + 左");
        entry(W_FWD, 0, "前进     Alt + 右");
        entry(W_RELOAD, 0, "刷新     F5");
        entry(W_HOME, 0, "应用起始页");
        entry(W_BACKAPP, 0, "在普通浏览器中打开");
        entry(W_COPYURL, 0, "复制当前地址");
        entry(W_SEC, 0, "真实来源与权限");
        entry(SITE_EDIT, windows[id].app, "编辑应用信息…");
        separator();
    } else {
        entry(W_NEW, 0, "新标签页         Ctrl + T");
        entry(W_NEWWIN, 0, "新建窗口         Ctrl + N");
        entry(W_PRIVATE, 0, "隐私窗口     Ctrl ⇧ N");
        entry(W_PICK, 0, "打开本地文件…");
        entry(W_PANEL, 1, "收藏管理器");
        entry(W_PANEL, 2, "历史记录         Ctrl + H");
        entry(W_PANEL, 3, "下载                Ctrl + J");
        entry(W_PANEL, 4, "最近关闭的页面");
        entry(W_PANEL, 5, "恢复上次会话");
        entry(W_PANEL, 6, "固定入口");
        entry(W_STARTCFG, 0, "自定义新标签页…");
        separator();
        if (!windows[id].private && t && !t->home)
            entry(W_APP, 0, "添加为应用…    Ctrl ⇧ A");
        entry(W_SEC, 0, "来源与权限");
    }
    entry(W_FIND, 0, "页内查找         Ctrl + F");
    entry(W_ZOOM, 1, "放大               Ctrl +");
    entry(W_ZOOM, -1, "缩小               Ctrl −");
    entry(W_ZOOM, 0, "默认缩放         Ctrl + 0");
    entry(W_FULLSCREEN, 0, "全屏                F11");
    entry(W_MVIDEO, 0, t && t->native_video ? "恢复视频尺寸" : "视频不放大");
    if (!app) {
        entry(S_CHECK, 10, "网页增强与 UA…");
        entry(S_CHECK, 5, "浏览器设置");
    }
}
void web_context(int id, int a, int k) {
    Tab *t = view_for(id);
    if (!t || id == BOARD)
        return;
    Chrome *c = chrome + id;
    popup(id, 240);
    if (a == W_NEWLINK) {
        entry(W_NEWLINK, k, "打开");
        entry(W_CUSTOM, k, "自定义此入口…");
        return;
    }
    if (a == W_TAB) {
        entry(W_TAB, k, "切换到这个标签");
        entry(W_PIN, k, tabs[k].pinned ? "取消固定" : "固定标签");
        entry(W_MUTE, k, tabs[k].quiet ? "恢复声音" : "标签页静音");
        entry(W_X, k, "关闭标签    Ctrl + W");
        entry(W_RESTORE, 0, "恢复关闭的页面");
        return;
    }
    if (a == W_ENTRY) {
        entry(W_ENTRY, k, "打开收藏");
        entry(W_ADD, k, "编辑收藏…");
        entry(W_DEL, k, "删除收藏");
        return;
    }
    if (a == W_PAGE) {
        int edit = k & WEBKIT_HIT_TEST_RESULT_CONTEXT_EDITABLE;
        if (edit || (k & WEBKIT_HIT_TEST_RESULT_CONTEXT_SELECTION)) {
            entry(W_EDIT, 'c', "复制选中文字    Ctrl + C");
            if (edit) {
                entry(W_EDIT, 'x', "剪切    Ctrl + X");
                entry(W_EDIT, 'v', "粘贴    Ctrl + V");
            }
            entry(W_EDIT, 'a', "全选    Ctrl + A");
            separator();
        }
    }
    if (a == W_PAGE && *c->link) {
        entry(W_LINK, 1, "在新标签页中打开链接");
        entry(W_LINK, 2, "在新窗口中打开链接");
        entry(W_LINK, 3, "复制链接地址");
        separator();
    }
    if (a == W_ADDRESS) {
        entry(W_ADDRESS, 0, "选中真实地址");
        entry(W_COPYURL, 0, "复制网址");
        entry(W_CLIP, 0, "粘贴并转到");
        return;
    }
    entry(W_BACK, 0, "后退");
    entry(W_FWD, 0, "前进");
    entry(W_RELOAD, 0, "刷新");
    entry(W_FIND, 0, "查找");
    entry(W_COPYURL, 0, "复制当前地址");
    if (browser(id)) {
        entry(W_STAR, 0, "加入收藏…");
        if (!windows[id].private)
            entry(W_APP, 0, "添加为应用…    Ctrl ⇧ A");
    } else
        entry(W_BACKAPP, 0, "在普通浏览器中打开");
}
static void findtext(int id, int dir) {
    Tab *t = view_for(id);
    if (!t || !t->view)
        return;
    Chrome *c = chrome + id;
    WebKitFindController *f = webkit_web_view_get_find_controller(t->view);
    if (!dir) {
        if (*c->query.value)
            webkit_find_controller_search(
                f, c->query.value, WEBKIT_FIND_OPTIONS_CASE_INSENSITIVE | WEBKIT_FIND_OPTIONS_WRAP_AROUND,
                1000);
        else
            webkit_find_controller_search_finish(f);
    } else if (dir > 0)
        webkit_find_controller_search_next(f);
    else
        webkit_find_controller_search_previous(f);
}
/* Route a plain shared-clipboard gesture once, through the very same
 * WebKit editing action as the context menu. Do not type clipboard data,
 * evaluate script or retry a possibly completed Paste. WebKit still owns
 * focus, selection, editability and the DOM copy/cut/paste events. */
static void web_edit(Tab *t, guint k) {
    if (!t->view || t->home || t->error)
        return;
    const char *op = k == 'c'   ? WEBKIT_EDITING_COMMAND_COPY
                     : k == 'x' ? WEBKIT_EDITING_COMMAND_CUT
                     : k == 'v' ? WEBKIT_EDITING_COMMAND_PASTE
                                : WEBKIT_EDITING_COMMAND_SELECT_ALL;
    if (k == 'c' || k == 'x')
        host_web_copy(t);
    webkit_web_view_execute_editing_command(t->view, op);
    web_input_fence(t, k);
}
void web_act(int id, int a, int k) {
    if (a == W_LOCAL || a == W_ONLY) {
        project_choice(a == W_LOCAL);
        return;
    }
    if (a == W_CLEAR || a == W_CLEAROK) {
        library_act(id, a, k);
        return;
    }
    if (!webwin(id))
        return;
    Chrome *c = chrome + id;
    Win *win = windows + id;
    Tab *t = view_for(id);
    if (!t)
        return;
    int app = win->app;
    WebKitWebView *v = t->view;
    dirty = 1;
    if (a != W_ADDRESS && a != W_FIND && a != W_SELECTED && a != W_NEXT && a != W_PREV)
        pick_editor(NULL);
    switch (a) {
        case W_NEW: new_tab(id, NULL); break;
        case W_PRIVATE: browser_window(1, NULL); break;
        case W_NEWWIN: browser_window(win->private, NULL); break;
        case W_TAB: web_select(id, k); break;
        case W_X: delete_tab(k); break;
        case W_STARTCFG:
            popup(id, 230);
            for (int i = 0; i < 4; i++) {
                char s[72];
                FMT(s, "编辑常用入口  %d…", i + 1);
                entry(W_CUSTOM, i, s);
            }
            separator();
            entry(S_TOGGLE, 23, cfg.days ? "显示收藏" : "隐藏收藏");
            entry(S_TOGGLE, 24, cfg.search ? "显示网页应用" : "隐藏网页应用");
            entry(S_TOGGLE, 17, cfg.recent ? "隐藏最近关闭" : "显示最近关闭");
            entry(S_TOGGLE, 25, cfg.compact ? "显示壁纸" : "隐藏壁纸");
            entry(S_TOGGLE, 18, cfg.quick ? "隐藏常用入口" : "显示常用入口");
            entry(S_CHECK, 0, "更改壁纸…");
            entry(S_TOGGLE, 22, cfg.sticky ? "末页关闭时关窗" : "末页关闭时保留新页");
            break;
        case W_NEWLINK:
            if (k < 0 || k >= 4)
                break;
            if (*links[k].uri)
                web_go(t, links[k].uri);
            else if (k < 2)
                web_go(t, k ? BILITOP : FILM);
            else if (k == 2)
                open_list(id, 1);
            else
                file_request(id, 5);
            break;
        case W_SEARCH: {
            Record *r = k < nbooks ? books + k : past + k - nbooks;
            if (fix_record(r))
                web_go(t, r->uri);
            break;
        }
        case W_PICK: file_request(id, 5); break;
        case W_SWITCH:
            popup(id, 282);
            for (int i = 0; i < c->count; i++) {
                int j = c->order[i];
                entry(W_TAB, j, *tabs[j].title ? tabs[j].title : tabs[j].uri);
            }
            break;
        case W_MENU:
        case W_APPMENU: menu_web(id, app >= 0); break;
        case W_MUTE:
            if (!tabs[k].view) {
                toast("请先打开有声音的页面");
                break;
            }
            if (tabs[k].view) {
                tabs[k].quiet ^= 1;
                webkit_web_view_set_is_muted(tabs[k].view, tabs[k].quiet);
            }
            break;
        case W_PIN:
            if ((tabs[k].home && !tabs[k].pinned) || tabs[k].priv) {
                toast("只支持固定普通网页");
                break;
            }
            toggle_pin(tabs + k);
            break;
        case W_ORDER:
            if (k < 0) {
                c->page += k == -2 ? -3 : 3;
                break;
            }
            int b = -1, d = -1;
            for (int i = 0; i < c->count; i++) {
                if (c->order[i] == k)
                    d = i;
                if (c->order[i] == down.k)
                    b = i;
            }
            if (b >= 0 && d >= 0) {
                c->order[b] = k;
                c->order[d] = down.k;
            }
            break;
        case W_ADDRESS:
            if (browser(id)) {
                if (fullpage == id)
                    fullscreen(0);
                c->panel = c->find = 0;
                pick_editor(&c->address);
                edit_all(&c->address);
            }
            break;
        case W_CLIP: {
            char *s = paste_text();
            if (s) {
                web_go(t, s);
                g_free(s);
            }
            break;
        }
        case W_EDIT: web_edit(t, k); break;
        case W_LINK:
            if (!valid_url(c->link, 1)) {
                toast("链接已失效，请重新右键选择");
                break;
            }
            if (k == 3) {
                copy_text(c->link);
                toast("链接已复制");
            } else if (k == 2)
                browser_window(win->private, c->link);
            else if (browser(id))
                new_tab(id, c->link);
            else
                web_open(c->link, 1);
            break;
        case W_BACK:
            if (c->panel)
                open_list(id, 0);
            else if (v && t->back)
                webkit_web_view_go_back(v);
            break;
        case W_FWD:
            if (v && t->forward)
                webkit_web_view_go_forward(v);
            break;
        case W_HOME:
            if (id != BOARD)
                web_go(t, app >= 0 ? sites[app].uri : cfg.home);
            break;
        case W_LOAD:
        case W_RELOAD:
            if (!v) {
                if (!t->home)
                    web_go(t, t->uri);
                break;
            }
            if (t->loading && a == W_LOAD) {
                webkit_web_view_stop_loading(v);
                break;
            }
            if (app >= 0 && sites[app].object) {
                char *p = g_filename_from_uri(sites[app].uri, NULL, NULL);
                struct stat st;
                int stale = !p || stat(p, &st) || st.st_ino != sites[app].object;
                g_free(p);
                if (stale) {
                    toast("源文件已移动 · 请关闭并重新打开应用");
                    return;
                }
            }
            if (t->error && id != BOARD) {
                web_go(t, app >= 0 ? sites[app].uri : t->uri);
                break;
            }
            t->error = 0;
            c->panel = 0;
            webkit_web_view_reload_bypass_cache(v);
            break;
        case W_FIND:
            if (!v) {
                toast("先打开一个页面");
                break;
            }
            edit_set(&c->query, "", 0);
            c->panel = 0;
            c->find = 1;
            pick_editor(&c->query);
            break;
        case W_NEXT:
        case W_PREV: findtext(id, a == W_NEXT ? 1 : -1); break;
        case W_CLOSEP:
            if (c->find && v)
                webkit_find_controller_search_finish(webkit_web_view_get_find_controller(v));
            c->panel = c->find = 0;
            break;
        case W_ZOOM:
            if (v)
                web_zoom(t, k);
            break;
        case W_FULLSCREEN: fullscreen(fullpage != id); break;
        case W_MVIDEO: web_video(t); break;
        case W_APP:
            if (t->error || t->loading) {
                toast("请先成功打开页面");
                break;
            }
            if (!win->private)
                web_install(t->uri, t->title);
            else
                toast("隐私窗口不注册应用");
            break;
        case W_BACKAPP: web_open(t->uri, 1); break;
        case W_COPYURL:
            copy_text(t->uri);
            toast("已复制当前地址");
            break;
        case W_MORE:
            popup(id, 215);
            entry(W_REORDER, 0, "按文件夹和标题排序");
            entry(W_REORDER, 1, "按添加时间排序");
            entry(W_IMPORT, 0, "导入 TSV…");
            entry(W_EXPORT, 0, "导出 TSV 到发件箱");
            entry(S_TOGGLE, 14, "切换收藏栏");
            break;
        case W_SEC:
            popup(id, 352);
            entry(W_COPYURL, 0,
                  t->home        ? "本机新标签页"
                  : t->secure    ? "HTTPS · 证书校验通过"
                  : HTTP(t->uri) ? "未确认连接安全"
                                 : "本机文件");
            entry(W_ABOUT, 0, t->home ? "浏览器身份" : t->uri);
            separator();
            entry(W_ABOUT, 0, "摄像头、麦克风、位置与通知：拒绝");
            if (HTTP(t->uri)) {
                if (!t->priv && !t->loading && !t->error)
                    entry(W_TOG, 0,
                          app >= 0 ? (popup_exception(t) >= 0 ? "撤销此应用的弹窗许可" : "允许此应用弹出窗口")
                                   : (popup_exception(t) >= 0 || t->allow_once ? "撤销自动弹窗许可"
                                                                               : "允许此来源自动弹窗"));
                if (app < 0 && !t->priv)
                    entry(W_CLEARDATA, 0,
                          t->error ? "站点未载入 · 检查连接" : "本站资料与权限…  ·  默认保存");
                if (t->priv)
                    entry(W_ABOUT, 0, "临时资料 · 关闭隐私窗口后释放");
            }
            if (app >= 0)
                entry(W_APPDATA, 0, "管理应用数据…");
            else
                addon_menu(t);
            break;
        case W_ABOUT:
            ask(id, CANCEL, 0, "来源和权限", "此环境没有启用进程沙箱。勿登录账号或输入敏感信息。", "知道了");
            askfield("当前地址（仅供复制）", t->uri);
            if (*t->root) {
                if (t->single)
                    askfield("只允许当前文件", t->start);
                else
                    askfield("允许只读访问此作品目录及其子目录", t->root);
            } else if (app >= 0)
                askfield("应用起始页 · 仅限同源", sites[app].uri);
            pick_editor(NULL);
            break;
        case W_ADDON: addon_choose(t, k); break;
        case W_CLEARDATA: vault_open(t); break;
        case W_TOG: grant_popup(id); break;
        case W_APPDATA:
            if (app >= 0) {
                if (!k)
                    site_preview(app, id, 0);
                else if (!hw.fs_health) {
                    int number = sites[app].id;
                    site_discard(id);
                    site_purge(number, 0, 1);
                } else
                    toast("个人卷不可写 · 未清理");
            }
            break;
        default: library_act(id, a, k); break;
    }
}
void web_scroll(int id, int n) {
    Chrome *c = chrome + id;
    if (c->panel) {
        c->page += n;
        dirty = 1;
        return;
    }
    if (my < windows[id].y + CAPTION && c->count > 1) {
        int k = windows[id].selected;
        for (int i = 0; i < c->count; i++)
            if (c->order[i] == k) {
                web_select(id, c->order[(i + (n > 0 ? 1 : -1) + c->count) % c->count]);
                break;
            }
    }
}
void web_key(int id, guint sym, int code, int press) {
    static unsigned char consumed[256];
    if ((unsigned)code >= COUNT(consumed))
        return;
    int paired = consumed[code];
    consumed[code] = 0;
    if (!press && paired)
        return;
    Tab *t = view_for(id);
    if (!t)
        return;
    Chrome *c = chrome + id;
    guint lower = gdk_keyval_to_lower(sym);
    if (press) {
        int a = 0, k = 0;
        if (ctrl && !alt && browser(id)) {
            switch (lower) {
                case 'l': a = W_ADDRESS; break;
                case 'w':
                    a = W_X;
                    k = windows[id].selected;
                    break;
                case 'd': a = W_STAR; break;
                case 'o':
                    a = shift ? W_PANEL : W_PICK;
                    k = 1;
                    break;
                case 't': a = shift ? W_RESTORE : W_NEW; break;
                case 'h':
                    a = W_PANEL;
                    k = 2;
                    break;
                case 'j':
                    a = W_PANEL;
                    k = 3;
                    break;
                case 'n': a = shift ? W_PRIVATE : W_NEWWIN; break;
                case 'a':
                    if (shift)
                        a = W_APP;
                    break;
                case GDK_KEY_Tab:
                    for (int i = 0; i < c->count; i++)
                        if (c->order[i] == windows[id].selected) {
                            a = W_TAB;
                            k = c->order[(i + (shift ? -1 : 1) + c->count) % c->count];
                            break;
                        }
                    break;
            }
        }
        if (ctrl && id != BOARD) {
            if (app_of(t) >= 0) {
                if (lower == 'l')
                    a = W_ABOUT;
                if (lower == 't') {
                    web_open(NULL, 1);
                    return;
                }
                if (lower == 'w') {
                    close_win(id);
                    return;
                }
            }
            if (lower == 'f')
                a = W_FIND;
            if (lower == 'r')
                a = W_RELOAD;
            if (lower == 'm')
                a = W_MVIDEO;
            if (lower == '+' || lower == '=' || lower == '-' || lower == '0') {
                a = W_ZOOM;
                k = lower == '0' ? 0 : lower == '-' ? -1 : 1;
            }
        }
        if (alt && sym == GDK_KEY_Left)
            a = W_BACK;
        if (alt && sym == GDK_KEY_Right)
            a = W_FWD;
        if (a) {
            web_act(id, a, k);
            return;
        }
        if (sym == GDK_KEY_Escape) {
            if (c->panel || c->find) {
                web_act(id, W_CLOSEP, 0);
                return;
            }
            if (editing) {
                edit_set(&c->address, t->uri, 0);
                pick_editor(NULL);
                return;
            }
        }
        if (editing == &c->address) {
            if (sym == GDK_KEY_Return)
                web_go(t, c->address.value);
            else
                edit_key(editing, sym, ctrl, 0);
            return;
        }
        if (editing == &c->query) {
            if (sym == GDK_KEY_Return) {
                if (c->find)
                    findtext(id, shift ? -1 : 1);
                else if (c->item >= 0)
                    web_act(id, W_OPEN, c->item);
            } else {
                edit_key(editing, sym, ctrl, 0);
                c->page = 0;
                if (c->find)
                    findtext(id, 0);
            }
            return;
        }
        if (t->home && !c->panel && browser(id) && !ctrl && !alt) {
            pick_editor(&c->address);
            edit_key(editing, sym, 0, 0);
            return;
        }
    }
    if (t->view && !editing && !t->error && !c->panel) {
        if (press && ctrl && !alt && !shift && !t->home && host_info.text_state == TEXT_READY &&
            (lower == 'c' || lower == 'x' || lower == 'v')) {
            consumed[code] = 1;
            web_edit(t, lower);
            return;
        }
        web_forward_key(id, sym, code, press);
    }
}
