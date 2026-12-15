/* Optional host probe. No page scripts, installed handlers or external origin.
 * Compare returning to one world in the same document with a fresh document.
 * Usage (host, not Aster): cc -O2 -Wall tests/world_identity.c $(pkg-config
 * --cflags --libs webkit2gtk-4.1) -o /tmp/identity-probe  (use a private dir). */
#include <gtk/gtk.h>
#include <webkit2/webkit2.h>

static WebKitWebView *view;
static WebKitUserScript *anchor;
static const char one[] = "Probe.Transient", two[] = "Probe.Retained";
static int doc, phase, failed = 1;
static int observations[2][7];

static void load(void) {
    const char *html = doc ? "<title>B</title><p>Second</p>" : "<title>A</title><p>First</p>";
    webkit_web_view_load_html(view, html, NULL);
}
static gboolean advance(gpointer unused);
static void returned(GObject *o, GAsyncResult *res, gpointer unused) {
    GError *err = NULL;
    JSCValue *v = webkit_web_view_call_async_javascript_function_finish(WEBKIT_WEB_VIEW(o), res, &err);
    if (!v || !jsc_value_is_number(v)) {
        g_printerr("No integer response in phase %d\n", phase);
        g_clear_error(&err);
        g_clear_object(&v);
        gtk_main_quit();
        return;
    }
    observations[doc][phase++] = jsc_value_to_int32(v);
    g_object_unref(v);
    if (phase < 7) {
        g_idle_add(advance, NULL);
        return;
    }
    int *r = observations[doc];
    g_print("document %d, unheld %d %d %d; retained %d %d %d; page %d\n", doc + 1,
            r[0], r[1], r[2], r[3], r[4], r[5], r[6]);
    if (r[0] != 1 || r[3] != 1 || r[4] != 2 || r[5] != 3 || r[6] != 0) {
        g_printerr("Document, world or isolation check failed\n");
        gtk_main_quit();
    } else if (!doc) {
        doc++;
        phase = 0;
        load();
    } else {
        failed = 0;
        gtk_main_quit();
    }
}
static gboolean advance(gpointer unused) {
    const char *src = phase < 6 ? "return globalThis.__mark=(globalThis.__mark||0)+1" : "return globalThis.__mark||0";
    const char *name = phase < 3 ? one : phase < 6 ? two : NULL;
    webkit_web_view_call_async_javascript_function(view, src, -1, NULL, name, NULL, NULL, returned, NULL);
    return G_SOURCE_REMOVE;
}
static void changed(WebKitWebView *v, WebKitLoadEvent event, gpointer unused) {
    if (event == WEBKIT_LOAD_FINISHED)
        g_idle_add(advance, NULL);
}
static gboolean expired(gpointer unused) {
    g_printerr("Probe timed out\n");
    gtk_main_quit();
    return G_SOURCE_REMOVE;
}
int main(int argc, char **argv) {
    gtk_init(&argc, &argv);
    g_print("Host WebKitGTK %d.%d.%d\n", webkit_get_major_version(), webkit_get_minor_version(),
            webkit_get_micro_version());
    WebKitWebContext *ctx = webkit_web_context_new_ephemeral();
    GtkWidget *win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    view = WEBKIT_WEB_VIEW(webkit_web_view_new_with_context(ctx));
    g_object_unref(ctx);
    anchor = webkit_user_script_new_for_world("void 0", WEBKIT_USER_CONTENT_INJECT_TOP_FRAME,
                                             WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_END, two, NULL, NULL);
    g_signal_connect(view, "load-changed", G_CALLBACK(changed), NULL);
    gtk_container_add(GTK_CONTAINER(win), GTK_WIDGET(view));
    gtk_widget_show_all(win);
    g_timeout_add_seconds(16, expired, NULL);
    load();
    gtk_main();
    webkit_user_script_unref(anchor);
    gtk_widget_destroy(win);
    return failed;
}
