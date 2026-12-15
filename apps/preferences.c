#include "aster.h"
#include <zlib.h>
/* One writer for the shell's small state files. Write the new version to
 * scratch; the kernel checks the final allocation before the rename. */
Config cfg;
Theme theme;
char *wallnames[] = {"夜航",     "焰沙",   "蓝调",   "霜光", "叠岚", "远潮",
                     "我的图片", "像素湖", "等高线", "拼色", "星影"};
char *wallfiles[] = {MEDIA "/Inlet.png",
                     MEDIA "/Sirocco.png",
                     MEDIA "/Cobalt.png",
                     MEDIA "/Pearl.png",
                     MEDIA "/Moss.png",
                     MEDIA "/Tide.png",
                     NULL,
                     MEDIA "/Bits.png",
                     MEDIA "/Map.png",
                     MEDIA "/Pop.png",
                     MEDIA "/Orbit.png"};
static Config defaults = {.version = 1201,
                          .round = 13,
                          .look = 1,
                          .pack = 1,
                          .rail = 1,
                          .launcher = 1,
                          .opacity = 100,
                          .labels = 1,
                          .volume = 64,
                          .hide = {0, 0x1c, 1 << PHOTO},
                          .show_ext = 1,
                          .thumb = 1,
                          .grid = 1,
                          .snap = 1,
                          .peek = 1,
                          .speed = 100,
                          .scroll = 1,
                          .history = 1,
                          .zoom = 100,
                          .block = 1,
                          .quick = 1,
                          .recent = 1,
                          .clock = 1,
                          .cw = {238, 156, 96, 93},
                          .co = {0, 1, 2, 3}};
static int pg, mon_offset;
static Editor find;
static char *sections[] = {"外观",     "桌面与窗口", "文件与输入", "时间与设备", "存储空间",
                           "浏览偏好", "网页应用",   "恢复与关于", "显示与主机", "网站资料", "网页增强"};
static int areas[] = {PHOTO, DESKICON, FILES, HELPICON, TRASH, WEB, APPICON, STATUS, WORLD, WEB, STAR};
int commit(void) {
    return syscall(SYS_sync) == 0;
}
int store(const char *dest, const void *data, size_t n) {
    static unsigned serial;
    char tmp[84];
    FMT(tmp, "/tmp/.as-save-%u", ++serial);
    int fd = open(tmp, O_CREAT | O_WRONLY | O_EXCL, 0600);
    if (fd < 0)
        return 0;
    size_t ix = 0;
    while (ix < n) {
        ssize_t r = write(fd, (const char *)data + ix, n - ix);
        if (r <= 0)
            break;
        ix += r;
    }
    int ok = ix == n && rename(tmp, dest) == 0 && fsync(fd) == 0;
    int why = errno;
    close(fd);
    if (!ok) {
        unlink(tmp);
        errno = why;
    }
    return ok;
}
int load_blob(const char *name, void *out, size_t len) {
    int fd = open(name, O_RDONLY);
    if (fd < 0)
        return 0;
    size_t pos = 0;
    while (pos < len) {
        ssize_t n = read(fd, (char *)out + pos, len - pos);
        if (n <= 0)
            break;
        pos += n;
    }
    char t;
    int ok = pos == len && read(fd, &t, 1) == 0;
    close(fd);
    return ok;
}
int read_checked(const char *path, void *data, size_t size) {
    unsigned char *buf = g_malloc(size + 4);
    uint32_t c;
    int ok = load_blob(path, buf, size + 4);
    if (ok) {
        memcpy(&c, buf + size, 4);
        ok = c == crc32(0, buf, size);
        if (ok)
            memcpy(data, buf, size);
    }
    g_free(buf);
    return ok;
}
int save_checked(const char *name, const void *data, size_t size) {
    unsigned char *b = g_malloc(size + 4);
    uint32_t c = crc32(0, data, size);
    memcpy(b, data, size);
    memcpy(b + size, &c, 4);
    int ok = store(name, b, size + 4);
    g_free(b);
    return ok;
}
void fmt_size(char *s, size_t len, uint64_t size) {
    if (size < 1024)
        snprintf(s, len, "%lu B", size);
    else if (size < 1024 * 1024)
        snprintf(s, len, "%.1f KiB", size / 1024.);
    else
        snprintf(s, len, "%.2f MiB", size / 1048576.);
}
/* File/history timestamps come from the record. A live clock instead uses
 * the same minute snapshot as the date, calendar and narrow task rail. A
 * slow repaint can straddle midnight; never reread time between layers. */
