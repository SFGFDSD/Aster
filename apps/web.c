#include "web.h"
#include "edit_order.h"
/* GTK's real toplevel keeps the CPU-rendered WebView and media pipeline
 * mapped. Aster is the compositor. A home tab has no WebProcess at all. */
Tab tabs[MAXTABS], board;
Chrome chrome[NWINDOW];
static int refresh_ui, pending_probe, sequence;
static gint64 last_probe, typing;
/* WebKit serialises keyboard events one at a time, separately from pointer
 * events. Do not dispatch a click past a backlog of keystrokes. After
 * a non-modifier transition, wait for a non-mutating editing query
 * to make a round trip to the same page. This neither reads the selection nor
 * executes Copy. GTK, transfers, timers and rendering continue asynchronously.
 * A tardy callback from an old view cannot release a newer fence. */
static EditOrder order_gate;
static gint64 escape_until;
static void key_roundtrip(GObject *object, GAsyncResult *answer, gpointer key) {
    GError *error = NULL;
    /* The boolean answers whether Copy is possible *now*. It is false after
     * a successful Cut. It is the arrival of the ordered reply, not that
     * boolean, that matters. Errors never grant permission. */
    webkit_web_view_can_execute_editing_command_finish(WEBKIT_WEB_VIEW(object), answer, &error);
    int r = edit_response(&order_gate, GPOINTER_TO_UINT(key), g_get_monotonic_time());
    if (r != EDIT_IGNORE)
        host_web_reply(!error && r == EDIT_DELIVER ? WEBKIT_WEB_VIEW(object) : NULL);
    g_clear_error(&error);
}
void web_input_interrupt(void) {
    if (edit_revoke(&order_gate))
        host_web_reply(NULL);
}
void web_input_fence(Tab *t, guint command) {
    if (!t || !t->view || t->home || t->error)
        return;
    typing = g_get_monotonic_time();
    int mode = EDIT_ORDINARY;
    if (host_info.text_state == TEXT_READY) {
        if (command == 'c' || command == 'x')
            mode = EDIT_COPY_OUT;
        else if (command == 'v')
            mode = EDIT_PASTE_IN;
    }
    if (mode == EDIT_ORDINARY && typing < escape_until)
        return;
    unsigned id = edit_issue(&order_gate, mode, typing);
    webkit_web_view_can_execute_editing_command(t->view, WEBKIT_EDITING_COMMAND_COPY, NULL, key_roundtrip,
                                                GUINT_TO_POINTER(id));
}
int web_prefer_reply(void) {
    /* Don't start a full desktop repaint in the same dispatch as an
     * outbound editing command. No sleeps: GTK and device polling continue. */
    return order_gate.offer && order_gate.input && g_get_monotonic_time() - typing < 180000;
}
int web_input_wait(void) {
    if (!order_gate.input && !order_gate.offer)
        return 0;
    gint64 now = g_get_monotonic_time();
    if (order_gate.offer && now >= order_gate.discard_at)
        web_input_interrupt();
    if (edit_release(&order_gate, now)) {
        escape_until = now + 2500000;
        if (order_gate.offer) {
            fprintf(stderr, "[WebKit] delayed edit reply; releasing input\n");
            toast("网页处理较慢 · 请核对主机文字");
        } else
            toast("网页迟迟未响应 · 请检查输入再提交");
    }
    return order_gate.input != 0;
}

static WebKitWebContext *regular;
static WebKitFileChooserRequest *upload;
static Tab *upload_owner;
static void withdraw(Tab *t) {
    t->activated = 0;
    if (upload && upload_owner == t)
        web_abort_upload();
}
static int supported_file(const char *p) {
    if (!p)
        return 0;
    char *norm = g_canonicalize_filename(p, NULL);
    int ok = strlen(p) < 480 && EQ(norm, p) && !strchr(p, '\\') && !strchr(p, '\n') &&
             (EQ(p, "/system/media.html") || EQ(p, "/system/start.html") || PREFIX(p, MEDIA) ||
              (PREFIX(p, DOCS) && !PREFIX(p, CFG) && !PREFIX(p, BIN)));
    g_free(norm);
    return ok;
}
int valid_url(const char *u, int local) {
    if (!u || !*u || strlen(u) >= 4095 || !g_utf8_validate(u, -1, NULL) || strpbrk(u, "\t\n\r\\"))
        return 0;
    if (local && g_str_has_prefix(u, "file:///")) {
        char *p = g_filename_from_uri(u, NULL, NULL);
        int ok = supported_file(p);
        g_free(p);
        return ok;
    }
    if (!HTTP(u))
        return 0;
    GUri *g = g_uri_parse(u, G_URI_FLAGS_NONE, NULL);
    if (!g)
        return 0;
    int ok = g_uri_get_host(g) && *g_uri_get_host(g) && !g_uri_get_userinfo(g);
    g_uri_unref(g);
    return ok;
}
int same_origin(const char *a, const char *b) {
    if (!a || !b || !HTTP(a) || !HTTP(b))
        return 0;
    GUri *x = g_uri_parse(a, G_URI_FLAGS_SCHEME_NORMALIZE, NULL),
         *y = g_uri_parse(b, G_URI_FLAGS_SCHEME_NORMALIZE, NULL);
    int ok = x && y && g_uri_get_host(x) && g_uri_get_host(y) && !g_uri_get_userinfo(y) &&
             !g_ascii_strcasecmp(g_uri_get_scheme(x), g_uri_get_scheme(y)) &&
             !g_ascii_strcasecmp(g_uri_get_host(x), g_uri_get_host(y)) &&
             g_uri_get_port(x) == g_uri_get_port(y);
    if (x)
        g_uri_unref(x);
    if (y)
        g_uri_unref(y);
    return ok;
}
Tab *view_for(int id) {
    if (!webwin(id))
        return NULL;
    if (kind(id) == BOARD)
        return &board;
    int j = windows[id].selected;
    if (j < 0 || j >= MAXTABS || !tabs[j].seq || tabs[j].owner != id)
        return NULL;
    return tabs + j;
}
static Tab *from_view(WebKitWebView *v) {
    for (int i = 0; i < MAXTABS; i++)
        if (tabs[i].view == v && v)
            return tabs + i;
    return NULL;
}
/* A local tab gets one read-only origin, rooted at the page's own folder.
 * Never pass an arbitrary file:// request issued by web content to GTK. */
