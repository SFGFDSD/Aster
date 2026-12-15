#include "web.h"

/* The first glyph means automatic, with APPICON as its fallback. Keep this
 * out of the Site record: updating an icon cannot change an app's storage
 * identity, permission grant, registry format, or original HTML. */
enum { SIDE = 64, BYTES = SIDE * SIDE * 4 };
typedef struct {
    char magic[4];
    uint32_t id;
    unsigned char identity[32], rgba[BYTES];
} Badge;
_Static_assert(sizeof(Badge) == BYTES + 40, "icon record");
static struct Artwork {
    cairo_surface_t *image, *preview;
    uint64_t ticket;
    int target;
    char uri[2050];
    Badge badge;
} art[APPCAP];
typedef struct {
    Tab *tab; /* fixed array; check sequence AND navigation before use */
    int seq, nav, k;
    uint64_t ticket;
} Request;

/* A detached Image and canvas in a private WebKit world. Do not parse SVG,
 * fetch URLs with native privileges or pass arbitrary compressed data into
 * the compositor. Same-origin network requests, or HTTPS CORS without
 * credentials. A local work can use data: or its own authorized mount only.
 * We do not add DOM nodes, expose a bridge or modify the site's handlers. */
static const char collect[] =
    "const net=location.protocol==='https:'||location.protocol==='http:',local=location.protocol==='aster-page:';"
    "const list=[];"
    "for(const node of document.querySelectorAll('link[rel][href]')){"
    " if(list.length===12)break;"
    " try{const type=node.rel.toLowerCase().split(/\\s+/);"
    " if(!type.some(s=>s==='icon'||s==='apple-touch-icon'||s==='apple-touch-icon-precomposed'))continue;"
    " if(node.media&&!matchMedia(node.media).matches)continue;"
    " const path=node.getAttribute('href').trim();if(!path||path.length>524288)continue;"
    " const u=new URL(path,document.baseURI);if(u.username||u.password)continue;"
    " const data=/^data:image\\//i.test(u.href),same=location.protocol===u.protocol&&location.host===u.host;"
    " const cors=net&&!same&&u.protocol==='https:';"
    " if(!data&&!cors&&!((local||net)&&same))continue;"
    " const sizes=(node.getAttribute('sizes')||'').toLowerCase();"
    " let rank=type.includes('icon')?0:4;"
    " if(sizes==='any'||node.type==='image/svg+xml'||/\\.svg($|[?#])/i.test(path))rank-=3;"
    " else if(/(48|64|96|128)x/.test(sizes))rank-=2;"
    " if(!list.some(e=>e.url===u.href))list.push({url:u.href,cors,rank});"
    " }catch{} }"
    "list.sort((a,b)=>a.rank-b.rank);list.length=Math.min(list.length,4);"
    "if(net){const url=new URL('/favicon.ico',location.href).href;"
    " if(!list.some(e=>e.url===url))list.push({url});}"
    "for(const item of list){try{"
    " const img=new Image(64,64);if(item.cors)img.crossOrigin='anonymous';img.referrerPolicy='no-referrer';"
    " const ok=await new Promise(done=>{let t=setTimeout(()=>{img.removeAttribute('src');done(false)},3200);"
    " img.onload=()=>{clearTimeout(t);done(true)};img.onerror=()=>{clearTimeout(t);done(false)};img.src=item.url});"
    " if(!ok)continue;"
    " const w=img.naturalWidth||64,h=img.naturalHeight||64;if(w>4096||h>4096)continue;"
    " const c=document.createElement('canvas');c.width=c.height=64;const x=c.getContext('2d');"
    " const f=64/Math.max(w,h);x.drawImage(img,(64-w*f)/2,(64-h*f)/2,w*f,h*f);"
    " const p=x.getImageData(0,0,64,64).data;let s='',visible=false;"
    " for(let j=0;j<p.length;j+=4){if(p[j+3])visible=true;s+=String.fromCharCode(p[j],p[j+1],p[j+2],p[j+3])}"
    " if(visible)return btoa(s);"
    "}catch{}}return '';";

