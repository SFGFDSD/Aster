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
#define DOCS "/home/aster/Documents"
#define MEDIA "/system/media"
#define START "file:///system/start.html"
#define FILM "file:///system/media.html"
#define BOARD_URI "file:///system/board.html"
#define BILI "https://www.bilibili.com/zh-Hans/video/BV1xx411c79H/"
#define BILITOP "https://www.bilibili.com/"
#define MAXTABS 4
#define NAV 84
#define BAR 34
#define INK 0x20253e
#define DIM 0x747b91
#define LINE 0xe4e6f0
#define ACCENT 0x6058dc
#define WHITE 0xffffff
#define SOFT 0xf1f2f9
#define COUNT(a) (int)(sizeof(a) / sizeof((a)[0]))
#define STR(a, s) g_strlcpy((a), (s) ? (s) : "", sizeof(a))
enum {
    WEB,
    FILES,
    NOTES,
    PHOTO,
    STATUS,
    BOARD,
    NWINDOW,
    MOVIE = 6,
    BTV = 7,
    EXIT = 8,
    TEXT = 9,
    STAR = 10,
    WORLD = 11
};
typedef struct {
    int x, y, w, h;
} Box;
typedef struct {
    int x, y, w, h;
    int visible, full;
    Box saved;
} Win;
typedef struct {
    char value[32768];
    int cursor, select, offset;
} Editor;
typedef struct {
    GtkWidget *window;
    WebKitWebView *view;
    cairo_surface_t *frame;
    Box damage, update;
    int w, h, ready, loading, invalid, painted, back, forward, progress, error, native_video;
    gint64 last_paint;
    char title[640], uri[4096], failure[512];
} Tab;
extern Tab tabs[MAXTABS], board;
extern int tabno, tabcount, diagnostics;
#define tab (&tabs[tabno])
extern Win windows[NWINDOW];
extern int order[NWINDOW], dirty, page_dirty, menu, mode, focus, mx, my, buttons, fullpage;
extern char *names[];
extern Info hw;
extern Editor address;
extern cairo_t *cr;
extern cairo_surface_t *wallpaper;
extern GdkModifierType modifiers;
extern guint last_time;
static inline int hit(int x, int y, int w, int h) {
    return mx >= x && my >= y && mx < x + w && my < y + h;
}
static inline int inside(int x, int y, int a, int b, int w, int h) {
    return x >= a && x < a + w && y >= b && y < b + h;
}
static inline int MW(void) {
    return hw.width;
}
static inline int MH(void) {
    return hw.height;
}
static inline int fw(void) {
    return fullpage ? MW() : windows[WEB].w - 2;
}
static inline int fh(void) {
    return fullpage ? MH() : windows[WEB].h - NAV - 1;
}
static inline int fx(void) {
    return fullpage ? 0 : windows[WEB].x + 1;
}
static inline int fy(void) {
    return fullpage ? 0 : windows[WEB].y + NAV;
}
void color(unsigned, double);
void path(int x, int y, int w, int h, double radius);
void rect(int x, int y, int w, int h, double r, unsigned c, double opacity);
void border(int x, int y, int w, int h, double r, unsigned c, double opacity);
void dot(double x, double y, double r, unsigned c, double a);
void ring(double, double, double, double, unsigned, double);
void line(double, double, double, double, double, unsigned, double);
void label(const char *, int x, int y, int width, int sz, int bold, unsigned c, int align);
int measure(const char *, int, int);
void logo(int x, int y, int size, unsigned c);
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
void edit_set(Editor *, const char *, int);
int edit_key(Editor *, guint, int, int);
void edit_draw(Editor *, int, int, int, int);
void paint_web(Win *);
void paint_board(Win *);
void board_mouse(int, int, Event *);
void board_start(void);
int store(const char *, const void *, size_t);
void web_mouse(int, int, Event *);
int display_start(int, int);
int web_present(Tab *, int, int);
void web_key(guint, int, int);
guint aster_symbol(int, int, int);
guint aster_keycode(int);
void web_init(void);
void web_tick(void);
void web_size(void);
void web_go(const char *);
void web_open(const char *, int);
void web_close(int);
void web_select(int);
void web_shortcut(int);
void web_refresh(void);
void web_popup(void);
int web_menu_click(void);
void paint_files(Win *);
void paint_notes(Win *);
void paint_photo(Win *);
void paint_status(Win *);
void app_mouse(int, int, int, Event *);
void app_key(int, guint, int);
void files_refresh(void);
void note_open(const char *);
int note_save(void);
void launch(int);
