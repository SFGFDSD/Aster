#include "aster.h"
/* WebKitGTK and the native editors live on the same local GTK display.
 * Read CLIPBOARD at paste time, not PRIMARY (a mere selection), and never
 * guess how long a remote WebProcess will take to complete a copy. */
void copy_text(const char *s) {
    if (g_utf8_validate(s, -1, NULL)) {
        gtk_clipboard_set_text(gtk_clipboard_get(GDK_SELECTION_CLIPBOARD), s, -1);
        host_copy_text(s);
    }
}
char *paste_text(void) {
    /* The only owner supported by our in-process Broadway display is local.
     * Host imports, if enabled, arrive as native text before this call. */
    if (!gdk_selection_owner_get(GDK_SELECTION_CLIPBOARD))
        return NULL;
    char *v = gtk_clipboard_wait_for_text(gtk_clipboard_get(GDK_SELECTION_CLIPBOARD));
    if (v && (!*v || !g_utf8_validate(v, -1, NULL)))
        g_clear_pointer(&v, g_free);
    return v;
}

/* The selection is a half-open interval. No partial writes: fit the
 * replacement before touching either side, even on a full document. */
void edit_set(Editor *e, const char *s, int all) {
    const char *bad;
    g_strlcpy(e->value, s, sizeof e->value);
    if (!g_utf8_validate(e->value, -1, &bad))
        e->value[bad - e->value] = 0;
    e->cursor = strlen(e->value);
    e->anchor = all ? 0 : e->cursor;
    e->offset = 0;
}
void edit_move(Editor *e, int pos, int extend) {
    int len = strlen(e->value);
    pos = CLAMP(pos, 0, len);
    while (pos && (e->value[pos] & 0xc0) == 0x80)
        pos--;
    if (!extend)
        e->anchor = pos;
    e->cursor = pos;
    dirty = 1;
}
void edit_all(Editor *e) {
    e->anchor = e->offset = 0;
    e->cursor = strlen(e->value);
    dirty = 1;
}
static int replace(Editor *e, const char *s, int first, int last) {
    size_t n = strlen(s), end = strlen(e->value);
    if (!n && first == last)
        return 0;
    if (n + end - (last - first) >= sizeof e->value) {
        toast("超出 65,535 字节 · 已保留原文和选区");
        return 0;
    }
    char *p = e->value + first;
    int changed = n != last - first || memcmp(p, s, n);
    if (changed) {
        memmove(p + n, e->value + last, end - last + 1);
        memcpy(p, s, n);
    }
    edit_move(e, first + n, 0);
    return changed;
}
/* Step across a whole grapheme, not a byte or part of a combining
 * sequence. Pango also treats CRLF as one cursor stop. */
static int step(Editor *e, int forward, int word) {
    const char *s = e->value;
    int n = g_utf8_strlen(s, -1), i = g_utf8_pointer_to_offset(s, s + e->cursor);
    if (forward ? i == n : i == 0)
        return e->cursor;
    PangoLogAttr *a = g_new0(PangoLogAttr, n + 1);
    pango_get_log_attrs(s, -1, -1, pango_language_get_default(), a, n + 1);
    do {
        i += forward ? 1 : -1;
    } while (i > 0 && i < n && (!a[i].is_cursor_position || (word && !a[i].is_word_start)));
    g_free(a);
    return g_utf8_offset_to_pointer(s, i) - s;
}
int edit_key(Editor *e, guint sym, int ct, int multiline) {
    int first = sel_start(e), last = sel_end(e);
    if (sym == GDK_KEY_Left || sym == GDK_KEY_Right || sym == GDK_KEY_Home || sym == GDK_KEY_End) {
        int pos = e->cursor;
        if (sym == GDK_KEY_Home || sym == GDK_KEY_End) {
            int home = sym == GDK_KEY_Home;
            if (!multiline || ct)
                pos = home ? 0 : strlen(e->value);
            else if (home) {
                while (pos > 0 && e->value[pos - 1] != '\n' && e->value[pos - 1] != '\r')
                    pos--;
            } else
                pos += strcspn(e->value + pos, "\r\n");
        } else if (edit_selected(e) && !shift && !ct)
            pos = sym == GDK_KEY_Left ? first : last;
        else
            pos = step(e, sym == GDK_KEY_Right, ct);
        edit_move(e, pos, shift);
        return 0;
    }
    if (ct) {
        guint key = gdk_keyval_to_lower(sym);
        if (key == 'a')
            edit_all(e);
        else if ((key == 'c' || key == 'x') && edit_selected(e)) {
            char *s = g_strndup(e->value + first, last - first);
            copy_text(s);
            g_free(s);
            if (key == 'x')
                return replace(e, "", first, last);
        } else if (key == 'v') {
            char *s = paste_text();
            if (!s)
                return 0;
            if (!multiline)
                s[strcspn(s, "\r\n")] = 0;
            int changed = *s && replace(e, s, first, last);
            g_free(s);
            return changed;
        }
        return 0;
    }
    if (sym == GDK_KEY_BackSpace || sym == GDK_KEY_Delete) {
        if (!edit_selected(e)) {
            if (sym == GDK_KEY_BackSpace)
                first = step(e, 0, 0);
            else
                last = step(e, 1, 0);
        }
        return replace(e, "", first, last);
    }
    if (multiline && sym == GDK_KEY_Return)
        return replace(e, "\n", first, last);
    gunichar ch = gdk_keyval_to_unicode(sym);
    if (ch < 32 || ch == 127)
        return 0;
    char buf[8] = {0};
    g_unichar_to_utf8(ch, buf);
    return replace(e, buf, first, last);
}
int edit_index(PangoLayout *layout, int x, int y) {
    int pos = 0, trailing = 0;
    pango_layout_xy_to_index(layout, x * PANGO_SCALE, y * PANGO_SCALE, &pos, &trailing);
    const char *s = pango_layout_get_text(layout);
    while (trailing-- > 0 && s[pos])
        pos = g_utf8_next_char(s + pos) - s;
    return pos;
}
/* Paint the precise glyph range using the very same layout as hit testing.
 * No substring re-shaping, including at soft wraps and bidi boundaries. */
