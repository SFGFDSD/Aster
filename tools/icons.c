/* Generate the master SVG resources with the same geometry routines that
 * draw at native resolution inside the guest. No external theme or fonts. */
#include "../apps/aster.h"
#include <cairo-svg.h>
#include <stdlib.h>
cairo_t *cr;
Theme theme;
Config cfg;
int mx, my;
/* This exporter must not load, or export, any user-specific site icons. */
void favicon_draw(int k, int x, int y, int size, int chooser) {
    abort();
}
int main(int argc, char **argv) {
    cfg.pack = 11;
    if (argc != 2)
        return 1;
    const char *names[] = {"browser", "files", "notes",   "photos", "settings", "board",
                           "movie",   "video", "power",   "text",   "star",     "web",
                           "trash",   "zip",   "desktop", "music",  "app",      "help"};
    _Static_assert(COUNT(names) == ICON_N, "icon catalog");
    for (int j = 0; j < ICON_N + 1 + 23; j++) {
        char path[512];
        if (j < ICON_N)
            FMT(path, "%s/%s.svg", argv[1], names[j]);
        else if (j == ICON_N)
            FMT(path, "%s/aster.svg", argv[1]);
        else
            FMT(path, "%s/control-%02d.svg", argv[1], j - ICON_N - 1);
        cairo_surface_t *svg = cairo_svg_surface_create(path, 48, 48);
        cairo_svg_surface_set_document_unit(svg, CAIRO_SVG_UNIT_PX);
        cr = cairo_create(svg);
        if (j < ICON_N)
            icon(j, 0, 0, 48);
        else if (j == ICON_N)
            logo(24, 24, 48, 0xd3f78a);
        else {
            cairo_scale(cr, 2, 2);
            glyph(j - ICON_N - 1, 12, 12, 0x142535);
        }
        cairo_destroy(cr);
        cairo_surface_finish(svg);
        if (cairo_surface_status(svg) != CAIRO_STATUS_SUCCESS)
            return 2;
        cairo_surface_destroy(svg);
    }
    return 0;
}
