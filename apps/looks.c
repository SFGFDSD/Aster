#include "aster.h"
/* Six independent selectors. A draft is live on screen but never published by
 * an unrelated settings write, by a site, or during normal shutdown. */
typedef struct {
    const char *name;
    int wall, pack, rail, launcher, light, glass, radius;
    unsigned base, panel, card, line, ink, dim, accent;
} Preset;
static const Preset book[] = {
    {"远潮", 5, 0, 0, 0, 0, 1, 21, 0x0A1229, 0x161B36, 0x232B4A, 0x343E5F, 0xF5F4FF, 0xB3B9D3, 0xFFC5A4},
    {"夜航黑", 0, 0, 1, 1, 0, 0, 13, 0x030D19, 0x0B192A, 0x14243A, 0x263951, 0xEFF5FF, 0x9DAFC7, 0x9DCAFF},
    {"石墨", 2, 2, 2, 2, 0, 0, 6, 0x101012, 0x19191B, 0x27272B, 0x38383D, 0xF6F6F9, 0xB0B0B9, 0xF1F1F4},
    {"霜瓷", 3, 3, 3, 0, 1, 0, 17, 0xFCFCFF, 0xF2F5FB, 0xE9EEFA, 0xD7DFF0, 0x141E33, 0x56637D, 0x3059C7},
    {"暮紫", 2, 4, 4, 3, 0, 1, 29, 0x171329, 0x26203C, 0x382F54, 0x4E426D, 0xFAF5FF, 0xCBBEE6, 0xD6BCFF},
    {"余晖", 1, 5, 4, 4, 0, 0, 15, 0x1D1513, 0x2D211E, 0x3B2B25, 0x543F36, 0xFFF3E4, 0xD2BAA9, 0xFFC185},
    {"纸页", 5, 6, 3, 5, 1, 0, 8, 0xFFFBF2, 0xF5EFE4, 0xEFE6D7, 0xD7CEBD, 0x322A26, 0x716559, 0x9F422A},
    {"蓝图", 8, 7, 5, 2, 0, 0, 3, 0x081738, 0x102752, 0x183464, 0x2E4D7F, 0xF2F7FF, 0xB1C6E6, 0x84D6FF},
    {"像素湖", 7, 8, 1, 1, 1, 0, 1, 0xEEEAF5, 0xDAD6E5, 0xFCFBFF, 0x878296, 0x211E30, 0x524E67, 0x494692},
    {"积木", 9, 9, 4, 4, 1, 0, 12, 0xFFF9E9, 0xFFE698, 0xFFFFFA, 0x282335, 0x262135, 0x574959, 0x4842C3},
    {"星轨", 10, 10, 2, 3, 0, 0, 18, 0x080913, 0x111421, 0x1B1F32, 0x323753, 0xF2F2FF, 0xACB0CC, 0xA7B5FF},
    {"叠岚", 4, 6, 5, 5, 1, 0, 14, 0xFAF9F6, 0xECECEB, 0xE3E7E9, 0xCDD3D7, 0x202938, 0x566171, 0xA1433D}};
static const char *skins[] = {"湖光立体", "轻彩 · 首版", "银墨", "白瓷", "光环", "剪纸",
                              "墨线",     "工程线",      "像素", "贴纸", "霓虹", "原版混合"};
static const char *rails[] = {"浮动坞", "经典底栏", "窄侧栏·左", "顶部通栏", "浮岛", "宽侧栏·左", "窄侧栏·右", "宽侧栏·右"};
static const char *shelves[] = {"常用", "应用库", "列表", "环形", "磁贴", "分栏"};
static const unsigned tones[2][8] = {
    {0xffc5a4, 0x9dcaff, 0xd0b6ff, 0xffa7bf, 0xfae893, 0xf2f2f7, 0xff9e8f, 0x84dcff},
    {0xa64b11, 0x235dcf, 0x7445b0, 0xad3260, 0x805500, 0x2a3040, 0xb33427, 0x02618f}};
