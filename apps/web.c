#include "aster.h"
/* The GTK toplevel is essential: WebKit suspends AV for GtkOffscreenWindow.
 * GTK supplies the WebView backing store only. Aster owns all windows, chrome,
 * input dispatch and scanout. Our display broker uses one AF_UNIX socket. */
Tab tabs[MAXTABS], board;
int tabno, tabcount = 1, diagnostics;
Editor address;
static WebKitWebContext *context;
static int refresh_ui;
static gint64 last_probe;
static char bookmark[4096], first_uri[8192] = START;
static int pending_probe;
static void resize_tab(Tab *t) {
    if (!t->window)
        return;
    int w = t == &board ? windows[BOARD].w - 2 : fw(), h = t == &board ? windows[BOARD].h - 47 : fh();
    if (t->w == w && t->h == h)
        return;
    if (t->frame)
        cairo_surface_destroy(t->frame);
    t->frame = NULL;
    t->w = w;
    t->h = h;
    t->ready = 0;
    t->invalid = 0;
    t->damage = (Box){};
    gtk_widget_set_size_request(GTK_WIDGET(t->view), w, h);
    gtk_window_resize(GTK_WINDOW(t->window), w, h);
}
static void active(Tab *t) {
    if (!t->window)
        return;
    gtk_widget_show_all(t->window);
    gtk_widget_grab_focus(GTK_WIDGET(t->view));
    gtk_window_set_focus(GTK_WINDOW(t->window), GTK_WIDGET(t->view));
    GdkEvent *ev = gdk_event_new(GDK_FOCUS_CHANGE);
    ev->focus_change.in = TRUE;
    ev->focus_change.window = g_object_ref(gtk_widget_get_window(t->window));
    ev->focus_change.send_event = TRUE;
    gtk_widget_event(t->window, ev);
    gdk_event_free(ev);
    gtk_widget_queue_draw(GTK_WIDGET(t->view));
}
static void uri_update(WebKitWebView *v, GParamSpec *p, Tab *t) {
    const char *s = webkit_web_view_get_uri(v);
    if (!s)
        return;
    g_strlcpy(t->uri, s, sizeof t->uri);
    if (t == tab) {
        if (focus != 1)
            edit_set(&address, !strcmp(t->uri, START) ? "" : t->uri, 0);
        refresh_ui = 1;
    }
}
static void title_update(WebKitWebView *v, GParamSpec *p, Tab *t) {
    const char *s = webkit_web_view_get_title(v);
    g_strlcpy(t->title, s ? s : "", sizeof t->title);
    refresh_ui = 1;
}
static void progress(WebKitWebView *v, GParamSpec *p, Tab *t) {
    int percent = webkit_web_view_get_estimated_load_progress(v) * 100;
    if (abs(percent - t->progress) > 5 || percent == 100) {
        t->progress = percent;
        refresh_ui = 1;
    }
}
static void status_change(WebKitWebView *v, WebKitLoadEvent event, Tab *t) {
    t->loading = event != WEBKIT_LOAD_FINISHED;
    refresh_ui = 1;
    if (event == WEBKIT_LOAD_STARTED) {
        t->error = 0;
        t->progress = 5;
    }
    t->back = webkit_web_view_can_go_back(v);
    t->forward = webkit_web_view_can_go_forward(v);
    uri_update(v, NULL, t);
    title_update(v, NULL, t);
    if (event == WEBKIT_LOAD_COMMITTED || event == WEBKIT_LOAD_FINISHED) {
        const char *u = t->uri;
        int len = strcspn(u, "?#");
        fprintf(stderr, "[WebKit %lu ms] %s %.*s\n", hw.uptime,
                event == WEBKIT_LOAD_COMMITTED ? "commit" : "finished", MIN(len, 220), u);
    }
}
static gboolean failed(WebKitWebView *v, WebKitLoadEvent ev, const char *uri, GError *err, Tab *t) {
    if (g_error_matches(err, WEBKIT_NETWORK_ERROR, WEBKIT_NETWORK_ERROR_CANCELLED) ||
        g_error_matches(err, WEBKIT_POLICY_ERROR,
                        WEBKIT_POLICY_ERROR_FRAME_LOAD_INTERRUPTED_BY_POLICY_CHANGE) ||
        g_error_matches(err, WEBKIT_PLUGIN_ERROR, WEBKIT_PLUGIN_ERROR_WILL_HANDLE_LOAD))
        return TRUE;
    t->loading = 0;
    t->error = 1;
    g_strlcpy(t->failure, err->message, sizeof t->failure);
    fprintf(stderr, "[WebKit] load error %d: %s\n", err->code, err->message);
    dirty = 1;
    return TRUE;
}
static void crashed(WebKitWebView *v, WebKitWebProcessTerminationReason reason, Tab *t) {
    t->error = 1;
    t->loading = 0;
    snprintf(t->failure, sizeof t->failure, "网页进程已退出（%d） · 按 F5 重新载入", reason);
    dirty = 1;
    fprintf(stderr, "[WebKit] WebProcess terminated %d\n", reason);
}
static gboolean entering(WebKitWebView *v, Tab *t) {
    if (t == tab)
        fullscreen(1);
    return TRUE;
}
static gboolean leaving(WebKitWebView *v, Tab *t) {
    if (t == tab)
        fullscreen(0);
    return TRUE;
}
/* Accumulate GTK damage until the next desktop tick. The signal is emitted
 * during painting, so the backing store is read only later, after GDK ends
 * its paint transaction. Never re-enter gtk_widget_draw from a timer. */
