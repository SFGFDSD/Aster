#pragma once
#define _GNU_SOURCE
#include <webkit2/webkit2.h>
#include <gtk/gtk.h>
#include <cairo.h>
#include <pango/pangocairo.h>
#include <gdk/gdkkeysyms.h>
#include <sys/syscall.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <dirent.h>
#include <errno.h>
#include <stdint.h>
#include <unistd.h>
#include <time.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../api.h"
#define SHELL_FONT "MiSans, DejaVu Sans, WenQuanYi Zen Hei"
#define DOCS "/home/aster/Documents"
#define MEDIA "/system/media"
#define START "file:///system/start.html"
#define FILM "file:///system/media.html"
#define BOARD_URI "file:///system/board.html"
#define BILI "https://www.bilibili.com/zh-Hans/video/BV1xx411c79H/"
#define BILITOP "https://www.bilibili.com/"
#define HOME_DIR DOCS
#define DESKTOP DOCS "/Desktop"
#define CFG DOCS "/.aster"
#define BIN DOCS "/Trash"
#define DL DOCS "/Downloads"
#define INBOX DOCS "/Inbox"
#define OUTBOX DOCS "/Outbox"
#define APPDIR DOCS "/Applications"
#define SINGLE 8
#define MANAGED 16
#define APP_POPUP 32
#define MAXTABS 14
#define APPCAP 24
#define NWINDOW 20
#define DESK NWINDOW
#define BAR 54
#define CAPTION 42
#define NAV 88
#define COUNT(a) ((int)(sizeof(a) / sizeof((a)[0])))
#define STR(a, s) g_strlcpy(a, (s), sizeof(a))
#define FMT(a, ...) snprintf(a, sizeof(a), __VA_ARGS__)
#define EQ(a, b) (!strcmp((a), (b)))
#define WHITE 0xffffff
#define INK theme.ink
#define DIM theme.dim
#define LINE theme.line
#define SOFT theme.soft
#define BG theme.base
#define PANEL theme.panel
#define ACCENT theme.accent
#define CONTRAST theme.on
#define TINT theme.tint
#define DANGER theme.danger
#define ROUND cfg.round
#define RIGHT_RAIL (cfg.rail == 6 || cfg.rail == 7)
#define SIDE_RAIL (cfg.rail == 2 || cfg.rail == 5 || RIGHT_RAIL)
#define RAIL_WIDTH (cfg.rail == 2 || cfg.rail == 6 ? 64 : SIDE_RAIL ? CLAMP(MW() - 670, 96, 176) : 0)
#define HOME_X (SIDE_RAIL && !RIGHT_RAIL ? RAIL_WIDTH : 0)
#define HOME_Y (cfg.rail == 0 ? 36 : cfg.rail == 3 ? BAR : 0)
#define AVH (MH() - HOME_Y - (SIDE_RAIL || cfg.rail == 3 ? 0 : cfg.rail == 1 ? BAR : 74))
#define AVW (MW() - RAIL_WIDTH)
#define CLIP(X, Y, W, H)                                                                                     \
    do {                                                                                                     \
        cairo_save(cr);                                                                                      \
        cairo_rectangle(cr, X, Y, W, H);                                                                     \
        cairo_clip(cr);                                                                                      \
    } while (0)
