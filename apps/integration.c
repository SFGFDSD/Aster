#include "aster.h"
/* Fixed resolutions last one boot. For text, persist only the user's
 * choice, never the clipboard or a channel state. Only editor copies and
 * explicit WebKit copy/cut commands may be offered. */
HostLink host_info;
static int manual, pending, next_w, next_h, first_poll = 1;
static uint64_t deadline, began;
static const int sizes[][2] = {{1024, 768}, {1280, 800},  {1366, 768},
                               {1600, 900}, {1920, 1080}, {2560, 1440}};
static guint16 units[HOST_TEXT_BYTES / 2];
static char *previous, *imported;
/* Tab slots live for the whole desktop. A slot can be closed and reused
 * while an asynchronous editing query is outstanding. */
static Tab *copy_tab;
static int copy_seq, copy_nav;
static unsigned delivered;

static int preset_width(int i) {
    /* Standard VGA in QEMU rounds XRES down to a multiple of eight.
     * VBoxVGA has no such restriction, including on host hints. */
    int w = sizes[i][0];
    return (host_info.flags & LINK_STEP8) ? w & ~7 : w;
}
static int fits(int w, int h) {
    return (host_info.flags & LINK_MODE) && w >= MODE_MIN_W && h >= MODE_MIN_H && w <= MODE_MAX_W &&
           h <= MODE_MAX_H && (unsigned)w * h * 4 <= host_info.video_bytes;
}
static void schedule(int w, int h, int automatic) {
    if (!fits(w, h)) {
        pending = 0;
        toast("此尺寸超出当前显示设备的范围");
        return;
    }
    if (!pending)
        began = hw.uptime;
    next_w = w;
    next_h = h;
    pending = (w != hw.width || h != hw.height);
    deadline = automatic ? MIN(began + 550, hw.uptime + 100) : hw.uptime;
    dirty = 1;
}
static void follow(void) {
    if (!host_info.hint_serial || manual || !(host_info.flags & LINK_FIT))
        return;
    unsigned w = CLAMP(host_info.hint_w, MODE_MIN_W, MODE_MAX_W);
    unsigned h = CLAMP(host_info.hint_h, MODE_MIN_H, MODE_MAX_H);
    schedule(w, h, 1);
}
void host_resize(void) {
    if (!pending)
        desktop_cancel_mode();
    else if (hw.uptime >= deadline && desktop_mode(next_w, next_h) >= 0)
        pending = 0;
}
static void forget_copy(void) {
    g_clear_pointer(&previous, g_free);
    copy_tab = NULL;
}
static void forget_import(void) {
    if (imported) {
        char *s = paste_text();
        if (s && EQ(imported, s))
            gtk_clipboard_clear(gtk_clipboard_get(GDK_SELECTION_CLIPBOARD));
        g_free(s);
        g_clear_pointer(&imported, g_free);
    }
}
void host_web_copy(Tab *t) {
    forget_copy();
    if (host_info.text_state != TEXT_READY || !t || !t->view || t->home || t->error)
        return;
    /* Hold only a fingerprint, not a second copy of possibly sensitive
     * text, while the WebProcess finishes the explicit operation. */
    char *before = paste_text();
    previous = before ? g_compute_checksum_for_string(G_CHECKSUM_SHA256, before, -1) : NULL;
    g_free(before);
    copy_tab = t;
    copy_seq = t->seq;
    copy_nav = t->nav;
}
/* Only the callback for the matching, explicit Copy/Cut can authorize an
 * offer. A timeout is NOT proof of completion. Never sample a later copy
 * from another tab, a replaced document or a newer host clipboard. */
