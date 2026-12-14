/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Build on the HOST with the target WebKitGTK ABI and read back the result.
 * No content, navigation, WebView, JavaScript, or downloaded code is run. */
#include <webkit2/webkit2.h>
#include <stdio.h>
#include <stdlib.h>
static GMainLoop *loop;
static const char *identifier;
static void loaded(GObject *source, GAsyncResult *result, gpointer unused) {
    GError *error = NULL;
    WebKitUserContentFilter *filter = webkit_user_content_filter_store_load_finish(
        WEBKIT_USER_CONTENT_FILTER_STORE(source), result, &error);
    if (!filter || g_strcmp0(webkit_user_content_filter_get_identifier(filter), identifier)) {
        fprintf(stderr, "cannot reload %s: %s\n", identifier, error ? error->message : "name mismatch");
        exit(3);
    }
    webkit_user_content_filter_unref(filter);
    g_main_loop_quit(loop);
}
static void saved(GObject *source, GAsyncResult *result, gpointer unused) {
    GError *error = NULL;
    WebKitUserContentFilterStore *store = WEBKIT_USER_CONTENT_FILTER_STORE(source);
    WebKitUserContentFilter *filter = webkit_user_content_filter_store_save_finish(store, result, &error);
    if (!filter) {
        fprintf(stderr, "cannot compile %s: %s\n", identifier, error ? error->message : "unknown");
        exit(2);
    }
    webkit_user_content_filter_unref(filter);
    webkit_user_content_filter_store_load(store, identifier, NULL, loaded, NULL);
}
int main(int argc, char **argv) {
    gchar *json;
    gsize size;
    if (argc != 4 || !g_path_is_absolute(argv[1]) || !g_file_get_contents(argv[3], &json, &size, NULL))
        return 1;
    identifier = argv[2];
    WebKitUserContentFilterStore *store = webkit_user_content_filter_store_new(argv[1]);
    loop = g_main_loop_new(NULL, FALSE);
    GBytes *bytes = g_bytes_new_take(json, size);
    webkit_user_content_filter_store_save(store, identifier, bytes, NULL, saved, NULL);
    g_bytes_unref(bytes);
    g_main_loop_run(loop);
    g_main_loop_unref(loop);
    g_object_unref(store);
    printf("%s: %zu bytes accepted by WebKitGTK %u.%u.%u\n", identifier, size, webkit_get_major_version(),
           webkit_get_minor_version(), webkit_get_micro_version());
    return 0;
}