static gboolean draw_view(GtkWidget *v, cairo_t *ctx, Tab *t) {
    double x1, y1, x2, y2;
    cairo_clip_extents(ctx, &x1, &y1, &x2, &y2);
    int a = MAX(0, (int)floor(x1)), b = MAX(0, (int)floor(y1));
    int c = MIN(t->w, (int)ceil(x2)), d = MIN(t->h, (int)ceil(y2));
    if (c <= a || d <= b)
        return FALSE;
    if (t->invalid) {
        Box u = t->damage;
        a = MIN(a, u.x);
        b = MIN(b, u.y);
        c = MAX(c, u.x + u.w);
        d = MAX(d, u.y + u.h);
    }
    t->damage = (Box){a, b, c - a, d - b};
    t->invalid = 1;
    return FALSE;
}
static gboolean no_native_menu(WebKitWebView *v, WebKitContextMenu *m, GdkEvent *e, WebKitHitTestResult *h,
                               Tab *t) {
    return TRUE;
}
static gboolean later_open(gpointer s) {
    web_open(s, 1);
    g_free(s);
    return G_SOURCE_REMOVE;
}
static gboolean policy(WebKitWebView *v, WebKitPolicyDecision *decision, WebKitPolicyDecisionType type,
                       Tab *t) {
    if (t == &board && type != WEBKIT_POLICY_DECISION_TYPE_RESPONSE) {
        WebKitNavigationAction *a = webkit_navigation_policy_decision_get_navigation_action(
            WEBKIT_NAVIGATION_POLICY_DECISION(decision));
        const char *s = webkit_uri_request_get_uri(webkit_navigation_action_get_request(a));
        if (!s || strcmp(s, BOARD_URI) || type != WEBKIT_POLICY_DECISION_TYPE_NAVIGATION_ACTION) {
            webkit_policy_decision_ignore(decision);
            return TRUE;
        }
    }
    if (type == WEBKIT_POLICY_DECISION_TYPE_NEW_WINDOW_ACTION) {
        WebKitNavigationAction *a = webkit_navigation_policy_decision_get_navigation_action(
            WEBKIT_NAVIGATION_POLICY_DECISION(decision));
        const char *s = webkit_uri_request_get_uri(webkit_navigation_action_get_request(a));
        if (webkit_navigation_action_is_user_gesture(a) && s)
            g_idle_add(later_open, g_strdup(s));
        webkit_policy_decision_ignore(decision);
        return TRUE;
    }
    if (type == WEBKIT_POLICY_DECISION_TYPE_RESPONSE) {
        WebKitResponsePolicyDecision *p = WEBKIT_RESPONSE_POLICY_DECISION(decision);
        if (webkit_response_policy_decision_is_main_frame_main_resource(p) &&
            !webkit_response_policy_decision_is_mime_type_supported(p)) {
            webkit_policy_decision_download(decision);
            return TRUE;
        }
    }
    return FALSE;
}
static GtkWidget *popup(WebKitWebView *v, WebKitNavigationAction *a, Tab *t) {
    const char *s = webkit_uri_request_get_uri(webkit_navigation_action_get_request(a));
    if (t != &board && s && webkit_navigation_action_is_user_gesture(a))
        g_idle_add(later_open, g_strdup(s));
    return NULL;
}
static void downloaded(WebKitDownload *d, gpointer unused) {
    if (!g_object_get_data(G_OBJECT(d), "failed") && webkit_download_get_destination(d)) {
        sync();
        files_refresh();
        toast("下载已结束 · 在个人文档中查看");
    }
}
static void download_error(WebKitDownload *d, GError *e, gpointer unused) {
    g_object_set_data(G_OBJECT(d), "failed", GINT_TO_POINTER(1));
    toast("下载失败 · 请检查文件大小和网络");
}
static gboolean destination(WebKitDownload *d, const char *filename, gpointer unused) {
    gchar *base = g_path_get_basename(filename);
    if (!base[0] || base[0] == '.' || strlen(base) > 180) {
        g_free(base);
        webkit_download_cancel(d);
        return TRUE;
    }
    gchar *path = g_build_filename(DOCS, base, NULL);
    for (int i = 1; access(path, F_OK) == 0 && i <= 128; i++) {
        g_free(path);
        path = g_strdup_printf(DOCS "/%d-%s", i, base);
    }
    if (!access(path, F_OK) ||
        webkit_uri_response_get_content_length(webkit_download_get_response(d)) > hw.fs_max - hw.fs_used) {
        toast("文档剩余空间不足");
        webkit_download_cancel(d);
        g_free(base);
        g_free(path);
        return TRUE;
    }
    gchar *url = g_filename_to_uri(path, NULL, NULL);
    if (url) {
        webkit_download_set_destination(d, url);
        toast("正在下载到个人文档");
    } else
        webkit_download_cancel(d);
    g_free(url);
    g_free(base);
    g_free(path);
    return TRUE;
}
static void on_download(WebKitWebContext *c, WebKitDownload *d, gpointer unused) {
    g_signal_connect(d, "decide-destination", G_CALLBACK(destination), NULL);
    g_signal_connect(d, "finished", G_CALLBACK(downloaded), NULL);
    g_signal_connect(d, "failed", G_CALLBACK(download_error), NULL);
}
static void create(Tab *t) {
    t->window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_decorated(GTK_WINDOW(t->window), FALSE);
    /* Keep each tab's optional user stylesheet and the board's message
     * handler on separate managers, even within the same web context. */
    WebKitUserContentManager *manager = webkit_user_content_manager_new();
    t->view = WEBKIT_WEB_VIEW(
        g_object_new(WEBKIT_TYPE_WEB_VIEW, "web-context", context, "user-content-manager", manager, NULL));
    g_object_unref(manager);
    WebKitWebView *v = t->view;
    WebKitSettings *s = webkit_web_view_get_settings(v);
    webkit_settings_set_hardware_acceleration_policy(s, WEBKIT_HARDWARE_ACCELERATION_POLICY_NEVER);
    webkit_settings_set_enable_mediasource(s, TRUE);
    webkit_settings_set_enable_media(s, TRUE);
    webkit_settings_set_enable_webgl(s, FALSE);
    webkit_settings_set_enable_webaudio(s, TRUE);
    webkit_settings_set_enable_fullscreen(s, TRUE);
    webkit_settings_set_media_playback_requires_user_gesture(s, FALSE);
    webkit_settings_set_enable_smooth_scrolling(s, FALSE);
    webkit_settings_set_enable_page_cache(s, FALSE);
    webkit_settings_set_default_font_family(s, "DejaVu Sans");
    webkit_settings_set_sans_serif_font_family(s, "DejaVu Sans");
    gtk_container_add(GTK_CONTAINER(t->window), GTK_WIDGET(v));
#define ON(name, cb) g_signal_connect(v, name, G_CALLBACK(cb), t)
    ON("draw", draw_view);
    ON("load-changed", status_change);
    ON("notify::title", title_update);
    ON("notify::uri", uri_update);
    ON("notify::estimated-load-progress", progress);
    ON("load-failed", failed);
    ON("web-process-terminated", crashed);
    ON("enter-fullscreen", entering);
    ON("leave-fullscreen", leaving);
    ON("context-menu", no_native_menu);
    ON("decide-policy", policy);
    ON("create", popup);
#undef ON
    resize_tab(t);
    active(t);
}
void web_init(void) {
    g_object_set(gtk_settings_get_default(), "gtk-xft-dpi", 98304, "gtk-enable-animations", FALSE, NULL);
    gdk_screen_set_resolution(gdk_screen_get_default(), 96);
    context = webkit_web_context_new_ephemeral();
    const char *languages[] = {"zh-CN", "zh", "en", NULL};
    webkit_web_context_set_preferred_languages(context, languages);
    webkit_web_context_set_cache_model(context, WEBKIT_CACHE_MODEL_DOCUMENT_VIEWER);
    g_signal_connect(context, "download-started", G_CALLBACK(on_download), NULL);
    fprintf(stderr, "[Aster] WebKitGTK %d.%d.%d, CPU raster, GStreamer -> AC97\n", webkit_get_major_version(),
            webkit_get_minor_version(), webkit_get_micro_version());
    FILE *f = fopen(DOCS "/Bookmark.url", "r");
    if (f) {
        fgets(bookmark, sizeof bookmark, f);
        fclose(f);
    }
    tabcount = 1;
    tabno = 0;
    create(tab);
    web_go(first_uri);
}
void web_go(const char *url) {
    if (!url || !*url)
        return;
    if (!context) {
        g_strlcpy(first_uri, url, sizeof first_uri);
        return;
    }
    char uri[8192];
    g_strlcpy(uri, url, sizeof uri);
    g_strstrip(uri);
    if (!g_str_has_prefix(uri, "https://") && !g_str_has_prefix(uri, "http://") &&
        !g_str_has_prefix(uri, "file://") && !g_str_has_prefix(uri, "about:")) {
        char *temp = g_strdup(uri);
        if ((strchr(temp, '.') || strchr(temp, ':')) && !strchr(temp, ' '))
            snprintf(uri, sizeof uri, "https://%s", temp);
        else {
            char *q = g_uri_escape_string(temp, NULL, FALSE);
            snprintf(uri, sizeof uri, "https://www.bing.com/search?q=%s", q);
            g_free(q);
        }
        g_free(temp);
    }
    if (!*uri)
        return;
    focus = 0;
    menu = 0;
    tab->error = 0;
    tab->progress = 3;
    tab->loading = 1;
    edit_set(&address, !strcmp(uri, START) ? "" : uri, 0);
    g_strlcpy(tab->uri, uri, sizeof tab->uri);
    webkit_web_view_load_uri(tab->view, uri);
    dirty = 1;
}
void web_select(int i) {
    if (i < 0 || i >= MAXTABS || !tabs[i].view)
        return;
    if (i != tabno && tab->window)
        gtk_widget_hide(tab->window);
    tabno = i;
    focus = 0;
    resize_tab(tab);
    active(tab);
    edit_set(&address, !strcmp(tab->uri, START) ? "" : tab->uri, 0);
    dirty = 1;
}
void web_open(const char *url, int newtab) {
    if (!url || !*url)
        return;
    if (!context) {
        g_strlcpy(first_uri, url, sizeof first_uri);
        show(WEB);
        return;
    }
    if (newtab && tabcount < MAXTABS && hw.ram_free > 148) {
        int i = 0;
        while (i < MAXTABS && tabs[i].view)
            i++;
        if (i < MAXTABS) {
            gtk_widget_hide(tab->window);
            tabno = i;
            tabcount++;
            create(tab);
        }
    } else if (newtab) {
        toast("标签页或可用内存已达上限");
        return;
    }
    show(WEB);
    web_go(url);
    if (newtab && !strcmp(url, START))
        focus = 1;
}
void web_size(void) {
    if (tab->view)
        resize_tab(tab);
    if (board.view)
        resize_tab(&board);
    dirty = 1;
}
void web_close(int i) {
    if (i < 0 || i >= MAXTABS || !tabs[i].view)
        return;
    if (tabcount == 1) {
        if (strcmp(tab->uri, START))
            web_go(START);
        windows[WEB].visible = 0;
        fullscreen(0);
        dirty = 1;
        return;
    }
    Tab *t = tabs + i;
    g_signal_handlers_disconnect_by_data(t->view, t);
    gtk_widget_destroy(t->window);
    if (t->frame)
        cairo_surface_destroy(t->frame);
    *t = (Tab){};
    --tabcount;
    if (tabno == i)
        for (int j = MAXTABS - 1; j >= 0; j--)
            if (tabs[j].view) {
                web_select(j);
                break;
            }
    dirty = 1;
}
void web_refresh(void) {
    if (tab->view) {
        tab->error = 0;
        webkit_web_view_reload(tab->view);
    }
}
/* Read-only sampling for acceptance tests. Doesn't set any property, fetch a
 * stream URL, create a player or press play. Never log cookies or query data. */
