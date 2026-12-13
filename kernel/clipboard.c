/* Aster's opt-in text channel. No generic host call, address, page number,
 * filename or service name crosses the syscall boundary. Wire descriptions:
 * VMMDev{,CoreTypes}.h and HostServices/VBoxClipboardSvc.h. VirtualBox still
 * enforces the sharing direction. Only the Unicode format is negotiated.
 * All HGCM work is asynchronous: even a hung service must not stall input.
 */
#include "core.h"

enum { CONNECT = 60, DISCONNECT, CALL64 = 63 };
enum { WAIT_MSG = 1, OFFER, FETCH, SUPPLY };
enum { QUIT = 1, WANT_DATA, FORMATS };
enum { INTEGER = 1, PAGE_LIST = 10, UNICODE = 1, TO_HOST = 1, FROM_HOST = 2 };
typedef struct {
    u32 type, value, offset, reserved;
} Parameter;
typedef struct {
    u32 header[6];
    volatile u32 flags;
    int result;
    union {
        struct {
            u32 where;
            char service[128];
            u32 assigned;
        } open;
        struct {
            u32 id, fn, count;
            Parameter params[3];
        } call;
    };
    /* Pad up to natural alignment, after either header. */
    u32 direction;
    u16 first, pages;
    u64 physical[HOST_TEXT_BYTES / PAGE];
} HgPacket;
_Static_assert(offsetof(HgPacket, call.params) == 44 && sizeof(Parameter) == 16, "HGCM64 wire layout");
_Static_assert(offsetof(HgPacket, open.assigned) == 164 && offsetof(HgPacket, physical) == 176, "HGCM pages");
/* Never recycle an outstanding descriptor, including during disconnect.
 * The only pages ever described are these two permanently owned bounce areas. */