#define ENDCLIP cairo_restore(cr)
enum {
    WEB,
    FILES,
    NOTES,
    PHOTO,
    STATUS,
    BOARD,
    MOVIE,
    BTV,
    EXIT,
    TEXT,
    STAR,
    WORLD,
    TRASH,
    ZIP,
    DESKICON,
    AUDIO,
    APPICON,
    HELPICON,
    ICON_N
};
typedef struct {
    int x, y, w, h;
} Box;
typedef struct {
    int x, y, w, h, visible, full;
    Box saved;
    int live, kind, app, selected, private, shown, dock;
    char title[256];
} Win;
typedef struct {
    char value[65536];
    /* UTF-8 byte positions like Pango. Either end may come first. */
    int cursor, anchor, offset;
} Editor;
static inline int edit_selected(const Editor *e) {
    return e->cursor != e->anchor;
}
static inline int sel_start(const Editor *e) {
    return MIN(e->cursor, e->anchor);
}
static inline int sel_end(const Editor *e) {
    return MAX(e->cursor, e->anchor);
}
typedef struct {
    unsigned ink, dim, line, soft, base, panel, accent, on, tint, danger;
} Theme;
typedef struct {
    int version, light, accent, round, wall, top, military, dbl, volume, show_ext, hidden, thumb, view, grid,
        snap, peek, speed, scroll, invert, share_text, days, search, restore, zoom, scale, compact, fit,
        engine, history, density, bar, block, download, hide[3], cw[4], co[4], sort, reverse, quick, recent,
        openhtml, clock, reduce, sticky;
    int look, pack, rail, launcher, opacity, tight, labels, fixedwall, note_all;
    int fixedpack;
    char custom[512], home[512];
} Config;
_Static_assert(sizeof(Config) == 1272 && offsetof(Config, share_text) == 76, "0.12.0 fresh profile");
typedef struct {
    int enabled, id, place, glyph;
    Box saved;
    uint64_t object;
    char name[100], uri[2050], root[482];
    uint64_t parent;
} Site;
typedef struct {
    GtkWidget *window;
    WebKitWebView *view;
    cairo_surface_t *frame, *badge;
    uint64_t activated, badge_ticket;
    Box damage, update;
    int w, h, ready, loading, invalid, painted, back, forward, progress, error, native_video;
    gint64 last_paint;
    char title[640], uri[4096], failure[512];
    int owner, pinned, quiet, secure, seq, priv, home;
    char start[4096], root[512], mount[96];
    uint64_t nextdata;
    unsigned state_crc;
    int busy, seeded, wantsave, nav, started;
    uint64_t deadline, entry_id, folder_id, grant;
    int single, has_document, posted, mouse;
    int allow_once, payload_claimed;
    int web_scale;
    double user_zoom;
    WebKitUserStyleSheet *video_sheet, *reading_sheet, *hiding_sheet;
    char *style_origin;
    WebKitUserScript *restore_script, *reading_script;
    int content_mode, identity;
} Tab;
typedef struct {
    Box b;
    int id, a, k;
    Editor *editor;
    int origin, size;
} Region;
typedef struct {
    int id, action, k, n, cur;
    char title[112], note[300], field[3][132], ok[56];
    Editor inputs[3];
} Dialog;
extern Dialog dlg;
extern Config cfg;
extern Site sites[APPCAP];
extern Theme theme;
extern char *names[], *wallnames[], *wallfiles[];
extern Win windows[NWINDOW];
extern int order[NWINDOW], dirty, page_dirty, menu, focus, mx, my, buttons, fullpage, ctrl, shift, alt, caps,
    diagnostics, layer, ax, ay, dragging;