static const char *tones_title[] = {"主题色", "霞杏", "冰蓝", "薰衣草", "玫红",
                                    "鹅黄",   "银灰", "珊瑚", "青空"};
static const int order_wall[] = {5, 0, 3, 2, 1, 4, 7, 8, 9, 10};
const char *rail_name(int k) {
    return rails[CLAMP(k, 0, 7)];
}
const char *shelf_name(void) {
    return shelves[cfg.launcher];
}
static unsigned mix(unsigned a, unsigned b, int q) {
    unsigned c = 0;
    for (int i = 0; i <= 16; i += 8)
        c |= ((((a >> i) & 255) * (100 - q) + ((b >> i) & 255) * q + 50) / 100) << i;
    return c;
}
static unsigned swatch(int i) {
    return i ? tones[!!cfg.light][i - 1] : book[cfg.look].accent;
}
void update_theme(void) {
    const Preset *v = &book[cfg.look];
    cfg.light = v->light;
    addon_theme();
    cfg.top = cfg.rail == 3;
    unsigned high = swatch(cfg.accent);
    theme = (Theme){.ink = v->ink,
                    .dim = v->dim,
                    .line = v->line,
                    .soft = v->card,
                    .base = v->base,
                    .panel = v->panel,
                    .accent = high,
                    .on = v->light ? 0xffffff : 0x09152a,
                    .tint = mix(v->panel, high, v->light ? 13 : 19),
                    .danger = v->light ? 0xb31f39 : 0xff8797};
    dirty = 1;
}
void look_ink(int light) {
    cfg.look = light ? 3 : 1;
    cfg.accent = 0;
    update_theme();
}
/* Save only the appearance fields. A combination must not contain browser
 * history, home page, text sharing, grants or any installed application. */
