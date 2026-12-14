/* Host-only raster crosscheck. old.inc and new.inc are the renderer functions
 * from two explicitly named trees; never executed on guest data. */
#include <pango/pangocairo.h>
#include <pango/pangofc-font.h>
#include <fontconfig/fontconfig.h>
#include <math.h>
#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static cairo_t *cr;
static int diagnostics;
static char *base(char *s) {
    char *tail = strrchr(s, '/');
    return tail ? tail + 1 : s;
}
#define ink_origin prior_origin
#define ink_show prior_show
#define type_layout prior_layout
#include "old.inc"
#undef ink_origin
#undef ink_show
#undef type_layout
#include "new.inc"
static void rgb(unsigned c) {
    cairo_set_source_rgb(cr, (c >> 16) / 255., (c >> 8 & 255) / 255., (c & 255) / 255.);
}
int main(void) {
    setlocale(LC_ALL, "");
    const char *body = "中文标点：夜航，远潮。 Aster 0123456789\nLatin 中文混排 / WiFi 5G • café 42\n便笺  文件  浏览器  预览  取消  应用";
    const char *coverage = "设置 便笺 器 窗 国 目 重 Il1 / O0 / 8B 香港 臺灣 繁體 漢字";
    for (int f = 0; f < 2; f++)
        for (int path = 0; path < 2; path++)
            for (int i = 0; i < 4; i++) {
                int px = i < 2 ? (i == 0 ? 15 : 17) : 16;
                char name[44];
                snprintf(name, sizeof(name), "%d-%d-%d.png", f, path, i);
                cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_RGB24, 600, 104);
                cr = cairo_create(s);
                rgb(0x0b192a);
                cairo_paint(cr);
                PangoLayout *layout = pango_cairo_create_layout(cr);
                (path ? type_layout : prior_layout)(layout);
                PangoFontDescription *d = pango_font_description_from_string(
                    f ? "MiSans, DejaVu Sans, WenQuanYi Zen Hei" : "DejaVu Sans, WenQuanYi Zen Hei");
                pango_font_description_set_absolute_size(d, px * PANGO_SCALE);
                if (i == 3)
                    pango_font_description_set_weight(d, f ? PANGO_WEIGHT_SEMIBOLD : PANGO_WEIGHT_BOLD);
                pango_layout_set_font_description(layout, d);
                pango_font_description_free(d);
                pango_layout_set_width(layout, 594 * PANGO_SCALE);
                pango_layout_set_spacing(layout, (i == 0 ? 5 : 6) * PANGO_SCALE);
                pango_layout_set_wrap(layout, PANGO_WRAP_WORD_CHAR);
                pango_layout_set_text(layout, i < 2 ? body : coverage, -1);
                int unknown = pango_layout_get_unknown_glyphs_count(layout);
                if (unknown)
                    return 1;
                PangoLayoutIter *it = pango_layout_get_iter(layout);
                do {
                    PangoLayoutRun *r = pango_layout_iter_get_run_readonly(it);
                    if (!r)
                        continue;
                    FcPattern *q = pango_fc_font_get_pattern(PANGO_FC_FONT(r->item->analysis.font));
                    FcChar8 *file = NULL;
                    FcBool emb = 0;
                    int weight;
                    FcPatternGetString(q, FC_FILE, 0, &file);
                    FcPatternGetInteger(q, FC_WEIGHT, 0, &weight);
                    FcPatternGetBool(q, FC_EMBOLDEN, 0, &emb);
                    printf("%s\t%.*s\t%s\t%d\t%d\n", name, r->item->length,
                           pango_layout_get_text(layout) + r->item->offset, base((char *)file), weight, emb);
                } while (pango_layout_iter_next_run(it));
                pango_layout_iter_free(it);
                rgb(0xeff5ff);
                (path ? ink_origin : prior_origin)(0, 0);
                (path ? ink_show : prior_show)(layout);
                if (cairo_surface_write_to_png(s, name))
                    return 2;
                g_object_unref(layout);
                cairo_destroy(cr);
                cairo_surface_destroy(s);
            }
    return 0;
}
