#include "aster.h"
#include <pango/pangofc-font.h>
static PangoLayout *layout;
static PangoFontDescription *font[90][2];
void color(unsigned c, double a) {
    cairo_set_source_rgba(cr, ((c >> 16) & 255) / 255., ((c >> 8) & 255) / 255., (c & 255) / 255., a);
}
void path(int x, int y, int w, int h, double r) {
    cairo_new_path(cr);
    if (r < .5) {
        cairo_rectangle(cr, x, y, w, h);
        return;
    }
    r = MIN(r, MIN(w, h) * .5);
    cairo_new_sub_path(cr);
    cairo_arc(cr, x + w - r, y + r, r, -M_PI_2, 0);
    cairo_arc(cr, x + w - r, y + h - r, r, 0, M_PI_2);
    cairo_arc(cr, x + r, y + h - r, r, M_PI_2, M_PI);
    cairo_arc(cr, x + r, y + r, r, M_PI, 3 * M_PI_2);
    cairo_close_path(cr);
}
void rect(int x, int y, int w, int h, double r, unsigned c, double a) {
    if (w < 1 || h < 1)
        return;
    path(x, y, w, h, r);
    color(c, a);
    cairo_fill(cr);
}
/* The next fill in render_win() completely covers the centre of an
 * opaque window. Avoid four passes of alpha blending behind that fill.
 * Only the internal cut-out has hard edges; keep the normal antialiasing
 * for every visible arc. The guard stays fully inside at all UI scales.
 * The outer clip contains the largest shadow plus a two-pixel margin.
 * Never discard the layers visible through a translucent window. */
void window_shadow(int x, int y, int w, int h, int r, int opacity) {
    int margin = r + 2;
    int skip = opacity == 100 && r >= 0 && w > 2 * margin && h > 4;
    if (skip) {
        /* A pre-existing antialiased clip may expose some shadow at its
         * edge even through a fully opaque fill. Require a simple hard
         * rectangle (the normal desktop surface), otherwise draw it all. */
        cairo_rectangle_list_t *clip = cairo_copy_clip_rectangle_list(cr);
        cairo_matrix_t m;
        cairo_get_matrix(cr, &m);
        skip = clip->status == CAIRO_STATUS_SUCCESS && clip->num_rectangles == 1 &&
               m.xx >= 1 && m.yy >= 1 && m.xy == 0 && m.yx == 0;
        cairo_rectangle_list_destroy(clip);
    }
    if (skip) {
        cairo_save(cr);
        cairo_antialias_t aa = cairo_get_antialias(cr);
        cairo_fill_rule_t rule = cairo_get_fill_rule(cr);
        cairo_set_antialias(cr, CAIRO_ANTIALIAS_NONE);
        cairo_set_fill_rule(cr, CAIRO_FILL_RULE_EVEN_ODD);
        cairo_new_path(cr);
        cairo_rectangle(cr, x - 14, y - 9, w + 28, h + 28);
        cairo_rectangle(cr, x + margin, y + 2, w - 2 * margin, h - 4);
        cairo_clip(cr);
        cairo_set_antialias(cr, aa);
        cairo_set_fill_rule(cr, rule);
    }
    for (int j = 12; j >= 2; j -= 3)
        rect(x - j, y - j + 5, w + 2 * j, h + 2 * j, r + j, 0, .062);
    if (skip)
        cairo_restore(cr);
}
void border(int x, int y, int w, int h, double r, unsigned c, double a) {
    path(x, y, w, h, r);
    color(c, a);
    cairo_set_line_width(cr, 1);
    cairo_stroke(cr);
}
void dot(double x, double y, double r, unsigned c, double a) {
    cairo_new_path(cr);
    cairo_arc(cr, x, y, r, 0, 2 * M_PI);
    color(c, a);
    cairo_fill(cr);
}
void ring(double x, double y, double r, double width, unsigned c, double a) {
    cairo_new_path(cr);
    cairo_arc(cr, x, y, r, 0, 2 * M_PI);
    color(c, a);
    cairo_set_line_width(cr, width);
    cairo_stroke(cr);
}
void line(double x, double y, double a, double b, double l, unsigned c, double alpha) {
    cairo_new_path(cr);
    cairo_move_to(cr, x, y);
    cairo_line_to(cr, a, b);
    color(c, alpha);
    cairo_set_line_width(cr, l);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_stroke(cr);
}
/* Layout metrics and painting must share the CURRENT scale. A layout
 * created in a previous video mode is not a reusable pixel grid. Never
 * filter a small text bitmap, and do not assume RGB/BGR order in a VM. */