void edit_show(PangoLayout *layout, Editor *e, int x, int y) {
    color(INK, 1);
    ink_origin(x, y);
    ink_show(layout);
    if (editing != e || !edit_selected(e))
        return;
    int range[] = {sel_start(e), sel_end(e)};
    cairo_region_t *r = gdk_pango_layout_get_clip_region(layout, x, y, range, 1);
    cairo_save(cr);
    cairo_new_path(cr);
    gdk_cairo_region(cr, r);
    cairo_clip(cr);
    color(ACCENT, 1);
    cairo_paint(cr);
    color(CONTRAST, 1);
    ink_origin(x, y);
    ink_show(layout);
    cairo_restore(cr);
    cairo_region_destroy(r);
}

/* Word boundaries for alphabetic text; a short contiguous Han/kana run
 * is selected together. Never cut UTF-8, combining clusters or a ZWJ. */
static int family(gunichar c) {
    GUnicodeScript s = g_unichar_get_script(c);
    if (s == G_UNICODE_SCRIPT_HAN || s == G_UNICODE_SCRIPT_KATAKANA || s == G_UNICODE_SCRIPT_HIRAGANA)
        return 2;
    if (c == '_' || g_unichar_isalnum(c))
        return 1;
    if (g_unichar_isspace(c) && c != '\n' && c != '\r')
        return 3;
    return 0;
}
void edit_segment(Editor *e) {
    const char *s = e->value;
    if (!*s)
        return;
    int n = g_utf8_strlen(s, -1);
    PangoLogAttr *a = g_new0(PangoLogAttr, n + 1);
    pango_get_log_attrs(s, -1, -1, pango_language_get_default(), a, n + 1);
    gunichar *chars = g_utf8_to_ucs4_fast(s, -1, NULL);
    int p = MIN(n - 1, (int)g_utf8_pointer_to_offset(s, s + e->cursor));
    while (p > 0 && !a[p].is_cursor_position)
        p--;
    int cl = family(chars[p]), x = p, y = p + 1;
    while (x > 0 && cl) {
        int k = x - 1;
        while (k > 0 && !a[k].is_cursor_position)
            k--;
        if (family(chars[k]) != cl)
            break;
        x = k;
    }
    while (y < n && (!a[y].is_cursor_position || (cl && family(chars[y]) == cl)))
        y++;
    if (cl == 2 && y - x > 16) {
        x += ((p - x) / 8) * 8;
        y = MIN(y, x + 8);
        while (x > 0 && !a[x].is_cursor_position)
            x--;
        while (y < n && !a[y].is_cursor_position)
            y++;
    }
    edit_move(e, g_utf8_offset_to_pointer(s, x) - s, 0);
    edit_move(e, g_utf8_offset_to_pointer(s, y) - s, 1);
    g_free(chars);
    g_free(a);
}
