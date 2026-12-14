/* Host-only failure injection, not a transport test. Include the real desktop
 * code with in-memory I/O. No VM, display, host clipboard or personal files. */
#include "../apps/aster.h"
#include <assert.h>
#include <stdarg.h>
#include <zlib.h>
#ifdef NDEBUG
#error Assertions required
#endif

Info hw;
Win windows[NWINDOW];
int dirty;
static HostLink wire_state;
static int starts, stops, refuse, full, writes, available, pos;
static unsigned char record[sizeof(Config) + 4];
static long service(long id, ...) {
    va_list a;
    va_start(a, id);
    long rc = 0;
    if (id == AS_LINK)
        *va_arg(a, HostLink *) = wire_state;
    else if (id == AS_HOSTTEXT) {
        assert(wire_state.flags & LINK_HOST);
        int command = va_arg(a, int);
        assert(command == TEXT_BEGIN || command == TEXT_END);
        if (command == TEXT_END) {
            ++stops;
            wire_state.text_state = TEXT_OFF;
        } else {
            ++starts;
            if (refuse)
                rc = -1;
            else
                wire_state.text_state = TEXT_OPENING;
        }
    } else
        assert(id == SYS_sync || id == AS_VOLUME || id == AS_POINTER);
    va_end(a);
    return rc;
}
static ssize_t input_bytes(void *p, size_t n) {
    if (pos == sizeof record)
        return 0;
    assert(n == sizeof record && pos == 0);
    memcpy(p, record, n);
    return pos = n;
}
static ssize_t output_bytes(const void *p, size_t n) {
    if (full) {
        errno = ENOSPC;
        return -1;
    }
    assert(n == sizeof record);
    ++writes;
    memcpy(record, p, n);
    return n;
}
int front(void) { return -1; }
int valid_url(const char *s, int n) { return 0; }
void toast(const char *s) { assert(s && *s); }
char *paste_text(void) { abort(); }
#define syscall service
#define mkdir(...) 0
#define open(path, flags, ...) ((flags) == O_RDONLY ? (available ? 3 : -1) : 4)
#define read(fd, p, n) input_bytes(p, n)
#define write(fd, p, n) output_bytes(p, n)
#define close(fd) ((void)0)
#define fsync(fd) 0
#define unlink(path) 0
#define access(...) (-1)
#define rename(...) 0
#define fopen(...) ((FILE *)NULL)
#define gtk_clipboard_clear(...) abort()
#define gtk_clipboard_set_text(...) abort()
#include "../apps/preferences.c"
#include "../apps/integration.c"

static void boot(int version, int value, int corrupt, int health, int host) {
    Config c = defaults;
    c.version = version;
    c.share_text = value;
    c.light = 1;
    memcpy(record, &c, sizeof c);
    uint32_t crc = crc32(0, record, sizeof c) ^ corrupt;
    memcpy(record + sizeof c, &crc, 4);
    first_poll = 1;
    starts = stops = writes = pos = full = refuse = 0;
    host_info = (HostLink){0};
    wire_state = (HostLink){.flags = host ? LINK_HOST : 0};
    hw.fs_health = health;
    available = version != 0;
    init_settings();
    for (int i = 0; i < 12; ++i)
        host_poll();
    assert(!writes && cfg.version == 906 && !text_choice_pending());
}
int main(void) {
    boot(0, 0, 0, 0, 1);
    assert(!cfg.share_text && !starts);
    boot(905, 1, 0, 0, 1);
    assert(cfg.light && !cfg.share_text && !starts);
    boot(906, 1, 1, 0, 1);
    assert(!cfg.light && !cfg.share_text && !starts);
    boot(906, 2, 0, 0, 1);
    assert(cfg.light && !cfg.share_text && !starts);
    boot(906, 1, 0, 1, 1);
    assert(cfg.share_text && !starts);
    boot(906, 1, 0, 0, 0);
    assert(cfg.share_text && !starts);
    host_action(S_HOSTTEXT, 0);
    assert(!cfg.share_text && writes == 1 && !stops);
    boot(906, 1, 0, 0, 1);
    assert(cfg.share_text && starts == 1);
    wire_state.text_state = TEXT_ERROR;
    wire_state.text_error++;
    for (int i = 0; i < 20; ++i)
        host_poll();
    assert(cfg.share_text && starts == 1 && !writes);
    host_action(S_HOSTTEXT, 1);
    assert(starts == 2 && !writes);
    full = 1;
    host_action(S_HOSTTEXT, 0);
    assert(stops == 1 && !cfg.share_text && !writes && text_choice_pending() && !settings_published());
    full = 0;
    save_settings();
    assert(writes == 1 && !text_choice_pending() && settings_published());
    full = 1;
    host_action(S_HOSTTEXT, 0);
    assert(!cfg.share_text && starts == 2 && settings_published());
    full = 0;
    refuse = 1;
    host_action(S_HOSTTEXT, 0);
    for (int i = 0; i < 20; ++i)
        host_poll();
    assert(cfg.share_text && writes == 2 && starts == 3 && host_info.text_state == TEXT_OFF);
    refuse = 0;
    host_action(S_HOSTTEXT, 1);
    wire_state.text_state = TEXT_READY;
    host_poll();
    assert(starts == 4 && writes == 2 && host_info.text_state == TEXT_READY);
    hw.fs_health = 2;
    host_poll();
    assert(stops == 2 && host_info.text_state == TEXT_OFF);
    puts("PASS defaults, legacy, CRC, strict opt-in, read-only, no host, failure, save and explicit retry");
}