static void sampled(GObject *o, GAsyncResult *r, gpointer data) {
    pending_probe = 0;
    GError *error = NULL;
    JSCValue *result = webkit_web_view_evaluate_javascript_finish(WEBKIT_WEB_VIEW(o), r, &error);
    if (result) {
        gchar *json = jsc_value_to_string(result);
        if (strcmp(json, "[]"))
            fprintf(stderr, "[media %lu ms] %s\n", hw.uptime, json);
        g_free(json);
        g_object_unref(result);
    }
    if (error)
        g_error_free(error);
}
static void probe(void) {
    if (pending_probe)
        return;
    pending_probe = 1;
    const char *js =
        "JSON.stringify(Array.from(document.querySelectorAll('video')).map(v=>({w:v.videoWidth,h:v.videoHeight,fit:getComputedStyle(v).objectFit,time:v.currentTime,duration:v.duration,paused:v.paused,muted:v.muted,volume:v.volume,ready:v.readyState,seeking:v.seeking,buffered:v.buffered.length?v.buffered.end(v.buffered.length-1):0,frames:v.getVideoPlaybackQuality().totalVideoFrames,dropped:v.getVideoPlaybackQuality().droppedVideoFrames,error:v.error?.code||0})))";
    webkit_web_view_evaluate_javascript(tab->view, js, -1, NULL, NULL, NULL, sampled, NULL);
}
static void raster(Tab *t, int id, gint64 time) {
    if (!windows[id].visible || !t->view || !t->invalid || t->error)
        return;
    GtkWidget *v = GTK_WIDGET(t->view);
    if (!gtk_widget_get_mapped(v) || gtk_widget_get_allocated_width(v) != t->w ||
        gtk_widget_get_allocated_height(v) != t->h)
        return;
    if (front() != id && time - t->last_paint < 400000)
        return;
    if (time - t->last_paint < 16000)
        return;
    GdkWindow *window = gtk_widget_get_window(t->window);
    if (!window || gdk_window_get_width(window) != t->w || gdk_window_get_height(window) != t->h)
        return;
    cairo_t *ctx = gdk_cairo_create(window);
    cairo_surface_t *surface = cairo_surface_reference(cairo_get_target(ctx));
    cairo_destroy(ctx);
    if (cairo_surface_status(surface)) {
        cairo_surface_destroy(surface);
        return;
    }
    if (t->frame)
        cairo_surface_destroy(t->frame);
    t->frame = surface;
    t->update = t->ready ? t->damage : (Box){0, 0, t->w, t->h};
    t->last_paint = time;
    t->ready = 1;
    t->invalid = 0;
    t->painted++;
    page_dirty |= 1 << id;
}
/* A top-level page with nothing on top can go straight from the shared
 * backing store to the kernel. The image mapping is scoped to the call. */
