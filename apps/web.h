#pragma once
#include "aster.h"
#define BOOK_N 192
#define HIST_N 150
#define RECENT_N 24
#define DOWNLOAD_N 18
#define SITE_MAX (256u * 1024u)
#define SCHEME "aster-page"
#define LOCAL SCHEME "://"
#define HTTP(x) (g_str_has_prefix(x, "https://") || g_str_has_prefix(x, "http://"))
#define PREFIX(x, p) (g_str_has_prefix(x, p) && ((x)[strlen(p)] == '/' || !(x)[strlen(p)]))
typedef struct {
    int kind, id;
    time_t stamp;
    uint64_t oid;
    char title[150], uri[2050], folder[80];
} Record;
typedef struct {
    Editor address, query;
    int panel, page, item, find, first, selected, count, order[MAXTABS], history, last;
    WebKitWebContext *ctx;
    char link[4096];
} Chrome;
typedef struct {
    int state, percent;
    WebKitDownload *job;
    WebKitWebContext *origin; /* weak: never prolong a private/app session for a retry */
    const char *reason;
    char name[201], tmp[512], path[512], uri[2050];
    guint64 total, got;
    uint64_t oid;
} Download;
extern Tab tabs[MAXTABS], board;
extern Chrome chrome[NWINDOW];
extern Record books[BOOK_N], past[HIST_N], recent[RECENT_N], session[MAXTABS];
extern int nbooks, npast, nrecent, nsession, npins;
extern Record pins[MAXTABS], links[4];
void toggle_pin(Tab *);
extern Download downloads[DOWNLOAD_N];
static inline int app_of(Tab *t) {
    return t && inner(t->owner) ? windows[t->owner].app : -1;
}
static inline int visible(Tab *t) {
    return t && inner(t->owner) && t == view_for(t->owner) && windows[t->owner].visible;
}
void remember(Tab *t, int closed);
void library_load(void);
void library_act(int id, int a, int k);
int library_save(int session);
void project_choice(int);
void web_go(Tab *t, const char *s);
void web_select(int id, int ix);
int new_tab(int id, const char *s);
void delete_tab(int ix);
int browser_window(int priv, const char *s);
void web_forward_key(int id, guint, int, int);
void web_video(Tab *);
void web_zoom(Tab *, int change);
void web_composite(Tab *);
void downloads_attach(WebKitWebContext *);

void web_tab_release(Tab *);
int valid_url(const char *s, int local);
int same_origin(const char *, const char *);
WebKitWebContext *site_context(int k);
void site_data(Tab *t, int load);
void site_tick(Tab *t);
void site_uri(int k, char *path);
int fix_record(Record *r);
int book_index(const char *uri);
void new_site_window(int i);
void file_request(int id, int op);
void upload_result(const char **);
void web_abort_upload(void);
void grant_popup(int);
int popup_policy(Tab *);
int popup_consume(Tab *);
int ordinary_visit(const char *uri);
int limited(const char *uri);
int site_audio(const char *uri);
const char *rule_at(int i);
int set_rule(const char *origin, int access_rule, int value);
int popup_exception(Tab *);
void popup_apply(void);
void last_session(int);
void library_visit(void);
void favicon_offer(int k, const char *uri);
void favicon_changed(int k, const Site *old, int confirm);
void favicon_visit(Tab *);
void favicon_load(int);

#define PROFILE DOCS AS_PROFILE
WebKitWebContext *profile_open(void);
WebKitWebsiteDataManager *profile_manager(void);
int profile_ready(void);
void profile_watch(void);
const char *profile_failure(void);
int profile_repair(char *msg, size_t n);

void watch_menu(WebKitUserContentManager *);
const char *origin_of(const char *, char [512]);
void addon_boot(void);
void addon_sync(Tab *, const char *, int);
void addon_menu(Tab *);
void addon_choose(Tab *, int);
void addon_release(Tab *);
void addon_close(int);

int profile_bytes(void *, int, const void *, int, const void *);
