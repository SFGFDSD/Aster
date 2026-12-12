#include "aster.h"
/* Set 1 PS/2 codes are used by the desktop. DOM KeyboardEvent.code in
 * WebKitGTK expects physical XKB keycodes. Broadway normally has no physical
 * keyboard: its default keymap uses keycode == keysym, leaves the consumed
 * modifier mask unset, and can activate a shortcut for an unrelated key.
 * Our native UI exports the two keymap queries GTK uses for its bindings. */
static const char lower[128] = {[2] = '1',   '2', '3', '4', '5', '6', '7', '8', '9', '0', '-',  '=',
                                [16] = 'q',  'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p', '[',  ']',
                                [30] = 'a',  's', 'd', 'f', 'g', 'h', 'j', 'k', 'l', ';', '\'', '`',
                                [43] = '\\', 'z', 'x', 'c', 'v', 'b', 'n', 'm', ',', '.', '/',  [57] = ' '};
static const char upper[128] = {[2] = '!',  '@', '#', '$', '%', '^', '&', '*', '(', ')', '_', '+',
                                [16] = 'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I', 'O', 'P', '{', '}',
                                [30] = 'A', 'S', 'D', 'F', 'G', 'H', 'J', 'K', 'L', ':', '"', '~',
                                [43] = '|', 'Z', 'X', 'C', 'V', 'B', 'N', 'M', '<', '>', '?', [57] = ' '};
guint aster_symbol(int code, int shift, int caps) {
    if (code >= 0 && code < 128 && lower[code]) {
        int a = lower[code];
        return ((!!shift) ^ (caps && a >= 'a' && a <= 'z')) ? upper[code] : a;
    }
    switch (code) {
        case 1: return GDK_KEY_Escape;
        case 14: return GDK_KEY_BackSpace;
        case 15: return GDK_KEY_Tab;
        case 28:
        case 156: return GDK_KEY_Return;
        case 42: return GDK_KEY_Shift_L;
        case 54: return GDK_KEY_Shift_R;
        case 29:
        case 157: return GDK_KEY_Control_L;
        case 56:
        case 184: return GDK_KEY_Alt_L;
        case 199: return GDK_KEY_Home;
        case 200: return GDK_KEY_Up;
        case 201: return GDK_KEY_Page_Up;
        case 203: return GDK_KEY_Left;
        case 205: return GDK_KEY_Right;
        case 207: return GDK_KEY_End;
        case 208: return GDK_KEY_Down;
        case 209: return GDK_KEY_Page_Down;
        case 211: return GDK_KEY_Delete;
        default: return 0;
    }
}

static const unsigned char extended[128] = {
    [28] = 104, [29] = 105, [53] = 106, [56] = 108, [71] = 110, [72] = 111,
    [73] = 112, [75] = 113, [77] = 114, [79] = 115, [80] = 116, [81] = 117,
    [82] = 118, [83] = 119, [91] = 133, [92] = 134, [93] = 135};
guint aster_keycode(int sc) {
    return sc >= 128 ? extended[sc & 127] : sc + 8;
}
static int physical(guint hardware) {
    if (hardware >= 104) {
        for (int i = 0; i < 128; i++)
            if (extended[i] == hardware)
                return i + 128;
    }
    return hardware >= 8 && hardware < 104 ? (int)hardware - 8 : 0;
}
gboolean gdk_keymap_translate_keyboard_state(GdkKeymap *map, guint hwcode, GdkModifierType flags, gint group,
                                             guint *val, gint *effective, gint *level,
                                             GdkModifierType *consumed) {
    int code = physical(hwcode);
    guint lo = aster_symbol(code, 0, 0), hi = aster_symbol(code, 1, 0);
    guint sym = aster_symbol(code, (flags & GDK_SHIFT_MASK) != 0, (flags & GDK_LOCK_MASK) != 0);
    if (val)
        *val = sym;
    if (effective)
        *effective = 0;
    if (level)
        *level = lo != sym;
    if (consumed)
        *consumed = lo == hi ? 0 : GDK_SHIFT_MASK | ((lo >= 'a' && lo <= 'z') ? GDK_LOCK_MASK : 0);
    return sym != 0;
}
gboolean gdk_keymap_get_entries_for_keyval(GdkKeymap *map, guint sym, GdkKeymapKey **keys, gint *n) {
    int used = 0;
    GdkKeymapKey out[6];
    for (int i = 1; i < 256 && used < 6; i++) {
        if (!sym || !aster_keycode(i))
            continue;
        int level = aster_symbol(i, 0, 0) == sym ? 0 : aster_symbol(i, 1, 0) == sym ? 1 : -1;
        if (level >= 0)
            out[used++] = (GdkKeymapKey){aster_keycode(i), 0, level};
    }
    if (keys)
        *keys = used ? g_memdup2(out, sizeof(*out) * used) : NULL;
    if (n)
        *n = used;
    return used > 0;
}