int web_present(Tab *t, int x, int y) {
    Box b = t->update;
    if (!t->frame || b.w < 1 || b.h < 1)
        return 0;
    cairo_rectangle_int_t r = {b.x, b.y, b.w, b.h};
    cairo_surface_t *im = cairo_surface_map_to_image(t->frame, &r);
    int ok = !cairo_surface_status(im) && cairo_image_surface_get_width(im) == b.w &&
             cairo_image_surface_get_height(im) == b.h;
    if (ok)
        ok = !syscall(AS_PRESENT, cairo_image_surface_get_data(im), cairo_image_surface_get_stride(im) / 4,
                      x + b.x, y + b.y, b.w, b.h);
    cairo_surface_unmap_image(t->frame, im);
    return ok;
}
static void composite(Tab *t, int x, int y) {
    if (!t->frame)
        return;
    cairo_save(cr);
    cairo_rectangle(cr, x, y, t->w, t->h);
    cairo_clip(cr);
    cairo_set_source_surface(cr, t->frame, x, y);
    cairo_paint(cr);
    cairo_restore(cr);
}
void web_tick(void) {
    if (!tab->view)
        return;
    gint64 time = g_get_monotonic_time();
    if (diagnostics && time - last_probe > 3000000) {
        last_probe = time;
        probe();
        fprintf(stderr, "[sample] %lu ms, %d MiB free, RX %u TX %u PCM %u page paints %d\n", hw.uptime,
                hw.ram_free, hw.rx, hw.tx, hw.played, tab->painted);
    }
    if (refresh_ui) {
        refresh_ui = 0;
        if (windows[WEB].visible || windows[BOARD].visible)
            dirty = 1;
    }
    raster(tab, WEB, time);
    if (!fullpage)
        raster(&board, BOARD, time);
}
static WebKitWebView *input_view(void) {
    return front() == BOARD ? board.view : tab->view;
}
static void send_event(GdkEvent *event, int keys) {
    GtkWidget *v = GTK_WIDGET(input_view());
    GdkWindow *w = gtk_widget_get_window(v);
    if (!w) {
        gdk_event_free(event);
        return;
    }
    event->any.window = g_object_ref(w);
    event->any.send_event = TRUE;
    GdkSeat *seat = gdk_display_get_default_seat(gdk_display_get_default());
    GdkDevice *device = keys ? gdk_seat_get_keyboard(seat) : gdk_seat_get_pointer(seat);
    gdk_event_set_device(event, device);
    gdk_event_set_source_device(event, device);
    if (keys)
        gtk_main_do_event(event);
    else
        gtk_widget_event(v, event);
    gdk_event_free(event);
}
static void mouse(int x, int y, Event *s) {
    static int previous = 0;
    int changes = previous ^ s->buttons;
    int state = modifiers | ((previous & 1) ? GDK_BUTTON1_MASK : 0) | ((previous & 2) ? GDK_BUTTON3_MASK : 0);
    GdkEvent *e;
    if (s->delta) {
        e = gdk_event_new(GDK_SCROLL);
        e->scroll.time = s->ms;
        e->scroll.state = state;
        e->scroll.x = e->scroll.x_root = x;
        e->scroll.y = e->scroll.y_root = y;
        e->scroll.direction = s->delta > 0 ? GDK_SCROLL_DOWN : GDK_SCROLL_UP;
    } else if (changes) {
        int mask = changes & -changes;
        int down = !!(mask & s->buttons);
        if (down)
            gtk_widget_grab_focus(GTK_WIDGET(input_view()));
        e = gdk_event_new(down ? GDK_BUTTON_PRESS : GDK_BUTTON_RELEASE);
        e->button.state = state;
        e->button.time = s->ms;
        e->button.button = mask == 1 ? 1 : mask == 2 ? 3 : 2;
        e->button.x = e->button.x_root = x;
        e->button.y = e->button.y_root = y;
    } else {
        e = gdk_event_new(GDK_MOTION_NOTIFY);
        e->motion.time = s->ms;
        e->motion.state = state;
        e->motion.x = e->motion.x_root = x;
        e->motion.y = e->motion.y_root = y;
    }
    previous = s->buttons;
    send_event(e, 0);
}
void web_key(guint sym, int code, int down) {
    if (!input_view())
        return;
    GdkEvent *e = gdk_event_new(down ? GDK_KEY_PRESS : GDK_KEY_RELEASE);
    e->key.time = last_time;
    e->key.keyval = sym;
    e->key.state = modifiers;
    e->key.hardware_keycode = aster_keycode(code);
    e->key.group = 0;
    e->key.is_modifier = (sym == GDK_KEY_Shift_L || sym == GDK_KEY_Shift_R || sym == GDK_KEY_Control_L ||
                          sym == GDK_KEY_Alt_L);
    char buf[10] = {0};
    gunichar ch = gdk_keyval_to_unicode(sym);
    if (ch)
        e->key.length = g_unichar_to_utf8(ch, buf);
    e->key.string = g_strdup(buf);
    send_event(e, 1);
}
static int tabsize(Win *w) {
    return MIN(210, (w->w - 196) / tabcount);
}
void paint_web(Win *w) {
    int x = w->x, y = w->y, W = w->w;
    Tab *t = tab;
    if (!fullpage) {
        rect(x, y, W, 42, 0, 0xe7e9f3, 1);
        int k = x + 89, tw = tabsize(w);
        for (int i = 0; i < MAXTABS; i++)
            if (tabs[i].view) {
                Tab *a = tabs + i;
                if (i == tabno) {
                    rect(k, y + 6, tw - 2, 42, 10, WHITE, 1);
                } else if (hit(k, y + 6, tw - 2, 34))
                    rect(k, y + 6, tw - 2, 34, 9, WHITE, .46);
                logo(k + 19, y + 23, 18, i == tabno ? ACCENT : DIM);
                const char *s = a->title[0]              ? a->title
                                : !strcmp(a->uri, START) ? "起始页"
                                : a->loading             ? "正在载入…"
                                                         : "网页";
                label(s, k + 34, y + 23, tw - 65, 13, 0, i == tabno ? INK : DIM, -1);
                if (hit(k + tw - 32, y + 11, 23, 24))
                    dot(k + tw - 18, y + 23, 10, 0xdce0ed, 1);
                line(k + tw - 21.5, y + 19.5, k + tw - 14.5, y + 26.5, 1.5, DIM, 1);
                line(k + tw - 21.5, y + 26.5, k + tw - 14.5, y + 19.5, 1.5, DIM, 1);
                k += tw;
            }
        glyph(3, k + 17, y + 22, DIM);
        rect(x, y + 40, W, 44, 0, WHITE, 1);
        for (int i = 0; i < 4; i++) {
            int u = x + 24 + i * 34;
            if (hit(u - 14, y + 48, 28, 28))
                rect(u - 14, y + 48, 28, 28, 8, SOFT, 1);
            glyph(i == 0   ? 4
                  : i == 1 ? 5
                  : i == 2 ? (t->loading ? 0 : 6)
                           : 9,
                  u, y + 62, ((!i && !t->back) || (i == 1 && !t->forward)) ? 0xc1c6d7 : 0x474d65);
        }
        int rx = x + 151, rw = W - 234;
        rect(rx, y + 46, rw, 32, 11, focus == 1 ? WHITE : 0xf0f2f8, 1);
        if (focus == 1)
            border(rx, y + 46, rw, 32, 11, ACCENT, .94);
        GTlsCertificate *cert = NULL;
        GTlsCertificateFlags tls_errors = 0;
        int secure = t->view && !t->error && !t->loading && g_str_has_prefix(t->uri, "https://") &&
                     webkit_web_view_get_tls_info(t->view, &cert, &tls_errors) && cert && !tls_errors;
        glyph(focus != 1 && secure ? 16 : 7, rx + 18, y + 62, DIM);
        if (focus == 1)
            edit_draw(&address, rx + 36, y + 62, rw - 75, 14);
        else
            label(address.value[0] ? address.value : "搜索或输入网址", rx + 36, y + 62, rw - 74, 14, 0,
                  address.value[0] ? INK : DIM, -1);
        int mark = *bookmark && !strcmp(bookmark, t->uri);
        glyph(mark ? 11 : 10, rx + rw - 18, y + 62, mark ? 0xea913c : DIM);
        glyph(17, x + W - 58, y + 62, DIM);
        glyph(8, x + W - 23, y + 62, t->native_video ? ACCENT : DIM);
        rect(x, y + 83, W, 1, 0, LINE, 1);
        if (t->loading)
            rect(x, y + 82, MAX(10, W * t->progress / 100), 2, 1, ACCENT, 1);
    }
    int a = fx(), b = fy(), cw = fw(), ch = fh();
    if (t->error || !t->ready) {
        rect(a, b, cw, ch, 0, 0xf9fafe, 1);
        logo(a + cw / 2, b + ch / 2 - 54, 52, ACCENT);
        label(t->error ? "暂时无法打开网页" : "正在打开网页…", a + 20, b + ch / 2 + 1, cw - 40, 18, 1, INK,
              0);
        if (t->error) {
            label(t->failure, a + 44, b + ch / 2 + 39, cw - 88, 13, 0, DIM, 0);
            btn("重新载入", a + cw / 2 - 53, b + ch / 2 + 73, 106, 34, 1);
        }
    } else
        composite(t, a, b);
}
void web_shortcut(int which) {
    if (!tab->view) {
        if (which == 9)
            focus = 1;
        return;
    }
    switch (which) {
        case 0: webkit_web_view_go_back(tab->view); break;
        case 1: webkit_web_view_go_forward(tab->view); break;
        case 2:
            if (tab->loading)
                webkit_web_view_stop_loading(tab->view);
            else
                web_refresh();
            break;
        case 3: web_go(START); break;
        case 4: {
            if (!strcmp(bookmark, tab->uri)) {
                bookmark[0] = 0;
                unlink(DOCS "/Bookmark.url");
                sync();
                toast("书签已移除");
            } else if (g_str_has_prefix(tab->uri, "https://") || g_str_has_prefix(tab->uri, "http://")) {
                if (store(DOCS "/Bookmark.url", tab->uri, strlen(tab->uri))) {
                    g_strlcpy(bookmark, tab->uri, sizeof bookmark);
                    toast("已保存到快速书签");
                } else
                    toast("无法写入书签");
            } else
                toast("请先打开一个网站");
            break;
        }
        case 5:
            if (*bookmark)
                web_go(bookmark);
            else
                toast("点击地址栏中的星标保存书签");
            break;
        case 6:
        case 7:
        case 8: {
            double z = webkit_web_view_get_zoom_level(tab->view);
            z = which == 8 ? 1 : CLAMP(z + (which == 6 ? -.1 : .1), .5, 2.);
            webkit_web_view_set_zoom_level(tab->view, z);
            break;
        }
        case 10: {
            /* Opt-in, per tab. Let WebKit keep the video at its intrinsic
             * size where possible, but don't crop large videos. The player,
             * its controls, media source, timers and audio are untouched. */
            WebKitUserContentManager *manager = webkit_web_view_get_user_content_manager(tab->view);
            tab->native_video = !tab->native_video;
            if (tab->native_video) {
                const char *css =
                    "video { object-fit: scale-down !important; image-rendering: pixelated !important;"
                    " box-shadow: none !important; border-radius: 0 !important; }";
                WebKitUserStyleSheet *sheet = webkit_user_style_sheet_new(
                    css, WEBKIT_USER_CONTENT_INJECT_ALL_FRAMES, WEBKIT_USER_STYLE_LEVEL_USER, NULL, NULL);
                webkit_user_content_manager_add_style_sheet(manager, sheet);
                webkit_user_style_sheet_unref(sheet);
            } else {
                webkit_user_content_manager_remove_all_style_sheets(manager);
            }
            toast(tab->native_video ? "视频不放大 · Ctrl M 恢复" : "已恢复网页的视频尺寸");
            break;
        }
        case 9:
            focus = 1;
            address.select = 1;
            address.cursor = strlen(address.value);
            break;
    }
    dirty = 1;
}
void web_mouse(int x, int y, Event *e) {
    if (!tab->view)
        return;
    Win *w = windows + WEB;
    if (fullpage || inside(x, y, 1, NAV, fw(), fh())) {
        if ((buttons & 1) && focus == 1) {
            focus = 0;
            dirty = 1;
        }
        if (tab->error) {
            if ((buttons & 1) && hit(fx() + fw() / 2 - 53, fy() + fh() / 2 + 73, 106, 34))
                web_refresh();
            return;
        }
        mouse(mx - fx(), my - fy(), e);
        return;
    }
    if (!(e->type == 3 && (buttons & 1)))
        return;
    if (y < 40) {
        int k = 89, tw = tabsize(w);
        for (int i = 0; i < MAXTABS; i++)
            if (tabs[i].view) {
                if (x >= k && x < k + tw) {
                    if (x >= k + tw - 32)
                        web_close(i);
                    else
                        web_select(i);
                    return;
                }
                k += tw;
            }
        if (x >= k && x < k + 35)
            web_open(START, 1);
        return;
    }
    if (y < NAV) {
        if (x >= 7 && x < 143)
            web_shortcut((x - 7) / 34);
        else if (x >= 151 && x < w->w - 119)
            web_shortcut(9);
        else if (x >= w->w - 119 && x < w->w - 83)
            web_shortcut(4);
        else if (x >= w->w - 80 && x < w->w - 40)
            fullscreen(1);
        else if (x >= w->w - 40)
            menu = 2, dirty = 1;
    }
}
static const char *actions[] = {"新建标签页      Ctrl T",
                                "打开快速书签",
                                "查看下载文件",
                                "缩小网页         Ctrl −",
                                "放大网页         Ctrl +",
                                "实际大小         Ctrl 0",
                                "全屏浏览            F11",
                                "视频不放大      Ctrl M"};
