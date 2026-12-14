/* Host unit test, not end-user latency. Link the actual desktop drawing
 * helpers under test with --gc-sections, never the whole application. */
#include "aster.h"

cairo_t *cr;

typedef struct {
    int x, y, w, h, r, opacity;
} WindowCase;

static void draw(const WindowCase *item, int fast) {
    int x = item->x, y = item->y, w = item->w, h = item->h, r = item->r;
    int opacity = item->opacity;
    if (fast)
        window_shadow(x, y, w, h, r, opacity);
    else
        for (int j = 12; j >= 2; j -= 3)
            rect(x - j, y - j + 5, w + 2 * j, h + 2 * j, r + j, 0, .062);
    cairo_save(cr);
    path(x, y, w, h, r);
    cairo_clip(cr);
    rect(x, y, w, h, 0, 0x274563, opacity * .01);
    rect(x, y, w, 43, 0, 0x9ccdee, opacity * .01);
    cairo_restore(cr);
    border(x, y, w, h, r, 0x6faaee, .37);
}
static void fill(cairo_surface_t *s, const WindowCase *item, double scale, int fast, int crop) {
    cr = cairo_create(s);
    cairo_set_source_rgb(cr, .80, .48, .94);
    cairo_paint(cr);
    cairo_scale(cr, scale, scale);
    rect(8, 25, 140, 88, 9, 0xcffee6, .7);
    if (crop) {
        if (crop == 2)
            path(29, 5, 270, 209, 13);
        else
            cairo_rectangle(cr, 29, 5, 270, 209);
        cairo_clip(cr);
    }
    draw(item, fast);
    /* The next draw must not inherit a clipped-out centre. */
    rect(42, 44, 35, 65, 7, 0x101a16, .3);
    cairo_surface_flush(s);
    if (cairo_status(cr) != CAIRO_STATUS_SUCCESS || cairo_surface_status(s) != CAIRO_STATUS_SUCCESS)
        abort();
    cairo_destroy(cr);
}
static void compare(void) {
    cairo_surface_t *a = cairo_image_surface_create(CAIRO_FORMAT_RGB24, 401, 297);
    cairo_surface_t *b = cairo_image_surface_create(CAIRO_FORMAT_RGB24, 401, 297);
    const int alphas[] = {78, 86, 92, 96, 99, 100};
    const double densities[] = {1., 1.1, 1.2, .9};
    int trials = 0;
    for (int k = 0; k < 4; k++)
        for (int r = 0; r <= 32; r++)
            for (int j = 0; j < 6; j++) {
                WindowCase v[] = {{29, 25, 241, 157, r, alphas[j]},   {-31, 88, 270, 238, r, alphas[j]},
                                  {120, -11, 201, 186, r, alphas[j]}, {8, 8, 37, 71, r, alphas[j]},
                                  {97, 41, 289, 227, r, alphas[j]},   {12, 19, 198, 4, r, alphas[j]}};
                for (int i = 0; i < 6; i++) {
                    int clip = i == 4 ? 1 : i == 1 ? 2 : 0;
                    fill(a, &v[i], densities[k], 0, clip);
                    fill(b, &v[i], densities[k], 1, clip);
                    if (memcmp(cairo_image_surface_get_data(a), cairo_image_surface_get_data(b),
                               cairo_image_surface_get_stride(a) * 297)) {
                        fprintf(stderr, "different: density=%d r=%d a=%d case=%d\n",
                                (int)(densities[k] * 100 + .5), r, alphas[j], i);
                        exit(1);
                    }
                    trials++;
                }
            }
    cairo_surface_destroy(a);
    cairo_surface_destroy(b);
    printf("PASS %d paired RGB24 images, including translucent and cropped windows\n", trials);
}
static double cpu(void) {
    struct timespec p;
    if (clock_gettime(CLOCK_THREAD_CPUTIME_ID, &p) < 0)
        abort();
    return p.tv_sec * 1000. + p.tv_nsec / 1.e6;
}
static double bench(int fast) {
    WindowCase wb = {90, 63, 1101, 627, 13, 100};
    double t = cpu();
    for (int i = 0; i < 30; i++)
        draw(&wb, fast);
    cairo_surface_flush(cairo_get_target(cr));
    if (cairo_status(cr) != CAIRO_STATUS_SUCCESS)
        abort();
    return (cpu() - t) / 30;
}
int main(void) {
    compare();
    cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1280, 800);
    cr = cairo_create(s);
    bench(0);
    bench(1);
    for (int i = 0; i < 7; i++) {
        double a = bench(i & 1), b = bench(!(i & 1));
        printf("original_ms %.4f clipped_ms %.4f\n", (i & 1) ? b : a, (i & 1) ? a : b);
    }
    cairo_destroy(cr);
    cairo_surface_destroy(s);
    return 0;
}