static void binding(const Site *s, unsigned char dest[32]) {
    GChecksum *h = g_checksum_new(G_CHECKSUM_SHA256);
    if (s->object)
        g_checksum_update(h, (const guchar *)&s->object, sizeof s->object);
    else
        g_checksum_update(h, (const guchar *)s->uri, strlen(s->uri));
    gsize len = 32;
    g_checksum_get_digest(h, dest, &len);
    g_checksum_free(h);
}
static cairo_surface_t *decode(const Badge *data) {
    cairo_surface_t *image = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, SIDE, SIDE);
    int present = 0;
    if (!cairo_surface_status(image)) {
        unsigned char *out = cairo_image_surface_get_data(image);
        for (int y = 0; y < SIDE; y++) {
            uint32_t *line = (uint32_t *)(out + y * cairo_image_surface_get_stride(image));
            for (int x = 0; x < SIDE; x++) {
                const unsigned char *p = data->rgba + (y * SIDE + x) * 4;
                uint32_t a = p[3];
                present |= a;
                line[x] = (a << 24) | (((p[0] * a + 127) / 255) << 16) | (((p[1] * a + 127) / 255) << 8) |
                          ((p[2] * a + 127) / 255);
            }
        }
    }
    if (!present) {
        cairo_surface_destroy(image);
        return NULL;
    }
    cairo_surface_mark_dirty(image);
    return image;
}
void favicon_load(int k) {
    Site *s = sites + k;
    struct Artwork *a = art + k;
    char path[96];
    unsigned char ref[32];
    FMT(path, DOCS AS_ICON_PREFIX "%d", s->id);
    binding(s, ref);
    if (read_checked(path, &a->badge, sizeof a->badge) && !memcmp(a->badge.magic, "ASi2", 4) &&
        a->badge.id == s->id && !memcmp(a->badge.identity, ref, 32))
        a->image = decode(&a->badge);
}
static void publish(int k) {
    struct Artwork *a = art + k;
    Site *s = sites + k;
    if (!a->preview || !s->enabled || !a->target || a->target != s->id || s->glyph != APPICON ||
        !EQ(a->uri, s->uri) || hw.fs_health || site_cleaning(s->id))
        return;
    char path[96];
    FMT(path, DOCS AS_ICON_PREFIX "%d", s->id);
    a->badge.id = s->id;
    memcpy(a->badge.magic, "ASi2", 4);
    binding(s, a->badge.identity);
    int ok = save_checked(path, &a->badge, sizeof a->badge);
    g_clear_pointer(&a->image, cairo_surface_destroy);
    a->image = g_steal_pointer(&a->preview);
    a->target = 0;
    dirty = 1;
    if (!ok)
        toast("图标仅在本次开机可见 · 下次打开将重试");
    if (diagnostics)
        fprintf(stderr, "[icon] app=%d 64x64 persistent=%d\n", s->id, ok);
}
static void received(GObject *view, GAsyncResult *result, gpointer opaque) {
    Request *r = opaque;
    struct Artwork *a = art + r->k;
    Tab *t = r->tab;
    GError *error = NULL;
    JSCValue *v =
        webkit_web_view_call_async_javascript_function_finish(WEBKIT_WEB_VIEW(view), result, &error);
    if (a->ticket == r->ticket && t->seq == r->seq && t->nav == r->nav && t->view == WEBKIT_WEB_VIEW(view) &&
        !t->priv && !t->error && !t->home && EQ(t->uri, a->uri) &&
        (a->target || (dlg.action == SITE_OK && dlg.k == r->k))) {
        char *b64 = v && jsc_value_is_string(v) ? jsc_value_to_string(v) : NULL;
        if (b64 && strlen(b64) == 4 * ((BYTES + 2) / 3)) {
            gsize n = 0;
            unsigned char *bytes = g_base64_decode(b64, &n);
            if (bytes && n == BYTES) {
                memcpy(a->badge.rgba, bytes, n);
                a->preview = decode(&a->badge);
                dirty = 1;
                publish(r->k);
            }
            g_free(bytes);
        } else if (diagnostics)
            fprintf(stderr, "[icon] no bitmap, script_error=%d\n", !!error);
        g_free(b64);
    }
    g_clear_error(&error);
    g_clear_object(&v);
    g_free(r);
}
static void clear_pending(int k) {
    struct Artwork *a = art + k;
    ++a->ticket;
    a->target = 0;
    a->uri[0] = 0;
    g_clear_pointer(&a->preview, cairo_surface_destroy);
}
static void request(int k, Tab *t) {
    if (!t || !t->view || t->priv || t->home || t->error || t->loading || !t->has_document ||
        !EQ(t->uri, art[k].uri))
        return;
    Request *r = g_new(Request, 1);
    *r = (Request){t, t->seq, t->nav, k, art[k].ticket};
    webkit_web_view_call_async_javascript_function(t->view, collect, -1, NULL, "Aster.AppArtwork", NULL, NULL,
                                                   received, r);
}
void favicon_offer(int k, const char *uri) {
    clear_pending(k);
    STR(art[k].uri, uri);
    request(k, view_for(front()));
}
/* Called only after a registry commit. A fast Return can precede WebKit's
 * callback. A cancel, new dialog or new identity cannot inherit its pixels. */
void favicon_changed(int k, const Site *old, int confirm) {
    Site *s = sites + k;
    struct Artwork *a = art + k;
    if (!s->enabled || old->id != s->id || old->object != s->object || (!s->object && !EQ(old->uri, s->uri)))
        g_clear_pointer(&a->image, cairo_surface_destroy);
    if (confirm && s->enabled && s->glyph == APPICON && EQ(a->uri, s->uri)) {
        a->target = s->id;
        publish(k);
    } else
        clear_pending(k);
}
/* Direct installation from Files has no loaded document. Retry the first
 * time the actual entry opens; never ask a different origin on its behalf. */