void host_web_reply(WebKitWebView *view) {
    if (!copy_tab)
        return;
    if (view)
        host_poll();
    Tab *t = copy_tab;
    if (view && t && t->seq == copy_seq && t->nav == copy_nav && t->view == view && !t->home && !t->error &&
        t->owner == front() && view_for(t->owner) == t && !editing && !dlg.action) {
        char *s = paste_text();
        char *fingerprint = s ? g_compute_checksum_for_string(G_CHECKSUM_SHA256, s, -1) : NULL;
        if (fingerprint && (!previous || !EQ(fingerprint, previous)))
            host_copy_text(s);
        else
            toast("网页没有新的共享文字 · 请核对内容");
        g_free(fingerprint);
        g_free(s);
    }
    forget_copy();
}
void host_copy_text(const char *s) {
    forget_copy();
    g_clear_pointer(&imported, g_free);
    if (host_info.text_state != TEXT_READY || !s || !*s)
        return;
    if (strlen(s) > 3 * (HOST_TEXT_BYTES / 2 - 1)) {
        toast("文字较长 · 仅在 Aster 内复制");
        return;
    }
    /* Wire representation is NUL-terminated UTF-16LE with Windows line ends.
     * This guest is little endian. Do not double the CR in existing CRLF. */
    GString *crlf = g_string_new(NULL);
    for (const char *p = s; *p; p++) {
        if (*p == '\n' && (p == s || p[-1] != '\r'))
            g_string_append_c(crlf, '\r');
        g_string_append_c(crlf, *p);
    }
    glong n = 0;
    gunichar2 *text = g_utf8_to_utf16(crlf->str, crlf->len, NULL, &n, NULL);
    g_string_free(crlf, TRUE);
    if (!text || n >= COUNT(units) || syscall(AS_HOSTTEXT, TEXT_SEND, text, 2 * (n + 1)))
        toast("未共享这段文字 · 本机剪贴板仍可用");
    g_free(text);
}
static void receive(void) {
    int n = syscall(AS_HOSTTEXT, TEXT_TAKE, units, sizeof units);
    delivered = host_info.text_in;
    if (n < 4 || n > HOST_TEXT_BYTES || (n & 1))
        return;
    char *s = g_utf16_to_utf8(units, n / 2 - 1, NULL, NULL, NULL);
    memset(units, 0, n);
    if (!s)
        return;
    char *q = s;
    for (char *p = s; *p; p++)
        if (*p != '\r' || p[1] != '\n')
            *q++ = *p;
    *q = 0;
    g_free(imported);
    imported = s;
    /* Not copy_text(): an import must never trigger a fresh export. */
    gtk_clipboard_set_text(gtk_clipboard_get(GDK_SELECTION_CLIPBOARD), s, -1);
}
void host_disconnect(void) {
    if (host_info.flags & LINK_HOST)
        syscall(AS_HOSTTEXT, TEXT_END, 0, 0);
    host_info.text_state = TEXT_OFF;
    forget_copy();
    forget_import();
}
static void connect_text(void) {
    /* A recovered read-only generation may predate an opt-out. */
    if (!cfg.share_text || hw.fs_health || !(host_info.flags & LINK_HOST) ||
        host_info.text_state == TEXT_OPENING || host_info.text_state == TEXT_READY)
        return;
    if (syscall(AS_HOSTTEXT, TEXT_BEGIN, 0, 0))
        toast("开关已保存 · 通道尚未释放，请稍后重连");
    else
        host_info.text_state = TEXT_OPENING;
}
void host_poll(void) {
    if (!first_poll && !(host_info.flags & LINK_HOST))
        return;
    HostLink last = host_info;
    if (syscall(AS_LINK, &host_info, sizeof host_info))
        return;
    if (first_poll) {
        first_poll = 0;
        connect_text(); /* Exactly one startup attempt, never a retry loop. */
    }
    if (hw.fs_health && (host_info.text_state == TEXT_READY || host_info.text_state == TEXT_OPENING))
        host_disconnect();
    if (last.hint_serial != host_info.hint_serial)
        follow();
    if (kind(front()) == STATUS && memcmp(&last, &host_info, sizeof last))
        dirty = 1;
    if (last.text_error != host_info.text_error)
        toast(host_info.text_state == TEXT_ERROR ? "未能连接文字通道 · 可在设置中重连"
                                                 : "未能交换这段文字 · 检查主机方向和长度");
    if (host_info.text_state != TEXT_READY) {
        forget_copy();
        forget_import();
        delivered = host_info.text_in;
        return;
    }
    if (last.text_clear != host_info.text_clear || delivered != host_info.text_in)
        forget_copy();
    if (last.text_clear != host_info.text_clear)
        forget_import();
    if (delivered != host_info.text_in)
        receive();
}
void host_action(int action, int key) {
    if (action == S_HOSTTEXT) {
        if (key) /* Reconnect is not a preference change. */
            connect_text();
        else if (cfg.share_text) {
            host_disconnect();
            save_text_choice(0);
        } else if ((host_info.flags & LINK_HOST) && !hw.fs_health) {
            save_text_choice(1);
            connect_text();
        }
        host_poll();
    } else if (action == S_FOLLOW && (host_info.flags & LINK_FIT)) {
        manual = !manual;
        pending = 0;
        follow();
    } else if (action == S_RESOLUTION && (unsigned)key < COUNT(sizes)) {
        if (!fits(preset_width(key), sizes[key][1])) {
            toast("当前显卡不支持这一模式");
            return;
        }
        manual = 1;
        schedule(preset_width(key), sizes[key][1], 0);
    }
    dirty = 1;
}
static void monitor(int x, int y) {
    border(x, y, 54, 35, 5, ACCENT, 1);
    rect(x + 5, y + 5, 44, 25, 2, ACCENT, .12);
    facet(x + 5, y + 5, 12);
    logo(x + 29, y + 18, 15, ACCENT);
    rect(x + 26, y + 35, 2, 6, 0, ACCENT, 1);
    rect(x + 16, y + 41, 22, 2, 1, ACCENT, 1);
}
void host_page(int x, int y, int w) {
    char b[156];
    int f = host_info.flags, host = f & LINK_HOST, auto_fit = f & LINK_FIT;
    rect(x, y, w, 81, 10, TINT, 1);
    monitor(x + 18, y + 19);
    FMT(b, "%d × %d", hw.width, hw.height);
    label(b, x + 89, y + 28, w - 229, 21, 1, INK, -1);
    FMT(b, "%s   /   %d%%",
        host              ? "VirtualBox"
        : (f & LINK_MODE) ? "VBE · DISPI"
                          : "VBE",
        100 + 10 * density());
    label(b, x + 90, y + 55, w - 215, 12, 0, DIM, -1);
    if (auto_fit)
        button(S_FOLLOW, 0, manual ? "恢复跟随" : "跟随窗口 · 开", x + w - 138, y + 22, 119, 37, !manual);
    else
        label((f & LINK_MODE) ? "手动设置" : "启动模式", x + w - 135, y + 41, 112, 13, 1, DIM, 1);
    label("固定分辨率", x + 1, y + 108, 115, 14, 1, INK, -1);
    label("本次启动有效    ·    Ctrl + Alt + 0 回到 1280 × 800", x + 113, y + 108, w - 114, 12, 0, DIM, 1);
    int cell = (w - 20) / 3;
    for (int i = 0; i < COUNT(sizes); i++) {
        int a = preset_width(i), z = sizes[i][1];
        int cx = x + i % 3 * (cell + 10), cy = y + 128 + i / 3 * 46;
        FMT(b, "%d × %d", a, z);
        if (fits(a, z))
            button(S_RESOLUTION, i, b, cx, cy, cell, 37,
                   (!auto_fit || manual) && hw.width == a && hw.height == z);
        else {
            border(cx, cy, cell, 37, 6, LINE, 1);
            label(b, cx, cy + 18, cell, 13, 0, DIM, 0);
        }
    }
    label("鼠标", x + 1, y + 241, 92, 14, 1, INK, -1);
    label((f & LINK_ABS)     ? "已集成 · 移出窗口即可返回主机"
          : (f & LINK_MOUSE) ? "支持集成 · 将主机指针移入窗口"
                             : "PS/2 · 相对移动",
          x + 95, y + 241, w - 97, 13, 0, DIM, 1);
    rect(x, y + 266, w, 1, 0, LINE, 1);
    int on = cfg.share_text, ready = host_info.text_state == TEXT_READY;
    int opening = host_info.text_state == TEXT_OPENING, can_link = host && !hw.fs_health;
    label("共享文字剪贴板", x + 1, y + 298, w - 222, 16, 1, INK, -1);
    if (on || can_link)
        button(S_HOSTTEXT, 0, on ? "关闭共享" : "开启共享", x + w - 121, y + 280, 120, 37, !on);
    if (on && can_link && !ready && !opening)
        button(S_HOSTTEXT, 1, "重连", x + w - 208, y + 280, 78, 37, 1);
    label(host ? "双向互贴：VirtualBox → 设备 → 共享剪贴板 → 双向"
               : "未检测到 VirtualBox 通道。文字仍可在系统内互贴。",
          x + 1, y + 340, w, 13, 0, INK, -1);
    label("重启后记住开关。共享时请勿复制密码或验证码。", x + 1, y + 364, w, 13, 0, DIM, -1);
    unsigned color = DIM;
    if (text_choice_pending()) {
        STR(b, "已断开，关闭未保存 · 请在 VirtualBox 禁用共享");
        color = DANGER;
    } else if (hw.fs_health)
        STR(b, "个人卷只读 · 共享已暂停");
    else if (!on)
        STR(b, "已关闭    /    仅文字 · 不共享文件");
    else if (ready) {
        FMT(b, "客体就绪    /    收到 %u 次    ·    应答 %u 次", host_info.text_in, host_info.text_out);
        color = ACCENT;
    } else
        STR(b, opening ? "已开启 · 正在连接" : "已开启 · 通道未连接");
    dot(x + 6, y + 404, 4, color, 1);
    label(b, x + 18, y + 404, w - 20, 13, 1, color, -1);
}