extern Region down;
extern Info hw;
extern Editor *editing;
extern cairo_t *cr;
extern cairo_surface_t *wallpaper;
extern GdkModifierType modifiers;
extern guint last_time;
extern struct tm date;
static inline int hit(int x, int y, int w, int h) {
    return mx >= x && my >= y && mx < x + w && my < y + h;
}
static inline int inside(int x, int y, int a, int b, int w, int h) {
    return x >= a && x < a + w && y >= b && y < b + h;
}
/* Window coordinates are logical; the video mode and AS_PRESENT stay native. */
/* Suspend enlargement on a small host window, without losing the saved choice. */
static inline int density(void) {
    return hw.width >= 1100 && hw.height >= 770 ? cfg.density : 0;
}
static inline int MW(void) {
    return hw.width * 10 / (10 + density());
}
static inline int MH(void) {
    return hw.height * 10 / (10 + density());
}
static inline const char *base(const char *s) {
    const char *b = strrchr(s, '/');
    return b ? b + 1 : s;
}
static inline int inner(int id) {
    return id >= 0 && id < NWINDOW;
}
static inline int kind(int id) {
    return inner(id) ? windows[id].kind : -1;
}
static inline int webwin(int id) {
    return kind(id) == WEB || kind(id) == BOARD;
}
static inline int browser(int id) {
    return kind(id) == WEB && windows[id].app < 0;
}
static inline int filewin(int id) {
    return id == DESK || kind(id) == FILES;
}
static inline int top(int id) {
    return fullpage == id ? 0 : browser(id) ? NAV + cfg.bar * 29 : CAPTION;
}
static inline Box wb(int id) {
    Win *w = windows + id;
    return fullpage == id ? (Box){0, 0, MW(), MH()}
                          : (Box){w->x + 1, w->y + top(id), w->w - 2, w->h - top(id) - 1};
}
/* The browser paints DEVICE pixels like the Pango labels. Keep a stable
 * backing size when the window is dragged across fractional positions. */