void type_layout(PangoLayout *layout) {
    PangoContext *p = pango_layout_get_context(layout);
    if (!pango_cairo_context_get_font_options(p) || !g_object_get_data(G_OBJECT(layout), "aster-type")) {
        cairo_font_options_t *opt = cairo_font_options_create();
        cairo_font_options_set_antialias(opt, CAIRO_ANTIALIAS_GRAY);
        cairo_font_options_set_hint_style(opt, CAIRO_HINT_STYLE_NONE);
        cairo_font_options_set_hint_metrics(opt, CAIRO_HINT_METRICS_OFF);
        pango_cairo_context_set_font_options(p, opt);
        pango_context_set_round_glyph_positions(p, FALSE);
        cairo_font_options_destroy(opt);
        g_object_set_data(G_OBJECT(layout), "aster-type", GINT_TO_POINTER(1));
    }
    cairo_matrix_t m;
    cairo_get_matrix(cr, &m);
    const PangoMatrix *v = pango_context_get_matrix(p);
    if (!v && m.xx == 1 && m.yy == 1 && m.xy == 0 && m.yx == 0)
        return;
    if (!v || fabs(v->xx - m.xx) > .00001 || fabs(v->yy - m.yy) > .00001 || fabs(m.xy - v->xy) > .00001 ||
        fabs(m.yx - v->yx) > .00001)
        pango_cairo_update_layout(cr, layout);
}
void ink_origin(double x, double y) {
    cairo_user_to_device(cr, &x, &y);
    x = round(x);
    y = round(y);
    cairo_device_to_user(cr, &x, &y);
    cairo_move_to(cr, x, y);
}
/* Render outlines on the final target and CTM. Editing, selection and display
 * share one layout. No device tile, nonlinear ink transfer or enlarged mask. */
void ink_show(PangoLayout *p) {
    static int seen;
    if (diagnostics && seen != 3) {
        PangoLayoutLine *line = pango_layout_get_line_readonly(p, 0);
        for (GSList *item = line ? line->runs : NULL; item; item = item->next) {
            PangoLayoutRun *run = item->data;
            PangoFont *font = run->item->analysis.font;
            if (!PANGO_IS_FC_FONT(font))
                continue;
            FcPattern *fc = pango_fc_font_get_pattern(PANGO_FC_FONT(font));
            FcChar8 *file = NULL;
            int weight = 0;
            if (FcPatternGetString(fc, FC_FILE, 0, &file) == FcResultMatch &&
                FcPatternGetInteger(fc, FC_WEIGHT, 0, &weight) == FcResultMatch) {
                int bit = weight >= FC_WEIGHT_DEMIBOLD ? 2 : 1;
                if (!(seen & bit) && g_str_has_prefix((char *)file, "/system/fonts/MiSans-")) {
                    fprintf(stderr, "[ink] %s role=%d gray unhinted direct\n", base((char *)file), weight);
                    seen |= bit;
                }
            }
        }
    }
    pango_cairo_show_layout(cr, p);
}
static void style(const char *s, int size, int bold) {
    if (!layout)
        layout = pango_cairo_create_layout(cr);
    type_layout(layout);
    /* Make room for complex Han strokes rather than darkening the mask. */
    if (size >= 11 && size < 24)
        size += (size <= 14 ? 2 : size <= 17) + cfg.scale;
    size = CLAMP(size, 7, 89);
    bold = !!bold;
    if (!font[size][bold]) {
        PangoFontDescription *fd = pango_font_description_new();
        font[size][bold] = fd;
        pango_font_description_set_family(fd, SHELL_FONT);
        pango_font_description_set_weight(fd, bold ? PANGO_WEIGHT_SEMIBOLD : PANGO_WEIGHT_NORMAL);
        pango_font_description_set_absolute_size(fd, size * PANGO_SCALE);
    }
    pango_layout_set_font_description(layout, font[size][bold]);
    pango_layout_set_single_paragraph_mode(layout, TRUE);
    pango_layout_set_width(layout, -1);
    pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_NONE);
    pango_layout_set_text(layout, s ? s : "", -1);
}
int measure(const char *s, int size, int bold) {
    style(s, size, bold);
    int w;
    pango_layout_get_pixel_size(layout, &w, NULL);
    return w;
}
/* Label y is the optical centre line. Alignment: -1 left, 0 centre, 1 right. */
void label(const char *s, int x, int y, int width, int sz, int bold, unsigned c, int align) {
    if (!s || !*s || width < 1)
        return;
    style(s, sz, bold);
    int w, h;
    pango_layout_get_pixel_size(layout, &w, &h);
    if (w > width) {
        pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
        pango_layout_set_width(layout, width * PANGO_SCALE);
        w = width;
    }
    if (align >= 0)
        x += (width - w) / (align ? 1 : 2);
    color(c, 1);
    ink_origin(x, y - (h + 1) / 2);
    ink_show(layout);
}
/* Measure whole words and CJK breaks with the same Pango font used by
 * normal labels. Confirmation text must not lose a word at a fixed UTF-8
 * column boundary. Keep the hit coordinates independent of line count. */