static char *resolved(Tab *t, const char *s) {
    if (!s || !t || !*t->mount || !g_str_has_prefix(s, t->mount))
        return NULL;
    const char *raw = s + strlen(t->mount);
    char *rel = g_uri_unescape_segment(raw, raw + strcspn(raw, "?#"), NULL);
    if (!rel)
        return NULL;
    if (!*rel || *rel == '/' || strchr(rel, '\\') || strpbrk(rel, "\n\t\r") ||
        !g_utf8_validate(rel, -1, NULL)) {
        g_free(rel);
        return NULL;
    }
    for (char *a = rel;;) {
        if (*a == '.') {
            g_free(rel);
            return NULL;
        }
        a = strchr(a, '/');
        if (!a)
            break;
        a++;
    }
    char *result = g_build_filename(t->root, rel, NULL);
    g_free(rel);
    if (!supported_file(result) || !PREFIX(result, t->root)) {
        g_free(result);
        return NULL;
    }
    if (t->single) {
        char *entry = g_filename_from_uri(t->start, NULL, NULL);
        int ok = entry && EQ(entry, result);
        g_free(entry);
        if (!ok) {
            g_free(result);
            return NULL;
        }
    }
    return result;
}
static char *display_uri(Tab *t, const char *s) {
    char *p = resolved(t, s);
    if (!p)
        return g_strdup(s ? s : "");
    char *uri = g_filename_to_uri(p, NULL, NULL);
    g_free(p);
    return uri ? uri : g_strdup("");
}
static const char *mime(const char *name) {
    const char *e = strrchr(name, '.');
    if (!e)
        return "application/octet-stream";
    static const char *pairs[][2] = {{".html", "text/html; charset=utf-8"},
                                     {".htm", "text/html; charset=utf-8"},
                                     {".css", "text/css; charset=utf-8"},
                                     {".js", "text/javascript; charset=utf-8"},
                                     {".mjs", "text/javascript; charset=utf-8"},
                                     {".json", "application/json"},
                                     {".txt", "text/plain; charset=utf-8"},
                                     {".wasm", "application/wasm"},
                                     {".png", "image/png"},
                                     {".ico", "image/x-icon"},
                                     {".jpg", "image/jpeg"},
                                     {".jpeg", "image/jpeg"},
                                     {".gif", "image/gif"},
                                     {".bmp", "image/bmp"},
                                     {".webp", "image/webp"},
                                     {".svg", "image/svg+xml"},
                                     {".mp3", "audio/mpeg"},
                                     {".mp4", "video/mp4"},
                                     {".wav", "audio/wav"},
                                     {".ogg", "audio/ogg"},
                                     {".webm", "video/webm"},
                                     {".woff2", "font/woff2"},
                                     {".woff", "font/woff"},
                                     {".xml", "text/xml"},
                                     {".pdf", "application/pdf"}};
    for (int i = 0; i < COUNT(pairs); i++)
        if (!strcasecmp(e, pairs[i][0]))
            return pairs[i][1];
    return "application/octet-stream";
}
static void serve(WebKitURISchemeRequest *req, void *ignored) {
    Tab *t = from_view(webkit_uri_scheme_request_get_web_view(req));
    char *p = resolved(t, webkit_uri_scheme_request_get_uri(req));
    struct stat st;
    GFile *f = NULL;
    GError *err = NULL;
    GFileInputStream *in = NULL;
    if (p) {
        const char *uri = webkit_web_view_get_uri(t->view);
        char *origin = g_filename_from_uri(t->start, NULL, NULL);
        int ok = uri && g_str_has_prefix(uri, t->mount) && origin && !stat(origin, &st) &&
                 st.st_ino == t->entry_id && !stat(t->root, &st) && st.st_ino == t->folder_id &&
                 !stat(p, &st) && S_ISREG(st.st_mode);
        g_free(origin);
        if (ok) {
            f = g_file_new_for_path(p);
            in = g_file_read(f, NULL, &err);
        }
    }
    if (in) {
        webkit_uri_scheme_request_finish(req, G_INPUT_STREAM(in), st.st_size, mime(p));
        g_object_unref(in);
    } else {
        if (!err)
            err = g_error_new_literal(G_IO_ERROR, G_IO_ERROR_NOT_FOUND, "未找到文件或超出本地作品目录");
        webkit_uri_scheme_request_finish_error(req, err);
        g_error_free(err);
    }
    if (f)
        g_object_unref(f);
    g_free(p);
}
static WebKitWebContext *make_context(int k) {
    WebKitWebContext *c = k >= 0    ? site_context(k)
                          : k == -2 ? profile_open()
                                    : webkit_web_context_new_ephemeral();
    if (!c)
        return NULL;
    const char *langs[] = {"zh-CN", "zh", "en", NULL};
    webkit_web_context_set_preferred_languages(c, langs);
    /* The ordinary profile retains site storage and a moderate resource
     * cache. Keep the aggressive browser page cache disabled on a small VM. */
    webkit_web_context_set_cache_model(c, k == -2 ? WEBKIT_CACHE_MODEL_DOCUMENT_BROWSER
                                                  : WEBKIT_CACHE_MODEL_DOCUMENT_VIEWER);
    webkit_web_context_register_uri_scheme(c, SCHEME, serve, NULL, NULL);
    WebKitSecurityManager *sec = webkit_web_context_get_security_manager(c);
    webkit_security_manager_register_uri_scheme_as_cors_enabled(sec, SCHEME);
    downloads_attach(c);
    return c;
}
WebKitWebsiteDataManager *profile_manager(void) {
    if (!regular)
        regular = make_context(-2);
    return regular ? webkit_web_context_get_website_data_manager(regular) : NULL;
}
static WebKitWebContext *context_for(int id) {
    if (browser(id) && !windows[id].private) {
        if (!regular)
            regular = make_context(-2);
        return regular;
    }
    if (!chrome[id].ctx)
        chrome[id].ctx = make_context(windows[id].app);
    return chrome[id].ctx;
}
/* Broadway emits size-changed when the mode of its one monitor changes.
 * The GTK 3 ScreenManager in our WebKitGTK 2.54 uses monitor lifetimes, not
 * geometry notifications, to send new ScreenProperties to WebProcesses.
 * Re-enumerate just our virtual monitor on that signal. This also updates
 * running pages, without script injection, page reload or an ID leak. */
static void new_geometry(GdkScreen *s, gpointer unused) {
    GdkDisplay *display = gdk_screen_get_display(s);
    if (gdk_display_get_n_monitors(display) != 1)
        return;
    GdkMonitor *m = gdk_display_get_monitor(display, 0);
    if (!m)
        return;
    GdkRectangle rect;
    gdk_monitor_get_geometry(m, &rect);
    if (diagnostics)
        fprintf(stderr, "[screen] monitor=%dx%d\n", rect.width, rect.height);
    g_object_ref(m);
    g_signal_emit_by_name(display, "monitor-removed", m);
    g_signal_emit_by_name(display, "monitor-added", m);
    g_object_unref(m);
}
void web_boot(void) {
    /* Keep the insertion point visible and steady. A timer-driven caret
     * invalidates a WebKit surface continuously even in an idle field. */
    g_object_set(gtk_settings_get_default(), "gtk-xft-dpi", 98304, "gtk-enable-animations", FALSE,
                 "gtk-cursor-blink", FALSE, NULL);
    gdk_screen_set_resolution(gdk_screen_get_default(), 96);
    g_signal_connect_after(gdk_screen_get_default(), "size-changed", G_CALLBACK(new_geometry), NULL);
    library_load();
    addon_boot();
    fprintf(stderr, "[Aster] WebKitGTK %d.%d.%d, local scheme, GStreamer -> AC97\n",
            webkit_get_major_version(), webkit_get_minor_version(), webkit_get_micro_version());
}
/* Multiplying page zoom once, instead of stretching the already-rasterized
 * page, leaves glyphs at full resolution. User zoom survives display changes. */