static int px(void) {
    return windows[WEB].x + windows[WEB].w - 223;
}
void web_popup(void) {
    int x = px(), y = windows[WEB].y + 80;
    int height = 17 + COUNT(actions) * 33;
    rect(x - 3, y, 212, height + 5, 15, INK, .12);
    rect(x, y, 206, height, 13, WHITE, 1);
    border(x, y, 206, height, 13, LINE, 1);
    for (int i = 0; i < COUNT(actions); i++) {
        int h = y + 8 + i * 33;
        if (hit(x + 6, h, 194, 33))
            rect(x + 6, h, 194, 33, 7, SOFT, 1);
        int native = i == 7 && tab->native_video;
        label(native ? "恢复视频尺寸  Ctrl M" : actions[i], x + 17, h + 16, 180, 14, 0, native ? ACCENT : INK,
              -1);
    }
}
int web_menu_click(void) {
    int x = px(), y = windows[WEB].y + 88;
    if (!hit(x, y, 206, 33 * COUNT(actions)))
        return 0;
    int i = (my - y) / 33;
    if (!i)
        web_open(START, 1);
    else if (i == 1)
        web_shortcut(5);
    else if (i == 2)
        show(FILES);
    else if (i < 6)
        web_shortcut(i + 3);
    else if (i == 6)
        fullscreen(1);
    else
        web_shortcut(10);
    return 1;
}

