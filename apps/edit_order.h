#pragma once
#include <stdint.h>
/* Two distinct lifetimes, all on the GTK main thread. A slow page must not
 * own the keyboard until it answers. Conversely, an input timeout alone
 * never authorizes an export. Only the ordered response for a Copy/Cut may
 * do so, and only while its single-use ticket has not been revoked. This
 * layer stores no text, page pointer, or host handle. Times are monotonic us. */
typedef struct {
    uint32_t serial, input, offer;
    int64_t release_at, discard_at;
} EditOrder;
enum { EDIT_ORDINARY, EDIT_PASTE_IN, EDIT_COPY_OUT };
enum { EDIT_IGNORE, EDIT_DELIVER, EDIT_EXPIRED };
static inline uint32_t edit_issue(EditOrder *o, int mode, int64_t now) {
    if (!++o->serial)
        o->serial = 1;
    o->input = o->serial;
    o->offer = mode == EDIT_COPY_OUT ? o->serial : 0;
    o->release_at = now + (mode == EDIT_ORDINARY ? 1800000 : 6000000);
    o->discard_at = now + 90000000;
    return o->serial;
}
static inline int edit_response(EditOrder *o, uint32_t id, int64_t now) {
    if (id == o->input)
        o->input = 0;
    if (!id || id != o->offer)
        return EDIT_IGNORE;
    o->offer = 0;
    return now < o->discard_at ? EDIT_DELIVER : EDIT_EXPIRED;
}
static inline int edit_revoke(EditOrder *o) {
    int drop = o->offer != 0;
    o->offer = 0;
    return drop;
}
static inline int edit_release(EditOrder *o, int64_t now) {
    if (!o->input || now < o->release_at)
        return 0;
    o->input = 0;
    return 1;
}