void web_zoom(Tab *t, int change) {
    if (!t->view)
        return;
    if (!t->user_zoom)
        t->user_zoom = 1.;
    t->user_zoom = change ? CLAMP(t->user_zoom + .1 * change, .5, 2.5) : 1.;
    webkit_web_view_set_zoom_level(t->view, t->user_zoom * (10 + t->web_scale) / 10.);
}
static void resize_tab(Tab *t) {
    if (!t->window)
        return;
    Box b = web_pixels(wb(t->owner));
    if (t->web_scale != density()) {
        t->web_scale = density();
        if (!t->user_zoom)
            t->user_zoom = 1.;
        webkit_web_view_set_zoom_level(t->view, t->user_zoom * (10 + t->web_scale) / 10.);
    }
    int w = b.w, h = b.h;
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
static void uri_update(WebKitWebView *v, GParamSpec *spec, Tab *t) {
    const char *s = webkit_web_view_get_uri(v);
    if (!s || t->home || t->error)
        return;
    char *u = display_uri(t, s);
    STR(t->uri, u);
    g_free(u);
    if (visible(t)) {
        Chrome *c = chrome + t->owner;
        if (editing != &c->address)
            edit_set(&c->address, t->uri, 0);
        refresh_ui = 1;
    }
}
static void title_update(WebKitWebView *v, GParamSpec *spec, Tab *t) {
    const char *title = webkit_web_view_get_title(v);
    if (!t->home && !t->error) {
        STR(t->title, title ? title : "");
        char *bad;
        if (!g_utf8_validate(t->title, -1, (const char **)&bad))
            *bad = 0;
    }
    if (visible(t))
        refresh_ui = 1;
}
static void progress(WebKitWebView *v, GParamSpec *spec, Tab *t) {
    int n = webkit_web_view_get_estimated_load_progress(v) * 100;
    if (abs(t->progress - n) > 5 || n == 100) {
        t->progress = n;
        refresh_ui = 1;
    }
}
static int allowed_frame(Tab *t, const char *uri) {
    if (!uri)
        return 0;
    if (t == &board)
        return EQ(uri, BOARD_URI);
    if (EQ(uri, "about:blank"))
        return app_of(t) < 0;
    if (HTTP(uri))
        return valid_url(uri, 0) && (app_of(t) < 0 || same_origin(t->start, uri));
    if (g_str_has_prefix(uri, LOCAL)) {
        char *p = resolved(t, uri);
        if (!p)
            return 0;
        g_free(p);
        return 1;
    }
    if (EQ(t->start, FILM) || EQ(t->start, START) || g_str_has_prefix(t->start, "file://" MEDIA "/"))
        return EQ(uri, t->start);
    return 0;
}
static void status_change(WebKitWebView *v, WebKitLoadEvent ev, Tab *t) {
    if (t->home)
        return;
    t->loading = ev != WEBKIT_LOAD_FINISHED;
    refresh_ui = 1;
    if (ev == WEBKIT_LOAD_STARTED) {
        withdraw(t);
        g_clear_pointer(&t->badge, cairo_surface_destroy);
        t->allow_once = t->payload_claimed = 0;
        t->nav++;
        if (diagnostics && !t->priv && browser(t->owner))
            fprintf(stderr, "[nav] started at=%lu\n", hw.uptime);
        t->progress = 5;
        t->secure = t->error = 0;
    }
    t->back = webkit_web_view_can_go_back(v);
    t->forward = webkit_web_view_can_go_forward(v);
    uri_update(v, NULL, t);
    title_update(v, NULL, t);
    if (ev == WEBKIT_LOAD_COMMITTED || ev == WEBKIT_LOAD_FINISHED) {
        if (t != &board)
            webkit_settings_set_javascript_can_open_windows_automatically(webkit_web_view_get_settings(v),
                                                                          popup_policy(t));
        const char *real = webkit_web_view_get_uri(v);
        if (app_of(t) >= 0 && !allowed_frame(t, real)) {
            t->error = 1;
            STR(t->failure, "来源已经改变 · 请在普通浏览器中查看");
            webkit_web_view_stop_loading(v);
            return;
        }
        GTlsCertificate *cert = NULL;
        GTlsCertificateFlags errors = 0;
        t->secure = !t->error && g_str_has_prefix(t->uri, "https://") &&
                    webkit_web_view_get_tls_info(v, &cert, &errors) && cert && !errors;
        if (!t->priv) {
            GUri *parsed = g_uri_parse(t->uri, G_URI_FLAGS_PARSE_RELAXED, NULL);
            const char *host = parsed ? g_uri_get_host(parsed) : NULL;
            fprintf(stderr, "[WebKit %lu ms] %s %s win=%d app=%d\n", hw.uptime,
                    ev == WEBKIT_LOAD_FINISHED ? "finished" : "commit", HTTP(t->uri) && host ? host : "local",
                    t->owner, app_of(t));
            if (parsed)
                g_uri_unref(parsed);
        }
    }
    if (ev == WEBKIT_LOAD_FINISHED && !t->error) {
        t->has_document = 1;
        favicon_visit(t);
        if (browser(t->owner) && !t->priv)
            remember(t, 0);
    }
}
static void fail_address(Tab *t, const char *uri) {
    t->secure = 0;
    char *shown = display_uri(t, uri);
    if (valid_url(shown, 1)) {
        STR(t->uri, shown);
        if (browser(t->owner) && visible(t))
            edit_set(&chrome[t->owner].address, shown, 0);
    }
    g_free(shown);
    STR(t->title, "连接失败");
}
static gboolean failed(WebKitWebView *v, WebKitLoadEvent ev, const char *uri, GError *err, Tab *t) {
    if (g_error_matches(err, WEBKIT_NETWORK_ERROR, WEBKIT_NETWORK_ERROR_CANCELLED) ||
        g_error_matches(err, WEBKIT_POLICY_ERROR,
                        WEBKIT_POLICY_ERROR_FRAME_LOAD_INTERRUPTED_BY_POLICY_CHANGE) ||
        g_error_matches(err, WEBKIT_PLUGIN_ERROR, WEBKIT_PLUGIN_ERROR_WILL_HANDLE_LOAD))
        return TRUE;
    withdraw(t);
    t->loading = 0;
    t->error = 1;
    fail_address(t, uri);
    g_strlcpy(t->failure, err->message, sizeof t->failure);
    fprintf(stderr, "[WebKit] load error %d\n", err->code);
    dirty = 1;
    return TRUE;
}
static void crashed(WebKitWebView *v, WebKitWebProcessTerminationReason reason, Tab *t) {
    withdraw(t);
    t->error = 1;
    t->loading = 0;
    snprintf(t->failure, sizeof t->failure, "网页进程已退出（%d） · 按 F5 重新载入", reason);
    dirty = 1;
    fprintf(stderr, "[WebKit] WebProcess terminated %d\n", reason);
}
static gboolean entering(WebKitWebView *v, Tab *t) {
    if (t == view_for(front()))
        fullscreen(1);
    return TRUE;
}
static gboolean leaving(WebKitWebView *v, Tab *t) {
    if (t == view_for(front()))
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
/* Only a real content-area right click can request this fallback. Keep
 * the original point across IPC and reject late replies after another
 * gesture, navigation, panel, window switch, or tab-slot reuse. */
static struct {
    int seq, nav, x, y;
    guint32 time;
    int has_fallback, flags, released, dom;
    guint64 start, offered;
    char link[4096];
} context_request;
void web_cancel_context(void) {
    context_request.seq = 0;
}
static int current_menu(Tab *t) {
    return t && t != &board && t->seq && t->seq == context_request.seq && t->nav == context_request.nav &&
           visible(t) && front() == t->owner && !editing && !menu && !dlg.action && !t->error && !t->home &&
           !chrome[t->owner].panel;
}
/* A private world reports only a trusted event's final cancelled bit. No
 * clipboard, selection, link or page data is read. This channel can veto a
 * fallback, never create one. A document need not install a handler. */
static void dom_menu(WebKitUserContentManager *m, WebKitJavascriptResult *r, Tab *t) {
    if (!current_menu(t) || !t->view || m != webkit_web_view_get_user_content_manager(t->view))
        return;
    JSCValue *v = webkit_javascript_result_get_js_value(r);
    if (!v || !jsc_value_is_boolean(v))
        return;
    context_request.dom = jsc_value_to_boolean(v) ? -1 : 1;
    if (context_request.dom < 0) {
        if (diagnostics && !t->priv)
            fprintf(stderr, "[route] page cancelled; no fallback\n");
        web_cancel_context();
    }
}
/* WebKit can discard the first provisional payload before policy is
 * resolved when a script clicks two download anchors back-to-back. Drop
 * the second default action in the *same task* before it starts a load.
 * No URLs leave the document. Do not interfere with trusted user clicks,
 * ordinary links, delivery of page events or other tasks. The native gate
 * remains authoritative, including for detached anchors and delayed clicks. */
void watch_menu(WebKitUserContentManager *m) {
    const char *src =
        "(()=>{if(globalThis.__asterWatching)return;globalThis.__asterWatching=1;"
        "addEventListener('contextmenu',e=>{if(!e.isTrusted)return;setTimeout(()=>{try{"
        "webkit.messageHandlers.rightClick.postMessage(e.defaultPrevented)}catch{}},0)},"
        "{capture:true,passive:true});let pending=false;"
        "addEventListener('click',e=>{if(e.isTrusted||!e.cancelable||e.defaultPrevented)return;"
        "const a=e.composedPath().find(n=>n instanceof HTMLAnchorElement);"
        "if(!a||!a.hasAttribute('download')||(a.protocol!=='blob:'&&a.protocol!=='data:'))return;"
        "if(pending){e.preventDefault();return}pending=true;setTimeout(()=>pending=false,0)})})()";
    WebKitUserScript *s = webkit_user_script_new_for_world(src, WEBKIT_USER_CONTENT_INJECT_ALL_FRAMES,
                                                           WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START,
                                                           "Aster.RightClick", NULL, NULL);
    webkit_user_content_manager_add_script(m, s);
    webkit_user_script_unref(s);
}
static gboolean default_menu(WebKitWebView *v, WebKitContextMenu *m, GdkEvent *e, WebKitHitTestResult *h,
                             Tab *t) {
    if (v != t->view || !current_menu(t) || context_request.has_fallback)
        return TRUE;
    if (e && e->type == GDK_BUTTON_PRESS &&
        (e->button.button != 3 || (e->button.time && e->button.time != context_request.time)))
        return TRUE;
    context_request.link[0] = 0;
    if (h) {
        context_request.flags = webkit_hit_test_result_get_context(h);
        const char *href = webkit_hit_test_result_get_link_uri(h);
        if (href) {
            char *u = display_uri(t, href);
            if (valid_url(u, 1) && strlen(u) < sizeof context_request.link)
                STR(context_request.link, u);
            g_free(u);
        }
    }
    context_request.has_fallback = 1;
    context_request.offered = stamp();
    return TRUE;
}
static void finish_menu(void) {
    if (!context_request.seq)
        return;
    Tab *t = view_for(front());
    if (!current_menu(t) || stamp() - context_request.start > 4500) {
        web_cancel_context();
        return;
    }
    if (!context_request.has_fallback || !context_request.released || buttons)
        return;
    /* WebKit's own signal is required even on a script-free document. A
     * timeout on its own must NEVER turn a page right click into a menu. */
    if (!context_request.dom && stamp() - context_request.offered < 170)
        return;
    /* A later pointer-motion notification may have changed Chrome.link in
     * between WebKit offering a menu and the button release. Use the hit
     * captured by WebKit for this press, not a subsequent hover target. */
    STR(chrome[t->owner].link, context_request.link);
    int flags = context_request.flags;
    web_cancel_context();
    if (diagnostics && !t->priv)
        fprintf(stderr, "[context] browser fallback win=%d flags=%d\n", t->owner, flags);
    web_context(t->owner, W_PAGE, flags);
    position_popup(context_request.x, context_request.y);
}
static gboolean later_open(gpointer s) {
    web_open(s, 1);
    g_free(s);
    return G_SOURCE_REMOVE;
}
static gboolean tls_error(WebKitWebView *v, const char *u, GTlsCertificate *cert, GTlsCertificateFlags flags,
                          Tab *t) {
    fail_address(t, u);
    t->secure = t->loading = 0;
    t->error = 1;
    FMT(t->failure, "TLS 证书校验失败（%u）· 已停止连接，不允许绕过", flags);
    dirty = 1;
    return TRUE;
}
static gboolean permit(WebKitWebView *v, WebKitPermissionRequest *r, Tab *t) {
    webkit_permission_request_deny(r);
    toast("页面请求了受限权限 · 已拒绝");
    return TRUE;
}
static gboolean choose_upload(WebKitWebView *v, WebKitFileChooserRequest *r, Tab *t) {
    if (v != t->view || !visible(t) || t->home || t->error || upload || t == &board || dlg.action || menu ||
        front() != t->owner || !valid_url(t->uri, 1)) {
        webkit_file_chooser_request_cancel(r);
        return TRUE;
    }
    upload = g_object_ref(r);
    upload_owner = t;
    file_request(t->owner, webkit_file_chooser_request_get_select_multiple(r) ? PICK_MANY : PICK_ONE);
    return TRUE;
}
int public_upload(void) {
    return upload_owner && !upload_owner->priv;
}
int upload_path(const char *p) {
    struct stat st;
    return supported_file(p) && !stat(p, &st) && S_ISREG(st.st_mode) && !access(p, R_OK);
}
void upload_result(const char **paths) {
    if (!upload)
        return;
    WebKitFileChooserRequest *req = upload;
    Tab *t = upload_owner;
    /* Detach before finishing: WebKit callbacks may be reentrant. */
    upload = NULL;
    upload_owner = NULL;
    int n = 0, allowed = paths && paths[0] && t && t->view && t == view_for(t->owner) && !t->home &&
                         !t->error && valid_url(t->uri, 1);
    if (allowed) {
        for (; paths[n]; n++)
            if (!upload_path(paths[n])) {
                allowed = 0;
                break;
            }
        if (n > 1 && !webkit_file_chooser_request_get_select_multiple(req))
            allowed = 0;
    }
    if (diagnostics && t && !t->priv)
        fprintf(stderr, "[picker] %s count=%d\n", allowed ? "submitted" : "cancelled", allowed ? n : 0);
    if (allowed)
        webkit_file_chooser_request_select_files(req, paths);
    else {
        webkit_file_chooser_request_cancel(req);
        if (paths)
            toast("页面或文件已变化 · 本次未提交");
    }
    g_object_unref(req);
}
static void link_update(WebKitWebView *v, WebKitHitTestResult *target, guint mod, Tab *t) {
    if (!visible(t) || menu)
        return;
    const char *link = webkit_hit_test_result_get_link_uri(target);
    char *u = display_uri(t, link);
    if (valid_url(u, 1))
        STR(chrome[t->owner].link, u);
    else
        chrome[t->owner].link[0] = 0;
    g_free(u);
}
static void external(Tab *t, const char *s) {
    char *u = display_uri(t, s);
    if (valid_url(u, g_str_has_prefix(s, LOCAL))) {
        if (t->priv)
            browser_window(1, u);
        else
            g_idle_add(later_open, g_strdup(u));
    }
    g_free(u);
}
static gboolean policy(WebKitWebView *v, WebKitPolicyDecision *decision, WebKitPolicyDecisionType type,
                       Tab *t) {
    if (type == WEBKIT_POLICY_DECISION_TYPE_RESPONSE) {
        WebKitResponsePolicyDecision *p = WEBKIT_RESPONSE_POLICY_DECISION(decision);
        if (webkit_response_policy_decision_is_main_frame_main_resource(p)) {
            const char *s = webkit_uri_response_get_uri(webkit_response_policy_decision_get_response(p));
            if (app_of(t) >= 0 && !allowed_frame(t, s)) {
                webkit_policy_decision_ignore(decision);
                if (s && HTTP(s))
                    external(t, s);
                return TRUE;
            }
            /* Only the main response, never a subframe, can change the
             * site's rules when a link or a redirect crosses origins. */
            if (webkit_response_policy_decision_is_mime_type_supported(p))
                addon_sync(t, s, 0);
            if (!webkit_response_policy_decision_is_mime_type_supported(p)) {
                if (app_of(t) >= 0 && s && g_str_has_prefix(s, LOCAL)) {
                    webkit_policy_decision_ignore(decision);
                    t->loading = 0;
                    t->error = 1;
                    STR(t->failure, "该文件不是可查看的网页入口");
                    dirty = 1;
                    return TRUE;
                }
                if (t != &board)
                    webkit_policy_decision_download(decision);
                else
                    webkit_policy_decision_ignore(decision);
                return TRUE;
            }
        }
        return FALSE;
    }
    WebKitNavigationAction *a =
        webkit_navigation_policy_decision_get_navigation_action(WEBKIT_NAVIGATION_POLICY_DECISION(decision));
    const char *verb = webkit_uri_request_get_http_method(webkit_navigation_action_get_request(a));
    if (verb && g_ascii_strcasecmp(verb, "GET"))
        t->posted = 1;
    const char *s = webkit_uri_request_get_uri(webkit_navigation_action_get_request(a));
    int gesture = webkit_navigation_action_is_user_gesture(a);
    if (t == &board) {
        if (type == WEBKIT_POLICY_DECISION_TYPE_NAVIGATION_ACTION && s && EQ(s, BOARD_URI))
            return FALSE;
        webkit_policy_decision_ignore(decision);
        return TRUE;
    }
    if (!s) {
        webkit_policy_decision_ignore(decision);
        return TRUE;
    }
    if (type == WEBKIT_POLICY_DECISION_TYPE_NEW_WINDOW_ACTION ||
        webkit_navigation_action_get_mouse_button(a) == 2 ||
        webkit_navigation_action_get_modifiers(a) & GDK_CONTROL_MASK) {
        if (gesture || popup_consume(t))
            external(t, s);
        else
            toast("已拦截弹出窗口");
        webkit_policy_decision_ignore(decision);
        return TRUE;
    }
    if (g_str_has_prefix(s, "blob:") || g_str_has_prefix(s, "data:")) {
        /* An asynchronous file read can outlive WebKit's activation. Allow
         * ONE link-initiated payload after a real primary click or Enter in
         * this foreground document. Never confer navigation or popup rights. */
        int blob = g_str_has_prefix(s, "blob:"),
            recent = t->activated && hw.uptime >= t->activated && hw.uptime - t->activated < 3500;
        int link = webkit_navigation_action_get_navigation_type(a) == WEBKIT_NAVIGATION_TYPE_LINK_CLICKED;
        if (diagnostics && !t->priv)
            fprintf(stderr, "[payload] %s gesture=%d recent=%d link=%d\n", blob ? "blob" : "data", gesture,
                    recent, link);
        /* WebKit may mark several script clicks as a single user gesture.
         * Never let the second one consume another save on its own. */
        if (t->payload_claimed && link) {
            if (visible(t))
                toast("已拦截重复下载 · 需要另存请再次点击");
            webkit_policy_decision_ignore(decision);
            return TRUE;
        }
        if (gesture) {
            t->activated = 0;
            t->payload_claimed = 1;
            if (app_of(t) < 0)
                return FALSE;
            webkit_policy_decision_download(decision);
            return TRUE;
        }
        const char *doc = webkit_web_view_get_uri(v);
        if (recent && link && !t->error && !t->loading && !t->home && visible(t) && front() == t->owner &&
            !dlg.action && !menu && !webkit_navigation_action_is_redirect(a) && doc &&
            (!blob || (HTTP(doc) && same_origin(doc, s + 5)))) {
            t->activated = 0;
            t->payload_claimed = 1;
            webkit_policy_decision_download(decision);
            return TRUE;
        }
        if (visible(t))
            toast("缺少当前页面的下载操作 · 请重新点击保存");
        webkit_policy_decision_ignore(decision);
        return TRUE;
    }
    if (browser(t->owner) && !t->priv && HTTP(s) && (!ordinary_visit(s) || !profile_ready())) {
        webkit_policy_decision_ignore(decision);
        return TRUE;
    }
    if (!allowed_frame(t, s)) {
        if (app_of(t) >= 0 && HTTP(s) && (gesture || webkit_navigation_action_is_redirect(a))) {
            external(t, s);
            toast("外部链接已交给普通浏览器");
        } else if (gesture)
            toast("不支持该链接或请求超出本地目录");
        webkit_policy_decision_ignore(decision);
        return TRUE;
    }
    if (browser(t->owner) && !t->priv && HTTP(s) && type == WEBKIT_POLICY_DECISION_TYPE_NAVIGATION_ACTION) {
        int audio = site_audio(s);
        if (audio) {
            WebKitWebsitePolicies *pol = webkit_website_policies_new_with_policies(
                "autoplay", audio > 0 ? WEBKIT_AUTOPLAY_ALLOW : WEBKIT_AUTOPLAY_DENY, NULL);
            webkit_policy_decision_use_with_policies(decision, pol);
            g_object_unref(pol);
            return TRUE;
        }
    }
    return FALSE;
}
static GtkWidget *link_popup(WebKitWebView *v, WebKitNavigationAction *a, Tab *t) {
    const char *s = webkit_uri_request_get_uri(webkit_navigation_action_get_request(a));
    if (s && t != &board && (webkit_navigation_action_is_user_gesture(a) || popup_consume(t)))
        external(t, s);
    return NULL;
}
static void create(Tab *t) {
    t->window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_decorated(GTK_WINDOW(t->window), FALSE);
    /* Keep each tab's optional user stylesheet and the board's message
     * handler on separate managers, even within the same web context. */
    WebKitUserContentManager *manager = webkit_user_content_manager_new();
    t->view = WEBKIT_WEB_VIEW(g_object_new(WEBKIT_TYPE_WEB_VIEW, "web-context", context_for(t->owner),
                                           "user-content-manager", manager, NULL));
    if (t != &board) {
        g_signal_connect(manager, "script-message-received::rightClick", G_CALLBACK(dom_menu), t);
        if (webkit_user_content_manager_register_script_message_handler_in_world(manager, "rightClick",
                                                                                 "Aster.RightClick"))
            watch_menu(manager);
    }
    g_object_unref(manager);
    WebKitWebView *v = t->view;
    WebKitSettings *s = webkit_web_view_get_settings(v);
    /* Expose the engine's native storage API to normal browsers and saved
     * web apps. Do not synthesize permission results: WebKit may deny the
     * request, especially when the app's general store is temporary.
     * Private windows retain their previous behaviour. */
    if (t != &board && !t->priv && (browser(t->owner) || windows[t->owner].app >= 0)) {
        WebKitFeatureList *features = webkit_settings_get_experimental_features();
        const char *ids[] = {"StorageAPI", "StorageAPIEstimate"};
        for (int i = 0; i < COUNT(ids); i++) {
            WebKitFeature *feature = webkit_feature_list_find(features, ids[i]);
            if (feature)
                webkit_settings_set_feature_enabled(s, feature, TRUE);
        }
        webkit_feature_list_unref(features);
    }
    webkit_settings_set_hardware_acceleration_policy(s, WEBKIT_HARDWARE_ACCELERATION_POLICY_NEVER);
    webkit_settings_set_enable_mediasource(s, TRUE);
    webkit_settings_set_enable_media(s, TRUE);
    webkit_settings_set_enable_webgl(s, FALSE);
    webkit_settings_set_enable_webaudio(s, TRUE);
    if (t != &board)
        webkit_settings_set_javascript_can_open_windows_automatically(s, popup_policy(t));
    webkit_settings_set_enable_fullscreen(s, TRUE);
    webkit_settings_set_media_playback_requires_user_gesture(s, FALSE);
    webkit_settings_set_enable_smooth_scrolling(s, FALSE);
    webkit_settings_set_enable_page_cache(s, FALSE);
    webkit_settings_set_default_font_family(s, "MiSans");
    webkit_settings_set_sans_serif_font_family(s, "MiSans");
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
    ON("context-menu", default_menu);
    ON("decide-policy", policy);
    ON("create", link_popup);
    ON("run-file-chooser", choose_upload);
    ON("permission-request", permit);
    ON("mouse-target-changed", link_update);
    ON("load-failed-with-tls-errors", tls_error);
    webkit_settings_set_allow_universal_access_from_file_urls(s, FALSE);
    webkit_settings_set_allow_file_access_from_file_urls(s, FALSE);
#undef ON
    resize_tab(t);
    active(t);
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
static void probe(Tab *tab) {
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
    if (time - t->last_paint < (time - typing < 145000 ? 86000 : 16000))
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
void web_composite(Tab *t) {
    if (!t->frame)
        return;
    Box b = web_pixels(wb(t->owner));
    cairo_save(cr);
    cairo_identity_matrix(cr);
    cairo_rectangle(cr, b.x, b.y, b.w, b.h);
    cairo_clip(cr);
    cairo_set_source_surface(cr, t->frame, b.x, b.y);
    cairo_paint(cr);
    cairo_restore(cr);
}

static int input_id;
static WebKitWebView *input_view(void) {
    Tab *t = view_for(input_id);
    return t ? t->view : NULL;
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
    Tab *t = view_for(input_id);
    if (!t)
        return;
    int previous = t->mouse;
    int changes = previous ^ s->buttons;
    int state = modifiers | ((previous & 1) ? GDK_BUTTON1_MASK : 0) |
                ((previous & 2) ? GDK_BUTTON3_MASK : 0) | ((previous & 4) ? GDK_BUTTON2_MASK : 0);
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
        if (mask == 1 && visible(t)) {
            if (down) {
                t->payload_claimed = 0;
                t->activated = 0;
            } else if (!t->payload_claimed)
                t->activated = hw.uptime;
        }
        if (down && mask == 2)
            context_request = (typeof(context_request)){t->seq, t->nav, mx, my, s->ms, .start = stamp()};
        if (!down && mask == 2 && context_request.seq == t->seq && context_request.nav == t->nav)
            context_request.released = 1;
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
    t->mouse = s->buttons;
    send_event(e, 0);
    /* Mouse and key IPC queues differ. Give a primary-button transition a
     * turn on the page before a following host paste can overtake it. */
    if ((changes & 1) && !s->delta && host_info.text_state == TEXT_READY)
        web_input_fence(t, 0);
}
void web_forward_key(int id, guint sym, int code, int down) {
    input_id = id;
    if (!input_view())
        return;
    if (down) {
        Tab *t = view_for(id);
        if (sym == GDK_KEY_Return || sym == GDK_KEY_space) {
            t->payload_claimed = 0;
            if (!ctrl && !alt)
                t->activated = hw.uptime;
        } else if (gdk_keyval_to_unicode(sym)) {
            t->payload_claimed = 0;
            t->activated = 0;
        }
    }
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
    /* Deliver modifiers to the page. Don't stall the *next* key of a
     * chord (in particular Paste) for a separate selection query just
     * because Control changed state. The action has its own fence. */
    int modifier = e->key.is_modifier;
    send_event(e, 1);
    if (!modifier)
        web_input_fence(view_for(id), 0);
}

void web_video(Tab *tab) {
    if (!tab || !tab->view)
        return; /* Opt-in, per tab. Let WebKit keep the video at its intrinsic
             * size where possible, but don't crop large videos. The player,
             * its controls, media source, timers and audio are untouched. */
    WebKitUserContentManager *manager = webkit_web_view_get_user_content_manager(tab->view);
    tab->native_video = !tab->native_video;
    if (tab->native_video) {
        const char *css = "video { object-fit: scale-down !important; image-rendering: pixelated !important;"
                          " box-shadow: none !important; border-radius: 0 !important; }";
        WebKitUserStyleSheet *sheet = webkit_user_style_sheet_new(css, WEBKIT_USER_CONTENT_INJECT_ALL_FRAMES,
                                                                  WEBKIT_USER_STYLE_LEVEL_USER, NULL, NULL);
        tab->video_sheet = sheet;
        webkit_user_content_manager_add_style_sheet(manager, sheet);
    } else if (tab->video_sheet) {
        webkit_user_content_manager_remove_style_sheet(manager, tab->video_sheet);
        g_clear_pointer(&tab->video_sheet, webkit_user_style_sheet_unref);
    }
    toast(tab->native_video ? "视频不放大 · Ctrl M 恢复" : "已恢复网页的视频尺寸");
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
    if (board.restore_script) {
        webkit_user_content_manager_remove_script(m, board.restore_script);
        g_clear_pointer(&board.restore_script, webkit_user_script_unref);
    }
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
        board.restore_script = seed;
        g_free(code);
    }
    g_free(state);
    board.error = 0;
    board.loading = 1;
    webkit_web_view_load_uri(board.view, BOARD_URI);
}
void web_tab_release(Tab *t) {
    if (!t)
        return;
    withdraw(t);
    if (t->view) {
        addon_release(t);
        g_signal_handlers_disconnect_by_data(webkit_web_view_get_user_content_manager(t->view), t);
        g_signal_handlers_disconnect_by_data(t->view, t);
        gtk_widget_destroy(t->window);
    }
    if (t->frame)
        cairo_surface_destroy(t->frame);
    g_clear_pointer(&t->badge, cairo_surface_destroy);
    *t = (Tab){};
}
void web_focus(int id) {
    Tab *t = view_for(id);
    if (t && t->view && !t->home)
        active(t);
}
void web_size(int id) {
    Tab *t = view_for(id);
    if (t && t->view)
        resize_tab(t);
    dirty = 1;
}
int web_overlay(int id) {
    return inner(id) && (chrome[id].panel || chrome[id].find);
}
void web_select(int id, int ix) {
    if (ix < 0 || ix >= MAXTABS || !tabs[ix].seq || tabs[ix].owner != id)
        return;
    Tab *prev = view_for(id);
    if (prev && prev != tabs + ix) {
        withdraw(prev);
        if (prev->window)
            gtk_widget_hide(prev->window);
    }
    windows[id].selected = ix;
    Chrome *c = chrome + id;
    Tab *t = tabs + ix;
    c->panel = c->find = 0;
    c->link[0] = 0;
    edit_set(&c->address, t->home ? "" : t->uri, 0);
    pick_editor(t->home ? &c->address : NULL);
    if (t->window) {
        resize_tab(t);
        active(t);
    }
    dirty = 1;
}
static void no_memory(void) {
    toast("网页资源不足 · 关闭不需要的标签后重试");
}
static int resources(void) {
    return hw.ram_free >= 152 && hw.tasks <= 228 && hw.processes < 23;
}
static struct {
    char url[4096];
    int id, seq;
    uint64_t folder, entry;
} consent;
static int once;
void project_choice(int allow) {
    dismiss();
    Tab *t = view_for(consent.id);
    if (!t || t->seq != consent.seq)
        return;
    char *p = g_filename_from_uri(consent.url, NULL, NULL);
    if (!p)
        return;
    char *dir = g_path_get_dirname(p);
    struct stat st;
    int ok = !stat(p, &st) && st.st_ino == consent.entry && !stat(dir, &st) && st.st_ino == consent.folder;
    g_free(p);
    g_free(dir);
    if (!ok) {
        toast("文件位置发生变化，请重新选择");
        return;
    }
    t->grant = allow ? consent.folder : 0;
    once = !allow;
    web_go(t, consent.url);
    once = 0;
}
static int authorize(Tab *t, const char *url) {
    if (!g_str_has_prefix(url, "file://" DOCS "/"))
        return 1;
    char *p = g_filename_from_uri(url, NULL, NULL);
    if (!p)
        return 0;
    char *dir = g_path_get_dirname(p);
    struct stat st;
    int ok = 1;
    if (!stat(p, &st) && S_ISREG(st.st_mode)) {
        t->entry_id = st.st_ino;
        if (stat(dir, &st)) {
            ok = 0;
        } else {
            t->folder_id = st.st_ino;
            int k = app_of(t);
            t->single =
                !project_folder(dir) || !local_html(p) || once || (k >= 0 && (sites[k].place & SINGLE));
            if (k >= 0 && (sites[k].object != t->entry_id ||
                           (!t->single && sites[k].parent && sites[k].parent != st.st_ino))) {
                toast("原项目身份已变 · 请关闭应用并重新定位");
                ok = 0;
            }
            if (k < 0 && !t->single && t->grant != st.st_ino) {
                ok = 0;
                if (!dlg.action) {
                    if (!t->view) {
                        t->home = 1;
                        STR(t->title, "新标签页");
                    }
                    consent.id = t->owner;
                    consent.seq = t->seq;
                    consent.folder = st.st_ino;
                    consent.entry = t->entry_id;
                    STR(consent.url, url);
                    ask(t->owner, W_LOCAL, 0, "允许页面读取作品目录？",
                        "允许读取目录内的非隐藏文件。不要把无关文档放在同一目录。", "读取作品目录");
                    askfield("授权目录（只读）", dir);
                    pick_editor(NULL);
                } else
                    toast("请先关闭当前对话框");
            }
        }
    }
    g_free(p);
    g_free(dir);
    return ok;
}
void web_go(Tab *t, const char *text) {
    if (!t)
        return;
    char buf[4096];
    STR(buf, text ? text : "");
    g_strstrip(buf);
    int id = t->owner;
    Chrome *c = chrome + id;
    if (text && strlen(text) >= sizeof buf) {
        toast("输入过长，未发送");
        return;
    }
    if (!*buf || EQ(buf, "about:newtab")) {
        if (t->view) {
            int pin = t->pinned;
            web_tab_release(t);
            t->pinned = pin;
            t->owner = id;
            t->priv = windows[id].private;
            t->seq = ++sequence;
        }
        c->panel = c->find = 0;
        t->home = 1;
        STR(t->title, "新标签页");
        edit_set(&c->address, "", 0);
        pick_editor(&c->address);
        dirty = 1;
        return;
    }
    char *url = NULL;
    if (*buf == '/')
        url = g_filename_to_uri(buf, NULL, NULL);
    else if (HTTP(buf) || g_str_has_prefix(buf, "file:///"))
        url = g_strdup(buf);
    else if (!g_ascii_strncasecmp(buf, "https://", 8) || !g_ascii_strncasecmp(buf, "http://", 7)) {
        url = g_strdup(buf);
        for (char *p = url; *p && *p != ':'; p++)
            *p = g_ascii_tolower(*p);
    } else if (strstr(buf, "://") || strchr(buf, '\\') || g_str_has_prefix(buf, "./") ||
               g_str_has_prefix(buf, "../") || g_str_has_prefix(buf, "Documents/") ||
               g_str_has_prefix(buf, "file:") || g_str_has_prefix(buf, "Desktop/") ||
               g_str_has_prefix(buf, "Inbox/") || g_str_has_prefix(buf, "Outbox/") ||
               g_str_has_prefix(buf, "Downloads/") || g_str_has_prefix(buf, "about:") ||
               g_str_has_prefix(buf, "javascript:") || *buf == '~') {
        toast("不支持此协议或不完整的本地路径");
        return;
    } else if ((!strchr(buf, '/') || !memchr(buf, '.', strchr(buf, '/') - buf)) &&
               (local_html(buf) || g_str_has_suffix(buf, ".txt") || g_str_has_suffix(buf, ".zip") ||
                g_str_has_suffix(buf, ".jpg") || g_str_has_suffix(buf, ".png"))) {
        toast("本地文件请按 Ctrl + O 选择，或输入完整路径");
        return;
    } else if ((strchr(buf, '.') || strchr(buf, ':')) && !strchr(buf, ' '))
        url = g_strconcat("https://", buf, NULL);
    else if (strchr(buf, '/') || strchr(buf, ':')) {
        toast("像是路径或特殊地址 · 未提交给搜索引擎");
        return;
    } else {
        char *q = g_uri_escape_string(buf, NULL, FALSE);
        url = g_strconcat(cfg.engine == 2   ? "https://www.baidu.com/s?wd="
                          : cfg.engine == 1 ? "https://duckduckgo.com/?q="
                                            : "https://www.bing.com/search?q=",
                          q, NULL);
        g_free(q);
    }
    if (!valid_url(url, 1)) {
        toast("无效地址 · 本地文件请使用个人文档中的完整路径");
        g_free(url);
        return;
    }
    if (browser(t->owner) && !t->priv &&
        (!ordinary_visit(url) || !profile_ready() || !context_for(t->owner))) {
        g_free(url);
        return;
    }
    if (!t->view && !resources()) {
        no_memory();
        g_free(url);
        return;
    }
    if (app_of(t) >= 0 && !EQ(url, sites[app_of(t)].uri)) {
        web_open(url, 1);
        g_free(url);
        return;
    }
    uint64_t prev_entry = t->entry_id, prev_dir = t->folder_id;
    int prev_only = t->single;
    if (!authorize(t, url)) {
        t->entry_id = prev_entry;
        t->folder_id = prev_dir;
        t->single = prev_only;
        g_free(url);
        return;
    }
    if (!g_str_has_prefix(url, "file://" DOCS "/"))
        t->grant = 0;
    t->posted = 0;
    STR(t->start, url);
    STR(t->uri, url);
    t->title[0] = 0;
    t->error = t->secure = t->home = 0;
    t->loading = 1;
    t->progress = 2;
    t->nextdata = hw.uptime + 1200;
    c->panel = c->find = 0;
    c->link[0] = 0;
    edit_set(&c->address, url, 0);
    pick_editor(NULL);
    dirty = 1;
    t->mount[0] = t->root[0] = 0;
    if (g_str_has_prefix(url, "file://" DOCS "/")) {
        char *p = g_filename_from_uri(url, NULL, NULL);
        struct stat st;
        if (!p || stat(p, &st) || !S_ISREG(st.st_mode)) {
            t->error = 1;
            STR(t->failure, "本地文件已移动或不可用");
            t->loading = 0;
            g_free(p);
            g_free(url);
            return;
        }
        char *parent = g_path_get_dirname(p);
        STR(t->root, parent);
        g_free(parent);
        int k = app_of(t);
        if (k >= 0)
            FMT(t->mount, LOCAL "app%d/", sites[k].id);
        else
            FMT(t->mount, LOCAL "doc%lu/", (unsigned long)st.st_ino);
        char *part = g_uri_escape_string(base(p), NULL, FALSE);
        g_free(url);
        url = g_strconcat(t->mount, part, NULL);
        g_free(part);
        g_free(p);
    }
    if (!t->view)
        create(t);
    if (app_of(t) >= 0)
        site_data(t, 1);
    addon_sync(t, url, 0);
    webkit_web_view_load_uri(t->view, url);
    g_free(url);
}
int new_tab(int id, const char *text) {
    Chrome *c = chrome + id;
    int i;
    for (i = 0; i < MAXTABS && tabs[i].seq; i++)
        ;
    if (i == MAXTABS) {
        if (diagnostics && !windows[id].private)
            fprintf(stderr, "[slots] refused page at capacity=%d\n", MAXTABS);
        toast("已达到 14 个页面窗口上限");
        return -1;
    }
    if (text && *text && !resources()) {
        no_memory();
        return -1;
    }
    /* The caller may point into this window (e.g. the context link).
     * Selecting a different tab must invalidate hover/menu state, so take
     * ownership of the full destination BEFORE that change of focus. */
    char *destination = g_strdup(text);
    tabs[i] = (Tab){.home = 1, .owner = id, .seq = ++sequence, .priv = windows[id].private};
    c->order[c->count++] = i;
    web_select(id, i);
    web_go(tabs + i, destination);
    g_free(destination);
    return i;
}
void delete_tab(int ix) {
    if (ix < 0 || ix >= MAXTABS || !tabs[ix].seq)
        return;
    Tab *t = tabs + ix;
    int id = t->owner;
    Chrome *c = chrome + id;
    int was = windows[id].selected == ix;
    if (t->pinned) {
        toast("固定标签请先右键取消固定");
        return;
    }
    if (c->count <= 1 && !cfg.sticky) {
        close_win(id);
        return;
    }
    if (!t->priv)
        remember(t, 1);
    int j = 0;
    for (; j < c->count && c->order[j] != ix; j++)
        ;
    if (j >= c->count)
        return;
    memmove(c->order + j, c->order + j + 1, (c->count - j - 1) * sizeof(int));
    c->count--;
    web_tab_release(t);
    if (c->count == 0)
        new_tab(id, NULL);
    else if (was)
        web_select(id, c->order[MIN(j, c->count - 1)]);
    dirty = 1;
}
int browser_window(int priv, const char *url) {
    int id = newwin(WEB, -1);
    if (id < 0)
        return -1;
    windows[id].private = priv;
    if (new_tab(id, url) < 0) {
        close_win(id);
        return -1;
    }
    if (!url)
        last_session(id);
    else if (!priv)
        library_visit();
    if (priv)
        toast("隐私窗口 · 不写普通历史，下载和主动保存的文件保留");
    return id;
}
void new_site_window(int i) {
    /* Do not give the engine a near-full store that might not have space
     * for even the first SQLite journal or Blob. Never substitute a new
     * transient database in that case. This is admission, not a reservation. */
    if (hw.fs_health) {
        toast("个人卷只读 · 暂停打开网页应用，原数据保留");
        return;
    }
    if (hw.fs_limit - hw.fs_entries < 8 || hw.fs_max - hw.fs_alloc < (1 << 20)) {
        toast("应用存储需要余量 · 请先留出 1 MiB 和 8 个条目");
        return;
    }
    int id = newwin(WEB, i);
    if (id < 0)
        return;
    /* Never fall back to the default profile when an application's
     * private store cannot be opened. */
    if (!context_for(id)) {
        close_win(id);
        toast("无法打开应用存储 · 请检查个人卷");
        return;
    }
    if (new_tab(id, sites[i].uri) < 0)
        close_win(id);
}
void web_open(const char *url, int fresh) {
    int id = front();
    if (!browser(id) || windows[id].private) {
        id = -1;
        for (int i = NWINDOW - 1; i >= 0; i--) {
            int j = order[i];
            if (browser(j) && !windows[j].private) {
                id = j;
                break;
            }
        }
    }
    if (id < 0) {
        browser_window(0, url);
        return;
    }
    if (front() != id)
        active_win(id);
    if (fresh)
        new_tab(id, url);
    else if (url)
        web_go(view_for(id), url);
    else {
        Tab *t = view_for(id);
        if (t && t->home)
            pick_editor(&chrome[id].address);
    }
}
void web_local(const char *path, int ignored) {
    char *s = g_filename_to_uri(path, NULL, NULL);
    if (!s || !valid_url(s, 1))
        toast("无法打开这个本地文件");
    else
        web_open(s, 1);
    g_free(s);
}
void web_show(int id) {
    if (id != BOARD)
        return;
    if (!board.view && !resources()) {
        no_memory();
        return;
    }
    show(BOARD);
    if (!board.view) {
        board = (Tab){.seq = ++sequence, .owner = BOARD};
        create(&board);
        WebKitUserContentManager *m = webkit_web_view_get_user_content_manager(board.view);
        g_signal_connect(m, "script-message-received::board", G_CALLBACK(board_commit), NULL);
        webkit_user_content_manager_register_script_message_handler(m, "board");
        board_load();
    } else
        active(&board);
}
void web_close(int id) {
    addon_close(id);
    Chrome *c = chrome + id;
    if (id == BOARD)
        web_tab_release(&board);
    for (int i = 0; i < MAXTABS; i++)
        if (tabs[i].seq && tabs[i].owner == id) {
            if (browser(id) && !windows[id].private)
                remember(tabs + i, 1);
            web_tab_release(tabs + i);
        }
    if (c->ctx)
        g_object_unref(c->ctx);
    memset(c, 0, sizeof *c);
    dirty = 1;
}
void web_tick(void) {
    profile_watch();
    vault_tick();
    finish_menu();
    gint64 now = g_get_monotonic_time();
    Tab *t = view_for(front());
    if (diagnostics && now - last_probe > 3000000) {
        last_probe = now;
        if (t && t->view && !t->priv)
            probe(t);
        fprintf(
            stderr,
            "[sample] %lu ms, %d MiB free, RX %u TX %u PCM %u page paints %d processes %d tasks %d fds %d\n",
            hw.uptime, hw.ram_free, hw.rx, hw.tx, hw.played, t ? t->painted : 0, hw.processes, hw.tasks,
            hw.descriptors);
    }
    if (refresh_ui) {
        refresh_ui = 0;
        dirty = 1;
    }
    for (int id = 0; id < NWINDOW; id++)
        if (webwin(id)) {
            Tab *s = view_for(id);
            if (!s || !s->view)
                continue;
            if (app_of(s) >= 0) {
                site_tick(s);
                if (!s->view)
                    continue;
            }
            if (fullpage < 0 || id == fullpage)
                raster(s, id, now);
        }
    library_save(0);
}
void web_mouse(int id, Event *e) {
    Tab *t = view_for(id);
    if (!t || !t->view || t->home || t->error)
        return;
    Box b = web_pixels(wb(id));
    input_id = id;
    mouse(e->x - b.x, e->y - b.y, e);
}
int web_save(void) {
    return library_save(1);
}