typedef struct {
    int version, look, accent, round, wall, pack, rail, launcher, opacity, tight, labels, fixedwall,
        fixedpack, fit, scale, density, clock;
    char custom[512];
} Style;
static Style snapshot(void) {
    Style s = {
        1,           cfg.look,  cfg.accent, cfg.round,     cfg.wall,      cfg.pack, cfg.rail,  cfg.launcher,
        cfg.opacity, cfg.tight, cfg.labels, cfg.fixedwall, cfg.fixedpack, cfg.fit,  cfg.scale, cfg.density,
        cfg.clock,   {0}};
    STR(s.custom, cfg.custom);
    return s;
}
static int safe(const Style *s) {
    return s->version == 1 && (unsigned)s->look < 12 && (unsigned)s->pack < 12 && (unsigned)s->rail < 8 &&
           (unsigned)s->launcher < 6 && (unsigned)s->accent < 9 && (unsigned)s->round <= 32 &&
           (unsigned)s->wall <= 10 && s->opacity >= 78 && s->opacity <= 100 && (unsigned)s->scale <= 1 &&
           (unsigned)s->density < 3 && memchr(s->custom, 0, sizeof s->custom) &&
           (s->wall != 6 ||
            (g_utf8_validate(s->custom, -1, NULL) && !strstr(s->custom, "/../") &&
             (g_str_has_prefix(s->custom, DOCS "/") || g_str_has_prefix(s->custom, MEDIA "/"))));
}
static void use(Config *out, const Style *v) {
    out->look = v->look;
    out->light = book[v->look].light;
    out->accent = v->accent;
    out->round = v->round;
    out->wall = v->wall;
    out->pack = v->pack;
    out->rail = v->rail;
    out->top = v->rail == 3;
    out->launcher = v->launcher;
    out->opacity = v->opacity;
    out->tight = !!v->tight;
    out->labels = !!v->labels;
    out->fixedwall = !!v->fixedwall;
    out->fixedpack = !!v->fixedpack;
    out->fit = !!v->fit;
    out->scale = v->scale;
    out->density = v->density;
    out->clock = !!v->clock;
    STR(out->custom, v->custom);
}
static Style prior, slots[3];
static int tab, preview, initialized, control;
static const int radii[] = {0, 3, 6, 8, 12, 13, 17, 21, 29};
static void slotfile(char path[96], int i) {
    g_snprintf(path, 96, CFG "/Style-%u", i + 1);
}
static void init(void) {
    if (initialized)
        return;
    initialized = 1;
    for (int i = 0; i < COUNT(slots); i++) {
        Style st;
        char path[96];
        slotfile(path, i);
        if (read_checked(path, &st, sizeof st) && safe(&st))
            slots[i] = st;
    }
}
static gint64 measure_from;
void style_presented(void) {
    if (measure_from) {
        gint64 delta = g_get_monotonic_time() - measure_from;
        measure_from = 0;
        if (diagnostics)
            art_metrics((int)((delta + 500) / 1000));
    }
}
static void apply_view(const Style *old) {
    if (diagnostics)
        measure_from = g_get_monotonic_time();
    update_theme();
    if (old->density != cfg.density || old->rail != cfg.rail)
        set_scale();
    else if (old->wall != cfg.wall || old->fit != cfg.fit || !EQ(old->custom, cfg.custom))
        update_wall();
    if (diagnostics)
        fprintf(stderr,
                "[style] draft=%d preset=%d icons=%d wallpaper=%d bar=%d launcher=%d radius=%d density=%d\n",
                preview, cfg.look, cfg.pack, cfg.wall, cfg.rail, cfg.launcher, cfg.round, cfg.density);
    dirty = 1;
}
static void begin(void) {
    if (!preview) {
        prior = snapshot();
        preview = 1;
    }
}
void look_saved_config(Config *out) {
    if (preview)
        use(out, &prior);
}
int look_dirty(void) {
    return preview;
}
void look_abort(void) {
    if (!preview)
        return;
    Style before = snapshot();
    preview = 0;
    use(&cfg, &prior);
    apply_view(&before);
}
static void publish(void) {
    if (!preview) {
        toast("已是当前搭配");
        return;
    }
    preview = 0;
    save_settings();
    if (!settings_published()) {
        preview = 1;
        look_abort();
        save_settings();
        toast("外观未能保存，已恢复上一次搭配");
        return;
    }
    toast("已保存当前搭配");
}
void look_restore(void) {
    look_abort();
    Style base = {.version = 1,
                  .look = 1,
                  .round = 13,
                  .wall = 0,
                  .pack = 0,
                  .rail = 1,
                  .launcher = 1,
                  .opacity = 100,
                  .labels = 1,
                  .clock = 1};
    STR(base.custom, cfg.custom);
    begin();
    use(&cfg, &base);
    tab = 0;
    apply_view(&prior);
    publish();
}
void look_picture(const char *path) {
    if (strlen(path) >= sizeof cfg.custom) {
        toast("图片路径过长");
        return;
    }
    int outside = front() != STATUS;
    if (outside)
        look_abort();
    else
        tab = 2;
    begin();
    cfg.wall = 6;
    cfg.fixedwall = 1;
    STR(cfg.custom, path);
    update_wall();
    if (outside)
        publish();
    else
        toast("已预览自选图片，请应用或取消");
}
static void choose(int k) {
    const Preset *v = &book[k];
    cfg.look = k;
    cfg.rail = v->rail;
    cfg.launcher = v->launcher;
    cfg.accent = 0;
    cfg.round = v->radius;
    if (!cfg.fixedpack)
        cfg.pack = v->pack;
    if (!cfg.fixedwall)
        cfg.wall = v->wall;
    cfg.opacity = v->glass ? 92 : 100;
    cfg.tight = 0;
    cfg.labels = k != 2 && k != 10;
}
enum {
    SELECT = 100,
    ICONS = 120,
    PAPER = 140,
    RAIL = 160,
    SHELF = 170,
    TONE = 190,
    RADIUS = 210,
    ALPHA = 250,
    SCALE = 270,
    LOAD = 280,
    WRITE = 290,
    LOCK_PACK = 301,
    LOCK_WALL,
    FILE_WALL,
    FIT,
    CLOCK,
    TIGHT,
    LABELS,
    TYPE,
    ABORT,
    COMMIT,
    TYPE_MAIN,
    TABS = 800
};
static void save_slot(int i) {
    Style a = snapshot(), test;
    char path[96];
    slotfile(path, i);
    if (!safe(&a) || !save_checked(path, &a, sizeof a) || !read_checked(path, &test, sizeof test) ||
        memcmp(&test, &a, sizeof a)) {
        toast("组合保存失败，请检查个人卷");
        if (diagnostics)
            fprintf(stderr, "[style] slot save failed\n");
        return;
    }
    slots[i] = a;
    toast("组合已保存 · 不会自动更改开机外观");
}
void look_act(int action, int k) {
    init();
    pick_editor(NULL);
    dirty = 1;
    if (action == S_LOOK_OK) {
        if (k >= 0 && k < 3)
            save_slot(k);
        return;
    }
    if (k >= TABS && k < TABS + 6) {
        tab = k - TABS;
        control = 0;
        settings(0);
        return;
    }
    if (k == ABORT) {
        look_abort();
        return;
    }
    if (k == COMMIT) {
        publish();
        return;
    }
    if (k == FILE_WALL) {
        files_choose(1);
        return;
    }
    if (k >= WRITE && k < WRITE + 3) {
        if (slots[k - WRITE].version)
            ask(STATUS, S_LOOK_OK, k - WRITE, "覆盖已保存的搭配？",
                "只替换这一格的外观组合，不改当前开机偏好或网页资料。", "确认覆盖");
        else
            save_slot(k - WRITE);
        return;
    }
    if (k >= SCALE && k < SCALE + 3 && k != SCALE && (hw.width < 1100 || hw.height < 770)) {
        toast("当前分辨率较低，请先增大画面");
        return;
    }
    Style old = snapshot();
    begin();
    if (k >= SELECT && k < SELECT + 12)
        choose(k - SELECT);
    else if (k >= ICONS && k < ICONS + 12) {
        cfg.pack = k - ICONS;
        cfg.fixedpack = 1;
    } else if (k >= PAPER && k < PAPER + 10) {
        cfg.wall = order_wall[k - PAPER];
        cfg.fixedwall = 1;
    } else if (k >= RAIL && k < RAIL + 8) {
        cfg.rail = k - RAIL;
        cfg.labels = cfg.rail != 2 && cfg.rail != 6;
    } else if (k >= SHELF && k < SHELF + 6)
        cfg.launcher = k - SHELF;
    else if (k >= TONE && k < TONE + 9)
        cfg.accent = k - TONE;
    else if (k >= RADIUS && k <= RADIUS + 32)
        cfg.round = k - RADIUS;
    else if (k >= ALPHA && k <= ALPHA + 3)
        cfg.opacity = ((int[]){100, 96, 92, 86})[k - ALPHA];
    else if (k >= SCALE && k < SCALE + 3)
        cfg.density = k - SCALE;
    else if (k >= LOAD && k < LOAD + 3 && safe(&slots[k - LOAD]))
        use(&cfg, &slots[k - LOAD]);
    else
        switch (k) {
            case LOCK_PACK:
                cfg.fixedpack = !cfg.fixedpack;
                if (!cfg.fixedpack)
                    cfg.pack = book[cfg.look].pack;
                break;
            case LOCK_WALL:
                cfg.fixedwall = !cfg.fixedwall;
                if (!cfg.fixedwall)
                    cfg.wall = book[cfg.look].wall;
                break;
            case FIT: cfg.fit = !cfg.fit; break;
            case TIGHT: cfg.tight = !cfg.tight; break;
            case CLOCK: cfg.clock = !cfg.clock; break;
            case LABELS: cfg.labels = !cfg.labels; break;
            case TYPE:
            case TYPE_MAIN: cfg.scale = k == TYPE; break;
            default: break;
        }
    apply_view(&old);
    Style next = snapshot();
    if (!memcmp(&next, &prior, sizeof next))
        preview = 0;
}
void look_key(guint sym) {
    if (sym == GDK_KEY_Escape)
        look_abort();
    if (sym == GDK_KEY_Return)
        publish();
    if (sym == GDK_KEY_Left || sym == GDK_KEY_Right) {
        tab = (tab + (sym == GDK_KEY_Right ? 1 : 5)) % 6;
        control = 0;
        dirty = 1;
        return;
    }
    if (tab == 4 && (sym == GDK_KEY_Down || sym == GDK_KEY_Up || sym == GDK_KEY_Tab)) {
        control = (control + (sym == GDK_KEY_Up || (shift && sym == GDK_KEY_Tab) ? 5 : 1)) % 6;
        dirty = 1;
        return;
    }
    if (shift) {
        if (sym == GDK_KEY_exclam)
            sym = GDK_KEY_1;
        else if (sym == GDK_KEY_at)
            sym = GDK_KEY_2;
        else if (sym == GDK_KEY_numbersign)
            sym = GDK_KEY_3;
    }
    if (tab == 1 && sym == GDK_KEY_space) {
        look_act(S_LOOK, LOCK_PACK);
        return;
    }
    if (tab == 2 && sym == GDK_KEY_space) {
        look_act(S_LOOK, LOCK_WALL);
        return;
    }
    if (tab == 2 && (sym == GDK_KEY_o || sym == GDK_KEY_O)) {
        look_act(S_LOOK, FILE_WALL);
        return;
    }
    if (tab == 2 && (sym == GDK_KEY_f || sym == GDK_KEY_F)) {
        look_act(S_LOOK, FIT);
        return;
    }
    if (tab == 3 && sym == GDK_KEY_space) {
        look_act(S_LOOK, LABELS);
        return;
    }
    if (tab == 3 && (sym == GDK_KEY_d || sym == GDK_KEY_D)) {
        look_act(S_LOOK, TIGHT);
        return;
    }
    if (sym >= GDK_KEY_1 && sym <= GDK_KEY_9) {
        int i = sym - GDK_KEY_1 + (shift ? 9 : 0);
        if (tab < 3 && i < (tab == 2 ? 10 : 12))
            look_act(S_LOOK, (tab == 0 ? SELECT : tab == 1 ? ICONS : PAPER) + i);
        else if (tab == 3 && i < (ctrl ? 6 : 8))
            look_act(S_LOOK, (ctrl ? SHELF : RAIL) + i);
        else if (tab == 4 && i < 9) {
            if (!control)
                look_act(S_LOOK, TONE + i);
            if (control == 1)
                look_act(S_LOOK, RADIUS + radii[i]);
            if (control == 2 && i < 4)
                look_act(S_LOOK, ALPHA + i);
            if (control == 3 && i < 3)
                look_act(S_LOOK, SCALE + i);
            if (control == 4 && i < 2)
                look_act(S_LOOK, i ? TYPE : TYPE_MAIN);
            if (control == 5 && i < 2 && cfg.clock != !i)
                look_act(S_LOOK, CLOCK);
        } else if (tab == 5 && i < 3 && (ctrl || slots[i].version))
            look_act(S_LOOK, (ctrl ? WRITE : LOAD) + i);
    }
}
static cairo_surface_t *thumbs[11];
static void photo(int id, int x, int y, int w, int h) {
    if (!thumbs[id]) {
        char file[100];
        FMT(file, "/system/previews/%s", base(wallfiles[id]));
        thumbs[id] = load_image(file, 288);
    }
    cairo_surface_t *s = thumbs[id];
    if (!s)
        return;
    int sw = cairo_image_surface_get_width(s), sh = cairo_image_surface_get_height(s);
    double z = MAX((double)w / sw, (double)h / sh);
    int a = ceil(sw * z), b = ceil(sh * z);
    cairo_save(cr);
    path(x, y, w, h, MIN(9, ROUND));
    cairo_clip(cr);
    picture(s, x + (w - a) / 2, y + (h - b) / 2, a, b, 1);
    cairo_restore(cr);
}
static void chip(int k, const char *s, int x, int y, int w, int h, int on) {
    int hover = hit(x, y, w, h);
    int r = MIN(ROUND, 8);
    rect(x, y, w, h, r, on ? TINT : hover ? mix(SOFT, INK, 6) : SOFT, 1);
    if (on || hover)
        border(x, y, w, h, r, ACCENT, on ? .94 : .45);
    label(s, x + 3, y + h / 2, w - 6, 13, on, on ? ACCENT : INK, 0);
    add_hit(S_LOOK, k, x, y, w, h);
}
static void check(int x, int y, unsigned ink, unsigned base) {
    dot(x, y, 8, ink, 1);
    line(x - 3, y, x - 1, y + 2.5, 1.6, base, 1);
    line(x - 1, y + 2.5, x + 3.5, y - 2.8, 1.6, base, 1);
}
static void card(int k, int x, int y, int w, int h, int fill, int on) {
    rect(x, y, w, h, MIN(ROUND, 11), fill, 1);
    add_hit(S_LOOK, k, x, y, w, h);
    border(x, y, w, h, MIN(ROUND, 11), on ? ACCENT : LINE, on || hit(x, y, w, h) ? 1 : .57);
    if (on)
        border(x + 1, y + 1, w - 2, h - 2, MIN(ROUND, 10), ACCENT, .68);
}
static void options(int id, const char *const *list, int n, int sel, int x, int y, int w, int h) {
    for (int i = 0; i < n; i++) {
        int a = x + i * (w + 5) / n, z = x + (i + 1) * (w + 5) / n - 5;
        chip(id + i, list[i], a, y, z - a, h, i == sel);
    }
}
void look_paint(int x, int y, int w, int h) {
    init();
    static const char *parts[] = {"主题", "图标", "壁纸", "布局", "细调", "组合"};
    int gap = 8, bottom = y + h - 41, top = y + 47, space = bottom - top - 11;
    char s[160];
    options(TABS, parts, 6, tab, x, y, w, 33);
    if (tab == 0 || tab == 1) {
        if (tab == 1)
            space -= 39;
        int r = (space + gap) / 4, c = (w + gap) / 3;
        for (int i = 0; i < 12; i++) {
            int a = x + i % 3 * c, b = top + i / 3 * r, bw = c - gap, bh = r - gap,
                sel = i == (tab ? cfg.pack : cfg.look);
            if (!tab) {
                const Preset *p = book + i;
                card(SELECT + i, a, b, bw, bh, p->panel, sel);
                int sz = MIN(bh - 14, bw * 38 / 100);
                photo(p->wall, a + 7, b + 7, sz, bh - 14);
                int nx = a + sz + 15;
                FMT(s, "%c  %s", 'A' + i, p->name);
                label(s, nx, b + bh / 2 - 9, bw - sz - 18, 13, 1, p->ink, -1);
                for (int z = 0; z < 3; z++)
                    dot(nx + 5 + z * 15, b + bh / 2 + 11, 5,
                        z == 0   ? p->line
                        : z == 1 ? p->ink
                                 : p->accent,
                        1);
                if (sel)
                    check(a + sz, b + bh - 15, p->accent, p->base);
            } else {
                card(ICONS + i, a, b, bw, bh, sel ? TINT : PANEL, sel);
                int step = MIN((bw - 16) / 4, MIN(bh - 26, 38)), sz = MIN(step - 4, 32);
                int old = cfg.pack;
                cfg.pack = i;
                for (int j = 0; j < 4; j++)
                    icon(j == 3 ? STATUS : j, a + (bw - 4 * step) / 2 + j * step + 2, b + (bh - 20 - sz) / 2,
                         sz);
                cfg.pack = old;
                label(skins[i], a + 6, b + bh - 14, bw - 12, 12, sel, sel ? ACCENT : INK, 0);
            }
        }
        if (tab) {
            label(cfg.fixedpack ? "切换主题时保留这组图标" : "切换主题时一起更换图标", x, bottom - 28,
                  w - 140, 13, 0, DIM, -1);
            chip(LOCK_PACK, cfg.fixedpack ? "改为跟随主题" : "保留当前图标", x + w - 136, bottom - 44, 136,
                 32, 0);
        }
    } else if (tab == 2) {
        int c = (w + gap) / 5, r = (space - 70) / 2;
        for (int i = 0; i < 10; i++) {
            int id = order_wall[i], on = cfg.wall == id, a = x + i % 5 * c, b = top + i / 5 * r;
            card(PAPER + i, a, b, c - gap, r - gap, on ? TINT : PANEL, on);
            photo(id, a + 5, b + 5, c - gap - 10, r - gap - 36);
            label(wallnames[id], a + 2, b + r - gap - 16, c - gap - 4, 13, on, on ? ACCENT : INK, 0);
            if (on)
                check(a + c - gap - 17, b + 18, ACCENT, CONTRAST);
        }
        label(cfg.wall == 6 ? base(cfg.custom) : wallnames[cfg.wall], x + 2, bottom - 73, w - 5, 13, 1, INK,
              -1);
        int cw = (w + 6) / 3;
        chip(FILE_WALL, "选本机图片…", x, bottom - 47, cw - 6, 34, cfg.wall == 6);
        chip(FIT, cfg.fit ? "完整显示" : "铺满桌面", x + cw, bottom - 47, cw - 6, 34, cfg.fit);
        chip(LOCK_WALL, cfg.fixedwall ? "已锁定壁纸" : "跟随主题", x + cw * 2, bottom - 47, cw - 6, 34,
             cfg.fixedwall);
    } else if (tab == 3) {
        int c = (w + gap) / 4, r = (space - 148) / 2;
        FMT(s, "任务栏　/　%s", rail_name(cfg.rail));
        label(s, x, top + 10, w, 14, 1, INK, -1);
        for (int i = 0; i < 8; i++) {
            int a = x + i % 4 * c, b = top + 28 + i / 4 * r, t = c - gap, q = r - gap;
            int on = cfg.rail == i;
            card(RAIL + i, a, b, t, q, on ? TINT : PANEL, on);
            int u = a + 12, v = b + 9, d = t - 24, f = q - 37;
            rect(u, v, d, f, 4, LINE, .72);
            if (i == 2 || i == 5 || i == 6 || i == 7) {
                int rw = i == 2 || i == 6 ? 9 : d / 4;
                rect(u + (i >= 6 ? d - rw : 0), v, rw, f, 3, ACCENT, 1);
            }
            else if (i == 4) {
                for (int j = 0; j < 3; j++)
                    rect(u + 4 + (d - 6) * j / 3, v + f - 10, (d - 6) / 3 - 3, 7, 3, ACCENT, 1);
            } else {
                if (i == 0)
                    rect(u, v, d, 3, 1, ACCENT, .75);
                rect(u + (i ? 0 : d / 4), i == 3 ? v : v + f - 8, i ? d : d / 2, 7, 3, ACCENT, 1);
            }
            label(rails[i], a, b + q - 15, t, 13, on, on ? ACCENT : INK, 0);
        }
        label("启动台", x, bottom - 107, w, 14, 1, INK, -1);
        options(SHELF, shelves, 6, cfg.launcher, x, bottom - 90, w, 33);
        int split = (w + 7) / 2;
        chip(LABELS, cfg.labels ? "显示应用名" : "只显示图标", x, bottom - 47, split - 7, 33, cfg.labels);
        chip(TIGHT, cfg.tight ? "紧凑间距" : "舒展间距", x + split, bottom - 47, split - 7, 33, cfg.tight);
    } else if (tab == 4) {
        int dy = space / 6, u = x + 88, d = w - 88;
        const char *labels[] = {"强调色", "圆角", "不透明度", "界面缩放", "文字大小", "桌面时钟"};
        for (int i = 0; i < 6; i++) {
            int b = top + dy * i + (dy - 32) / 2;
            if (i == 1)
                FMT(s, "圆角 %d", cfg.round);
            else
                STR(s, labels[i]);
            label(s, x, b + 16, 84, 13, i == control, i == control ? ACCENT : INK, -1);
            if (i != 5)
                rect(x, top + dy * (i + 1) - 1, w, 1, 0, LINE, .52);
            if (i == 0) {
                int q = (d - 56) / 9;
                for (int j = 0; j < 9; j++) {
                    int cx = u + j * q + q / 2;
                    unsigned col = swatch(j);
                    if (!j)
                        border(cx - 13, b + 3, 26, 26, 6, LINE, 1);
                    dot(cx, b + 16, 10, col, 1);
                    if (j == cfg.accent)
                        check(cx, b + 16, col, CONTRAST);
                    add_hit(S_LOOK, TONE + j, u + j * q, b, q, 32);
                }
                label(tones_title[cfg.accent], u + 9 * q, b + 16, d - 9 * q, 12, 0, DIM, 1);
            } else if (i == 1) {
                int q = d / COUNT(radii);
                for (int j = 0; j < COUNT(radii); j++) {
                    int n = radii[j];
                    FMT(s, "%d", n);
                    chip(RADIUS + n, s, u + q * j, b, q - 4, 32, cfg.round == n);
                }
            } else if (i == 2) {
                const char *list[] = {"实色", "96%", "92%", "86%"};
                options(ALPHA, list, 4,
                        cfg.opacity == 100  ? 0
                        : cfg.opacity == 96 ? 1
                        : cfg.opacity == 92 ? 2
                                            : 3,
                        u, b, d, 32);
            } else if (i == 3) {
                const char *list[] = {"100%", "110%", "120%"};
                options(SCALE, list, 3, density(), u, b, d, 32);
            } else if (i == 4) {
                chip(TYPE_MAIN, "标准", u, b, d / 2 - 5, 32, !cfg.scale);
                chip(TYPE, "较大", u + d / 2, b, d / 2, 32, cfg.scale);
            } else {
                chip(CLOCK, cfg.clock ? "显示" : "隐藏", u, b, d / 2 - 5, 32, cfg.clock);
                label("↑ ↓ 选行 · 数字键选项", u + d / 2 + 5, b + 16, d / 2 - 6, 12, 0, DIM, 1);
            }
        }
    } else {
        int r = (space - 34) / 3;
        label("1–3 预览 · Ctrl + 数字存入。仅保存外观。", x, top + 9, w, 13, 0, DIM, -1);
        for (int i = 0; i < 3; i++) {
            int a = top + 32 + r * i;
            Style *v = slots + i;
            rect(x, a, w, r - 9, 9, PANEL, 1);
            FMT(s, "组合 %d　/　%s", i + 1, v->version ? book[v->look].name : "尚未保存");
            label(s, x + 15, a + (r - 9) / 2 - 12, w - 208, 14, 1, INK, -1);
            if (v->version)
                FMT(s, "%s  ·  %s  ·  %s", skins[v->pack], wallnames[v->wall], rails[v->rail]);
            else
                STR(s, "保存后可在此预览或覆盖");
            label(s, x + 15, a + (r - 9) / 2 + 12, w - 200, 12, 0, DIM, -1);
            if (v->version)
                chip(LOAD + i, "预览", x + w - 173, a + (r - 9) / 2 - 17, 72, 34, 0);
            chip(WRITE + i, v->version ? "覆盖…" : "存入", x + w - 92, a + (r - 9) / 2 - 17, 79, 34, 0);
        }
    }
    rect(x, bottom - 5, w, 1, 0, LINE, .74);
    FMT(s, "%s　·　%s　/　%s　/　%s", preview ? "预览" : "已应用", book[cfg.look].name, skins[cfg.pack],
        rail_name(cfg.rail));
    label(s, x, bottom + 19, w - 180, 13, 0, preview ? ACCENT : DIM, -1);
    chip(ABORT, "取消", x + w - 166, bottom + 3, 75, 34, 0);
    button(S_LOOK, COMMIT, "应用", x + w - 84, bottom + 3, 84, 34, 1);
}