/* Private bridge for the packaged Web app. There is no bridge on browser
 * tabs, even when navigating to the same file. The payload is DATA only;
 * it cannot specify a destination, a syscall, or another host operation. */
static void board_commit(WebKitUserContentManager *m, WebKitJavascriptResult *result, gpointer data) {
    if (!board.view || g_strcmp0(webkit_web_view_get_uri(board.view), BOARD_URI))
        return;
    JSCValue *v = webkit_javascript_result_get_js_value(result);
    if (!v || !jsc_value_is_string(v))
        return;
    char *s = jsc_value_to_string(v);
    size_t len = strlen(s);
    int ok = len >= 2 && len < 61440 && *s == '[' && s[len - 1] == ']' && store(DOCS "/.Board.json", s, len);
    g_free(s);
    webkit_web_view_evaluate_javascript(board.view, ok ? "feedback(true)" : "feedback(false)", -1, NULL, NULL,
                                        NULL, NULL, NULL);
}
static void board_load(void) {
    WebKitUserContentManager *m = webkit_web_view_get_user_content_manager(board.view);
    webkit_user_content_manager_remove_all_scripts(m);
    char *state = NULL;
    gsize len = 0;
    if (g_file_get_contents(DOCS "/.Board.json", &state, &len, NULL) && len < 61440) {
        char *base = g_base64_encode((guchar *)state, len);
        char *code = g_strdup_printf("window.asterBoardSeed='%s';", base);
        g_free(base);
        const char *allow[] = {BOARD_URI, NULL};
        WebKitUserScript *seed =
            webkit_user_script_new(code, WEBKIT_USER_CONTENT_INJECT_TOP_FRAME,
                                   WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START, allow, NULL);
        webkit_user_content_manager_add_script(m, seed);
        webkit_user_script_unref(seed);
        g_free(code);
    }
    g_free(state);
    board.error = 0;
    board.loading = 1;
    webkit_web_view_load_uri(board.view, BOARD_URI);
}
void board_start(void) {
    if (!context)
        return;
    if (!board.view) {
        create(&board);
        WebKitUserContentManager *m = webkit_web_view_get_user_content_manager(board.view);
        g_signal_connect(m, "script-message-received::board", G_CALLBACK(board_commit), NULL);
        webkit_user_content_manager_register_script_message_handler(m, "board");
        board_load();
    } else {
        active(&board);
        resize_tab(&board);
        if (board.error)
            board_load();
    }
}
void paint_board(Win *w) {
    int x = w->x, y = w->y, W = w->w, H = w->h;
    rect(x, y, W, 46, 0, WHITE, 1);
    icon(BOARD, x + 97, y + 12, 22);
    label("星板", x + 128, y + 23, 100, 15, 1, INK, -1);
    label("Web 应用  ·  离线可用", x + W - 232, y + 23, 206, 12, 0, DIM, 1);
    if (board.ready && !board.error)
        composite(&board, x + 1, y + 46);
    else
        label(board.error ? "星板暂不可用，按 F5 重试" : "正在打开星板…", x, y + H / 2, W, 16, 0, DIM, 0);
}
void board_mouse(int x, int y, Event *e) {
    if (board.view && board.ready && !board.error && y >= 46)
        mouse(x - 1, y - 46, e);
}