static inline Box web_pixels(Box b) {
    if (density()) {
        double sx = (double)hw.width / MW(), sy = (double)hw.height / MH();
        b.w = (int)lround(b.w * sx);
        b.h = (int)lround(b.h * sy);
        b.x = MIN((int)lround(b.x * sx), hw.width - b.w);
        b.y = MIN((int)lround(b.y * sy), hw.height - b.h);
    }
    return b;
}
static inline uint64_t stamp(void) {
    return g_get_monotonic_time() / 1000;
}
/* Non-overlapping command ranges, shared by menus, pointer and keyboard. */
enum {
    NONE,
    RAISE,
    MOVE,
    RESIZE,
    MINI,
    MAXI,
    CLOSE,
    STARTER,
    LAUNCH,
    TASK,
    CALENDAR,
    POWER,
    POWERNOW,
    COMMIT_POWER,
    HELP,
    DESKSHOW,
    TEXT_CMD,
    FAST,
    EDIT_DLG,
    OK,
    CANCEL,
    QUICK,
    ABOUT,
    SITE_RUN,
    SITE_EDIT,
    SITE_DEL,
    SITE_OK,
    SITE_REMOVE,
    SITE_PIN,
    SITE_HIDE,
    SITE_GLYPH,
    SITE_RELINK,
    SITE_COPY,
    SITE_UPDATE,
    SITE_UPDATE_OK,
    SITE_SWITCH,
    DESKGRID,
    SEARCH,
    TASK_PAGE,
    SHELF_PAGE,
    SHCMD,
    SITE_FORCE,
    SWITCHER,
    RETURNTO,
    F0 = 100,
    F_BG,
    F_ITEM,
    F_HDR,
    F_SEP,
    F_SCROLL,
    F_VSCROLL,
    F_VIEW,
    F_POS,
    F_GO,
    F_PATH,
    F_SEARCH,
    F_NEW,
    F_NEWDIR,
    F_TXT,
    F_DIR,
    F_RENAME,
    F_CHANGED,
    F_OPEN,
    F_EDIT,
    F_COPY,
    F_CUT,
    F_PASTE,
    F_DELETE,
    F_DESTROY,
    F_SELECT,
    F_REFRESH,
    F_PROP,
    F_ZIP,
    F_UNZIP,
    F_FAV,
    F_RESTORE,
    F_EXPORT,
    F_EXT,
    F_HIDE,
    F_GLOBAL,
    F_FOLDER,
    F_LINK,
    F_WALL,
    F_BACK,
    F_UP,
    F_SHOW,
    F_OPENWITH,
    F_DROP,
    F_EMPTY,
    F_PURGE,
    F_CONFIRM,
    F_PICK,
    F_BINARY,
    F_PIN,
    F_DEFLINK,
    F_FIND,
    F_EXPAND,
    F_DEFAULT,
    F_SAVEAS,
    F_SITE,
    F_MORE,
    N0 = 170,
    N_BODY,
    N_NAME,
    N_SAVE,
    N_AS,
    N_NEW,
    N_REOPEN,
    N_CONFIRM,
    N_UNDO,
    N_REDO,
    N_ZOOM,
    N_FIND,
    N_REPLACE,
    N_CANCEL,
    N_PHOTO,
    N_ALT,
    N_DRAFT,
    N_ALL,
    N_WALL,
    N_ABANDON,
    S0 = 200,
    S_PAGE,
    S_TOGGLE,
    S_THEME,
    S_COLOR,
    S_WALL,
    S_ROUND,
    S_VOLUME,
    S_SPEED,
    S_STEP,
    S_VIEW,
    S_RESET,
    S_RESETOK,
    S_TIDY,
    S_SITE,
    S_CLEAN,
    S_HIDE,
    S_PICK,
    S_CHANGE,
    S_HOME,
    S_SEARCH,
    S_CAL,
    S_CHOOSE,
    S_GOBACK,
    S_ENGINE,
    S_FONTS,
    S_DEFAULT,
    S_APP,
    S_DELAPP,
    S_CHECK,
    S_DENSITY,
    S_GROUP,
    S_GROUP_OK,
    S_VOLUMEINFO,
    S_BIN,
    S_PERM,
    S_PERM_DEL,
    S_PERM_OK,
    S_SNAP,
    S_SNAP_OK,
    S_DENY_POPUP,
    S_FOLLOW,
    S_RESOLUTION,
    S_HOSTTEXT,
    S_VAULT,
    S_VAULT_OK,
    S_LOOK,
    S_LOOK_OK,
    S_DBL,
    S_ADDON,
    S_UA_OK,
    S_ADDON_RESET,
    S_ADDON_FORGET,
    S_ADDON_REMOVE,
    W0 = 300,
    W_PAGE,
    W_TAB,
    W_NEW,
    W_X,
    W_ADDRESS,
    W_HOME,
    W_FWD,
    W_BACK,
    W_LOAD,
    W_MENU,
    W_STAR,
    W_PANEL,
    W_ENTRY,
    W_ADD,
    W_APPLY,
    W_DEL,
    W_DODEL,
    W_LINK,
    W_ACTION,
    W_ZOOM,
    W_PIN,
    W_MUTE,
    W_RESTORE,
    W_FIND,
    W_NEXT,
    W_PREV,
    W_OPEN,
    W_FOLDER,
    W_MORE,
    W_SEARCH,
    W_CLEAR,
    W_CLEAROK,
    W_DOWNLOAD,
    W_IMPORT,
    W_EXPORT,
    W_DOWNLOADDIR,
    W_FINISH,
    W_MVIDEO,
    W_SETFOLDER,
    W_RELOAD,
    W_SEC,
    W_BACKAPP,
    W_LIBRARY,
    W_SELECTED,
    W_CANCEL,
    W_APP,
    W_OLD,
    W_SAVED,
    W_SEARCHBOX,
    W_POP,
    W_SWITCH,
    W_ORDER,
    W_SESS,
    W_NEWWIN,
    W_PRIVATE,
    W_RETRY,
    W_CLEARDATA,
    W_APPDATA,
    W_FULLSCREEN,
    W_PANEDIT,
    W_CLIP,
    W_CLOSEP,
    W_ABOUT,
    W_PICK,
    W_TOG,
    W_REORDER,
    W_ADDRESSCOPY,
    W_BOOKOPEN,
    W_APPMENU,
    W_WEBCTL,
    W_COPYURL,
    W_DLFOLD,
    W_HISTORY,
    W_PINICON,
    W_NEWLINK,
    W_RESET,
    W_MANAGE,
    W_LOCAL,
    W_ONLY,
    W_CUSTOM,
    W_CUSTOMOK,
    W_STARTCFG,
    W_UNPIN,
    W_EDIT,
    W_ADDON
};
void color(unsigned, double);
void path(int x, int y, int w, int h, double radius);
void rect(int x, int y, int w, int h, double r, unsigned c, double opacity);
void window_shadow(int x, int y, int w, int h, int r, int opacity);
void border(int x, int y, int w, int h, double r, unsigned c, double opacity);
void dot(double x, double y, double r, unsigned c, double a);
void ring(double, double, double, double, unsigned, double);
void line(double, double, double, double, double, unsigned, double);
void label(const char *, int x, int y, int width, int sz, int bold, unsigned c, int align);
int measure(const char *, int, int);
void facet(int x, int y, int n);
void logo(int x, int y, int size, unsigned c);
/* Extended glyph codes are for drawing only, never persisted as Site.glyph. */
#define SITE_ART(k) (ICON_N + (k))
void favicon_draw(int k, int x, int y, int size, int chooser);
void icon(int id, int x, int y, int size);
void glyph(int id, int x, int y, unsigned c);
void btn(const char *s, int x, int y, int w, int h, int primary);
void picture(cairo_surface_t *s, int x, int y, int w, int h, double opacity);
void toast(const char *);
void show(int);
void close_win(int);
void max_win(int);
void fullscreen(int);
int front(void);
void launch(int);
int newwin(int kind, int app);
void active_win(int);
void copy_text(const char *);
char *paste_text(void);
void edit_set(Editor *, const char *, int);
void edit_move(Editor *, int pos, int extend);
void edit_all(Editor *);
void edit_hit(Editor *, int a, int k, Box, int origin, int size);
int edit_point(Region, int x);
int edit_index(PangoLayout *, int x, int y);
void edit_show(PangoLayout *, Editor *, int x, int y);
int edit_key(Editor *, guint, int, int);
void edit_draw(Editor *, int, int, int, int);
void edit_field(Editor *, int, int, int, int, int, int, const char *);
void pick_editor(Editor *);
void add_hit(int a, int k, int x, int y, int w, int h);
void button(int a, int k, const char *, int, int, int, int, int);
void tool(int a, int k, int icon, int x, int y, int side, int on);
void popup(int id, int width);
void entry(int a, int k, const char *);
void separator(void);
void ask(int id, int a, int k, const char *, const char *, const char *);
void askfield(const char *, const char *);
void act(int id, int a, int k);
void dismiss(void);
void fmt_size(char *, size_t, uint64_t);
void display_stamp(char *dst, int size, time_t stamp);
void display_clock(char *dst, int size);
void update_theme(void);
void set_scale(void);
void update_wall(void);
int store(const char *, const void *, size_t);
int commit(void);
int read_checked(const char *, void *, size_t);
int save_checked(const char *, const void *, size_t);
int load_blob(const char *, void *, size_t);
void init_settings(void);
void save_settings(void);
int settings_published(void);
void save_text_choice(int);
int text_choice_pending(void);
void settings_mouse(int a, int k);
void settings_key(guint sym);
void paint_settings(Win *);
void settings(int page);
int settings_realtime(void);
void paint_calendar(int, int);
void paint_quick(int, int);
int display_start(int, int);
void display_resize(int, int);
extern HostLink host_info;
void host_page(int, int, int);
void host_action(int, int);
void host_poll(void);
void host_disconnect(void);
void host_resize(void);
int desktop_mode(int, int);
void desktop_cancel_mode(void);
void host_copy_text(const char *);
void host_web_copy(Tab *t);
void host_web_reply(WebKitWebView *view);
guint aster_symbol(int, int, int);
guint aster_keycode(int);
const char *launcher_search(void);
int portable_component(const char *);
void files_init(void);
void files_refresh(void);
void files_open(const char *, int);
void files_new(int);
void files_close(int);
void paint_files(int);
void files_pointer(int, int, int, int);
void files_act(int, int, int);
void files_key(int, guint);
void clear_grid(void);
void job_paint(void);
void files_tick(void);
enum { PICK_ONE = 2, PICK_MANY = 6 };
int files_choose(int);
int files_cancel_selection(int);
void files_drop_request(void);
void web_file_batch(const char **);
const char *request_origin(void);
int upload_path(const char *);
int public_upload(void);
int files_jobs(void);
void file_rbutton(int, int, int);
void open_path(const char *, int);
void file_info(const char *);
void file_dirty(const char *);
int destination_dialog(int, int, int);
void find_id(uint64_t, char *, int);
void note_open(const char *);
int note_save(void);
int note_close(void);
int note_pending(void);
void paint_notes(Win *);
void paint_photo(Win *);
void note_act(int, int);
void note_key(guint);
void note_pointer(int extend, int context);
int note_readonly(void);
void note_tick(void);
void photo_open(const char *);
cairo_surface_t *load_image(const char *, int);
void zip_skipped(int);
void zip_start(const char *, GPtrArray *, int);
int zip_busy(void);
void zip_cancel(void);
void zip_tick(void);
void status_job(const char *, int, int);
void job_ui(void);
int web_present(Tab *, int, int);
Tab *view_for(int);
void web_tick(void);
void web_composite(Tab *);
void web_size(int);
void web_focus(int);
int web_input_wait(void);
void web_input_fence(Tab *, guint command);
void web_input_interrupt(void);
int web_prefer_reply(void);
void web_cancel_context(void);
void position_popup(int, int);
int web_overlay(int);
int downloads_busy(void);
void save_site_windows(void);
void site_dialog(int, int);
int site_extra(void);
void site_copied(int);
int project_folder(const char *);
int local_html(const char *);
void web_show(int);
void web_close(int);
void web_open(const char *, int);
void web_local(const char *, int);
void paint_web(int);
void web_act(int, int, int);
void web_key(int, guint, int, int);
void web_mouse(int, Event *);
void web_context(int, int, int);
void web_scroll(int, int);
void web_boot(void);
void addon_theme(void);
void addon_home(void);
int addon_reset(void);
void addon_act(int, int);
void addon_paint(int, int, int, int);
void popup_settings(int action, int key);
void popup_apply(void);
int valid_url(const char *, int);
void web_install(const char *, const char *);
void web_file_result(const char *);
int web_save(void);
void site_action(int, int);
void site_load(void);
void site_save(void);
void site_size(int, char *, size_t);
void site_preview(int, int, int);
void site_purge(int, int, int);
int site_cleaning(int);
void app_popup(int, int);
int web_app_running(int);
void run_site(int);
int site_shutdown(int);
int site_defer(int);
void site_discard(int);
void site_barrier(void);
int site_count(void);
#define ARG(n) dlg.inputs[n].value

