#include "aster.h"
/* Paint directly at target device resolution. The optional regeneration step
 * converted arcs & quadratics into cubic segments. Preserve object-box ramps,
 * transforms, dash lengths and small-size simplifications from the masters. */
typedef struct {
    float a, b, c, d;
    int len;
    float pos[5];
    unsigned rgb[5];
} Ramp;
typedef struct {
    int index, fg, sg, flags;
    unsigned fill, stroke;
    float width, dash, gap, trans[6];
} Paint;
typedef struct {
    int index, len;
} Span;
#include "atlas.inc"
static void pigment(cairo_t *ctx, unsigned col, int ramp) {
    if (!ramp) {
        cairo_set_source_rgba(ctx, (col >> 24) / 255., (col >> 16 & 255) / 255., (col >> 8 & 255) / 255.,
                              (col & 255) / 255.);
        return;
    }
    double x, y, w, h;
    cairo_path_extents(ctx, &x, &y, &w, &h);
    w = MAX(.001, w - x);
    h = MAX(.001, h - y);
    const Ramp *r = &ramps[ramp - 1];
    cairo_pattern_t *p = cairo_pattern_create_linear(r->a, r->b, r->c, r->d);
    cairo_matrix_t matrix;
    cairo_matrix_init(&matrix, 1 / w, 0, 0, 1 / h, -x / w, -y / h);
    cairo_pattern_set_matrix(p, &matrix);
    for (int j = 0; j < r->len; j++) {
        unsigned b = r->rgb[j];
        cairo_pattern_add_color_stop_rgba(p, r->pos[j], (b >> 24) / 255., (b >> 16 & 255) / 255.,
                                          (b >> 8 & 255) / 255., (b & 255) / 255.);
    }
    cairo_pattern_set_extend(p, CAIRO_EXTEND_PAD);
    cairo_set_source(ctx, p);
    cairo_pattern_destroy(p);
}
static void emit(cairo_t *c, const Paint *p) {
    const float *s = p->trans;
    cairo_matrix_t m = {s[0], s[1], s[2], s[3], s[4], s[5]};
    cairo_save(c);
    cairo_transform(c, &m);
    cairo_new_path(c);
    if (p->flags & 4)
        cairo_set_antialias(c, CAIRO_ANTIALIAS_NONE);
    const float *q = cmds + p->index;
    while (*q) {
        int op = (int)*q++;
        switch (op) {
            case 1:
                cairo_move_to(c, q[0], q[1]);
                q += 2;
                break;
            case 2:
                cairo_line_to(c, q[0], q[1]);
                q += 2;
                break;
            case 3:
                cairo_curve_to(c, q[0], q[1], q[2], q[3], q[4], q[5]);
                q += 6;
                break;
            case 4: cairo_close_path(c); break;
            case 5: {
                double x = q[0], y = q[1], w = q[2], h = q[3], r = MIN(q[4], MIN(w, h) / 2);
                q += 5;
                if (!r)
                    cairo_rectangle(c, x, y, w, h);
                else {
                    cairo_arc(c, x + w - r, y + r, r, -M_PI_2, 0);
                    cairo_arc(c, x + w - r, y + h - r, r, 0, M_PI_2);
                    cairo_arc(c, x + r, y + h - r, r, M_PI_2, M_PI);
                    cairo_arc(c, x + r, y + r, r, M_PI, 3 * M_PI_2);
                    cairo_close_path(c);
                }
                break;
            }
            case 6:
                cairo_save(c);
                cairo_translate(c, q[0], q[1]);
                cairo_scale(c, q[2], q[3]);
                cairo_arc(c, 0, 0, 1, 0, 2 * M_PI);
                cairo_close_path(c);
                cairo_restore(c);
                q += 4;
                break;
        }
    }
    if (p->fill || p->fg) {
        pigment(c, p->fill, p->fg);
        cairo_fill_preserve(c);
    }
    if (p->stroke || p->sg) {
        pigment(c, p->stroke, p->sg);
        cairo_set_line_width(c, p->width);
        if (p->flags & 1)
            cairo_set_line_cap(c, CAIRO_LINE_CAP_ROUND);
        if (p->flags & 2)
            cairo_set_line_join(c, CAIRO_LINE_JOIN_ROUND);
        if (p->dash) {
            double d[] = {p->dash, p->gap};
            cairo_set_dash(c, d, 2, 0);
        }
        cairo_stroke(c);
    }
    cairo_restore(c);
}
typedef struct {
    int pack, light, id, n;
    unsigned touched;
    cairo_surface_t *s;
} Tile;
static Tile tiles[144];
static unsigned clockhand, hits, misses;
/* Report aggregate tile storage only on a requested F9 style change. No
 * titles, image data, URLs or app identifiers are logged. */
void art_metrics(int elapsed) {
    int n = 0, total = 0;
    for (int i = 0; i < COUNT(tiles); i++)
        if (tiles[i].s) {
            n++;
            total += tiles[i].n * cairo_image_surface_get_stride(tiles[i].s);
        }
    fprintf(stderr,
            "[atlas] preset=%d icons=%d presented=%dms hits=%u misses=%u tiles=%d bytes=%d free=%dMiB\n",
            cfg.look, cfg.pack, elapsed, hits, misses, n, total, hw.ram_free);
}
int art_icon(int pack, int id, int x, int y, int sz) {
    static const int map[] = {1, 2, 3, 6, 5, 4, 7, 12, -1, 8, -1, 1, -1, -1, 10, -1, 11, -1};
    if (id < 0 || id >= COUNT(map) || map[id] < 0 || pack < 0 || pack >= 11 || sz < 1)
        return 0;
    int which = map[id], light = pack == 6 && cfg.light;
    double a = x, b = y, scale = sz, dy = 0;
    cairo_user_to_device(cr, &a, &b);
    cairo_user_to_device_distance(cr, &scale, &dy);
    int n = CLAMP((int)round(scale), 8, 256);
    Tile *t = tiles;
    for (int i = 0; i < COUNT(tiles); i++) {
        Tile *r = tiles + i;
        if (r->s && r->pack == pack && r->light == light && r->id == which && r->n == n) {
            t = r;
            hits++;
            goto ready;
        }
        if (!r->s || r->touched < t->touched)
            t = r;
    }
    misses++;
    if (t->s)
        cairo_surface_destroy(t->s);
    *t = (Tile){pack, light, which, n, 0, cairo_image_surface_create(CAIRO_FORMAT_ARGB32, n, n)};
    cairo_t *ctx = cairo_create(t->s);
    cairo_scale(ctx, n / 48., n / 48.);
    Span z = atlas[pack][which][n < 27][light];
    for (int j = 0; j < z.len; j++)
        emit(ctx, paints + z.index + j);
    cairo_destroy(ctx);
ready:
    t->touched = ++clockhand;
    cairo_save(cr);
    cairo_identity_matrix(cr);
    cairo_set_source_surface(cr, t->s, round(a), round(b));
    cairo_paint(cr);
    cairo_restore(cr);
    return 1;
}