static HgPacket action AL(4096), watch AL(4096), close_request AL(4096);
static u16 wire[HOST_TEXT_BYTES / 2] AL(4096), reply[HOST_TEXT_BYTES / 2] AL(4096);
static u16 latest[HOST_TEXT_BYTES / 2], inbox[HOST_TEXT_BYTES / 2];
static unsigned client, sending, received, copy_serial, read_serial;
static int enabled, watching, busy, closing, announce, published;
static u64 stalled;
static void submit(HgPacket *p, unsigned size, unsigned kind) {
    int rc = vbox_submit(p, size, kind);
    if (rc < 0) {
        p->result = rc;
        p->flags = 1;
    }
}
static int finished(HgPacket *p) {
    if (!(p->flags & 1))
        return 0;
    barrier();
    return 1;
}
static void call(HgPacket *p, unsigned fn, unsigned n, unsigned format, unsigned bytes) {
    memset(p, 0, sizeof *p);
    p->call.id = client;
    p->call.fn = fn;
    p->call.count = n;
    unsigned size = 44 + sizeof(Parameter) * n;
    for (unsigned i = 0; i < n; i++)
        p->call.params[i].type = INTEGER;
    p->call.params[0].value = format;
    if (bytes) {
        p->call.params[1] = (Parameter){PAGE_LIST, bytes, offsetof(HgPacket, direction), 0};
        p->direction = fn == FETCH ? FROM_HOST : TO_HOST;
        p->pages = UP(bytes) / PAGE;
        u64 base = fn == FETCH ? phys(wire) : phys(reply);
        for (unsigned k = 0; k < p->pages; k++)
            p->physical[k] = base + k * PAGE;
        size = offsetof(HgPacket, physical) + 8 * p->pages;
    }
    submit(p, size, CALL64);
}
static int clean_text(const u16 *p, unsigned bytes) {
    if (bytes < 4 || bytes > HOST_TEXT_BYTES || (bytes & 1) || p[bytes / 2 - 1])
        return 0;
    for (unsigned i = 0; i + 1 < bytes / 2; i++) {
        unsigned v = p[i];
        if (!v || (v >= 0xdc00 && v < 0xe000))
            return 0;
        if (v >= 0xd800 && v < 0xdc00 && (p[++i] & 0xfc00) != 0xdc00)
            return 0;
    }
    return 1;
}
static void stop(int error) {
    enabled = announce = published = 0;
    sending = received = 0;
    memset(latest, 0, sizeof latest);
    memset(inbox, 0, sizeof inbox);
    bridge.text_state = error ? TEXT_ERROR : TEXT_OFF;
    if (error)
        ++bridge.text_error;
}
/* Only retire mirrored host text. The desktop keeps any newer local copy. */
static void invalidate_import(void) {
    if (received)
        memset(inbox, 0, received);
    received = 0;
    ++bridge.text_clear;
}
static void completed(void) {
    int rc = action.result;
    if (busy == CONNECT) {
        if (rc < 0 || !action.open.assigned) {
            if (enabled)
                stop(1);
        } else {
            client = action.open.assigned;
            if (enabled)
                bridge.text_state = TEXT_READY;
        }
        logk("[text] connect status=%d\n", rc);
    } else if (enabled && rc < 0) {
        /* e.g. wrong direction set in Devices. The guest's local copy survives. */
        ++bridge.text_error;
        if (busy == OFFER)
            published = 0;
        if (busy == FETCH && copy_serial == read_serial)
            invalidate_import();
        logk("[text] operation=%d refused status=%d\n", busy, rc);
    } else if (enabled && busy == FETCH && copy_serial == read_serial) {
        unsigned n = action.call.params[2].value;
        if (clean_text(wire, n)) {
            memcpy(inbox, wire, n);
            received = n;
            ++bridge.text_in;
        } else {
            invalidate_import();
            ++bridge.text_error;
        }
    } else if (busy == OFFER && enabled)
        published = 1;
    else if (busy == SUPPLY && enabled)
        ++bridge.text_out;
    if (busy == FETCH)
        memset(wire, 0, sizeof wire);
    if (busy == SUPPLY)
        memset(reply, 0, sizeof reply);
    busy = 0;
}
static void message(void) {
    unsigned op = watch.call.params[0].value, mask = watch.call.params[1].value;
    watching = 0;
    if (watch.result < 0 || op == QUIT) {
        stop(1);
        return;
    }
    if (op == FORMATS) {
        /* An unannounced newer local gesture wins a simultaneous change. */
        if (!announce) {
            published = 0;
            if (mask & UNICODE) {
                read_serial = copy_serial;
                busy = FETCH;
                call(&action, FETCH, 3, UNICODE, sizeof wire);
            } else
                invalidate_import();
        }
    } else if (op == WANT_DATA && (mask & UNICODE) && published && sending) {
        memcpy(reply, latest, sending);
        busy = SUPPLY;
        call(&action, SUPPLY, 2, UNICODE, sending);
    }
}
void shared_tick(void) {
    if (!enabled && !client && !busy && !watching && !closing)
        return;
    if (busy && finished(&action))
        completed();
    if (enabled && busy && now() >= stalled)
        stop(1);
    if (!enabled) {
        if (client && !closing) {
            closing = 1;
            memset(&close_request, 0, sizeof close_request);
            close_request.call.id = client;
            submit(&close_request, 36, DISCONNECT);
        }
        if (closing && finished(&close_request)) {
            client = 0;
            closing = 0;
        }
        if (watching && finished(&watch))
            watching = 0;
        return;
    }
    if (busy || !client)
        return;
    if (watching && finished(&watch))
        message();
    if (!enabled)
        return;
    if (!watching) {
        watching = 1;
        call(&watch, WAIT_MSG, 2, 0, 0);
    }
    if (!busy && announce) {
        announce = 0;
        busy = OFFER;
        call(&action, OFFER, 1, UNICODE, 0);
    }
    if (busy)
        stalled = now() + 10 * NS;
}
i64 shared_text(u64 command, u64 data, u64 bytes) {
    if (!(bridge.flags & LINK_HOST))
        return -ENODEV;
    if (command == TEXT_END) {
        stop(0);
        shared_tick();
        return 0;
    }
    if (command == TEXT_BEGIN) {
        if (enabled || client || closing || busy || watching)
            return -EBUSY;
        memset(&action, 0, sizeof action);
        action.open.where = 2; /* existing host service only */
        cpy(action.open.service, "VBoxSharedClipboard", sizeof action.open.service);
        bridge.text_state = TEXT_OPENING;
        busy = CONNECT;
        enabled = 1;
        stalled = now() + 10 * NS;
        submit(&action, 168, CONNECT);
        return 0;
    }
    if (!enabled || bridge.text_state != TEXT_READY)
        return -ENOTCONN;
    if (bytes > HOST_TEXT_BYTES || !USER_OK(data, bytes))
        return -EINVAL;
    if (command == TEXT_TAKE) {
        unsigned n = received;
        if (n > bytes)
            return -EMSGSIZE;
        if (n) {
            memcpy((void *)data, inbox, n);
            memset(inbox, 0, n);
            received = 0;
        }
        return n;
    }
    if (command == TEXT_SEND && clean_text((const u16 *)data, bytes)) {
        memcpy(latest, (void *)data, bytes);
        sending = bytes;
        ++copy_serial;
        if (received) {
            memset(inbox, 0, received);
            received = 0;
        }
        announce = 1;
        shared_tick();
        return 0;
    }
    return -EINVAL;
}