int profile_power(int mode);
void tab_badge(Tab *, int, int, unsigned);

void vault_open(Tab *t);
void vault_paint(int x, int y, int w, int h);
void vault_act(int a, int k);
void vault_tick(void);
void vault_key(guint);
void settings_wheel(int n);
void dialog_note(const char *s, int x, int y, int lines);
int vault_pending(void);
int popup_index(const char *uri);
const char *popup_list(int i);
int popup_mode(const char *uri);
void popup_for_site(const char *uri, int mode, Tab *t);

void type_layout(PangoLayout *p);
void ink_origin(double, double);
void ink_show(PangoLayout *p);
void edit_segment(Editor *);
void note_double(void);
int art_icon(int pack, int id, int x, int y, int size);
void art_metrics(int elapsed);
void style_presented(void);
void look_abort(void);
void look_picture(const char *path);

void look_saved_config(Config *out);
void look_paint(int, int, int, int);
void look_act(int, int);
void look_restore(void);
void look_ink(int);
const char *rail_name(int);
const char *shelf_name(void);
int look_dirty(void);
void look_key(guint);

void paint_rail(int hoverpeek);
void task_scroll(int n);
void paint_shelf(int x, int y, Editor *filter);
void shelf_scroll(int n);
void shelf_first(void);
void shelf_key(guint sym, Editor *filter);
