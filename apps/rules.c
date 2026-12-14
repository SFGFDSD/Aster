#include "web.h"
/* Exact origin choices of the ordinary browser. No regular expression,
 * host-only fallback, copied path, private session or installed-app rule.
 * A privacy gate acts on future NAVIGATIONS. It is not an HTTP filter. */
typedef struct {
    char origin[384];
    int audio, restricted;
} Choice;
static Choice rules[32];
static int loaded, broken;
#define RULEFILE CFG "/OriginRules"
static void read_rules(void) {
    if (loaded)
        return;
    loaded = 1;
    if (access(RULEFILE, F_OK)) {
        if (errno != ENOENT)
            broken = 1;
        return;
    }
    if (!read_checked(RULEFILE, rules, sizeof rules))
        broken = 1;
    for (int i = 0; i < COUNT(rules) && !broken; i++) {
        const Choice *r = &rules[i];
        if (!*r->origin)
            continue;
        if (!memchr(r->origin, 0, sizeof r->origin) || !valid_url(r->origin, 0) || r->audio > 1 ||
            r->audio < -1 || (unsigned)r->restricted > 1) {
            broken = 1;
            break;
        }
        for (int k = 0; k < i; k++)
            if (same_origin(r->origin, rules[k].origin))
                broken = 1;
    }
    if (broken)
        memset(rules, 0, sizeof rules);
}
static int find_rule(const char *uri) {
    read_rules();
    for (int i = 0; i < COUNT(rules); i++)
        if (*rules[i].origin && same_origin(uri, rules[i].origin))
            return i;
    return -1;
}
const char *rule_at(int i) {
    read_rules();
    return (unsigned)i < COUNT(rules) ? rules[i].origin : NULL;
}
int site_audio(const char *uri) {
    int i = find_rule(uri);
    return broken ? -1 : i >= 0 ? rules[i].audio : 0;
}
int limited(const char *uri) {
    int i = find_rule(uri);
    return broken ? 2 : i >= 0 ? rules[i].restricted : 0;
}
int ordinary_visit(const char *uri) {
    if (!uri || !HTTP(uri))
        return 1;
    int gate = limited(uri);
    if (!gate)
        return 1;
    toast(gate == 2 ? "访问规则校验失败 · 请先备份或用隐私窗口"
                    : "此来源限隐私窗口访问 · 可在设置的“网站资料”中撤销");
    return 0;
}
int set_rule(const char *origin, int access_rule, int value) {
    int i = find_rule(origin);
    if (broken || !valid_url(origin, 0) || strlen(origin) >= sizeof rules[0].origin ||
        value < (!access_rule ? -1 : 0) || value > 1)
        return 0;
    if (i < 0) {
        if (!value)
            return 1;
        for (i = 0; i < COUNT(rules) && *rules[i].origin; i++)
            ;
        if (i == COUNT(rules))
            return 0;
    }
    Choice old = rules[i], *r = &rules[i];
    STR(r->origin, origin);
    if (access_rule)
        r->restricted = value;
    else
        r->audio = value;
    if (!r->restricted && !r->audio)
        memset(r, 0, sizeof *r);
    if (!save_checked(RULEFILE, rules, sizeof rules)) {
        rules[i] = old;
        return 0;
    }
    if (diagnostics)
        fprintf(stderr, "[rules] audio=%d private-only=%d\n", r->audio, r->restricted);
    dirty = 1;
    return 1;
}