void dialog_note(const char *s, int x, int y, int lines) {
    if (!s || !*s)
        return;
    style(s, 13, 0);
    pango_layout_set_width(layout, 464 * PANGO_SCALE);
    pango_layout_set_wrap(layout, PANGO_WRAP_WORD_CHAR);
    pango_layout_set_height(layout, -lines);
    pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
    int h;
    pango_layout_get_pixel_size(layout, NULL, &h);
    color(DIM, 1);
    ink_origin(x, y - (h + 1) / 2);
    ink_show(layout);
    pango_layout_set_wrap(layout, PANGO_WRAP_WORD);
    pango_layout_set_height(layout, -1);
}
static void tri(double x, double y, double a, double b, double u, double v, unsigned col) {
    cairo_move_to(cr, x, y);
    cairo_line_to(cr, a, b);
    cairo_line_to(cr, u, v);
    cairo_close_path(cr);
    color(col, 1);
    cairo_fill(cr);
}
void logo(int x, int y, int size, unsigned col) {
    cairo_save(cr);
    cairo_translate(cr, x, y);
    cairo_scale(cr, size / 48., size / 48.);
    for (int j = 0; j < 4; j++) {
        cairo_move_to(cr, 0, -23);
        cairo_curve_to(cr, 4, -6, 7, -4, 22, 0);
        cairo_curve_to(cr, 8, 2, 5, 5, 0, 20);
        cairo_curve_to(cr, -4, 3, -4, 2, -20, 0);
        cairo_curve_to(cr, -4, -3, -2, -5, 0, -23);
        color(col, 1);
        cairo_fill(cr);
        cairo_rotate(cr, M_PI_2);
    }
    dot(17, -16, 3, col, 1);
    cairo_restore(cr);
}
static void gradient(unsigned a, unsigned b) {
    cairo_pattern_t *pat = cairo_pattern_create_linear(4, 0, 37, 49);
    cairo_pattern_add_color_stop_rgb(pat, 0, (a >> 16) / 255., ((a >> 8) & 255) / 255., (a & 255) / 255.);
    cairo_pattern_add_color_stop_rgb(pat, 1, (b >> 16) / 255., ((b >> 8) & 255) / 255., (b & 255) / 255.);
    cairo_set_source(cr, pat);
    cairo_fill(cr);
    cairo_pattern_destroy(pat);
}
void icon(int id, int x, int y, int sz) {
    if (id >= ICON_N && id < ICON_N + APPCAP) {
        favicon_draw(id - ICON_N, x, y, sz, 0);
        return;
    }
    if (art_icon(cfg.pack, id, x, y, sz))
        return;
    cairo_save(cr);
    cairo_translate(cr, x, y);
    cairo_scale(cr, sz / 48., sz / 48.);

    unsigned top[] = {0x63ffdc, 0xffef99, 0xb8f8e7, 0xffd29f, 0xcad1e4, 0xbdb3fb,
                      0xffb691, 0xff9fbc, 0x7785a3, 0xdadcf1, 0xffdc6d, 0x8793fe,
                      0x90b5bd, 0xffb983, 0x60dab8, 0x73e4ff, 0x8bf1d2, 0x83a2ba};
    unsigned bot[] = {0x215ac0, 0xff862d, 0x17afa1, 0xcc6799, 0x67799b, 0x6853dc,
                      0xe53272, 0xf24383, 0x344268, 0x9299bf, 0xff9a42, 0x4235ad,
                      0x425c68, 0xc25328, 0x256e9b, 0x2569b3, 0x0f6386, 0x273c56};
    if (id < 0 || id >= COUNT(top))
        id = 8;
    if (id != FILES) {
        cairo_move_to(cr, 1, 10);
        cairo_line_to(cr, 10, 1);
        cairo_line_to(cr, 42, 1);
        cairo_line_to(cr, 47, 6);
        cairo_line_to(cr, 47, 38);
        cairo_line_to(cr, 38, 47);
        cairo_line_to(cr, 6, 47);
        cairo_line_to(cr, 1, 42);
        cairo_close_path(cr);
        gradient(top[id], bot[id]);
    }
    switch (id) {
        case WEB:
            ring(24, 24, 13, 3, WHITE, .95);
            cairo_save(cr);
            cairo_translate(cr, 24, 24);
            cairo_rotate(cr, -.61);
            cairo_scale(cr, 1, .31);
            ring(0, 0, 22, 2.3, WHITE, 1);
            cairo_restore(cr);
            dot(34, 10, 4, 0xecfc8f, 1);
            break;
        case AUDIO:
            line(20, 30, 20, 15, 3, WHITE, 1);
            line(20, 15, 35, 10, 3, WHITE, 1);
            line(35, 10, 35, 27, 3, WHITE, 1);
            dot(15, 31, 6, WHITE, 1);
            dot(30, 28, 6, WHITE, 1);
            break;
        case ZIP:
            for (int i = 0; i < 5; i++)
                rect(19 + (i % 2) * 6, 4 + 4 * i, 5, 4, 0, WHITE, 1);
            border(19, 25, 10, 12, 2, WHITE, 3);
            break;
        case TRASH:
        case HELPICON:
            cairo_save(cr);
            cairo_scale(cr, 1.7, 1.7);
            glyph(id == TRASH ? 22 : 21, 14, 14, WHITE);
            cairo_restore(cr);
            break;
        case APPICON: logo(23, 25, 32, WHITE); break;
        case FILES:
            rect(1, 6, 22, 17, 5, 0xffba43, 1);
            rect(1, 10, 46, 32, 5, 0xffae30, 1);
            rect(5, 14, 38, 23, 3, 0xfff2c5, 1);
            path(0, 17, 48, 27, 5);
            gradient(0xffda68, 0xf49722);
            line(5, 18, 43, 18, 1, WHITE, .65);
            break;
        case NOTES:
            rect(10, 8, 28, 33, 4, 0x167775, .2);
            rect(10, 7, 28, 32, 4, WHITE, 1);
            line(16, 15, 31, 15, 2.8, 0x315477, 1);
            line(16, 22, 29, 22, 2, 0x51b8b0, 1);
            line(16, 28, 24, 28, 2, 0x51b8b0, 1);
            line(27, 34, 39, 20, 5, 0x306191, 1);
            line(28, 33, 40, 19, 2, 0x7c8efa, 1);
            tri(23, 38, 25, 32, 29, 36, 0xffae57);
            break;
        case PHOTO:
            path(1, 1, 46, 46, 9);
            cairo_clip(cr);
            dot(30, 16, 8, 0xfff8d9, 1);
            tri(-8, 46, 12, 17, 40, 46, 0x9660b0);
            tri(6, 50, 39, 21, 60, 50, 0x543d8a);
            tri(7, 47, 23, 35, 48, 50, 0x383872);
            rect(0, 41, 48, 8, 0, 0x383872, 1);
            break;
        case MOVIE:
            dot(24, 24, 16, WHITE, .22);
            ring(24, 24, 16.6, 1.7, WHITE, .76);
            tri(20, 15, 34, 24, 20, 33, WHITE);
            break;
        case BTV:
            line(14, 8, 20, 14, 2.6, WHITE, 1);
            line(33, 8, 27, 14, 2.6, WHITE, 1);
            rect(7, 13, 34, 26, 7, WHITE, 1);
            rect(11, 17, 26, 18, 4, 0xee6295, 1);
            line(17, 24, 17, 28, 2.5, WHITE, 1);
            line(31, 24, 31, 28, 2.5, WHITE, 1);
            break;
        case STATUS:
            for (int j = 0; j < 3; j++) {
                int cy = 14 + j * 10, cx = j == 0 ? 29 : j == 1 ? 18 : 26;
                line(11, cy, 37, cy, 3, 0x414e71, 1);
                dot(cx, cy + 1, 4.6, 0x364463, .45);
                dot(cx, cy, 4.4, WHITE, 1);
            }
            break;
        case EXIT:
            ring(24, 26, 13, 3, WHITE, 1);
            rect(18, 8, 12, 10, 3, 0x606c95, 1);
            line(24, 9, 24, 23, 3, WHITE, 1);
            break;
        case BOARD:
            rect(8, 9, 32, 30, 6, WHITE, .94);
            rect(12, 13, 24, 3, 1.5, 0xac92ff, 1);
            rect(12, 20, 6, 14, 2, 0x8f7ce9, 1);
            rect(21, 20, 6, 9, 2, 0xffaa79, 1);
            rect(30, 20, 6, 12, 2, 0x4fc9af, 1);
            break;
        case TEXT:
            rect(11, 7, 26, 34, 3, WHITE, 1);
            for (int j = 0; j < 4; j++)
                line(16, 15 + 6 * j, 31 - (j == 3 ? 6 : 0), 15 + j * 6, 1.6, 0x8491b2, 1);
            break;
        case STAR: logo(24, 24, 36, WHITE); break;
        case DESKICON:
            border(8, 10, 32, 23, 3, WHITE, 1);
            border(9, 11, 30, 21, 2, WHITE, 1);
            line(24, 34, 24, 38, 3, WHITE, 1);
            line(17, 39, 31, 39, 2, WHITE, 1);
            logo(24, 21, 13, WHITE);
            break;
        case WORLD:
            ring(24, 24, 16, 2, WHITE, 1);
            line(8, 24, 40, 24, 2, WHITE, 1);
            cairo_translate(cr, 24, 24);
            cairo_scale(cr, .48, 1);
            ring(0, 0, 16, 3, WHITE, 1);
            break;
    }
    cairo_restore(cr);
}
/* Small line icons in a consistent 20 px grid. */
void glyph(int g, int x, int y, unsigned c) {
    cairo_save(cr);
    cairo_translate(cr, x, y);
    cairo_new_path(cr);
    double z = 1.75;
#define L(x1, y1, x2, y2) line(x1, y1, x2, y2, z, c, 1)
    switch (g) {
        case 0:
            z = 1.42;
            L(-6, -6, 6, 6);
            L(-6, 6, 6, -6);
            break;
        case 1: L(-6, 0, 6, 0); break;
        case 2: border(-6, -6, 12, 12, 2, c, 1); break;
        case 3:
            L(-6, 0, 6, 0);
            L(0, -6, 0, 6);
            break;
        case 4:
        case 5:
            if (g == 5)
                cairo_scale(cr, -1, 1);
            L(-6, 0, 6, 0);
            L(-6, 0, 0, 6);
            L(-6, 0, 0, -6);
            break;
        case 6:
            color(c, 1);
            cairo_set_line_width(cr, 1.8);
            cairo_arc(cr, 0, 0, 6.7, -.48, 1.53 * M_PI);
            cairo_stroke(cr);
            tri(7, -1, 0, -2, 6, -8, c);
            break;
        case 7:
            ring(-1.5, -1.5, 5.8, 1.7, c, 1);
            L(3, 3, 7, 7);
            break;
        case 8:
            for (int i = -1; i <= 1; i++)
                dot(i * 5, 0, 1.6, c, 1);
            break;
        case 9:
            L(-7, 0, 0, -6);
            L(0, -6, 7, 0);
            L(-5, 0, -5, 6);
            L(5, 0, 5, 6);
            L(-5, 6, 5, 6);
            break;
        case 10:
        case 11:
            cairo_move_to(cr, 0, -8);
            for (int i = 1; i < 10; i++) {
                double a = i * M_PI / 5, r = i % 2 ? 4.5 : 8;
                cairo_line_to(cr, sin(a) * r, -cos(a) * r);
            }
            cairo_close_path(cr);
            color(c, 1);
            cairo_set_line_width(cr, 1.5);
            if (g == 11)
                cairo_fill(cr);
            else
                cairo_stroke(cr);
            break;
        case 12:
        case 13:
            rect(-8, -3, 5, 6, 1, c, 1);
            tri(-6, -1, -1, -7, -1, 7, c);
            if (g == 12) {
                for (int r = 5; r <= 9; r += 4) {
                    cairo_arc(cr, -1, 0, r, -.78, .78);
                    color(c, 1);
                    cairo_set_line_width(cr, 1.5);
                    cairo_stroke(cr);
                }
            } else {
                L(3, -3, 9, 3);
                L(3, 3, 9, -3);
            }
            break;
        case 14:
            border(-8, -6, 16, 11, 2, c, 1);
            L(0, 5, 0, 8);
            L(-4, 8, 4, 8);
            L(-5, 2, -3, 2);
            break;
        case 15:
            cairo_arc(cr, 0, 0, 6.5, -1, 4.14);
            cairo_set_line_width(cr, 1.75);
            color(c, 1);
            cairo_stroke(cr);
            L(0, -8, 0, 0);
            break;
        case 16:
            rect(-5, -1, 10, 8, 2, c, 1);
            cairo_arc(cr, 0, -1, 3.6, M_PI, 2 * M_PI);
            color(c, 1);
            cairo_set_line_width(cr, 1.7);
            cairo_stroke(cr);
            break;
        case 17:
            for (int j = 0; j < 4; j++) {
                L(-7, -7, -3, -7);
                L(-7, -7, -7, -3);
                cairo_rotate(cr, M_PI_2);
            }
            break;
        case 18:
            L(-7, 0, -2, 5);
            L(-2, 5, 7, -5);
            break;
        case 23:
            ring(0, 0, 7.5, 1.45, c, 1);
            dot(0, -3.5, 1, c, 1);
            L(0, 0, 0, 3.5);
            break;
        case 24:
            z = 1.5;
            L(-7, -4, 7, -4);
            L(-7, 4, 7, 4);
            dot(-2, -4, 2.6, c, 1);
            dot(3, 4, 2.6, c, 1);
            break;
        case 19:
            for (int j = 0; j < 2; j++)
                for (int i = 0; i < 2; i++)
                    rect(-7 + i * 8, -7 + j * 8, 6, 6, 1.5, c, 1);
            break;
        case 20:
            L(0, -7, 0, 4);
            L(-4, 0, 0, 4);
            L(0, 4, 4, 0);
            L(-6, 7, 6, 7);
            break;
        case 21:
            ring(0, 0, 7, 1.4, c, 1);
            L(0, -4, 0, 0);
            L(0, 0, 3, 2);
            break;
        case 22:
            L(-6, -4, 6, -4);
            L(-2, -7, 2, -7);
            border(-5, -4, 10, 11, 1, c, 1);
            L(-2, -1, -2, 4);
            L(2, -1, 2, 4);
            break;
    }
    cairo_restore(cr);
#undef L
}
void btn(const char *s, int x, int y, int w, int h, int primary) {
    int hot = hit(x, y, w, h);
    unsigned bg = primary == 2 ? 0xe75b67 : primary ? ACCENT : SOFT;
    rect(x, y, w, h, 8, bg, 1);
    if (hot)
        rect(x, y, w, h, 8, primary ? WHITE : ACCENT, .11);
    label(s, x + 5, y + h / 2, w - 10, 13, 1, primary == 2 ? WHITE : primary ? CONTRAST : INK, 0);
}
void picture(cairo_surface_t *s, int x, int y, int w, int h, double opacity) {
    if (!s || cairo_surface_status(s))
        return;
    int iw = cairo_image_surface_get_width(s), ih = cairo_image_surface_get_height(s);
    if (!iw || !ih)
        return;
    cairo_save(cr);
    cairo_translate(cr, x, y);
    cairo_scale(cr, (double)w / iw, (double)h / ih);
    cairo_set_source_surface(cr, s, 0, 0);
    if (opacity == 1)
        cairo_paint(cr);
    else
        cairo_paint_with_alpha(cr, opacity);
    cairo_restore(cr);
}

int edit_point(Region r, int x) {
    Editor *e = r.editor;
    style(e->value, r.size, 0);
    return edit_index(layout, x - r.origin + (editing == e ? e->offset : 0), 0);
}
void edit_draw(Editor *e, int x, int y, int width, int size) {
    if (width < 1)
        return;
    style(e->value, size, 0);
    PangoRectangle caret;
    pango_layout_get_cursor_pos(layout, e->cursor, &caret, NULL);
    int total, height, px = PANGO_PIXELS(caret.x);
    pango_layout_get_pixel_size(layout, &total, &height);
    if (sel_start(e) == 0 && sel_end(e) == strlen(e->value))
        e->offset = 0;
    else {
        e->offset = CLAMP(e->offset, px - width + 4, px);
        e->offset = CLAMP(e->offset, 0, MAX(0, total - width + 4));
    }
    CLIP(x - 1, y - size, width + 3, 2 * size);
    edit_show(layout, e, x - e->offset, y - (height + 1) / 2);
    if (!edit_selected(e))
        rect(x + px - e->offset, y - size / 2 - 3, 2, size + 6, 1, ACCENT, 1);
    ENDCLIP;
}