void display_stamp(char *s, int len, time_t t) {
    struct tm b;
    if (localtime_r(&t, &b))
        strftime(s, len, "%Y-%m-%d %H:%M", &b);
    else if (len > 0)
        s[0] = 0;
}
void display_clock(char *s, int len) {
    if (cfg.military)
        strftime(s, len, "%H:%M", &date);
    else
        snprintf(s, len, "%s %d:%02d", date.tm_hour >= 12 ? "下午" : "上午", (date.tm_hour + 11) % 12 + 1,
                 date.tm_min);
}
static Config saved;
static int uncommitted, backed;
int settings_published(void) {
    return !uncommitted;
}
void save_settings(void) {
    Config persisted = cfg;
    look_saved_config(&persisted);
    if (!memcmp(&persisted, &saved, sizeof cfg)) {
        uncommitted = 0;
        return;
    }
    if (backed < 0) {
        uncommitted = 1;
        toast("保留了原偏好，无法建立备份 · 本次改动仅临时生效");
        return;
    }
    Config check;
    if (save_checked(CFG "/Prefs", &persisted, sizeof cfg) &&
        read_checked(CFG "/Prefs", &check, sizeof check) && !memcmp(&check, &persisted, sizeof check)) {
        saved = persisted;
        uncommitted = 0;
    } else {
        uncommitted = 1;
        toast("偏好仅临时生效 · 清理空间后重试或还原");
    }
}
int text_choice_pending(void) {
    return cfg.share_text != saved.share_text;
}
void save_text_choice(int on) {
    cfg.share_text = on;
    save_settings();
    /* Never start sharing on an unsaved opt-in. A failed opt-out still
     * takes effect NOW; keep it dirty for the normal save/shutdown retry. */
    if (on && text_choice_pending()) {
        cfg.share_text = 0;
        uncommitted = memcmp(&cfg, &saved, sizeof cfg) != 0;
        toast("无法保存开关 · 未开启共享，请检查个人卷");
    } else if (text_choice_pending())
        toast("已断开，关闭未保存 · 请在 VirtualBox 禁用共享");
}
void init_settings(void) {
    const char *dirs[] = {CFG, DESKTOP, DL, BIN, INBOX, OUTBOX};
    if (!hw.fs_health) {
        for (int i = 0; i < COUNT(dirs); i++)
            if (mkdir(dirs[i], 0700) && errno != EEXIST)
                toast("个人卷初始化失败");
        commit();
    }
    if (!read_checked(CFG "/Prefs", &cfg, sizeof cfg) || cfg.version != defaults.version ||
        (unsigned)cfg.wall > 10 || (unsigned)cfg.accent > 8 || (unsigned)cfg.look >= 12 ||
        (unsigned)cfg.pack >= 12 || (unsigned)cfg.rail >= 6 || (unsigned)cfg.launcher >= 6 ||
        cfg.opacity < 78 || cfg.opacity > 100 || (unsigned)cfg.engine > 2 || (unsigned)cfg.view > 2) {
        if (!access(CFG "/Prefs", F_OK)) {
            char bin[160];
            FMT(bin, CFG "/Prefs-invalid-%ld", (long)time(NULL));
            backed = access(bin, F_OK) && !rename(CFG "/Prefs", bin) && commit() ? 1 : -1;
            toast(backed > 0 ? "原偏好校验失败 · 已保留备份，改用默认项" : "原偏好不可读 · 未覆盖原件");
        }
        cfg = defaults;
    }
    cfg.fixedpack = !!cfg.fixedpack;
    cfg.fixedwall = !!cfg.fixedwall;
    cfg.labels = !!cfg.labels;
    cfg.tight = !!cfg.tight;
    cfg.fit = !!cfg.fit;
    cfg.share_text = cfg.share_text == 1;
    cfg.note_all = cfg.note_all == 1;
    cfg.top = cfg.rail == 3;
    cfg.home[511] = cfg.custom[511] = 0;
    cfg.density = CLAMP(cfg.density, 0, 2);
    cfg.zoom = CLAMP(cfg.zoom, 50, 200);
    cfg.light = !!cfg.light;
    if (!g_str_has_prefix(cfg.home, "https://") || !valid_url(cfg.home, 0))
        cfg.home[0] = 0;
    if (!g_utf8_validate(cfg.custom, -1, NULL) || strstr(cfg.custom, "/../") ||
        (!g_str_has_prefix(cfg.custom, DOCS "/") && !g_str_has_prefix(cfg.custom, MEDIA "/")))
        cfg.custom[0] = 0;
    if (cfg.wall == 6 && !*cfg.custom)
        cfg.wall = 0;
    cfg.top = !!cfg.top;
    cfg.bar = !!cfg.bar;
    cfg.scale = !!cfg.scale;
    cfg.speed = CLAMP(cfg.speed, 40, 200);
    cfg.scroll = CLAMP(cfg.scroll, 1, 3);
    cfg.sort = CLAMP(cfg.sort, 0, 3);
    cfg.grid = CLAMP(cfg.grid, 0, 2);
    cfg.round = CLAMP(cfg.round, 0, 32);
    cfg.volume = CLAMP(cfg.volume, 0, 100);
    for (int j = 0; j < 4; j++) {
        cfg.co[j] = CLAMP(cfg.co[j], 0, 3);
        cfg.cw[j] = CLAMP(cfg.cw[j], 64, 1200);
    }
    int mask = 0;
    for (int j = 0; j < 4; j++)
        mask |= 1 << cfg.co[j];
    if (mask != 15)
        memcpy(cfg.co, defaults.co, sizeof cfg.co);
    saved = cfg;
    update_theme();
    syscall(AS_VOLUME, cfg.volume);
    syscall(AS_POINTER, cfg.speed);
}
/* No idle full-screen paint on static selectors. Host notifications,
 * keyboard, preview, validation and status changes invalidate explicitly. */
int settings_realtime(void) {
    return pg == 3 || pg == 4 || pg == 6 || pg == 8 || pg == 9;
}
void settings(int n) {
    if (n == 10)
        addon_home();
    if (n != 0 && pg == 0)
        look_abort();
    show(STATUS);
    pg = n;
    edit_set(&find, "", 0);
    dirty = 1;
}
static void row(int x, int y, int w, const char *name, const char *v, int a, int k) {
    if (hit(x, y, w, 41) && a)
        rect(x, y, w, 41, 7, SOFT, 1);
    label(name, x + 10, y + 20, w * .55, 14, 0, INK, -1);
    label(v, x + w * .5, y + 20, w * .5 - 12, 13, 1, a ? ACCENT : DIM, 1);
    if (a)
        add_hit(a, k, x, y, w, 41);
    rect(x + 9, y + 40, w - 18, 1, 0, LINE, .68);
}
static int *flags[] = {&cfg.light,    &cfg.top,     &cfg.snap,     &cfg.peek,     &cfg.dbl,      &cfg.hidden,
                       &cfg.show_ext, &cfg.thumb,   NULL,          &cfg.invert,   &cfg.military, &cfg.fit,
                       &cfg.restore,  &cfg.history, &cfg.bar,      &cfg.openhtml, &cfg.block,    &cfg.recent,
                       &cfg.quick,    &cfg.clock,   &cfg.download, &cfg.reduce,   &cfg.sticky,   &cfg.days,
                       &cfg.search,   &cfg.compact};