/* Browser art lives only in its tab. In particular private artwork is never
 * copied to an app record, an on-disk database, or another tab. */
static void tab_received(GObject *view, GAsyncResult *r, gpointer opaque) {
    Request *job = opaque;
    Tab *t = job->tab;
    JSCValue *v = webkit_web_view_call_async_javascript_function_finish(WEBKIT_WEB_VIEW(view), r, NULL);
    if (job->seq == t->seq && t->nav == job->nav && job->ticket == t->badge_ticket &&
        t->view == WEBKIT_WEB_VIEW(view) && !t->home && !t->error && v && jsc_value_is_string(v)) {
        char *s = jsc_value_to_string(v);
        if (s && strlen(s) == 4 * ((BYTES + 2) / 3)) {
            gsize n;
            unsigned char *bytes = g_base64_decode(s, &n);
            if (bytes && n == BYTES) {
                Badge *b = g_new0(Badge, 1);
                memcpy(b->rgba, bytes, n);
                g_clear_pointer(&t->badge, cairo_surface_destroy);
                t->badge = decode(b);
                g_free(b);
                if (diagnostics && !t->priv && t->badge)
                    fprintf(stderr, "[icon] tab=%d 64x64 memory\n", t->seq);
                dirty = 1;
            }
            g_free(bytes);
        }
        g_free(s);
    }
    g_clear_object(&v);
    g_free(job);
}
void tab_badge(Tab *t, int x, int y, unsigned col) {
    if (t->home)
        logo(x, y, 17, col);
    else if (t->loading)
        glyph(21, x, y, col);
    else if (t->badge && !t->error)
        picture(t->badge, x - 8, y - 8, 16, 16, 1);
    else {
        ring(x + .5, y + .5, 7, 1.25, col, .95);
        line(x - 6, y + .5, x + 7, y + .5, 1, col, .84);
        for (int r = -1; r <= 1; r += 2) {
            cairo_move_to(cr, x + .5, y - 6.5);
            cairo_curve_to(cr, x + .5 + 4 * r, y - 4, x + .5 + 4 * r, y + 5, x + .5, y + 7.5);
            color(col, .93);
            cairo_set_line_width(cr, 1.1);
            cairo_stroke(cr);
        }
    }
    if (t->quiet || t->pinned) {
        dot(x + 6, y + 6, 4, PANEL, 1);
        dot(x + 6, y + 6, 2.5, t->quiet ? DANGER : ACCENT, 1);
    }
}
/* One fixed, isolated world name, not an execution context for the page.
 * WebKitGTK 2.54 resolves an ad-hoc call by a weak name lookup. In contrast,
 * a named user script retains its ContentWorld. Keep one inert descriptor
 * for the UI lifetime so repeated visits can reuse the same identity.
 * Never register it on a view. Keep the icon collector below asynchronous,
 * in its own world, separate from the page, the app installer and the menu.
 * The descriptor contains no view, URL, JS value, icon or document data. */
static const char tab_world[] = "Aster.TabArtwork";
static WebKitUserScript *tab_world_anchor;

void favicon_visit(Tab *t) {
    if (t->view && t != &board && browser(t->owner) && !t->error && !t->home && t->has_document) {
        if (!tab_world_anchor)
            tab_world_anchor = webkit_user_script_new_for_world(
                "void 0", WEBKIT_USER_CONTENT_INJECT_TOP_FRAME, WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_END,
                tab_world, NULL, NULL);
        Request *r = g_new(Request, 1);
        *r = (Request){t, t->seq, t->nav, -1, ++t->badge_ticket};
        webkit_web_view_call_async_javascript_function(t->view, collect, -1, NULL, tab_world, NULL,
                                                       NULL, tab_received, r);
        return;
    }
    int k = app_of(t);
    if (k < 0 || !sites[k].enabled || sites[k].glyph != APPICON || art[k].image || hw.fs_health ||
        !EQ(t->uri, sites[k].uri) || (dlg.action == SITE_OK && dlg.k == k))
        return;
    clear_pending(k);
    STR(art[k].uri, sites[k].uri);
    art[k].target = sites[k].id;
    request(k, t);
}
void favicon_draw(int k, int x, int y, int size, int chooser) {
    struct Artwork *a = art + k;
    cairo_surface_t *p = chooser && a->preview ? a->preview : a->image;
    if (chooser && !a->preview && !EQ(a->uri, sites[k].uri))
        p = NULL;
    int fallback = chooser ? APPICON : sites[k].glyph;
    if (fallback == APPICON && p)
        picture(p, x, y, size, size, 1);
    else
        icon(fallback, x, y, size);
}