static void toggle(int x, int y, int w, const char *name, int k) {
    row(x, y, w, name, "", S_TOGGLE, k);
    int f = *flags[k];
    rect(x + w - 56, y + 9, 43, 23, 12, f ? ACCENT : LINE, 1);
    dot(x + w - (f ? 25 : 44), y + 20.5, 8.4, f ? CONTRAST : INK, 1);
}
static void range(int a, int x, int y, int w, int n, int maxv) {
    int z = x + n * w / maxv;
    rect(x, y + 15, w, 6, 3, LINE, 1);
    rect(x, y + 15, z - x, 6, 3, ACCENT, 1);
    dot(z, y + 18, 8, ACCENT, 1);
    add_hit(a, 0, x, y, w, 36);
}
static int totals(const char *where, long *out) {
    DIR *d = opendir(where);
    if (!d)
        return 0;
    struct dirent *e;
    int ok = 1;
    while ((e = readdir(d))) {
        if (EQ(e->d_name, ".") || EQ(e->d_name, ".."))
            continue;
        char p[768];
        FMT(p, "%s/%s", where, e->d_name);
        int g = EQ(p, DL)                                            ? 1
                : EQ(p, BIN)                                         ? 2
                : (EQ(p, CFG) || EQ(p, APPDIR) || *e->d_name == '.') ? 3
                : EQ(p, INBOX) || EQ(p, OUTBOX)                      ? 4
                                                                     : 0;
        if (e->d_type == DT_DIR) {
            Usage u;
            int fd = open(p, O_RDONLY | O_DIRECTORY);
            if (fd < 0 || syscall(AS_DISKUSE, fd, &u))
                ok = 0;
            else
                out[g] += u.allocated;
            if (fd >= 0)
                close(fd);
        } else {
            struct stat st;
            if (stat(p, &st))
                ok = 0;
            else
                out[g] += st.st_blocks * 512;
        }
    }
    closedir(d);
    return ok;
}
static void storage(int x, int y, int w) {
    char b[180], f[50];
    static int gen = -1;
    static long use[5];
    static int complete;
    Volume vol[2] = {};
    int nvol = syscall(AS_VOLUMES, vol, 2);
    if (gen != hw.fs_generation) {
        memset(use, 0, sizeof use);
        complete = totals(DOCS, use);
        gen = hw.fs_generation;
    }
    if (nvol != 2 || !hw.fs_max || hw.fs_health) {
        label(hw.fs_health == 1 ? "回退只读 · 请保留完整副本" : "个人卷不可用 · 已停止写入", x, y + 15, w, 15,
              1, DANGER, -1);
        label("关机后复制整台虚拟机。先运行 verify.py，勿在原地修复。", x, y + 63, w, 13, 0, INK, -1);
        label("有一代有效：在副本上运行 transfer.py rebuild --recover。", x, y + 103, w, 13, 0, INK, -1);
        label("两代均不可用：保留原盘，改从独立备份恢复。", x, y + 143, w, 13, 0, DIM, -1);
        return;
    }
    if (use[0] + use[1] + use[2] + use[3] + use[4] != hw.fs_alloc)
        complete = 0;
    fmt_size(f, sizeof f, vol[1].available);
    FMT(b, "可用  %s", f);
    label(b, x, y + 16, w, 23, 1, INK, -1);
    FMT(b, "已分配 %.2f%%", 100. * hw.fs_alloc / hw.fs_max);
    label(b, x, y + 17, w, 13, 0, DIM, 1);
    rect(x, y + 47, w, 15, 5, SOFT, 1);
    const char *s[] = {"文档与桌面", "下载", "回收站", "应用与设置", "导入与导出"};
    unsigned colors[] = {ACCENT, 0x709fff, 0xff946d, 0xaf8de4, 0x45beb3};
    int z = x;
    for (int i = 0; i < 5; i++) {
        int n = use[i] * w / hw.fs_max;
        if (complete && n > 0)
            rect(z, y + 47, n, 15, 0, colors[i], 1);
        z += n;
        int ry = y + 106 + i * 35;
        if (hit(x, ry - 16, w, 34))
            rect(x - 5, ry - 16, w + 10, 33, 6, SOFT, 1);
        dot(x + 6, ry, 5, colors[i], 1);
        /* A 512 MiB axis may be subpixel. Use a second, labelled scale for the
           share of allocated space. Do not round nonzero usage up to a pixel. */
        if (complete && w >= 432 && hw.fs_alloc) {
            int bar = w * 23 / 100;
            int l = x + w * 29 / 100;
            int v = (int)(use[i] * bar / hw.fs_alloc);
            rect(l, ry - 3, bar, 6, 3, LINE, .68);
            if (v > 0)
                rect(l, ry - 3, v, 6, 3, colors[i], 1);
            char percent[44];
            FMT(percent, "占已用 %.1f%%", 100. * use[i] / hw.fs_alloc);
            label(percent, l + bar + 12, ry, w * 25 / 100, 12, 0, DIM, -1);
        }
        label(s[i], x + 24, y + 106 + i * 35, w / 2, 14, 0, INK, -1);
        fmt_size(f, sizeof f, use[i]);
        if (!complete)
            STR(f, "统计不完整");
        label(f, x + w / 2, y + 106 + i * 35, w / 2 - 6, 13, 1, INK, 1);
        add_hit(S_APP, i, x, y + 90 + i * 35, w, 34);
    }
    fmt_size(f, sizeof f, hw.fs_alloc);
    FMT(b, "个人卷  %u MiB   ·   已分配 %s   ·   剩余 %d 项", hw.fs_max >> 20, f,
        hw.fs_limit - hw.fs_entries);
    label(b, x, y + 77, w, 13, 0, DIM, -1);
    FMT(b, "正文 %d B · 分配 %d B · %d / %d 项", hw.fs_used, hw.fs_alloc, hw.fs_entries, hw.fs_limit);
    label(b, x, y + 290, w, 13, 0, DIM, -1);
    FMT(b, "PrismFS 2    /    提交 %u    /    %s", hw.fs_generation,
        hw.fs_health > 1 ? "只读恢复"
        : hw.fs_health   ? "已回退"
                         : "可读写");
    label(b, x, y + 318, w, 13, 0, DIM, -1);
    fmt_size(f, sizeof f, vol[0].capacity);
    FMT(b, "只读系统 %s    ·    内存临时缓存不计入个人卷", f);
    label(b, x, y + 344, w, 12, 0, DIM, -1);
    button(LAUNCH, FILES, "查看文件", x, y + 365, 110, 36, 0);
    button(LAUNCH, TRASH, "管理回收站", x + 123, y + 365, 126, 36, 0);
    button(S_VOLUMEINFO, 0, "卷详情", x + 260, y + 365, 103, 36, 0);
}
static int siteoff;
void paint_settings(Win *win) {
    int X = win->x, Y = win->y + CAPTION, W = win->w, H = win->h - CAPTION;
    rect(X, Y, 185, H, 0, PANEL, 1);
    edit_field(&find, X + 15, Y + 16, 155, 35, S_SEARCH, 0, "搜索设置");
    int ri = 0;
    const char *hint[] = {"深色浅色壁纸主题外观图标布局字圆角缩放透明度任务栏启动台组合",
                          "图标网格隐藏任务栏贴靠桌面时钟",
                          "文件扩展名缩略图鼠标滚轮滚动输入键盘英文复制粘贴便笺双击选词全选",
                          "日历网络时钟音量声音内存设备",
                          "磁盘容量清理回收站",
                          "下载历史收藏搜索主页标签权限",
                          "网页应用管理安装",
                          "版本重置偏好关机重启",
                          "显示器分辨率自适应窗口全屏屏幕鼠标集成共享剪贴板复制粘贴主机增强",
                          "网站数据来源权限存储缓存本地清理删除持久化弹窗播放",
                          "浏览器扩展插件网页深色暗色模式广告过滤屏蔽阅读身份标识代理例外"};
    static const char *keywords[] = {
        "appearance theme font wallpaper size zoom scale color dark light",
        "desktop taskbar menu windows snap clock icons",
        "files input keyboard mouse scroll english text copy paste clipboard html",
        "time clock date calendar audio volume sound network memory devices",
        "storage disk cleanup trash space",
        "browser downloads history bookmarks tabs privacy search home permissions",
        "web apps install sites favicon indexeddb",
        "about version reset recovery restore restart power shutdown",
        "virtualbox guest additions clipboard display resolution screen mouse integration host",
        "cookie origin web permissions storage cache indexeddb",
        "ua user agent chrome android webkit dark reader darkreader adguard filters content extensions"};
    for (int i = 0; i < COUNT(sections); i++) {
        if (find.value[0] && !strstr(sections[i], find.value) && !strstr(hint[i], find.value) &&
            !strcasestr(keywords[i], find.value))
            continue;
        int y = Y + 64 + ri++ * 40;
        if (pg == i || hit(X + 10, y, 165, 38))
            rect(X + 10, y, 165, 38, 7, pg == i ? TINT : SOFT, 1);
        if (pg == i)
            rect(X + 10, y + 10, 3, 18, 1, ACCENT, 1);
        icon(areas[i], X + 23, y + 10, 19);
        label(sections[i], X + 52, y + 19, 118, 14, pg == i, i == pg ? ACCENT : INK, -1);
        add_hit(S_PAGE, i, X + 10, y, 165, 38);
    }
    if (!ri)
        label("无匹配结果", X + 21, Y + 89, 150, 13, 0, DIM, -1);
    if (H > 544)
        label("ASTER  /  0.12.0-dev.1", X + 25, Y + H - 30, 151, 12, 1, DIM, -1);
    int x = X + 213, y = Y + 73, w = W - 245;
    char b[210];
    label(sections[pg], x, Y + 34, w, 23, 1, INK, -1);
    if (pg == 10) {
        addon_paint(x, Y + 64, w, H - 72);
        return;
    }
    if (pg == 5)
        button(S_CHECK, 10, "网页增强与 UA", x + w - 315, Y + 16, 137, 33, 0);
    if (pg == 9) {
        vault_paint(x, y - 7, w, H - 72);
        return;
    }
    if (pg == 0 || pg == 1 || pg == 2 || pg == 3 || pg == 5)
        button(S_GROUP, pg, "还原此页", x + w - 169, Y + 16, 92, 33, 0);
    FMT(b, "%02d / 11", pg + 1);
    label(b, x + w - 66, Y + 33, 66, 12, 1, DIM, 1);
#define ROW(i, n, v, a, k) row(x, y + (i) * 42, w, n, v, a, k)
#define TOG(i, n, k) toggle(x, y + (i) * 42, w, n, k)
    if (pg == 0) {
        look_paint(x, y - 10, w, H - 72);
    } else if (pg == 1) {
        ROW(0, "任务栏与启动台", rail_name(cfg.rail), S_LOOK, 803);
        TOG(1, "拖动到屏幕边缘贴靠", 2);
        TOG(2, "悬停末端暂看桌面", 3);
        TOG(3, "在桌面显示时间", 19);
        label("图标间距", x + 10, y + 188, 105, 14, 0, INK, -1);
        for (int j = 0; j < 3; j++)
            button(S_VIEW, j, ((const char *[]){"紧凑", "标准", "宽松"})[j], x + 113 + (w - 113) * j / 3,
                   y + 172, (w - 113) / 3 - 6, 32, cfg.grid == j);
        button(S_TOGGLE, 21, cfg.reduce ? "减少动效 · 开" : "减少动效 · 关", x + w - 159, y + 223, 154, 32,
               cfg.reduce);
        label("系统入口    ·    点击标记切换可见性", x, y + 240, w, 13, 1, DIM, -1);
        int step = (w - 96) / 6;
        for (int k = 0; k < 6; k++)
            label(names[k], x + 92 + k * step, y + 272, step, 12, 0, DIM, 0);
        for (int k = 0; k < 3; k++) {
            label(k == 0   ? "启动器"
                  : k == 1 ? "桌面"
                           : "任务栏",
                  x + 8, y + 306 + k * 37, 77, 13, 0, INK, -1);
            for (int j = 0; j < 6; j++) {
                int a = x + 92 + j * step, h = y + 290 + k * 37;
                button(S_HIDE, k * 10 + j,
                       k == 0 && j == STATUS    ? "保留"
                       : (cfg.hide[k] >> j & 1) ? "隐藏"
                                                : "显示",
                       a + 3, h, step - 6, 31, !(cfg.hide[k] >> j & 1));
            }
        }
    } else if (pg == 2) {
        ROW(0, "项目打开方式", cfg.dbl ? "双击" : "单击", S_TOGGLE, 4);
        label("默认视图", x + 10, y + 62, 105, 14, 0, INK, -1);
        for (int j = 0; j < 3; j++)
            button(S_VIEW, 3 + j, ((const char *[]){"详细列表", "图标", "分栏"})[j],
                   x + 113 + (w - 113) * j / 3, y + 46, (w - 113) / 3 - 6, 32, cfg.view == j);
        TOG(2, "显示隐藏文件", 5);
        TOG(3, "显示扩展名", 6);
        TOG(4, "按需加载缩略图", 7);
        ROW(5, "HTML 默认打开方式", cfg.openhtml ? "编辑源码" : "浏览器", S_TOGGLE, 15);
        label("便笺正文双击", x + 10, y + 272, w - 219, 14, 0, INK, -1);
        button(S_DBL, 0, "选词", x + w - 208, y + 255, 98, 32, !cfg.note_all);
        button(S_DBL, 1, "全选", x + w - 102, y + 255, 96, 32, cfg.note_all);
        TOG(7, "反向滚动", 9);
        label("每格滚动", x + 10, y + 356, 105, 14, 0, INK, -1);
        for (int j = 0; j < 3; j++)
            button(S_STEP, j + 2, ((const char *[]){"1 步", "2 步", "3 步"})[j], x + 113 + (w - 113) * j / 3,
                   y + 340, (w - 113) / 3 - 6, 32, cfg.scroll == j + 1);
        if (host_info.flags & LINK_ABS)
            ROW(9, "集成指针速度", "由主机控制", 0, 0);
        else {
            FMT(b, "PS/2 速度  %d%%", cfg.speed);
            label(b, x + 10, y + 401, 170, 13, 0, INK, -1);
            range(S_SPEED, x + 161, y + 382, w - 177, cfg.speed - 40, 160);
        }
    } else if (pg == 3) {
        char t[96];
        display_clock(t, sizeof t);
        ROW(0, "24 小时制", t, S_TOGGLE, 10);
        ROW(1, "日历", "查看月份…", CALENDAR, 0);
        FMT(b, "AC97   ·   %d%%", cfg.volume);
        label(hw.pcm ? b : "未检测到声卡", x + 9, y + 109, 145, 13, 1, INK, -1);
        if (hw.pcm)
            range(S_VOLUME, x + 156, y + 91, w - 165, cfg.volume, 100);
        uint8_t *q = (void *)&hw.ip;
        FMT(b, "%d.%d.%d.%d", q[0], q[1], q[2], q[3]);
        ROW(3, "以太网   ·   E1000",
            !hw.nic       ? "未检测到网卡"
            : hw.nic == 1 ? "网络线未连接"
            : hw.ip       ? b
                          : "正在获取地址",
            0, 0);
        FMT(b, "%u   /   %u", hw.rx, hw.tx);
        ROW(4, "收包 / 发包", b, 0, 0);
        FMT(b, "%d × %d   ·   管理…", hw.width, hw.height);
        ROW(5, "显示与主机", b, S_PAGE, 8);
        FMT(b, "%d / %d MiB", hw.ram_total - hw.ram_free, hw.ram_total);
        ROW(6, "内存已用 / 可管理", b, 0, 0);
        FMT(b, "%d / %d / %d", hw.processes, hw.tasks, hw.descriptors);
        ROW(7, "进程 / 任务 / 描述符", b, 0, 0);
        ROW(8, "键鼠", (host_info.flags & LINK_ABS) ? "集成指针   /   US" : "PS/2   /   US", 0, 0);
        ROW(9, "系统时区", "Asia / Shanghai", 0, 0);
    } else if (pg == 4)
        storage(x, y, w);
    else if (pg == 5) {
        label("搜索引擎", x + 9, y + 18, 108, 14, 0, INK, -1);
        int ew = (w - 116) / 3;
        button(S_ENGINE, 0, "必应", x + 96, y, ew - 8, 34, cfg.engine == 0);
        button(S_ENGINE, 1, "DuckDuckGo", x + 96 + ew, y, ew + 20, 34, cfg.engine == 1);
        button(S_ENGINE, 2, "百度", x + 124 + ew * 2, y, ew - 14, 34, cfg.engine == 2);
        ROW(1, "主页", *cfg.home ? cfg.home : "新标签页", S_HOME, 0);
        TOG(2, "启动时提供恢复上次会话", 12);
        TOG(3, "记录访问历史", 13);
        TOG(4, "显示收藏栏", 14);
        TOG(5, "显示新标签页常用入口", 18);
        TOG(6, "阻止普通网页自动弹窗", 16);
        ROW(7, "下载位置", cfg.download ? "桌面" : "下载", S_TOGGLE, 20);
        ROW(8, "清除历史记录", "选择范围…", W_CLEAR, 0);
        ROW(9, "网页权限与弹窗例外", "查看和撤销…", S_PERM, 0);
    } else if (pg == 6) {
        label("独立窗口 · 点击项目管理入口与数据，右侧为数据库与快照大小", x, y + 7, w, 13, 0, DIM, -1);
        int row = 0;
        for (int i = 0; i < APPCAP; i++)
            if (sites[i].enabled) {
                int j = row++ - siteoff;
                if (j < 0 || j >= 6)
                    continue;
                int z = y + 35 + j * 53;
                icon(SITE_ART(i), x + 8, z + 9, 32);
                label(sites[i].name, x + 54, z + 16, w - 258, 14, 1, INK, -1);
                {
                    char state[64];
                    site_size(i, state, sizeof state);
                    label(state, x + w - 205, z + 16, 141, 12, 0, DIM, 1);
                }
                label(sites[i].uri, x + 54, z + 34, w - 122, 12, 0, DIM, -1);
                tool(S_DELAPP, i, 22, x + w - 45, z + 4, 36, 0);
                add_hit(S_SITE, i, x, z, w - 56, 49);
            }
        if (!row) {
            logo(x + 44, y + 122, 49, ACCENT);
            label("还没有网页应用", x + 93, y + 107, w - 111, 19, 1, INK, -1);
            label("在浏览器菜单或 HTML 右键中选择「添加为应用」。", x + 93, y + 142, w - 98, 13, 0, DIM, -1);
            button(LAUNCH, WEB, "打开浏览器", x + 93, y + 188, 141, 37, 1);
        } else if (row > 6) {
            button(S_SITE, -2, "上一页", x, y + 369, 92, 32, 0);
            button(S_SITE, -1, "下一页", x + 101, y + 369, 92, 32, 0);
        }
    } else if (pg == 8) {
        host_page(x, y, w);
    } else {
        logo(x + 36, y + 45, 49, ACCENT);
        label("Aster  0.12.0-dev.1    /    夜航", x + 82, y + 31, w - 95, 23, 1, INK, -1);
        FMT(b, "自研 x86-64 内核   ·   WebKitGTK %u.%u.%u", webkit_get_major_version(),
            webkit_get_minor_version(), webkit_get_micro_version());
        label(b, x + 82, y + 64, w - 95, 13, 0, DIM, -1);
        label("实验系统  ·  未启用网页沙箱，请勿登录账号或存放隐私数据。", x, y + 118, w, 13, 1, DANGER, -1);
        label("本系统使用 MiSans 字体 · 小米科技有限责任公司", x, y + 147, w, 13, 0, DIM, -1);
        ROW(4, "键盘与操作说明", "查看", LAUNCH, HELPICON);
        ROW(5, "恢复窗口与外观等偏好", "保留文件和收藏", S_RESET, 0);
        ROW(6, "回收站", "浏览或还原", LAUNCH, TRASH);
        button(POWER, 1, "重新启动", x, y + 329, 122, 39, 0);
        button(POWER, 0, "关闭系统", x + 135, y + 329, 122, 39, 1);
    }
}
void paint_quick(int x, int y) {
    label("快捷控制", x + 21, y + 30, 180, 17, 1, INK, -1);
    tool(LAUNCH, STATUS, 8, x + 292, y + 13, 39, 0);
    button(S_THEME, !cfg.light, cfg.light ? "切至深色" : "切至浅色", x + 20, y + 64, 143, 41, 1);
    button(LAUNCH, HELPICON, "键盘速查", x + 173, y + 64, 157, 41, 0);
    if (hw.pcm) {
        tool(S_STEP, 1, hw.volume ? 12 : 13, x + 12, y + 130, 35, 0);
        range(S_VOLUME, x + 56, y + 128, 223, cfg.volume, 100);
        char b[42];
        FMT(b, "%d%%", cfg.volume);
        label(b, x + 283, y + 146, 53, 13, 1, INK, 1);
    } else
        label("未检测到声卡", x + 19, y + 147, 207, 13, 0, DIM, -1);
    label(hw.ip ? "以太网已连接" : "未连接网络", x + 19, y + 207, 139, 13, 0, DIM, -1);
    button(POWER, 1, "重启", x + 176, y + 190, 70, 36, 0);
    button(POWER, 0, "关机", x + 256, y + 190, 74, 36, 0);
}
void paint_calendar(int x, int y) {
    struct tm t = date;
    t.tm_mon += mon_offset;
    t.tm_mday = 1;
    mktime(&t);
    int yr = t.tm_year + 1900, mo = t.tm_mon, d = t.tm_wday;
    char b[64];
    FMT(b, "%d 年 %d 月", yr, mo + 1);
    label(b, x + 20, y + 31, 164, 17, 1, INK, -1);
    tool(S_CAL, -1, 4, x + 240, y + 14, 33, 0);
    tool(S_CAL, 1, 5, x + 281, y + 14, 33, 0);
    char *days[] = {"日", "一", "二", "三", "四", "五", "六"};
    for (int i = 0; i < 7; i++)
        label(days[i], x + 16 + i * 44, y + 74, 43, 12, 0, DIM, 0);
    for (int i = 1; i <= 31; i++) {
        t.tm_mday = i;
        mktime(&t);
        if (t.tm_mon != mo)
            break;
        int cx = x + 16 + ((i + d - 1) % 7) * 44, cy = y + 112 + ((i + d - 1) / 7) * 37;
        int today = !mon_offset && date.tm_mday == i;
        if (today)
            dot(cx + 21, cy, 16, ACCENT, 1);
        FMT(b, "%d", i);
        label(b, cx, cy, 43, 14, today, today ? CONTRAST : INK, 0);
    }
    button(S_CAL, 0, "回到今天", x + 20, y + 329, 300, 35, 0);
}
void settings_mouse(int a, int k) {
    switch (a) {
        case S_FOLLOW:
        case S_RESOLUTION:
        case S_HOSTTEXT: host_action(a, k); return;
        case S_CHECK: settings(k); return;
        case S_SEARCH: pick_editor(&find); break;
        case S_ADDON:
        case S_UA_OK:
        case S_ADDON_RESET:
        case S_ADDON_REMOVE:
        case S_ADDON_FORGET: addon_act(a, k); return;
        case S_DBL: cfg.note_all = k; break;
        case S_LOOK:
        case S_LOOK_OK: look_act(a, k); return;
        case S_VAULT:
        case S_VAULT_OK: vault_act(a, k); return;
        case S_PAGE:
            if (k != 0 && pg == 0)
                look_abort();
            if (k == 9) {
                vault_open(NULL);
                return;
            }
            if (k == 10)
                addon_home();
            pg = k;
            siteoff = 0;
            pick_editor(NULL);
            break;
        case S_TOGGLE:
            if (k < 0 || k >= COUNT(flags) || !flags[k])
                return;
            *flags[k] = !*flags[k];
            if (k == 1)
                for (int i = 0; i < NWINDOW; i++) {
                    Win *v = windows + i;
                    if (v->live)
                        v->y = CLAMP(v->y, HOME_Y, HOME_Y + AVH - v->h);
                }
            if (k == 11)
                update_wall();
            if (k == 16)
                popup_apply();
            if (k == 14)
                for (int i = 0; i < NWINDOW; i++)
                    if (browser(i))
                        web_size(i);
            break;
        case S_COLOR: cfg.accent = k; break;
        case S_THEME:
            look_abort();
            look_ink(k);
            break;
        case S_WALL:
            cfg.wall = k;
            update_wall();
            break;
        case S_ROUND: cfg.round = CLAMP(k, 0, 32); break;
        case S_PICK: files_choose(1); return;
        case S_VIEW:
            if (k < 3)
                cfg.grid = k;
            else
                cfg.view = k - 3;
            break;
        case S_FONTS: cfg.scale = cfg.scale ? 0 : 1; break;
        case S_VOLUME:
        case S_SPEED: {
            int n = CLAMP((mx - down.b.x) * 100 / MAX(1, down.b.w), 0, 100);
            if (a == S_VOLUME) {
                cfg.volume = n;
                syscall(AS_VOLUME, n);
            } else {
                cfg.speed = 40 + n * 160 / 100;
                syscall(AS_POINTER, cfg.speed);
            }
            dirty = 1;
            if (!buttons)
                save_settings();
            return;
        }
        case S_STEP:
            if (k == 1) {
                cfg.volume = cfg.volume ? 0 : 65;
                syscall(AS_VOLUME, cfg.volume);
            } else if (k >= 2 && k <= 4)
                cfg.scroll = k - 1;
            break;
        case S_HIDE:
            if (k != STATUS && k >= 0 && k < 30)
                cfg.hide[k / 10] ^= 1 << (k % 10);
            break;
        case S_CAL:
            mon_offset = k ? CLAMP(mon_offset + k, -1200, 1200) : 0;
            menu = 2;
            dirty = 1;
            return;
        case S_APP:
            if (k == 3) {
                popup(STATUS, 208);
                entry(S_CHECK, 6, "应用与数据快照");
                if (access(APPDIR, F_OK) == 0)
                    entry(S_APP, 7, "应用副本目录");
                entry(S_CHECK, 7, "管理系统偏好");
                return;
            }
            if (k == 7) {
                files_open(APPDIR, 1);
                return;
            }
            if (k == 4) {
                popup(STATUS, 192);
                entry(S_APP, 5, "收件箱");
                entry(S_APP, 6, "发件箱");
                return;
            }
            files_open(k == 1 ? DL : k == 2 ? BIN : k == 5 ? INBOX : k == 6 ? OUTBOX : DOCS, 1);
            return;
        case S_ENGINE: cfg.engine = CLAMP(k, 0, 2); break;
        case S_HOME:
            ask(STATUS, S_CHANGE, 0, "浏览器主页", "输入完整的 HTTPS 地址，留空恢复起始页。", "保存");
            askfield("主页", cfg.home);
            return;
        case S_CHANGE:
            if (*ARG(0) && (!g_str_has_prefix(ARG(0), "https://") || !valid_url(ARG(0), 0) ||
                            strlen(ARG(0)) >= sizeof cfg.home)) {
                toast("需要有效的 HTTPS 地址");
                return;
            }
            STR(cfg.home, ARG(0));
            break;
        case S_SITE:
            if (k < 0) {
                siteoff = CLAMP(siteoff + (k == -2 ? -6 : 6), 0, MAX(0, (site_count() - 1) / 6) * 6);
                dirty = 1;
                return;
            }
            if (k >= APPCAP || !sites[k].enabled)
                return;
            popup(STATUS, 240);
            entry(SITE_RUN, k, "打开应用");
            entry(SITE_EDIT, k, "编辑入口与授权…");
            if (sites[k].place & MANAGED)
                entry(SITE_UPDATE, k, "从原作更新副本…");
            entry(S_SNAP, k, "管理应用数据…");
            if (sites[k].place & APP_POPUP)
                entry(S_DENY_POPUP, k, "撤销此应用的弹窗许可");
            return;
        case S_DENY_POPUP: app_popup(k, 0); return;
        case S_SNAP:
        case S_SNAP_OK: {
            if (k < 0 || k >= APPCAP || !sites[k].enabled)
                return;
            if (web_app_running(k) >= 0) {
                toast("请先关闭应用，或从该窗口管理数据");
                return;
            }
            if (a == S_SNAP)
                site_preview(k, -1, 0);
            else
                site_purge(sites[k].id, 0, 0);
            return;
        }
        case S_PERM:
        case S_PERM_DEL:
        case S_PERM_OK: popup_settings(a, k); return;
        case S_DELAPP: site_action(SITE_DEL, k); return;
        case S_RESET:
            ask(STATUS, S_RESETOK, 0, "恢复系统默认偏好？",
                "还原系统与网页增强，清除 UA 和增强例外，关闭文字共享。保留文件与收藏。", "还原偏好");
            return;
        case S_VOLUMEINFO: {
            char s[256];
            Volume vol[2] = {};
            if (syscall(AS_VOLUMES, vol, 2) != 2) {
                toast("未能取得卷详情");
                return;
            }
            FMT(s, "单文件上限 %lu MiB · %d / %d 项 · 不含回退区与元数据", vol[1].max_file >> 20,
                hw.fs_entries, hw.fs_limit);
            ask(STATUS, CANCEL, 0, "PrismFS 2   /   固定卷", s, "关闭");
            FMT(s, "正文 %u B · 分配 %u B · 可分配 %u B", hw.fs_used, hw.fs_alloc, hw.fs_max - hw.fs_alloc);
            askfield("个人卷 · 4 KiB 分配块 · 时间 UTC 秒", s);
            FMT(s, "%lu MiB 周转块 + %lu KiB 双槽元数据", vol[1].rollback >> 20, vol[1].metadata >> 10);
            askfield("提交预留（不计入可写容量）", s);
            askfield("临时区与宿主机", "临时文件占内存，VDI 实际大小请在宿主机查看");
            pick_editor(NULL);
            return;
        }
        case S_DENSITY:
            if (hw.width < 1100 || hw.height < 770) {
                toast("当前显示模式不支持更多缩放级别");
                return;
            }
            cfg.density = CLAMP(k, 0, 2);
            set_scale();
            break;
        case S_GROUP: ask(STATUS, S_GROUP_OK, k, "恢复这一页的默认值？", sections[k], "恢复此页"); return;
        case S_GROUP_OK:
        case S_RESETOK: {
            Config v = defaults;
            int g = a == S_RESETOK ? -1 : k;
            if (g < 0) {
                if (!addon_reset())
                    return;
                look_abort();
                cfg = v;
                host_disconnect();
            } else if (g == 0) {
                look_restore();
                return;
            } else if (g == 1) {
                cfg.rail = v.rail;
                cfg.top = v.top;
                cfg.snap = v.snap;
                cfg.peek = v.peek;
                cfg.clock = v.clock;
                cfg.reduce = v.reduce;
                cfg.grid = v.grid;
                memcpy(cfg.hide, v.hide, sizeof v.hide);
            } else if (g == 2) {
                cfg.note_all = 0;
                cfg.dbl = v.dbl;
                cfg.view = v.view;
                cfg.show_ext = v.show_ext;
                cfg.hidden = v.hidden;
                cfg.thumb = v.thumb;
                cfg.openhtml = v.openhtml;
                cfg.speed = v.speed;
                cfg.scroll = v.scroll;
                cfg.invert = v.invert;
                cfg.sort = v.sort;
                cfg.reverse = v.reverse;
                memcpy(cfg.co, v.co, sizeof v.co);
                memcpy(cfg.cw, v.cw, sizeof v.cw);
            } else if (g == 3) {
                cfg.military = v.military;
                cfg.volume = v.volume;
                mon_offset = 0;
            } else if (g == 5) {
                cfg.engine = v.engine;
                *cfg.home = 0;
                cfg.history = v.history;
                cfg.block = v.block;
                cfg.restore = v.restore;
                cfg.quick = v.quick;
                cfg.download = v.download;
                cfg.bar = v.bar;
                cfg.sticky = v.sticky;
                cfg.days = v.days;
                cfg.recent = v.recent;
                cfg.compact = v.compact;
                cfg.search = v.search;
            }
            popup_apply();
            syscall(AS_VOLUME, cfg.volume);
            syscall(AS_POINTER, cfg.speed);
            set_scale();
            break;
        }
    }
    update_theme();
    save_settings();
    files_refresh();
}
void settings_wheel(int n) {
    if (pg == 9 && n)
        vault_key(n > 0 ? GDK_KEY_Page_Down : GDK_KEY_Page_Up);
}
void settings_key(guint sym) {
    if (editing == &find)
        edit_key(&find, sym, ctrl, 0);
    else if (pg == 0)
        look_key(sym);
    else if (pg == 9)
        vault_key(sym);
    else if (pg == 2 && ctrl && sym >= GDK_KEY_1 && sym <= GDK_KEY_3)
        settings_mouse(S_STEP, sym - GDK_KEY_1 + 2);
    else if (pg == 2 && sym >= GDK_KEY_1 && sym <= GDK_KEY_2)
        settings_mouse(S_DBL, sym - GDK_KEY_1);
    else if (pg == 5 && sym >= GDK_KEY_1 && sym <= GDK_KEY_3)
        settings_mouse(S_ENGINE, sym - GDK_KEY_1);
}
