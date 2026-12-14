/* Aster single-screen VMMDev client. Protocol: VirtualBox VMMDev.h,
 * VMMDevCoreTypes.h (interface 1.04). No guest binaries loaded from a CD.
 * We poll; never unmask a PCI IRQ in the legacy PS/2 path. */
#include "core.h"
static u16 port;
enum { MOUSE_GET = 1, MOUSE_SET = 2, POINTER_SHAPE = 3, GUEST = 50, HINT = 54, FEATURES = 56 };
enum { ABS_INPUT = 1, HOST_ABS = 2, INDEPENDENT_XY = 16 };
enum { DISPLAY_CHANGE = 4, SUPPORTS_GRAPHICS = 4 };
/* Physical, 4K-aligned kernel storage. Only synchronous calls use this slot. */
static u32 request[12] AL(4096);
int vbox_submit(void *p, unsigned bytes, unsigned function) {
    if (!port || bytes > PAGE || bytes < 24 || (phys(p) & 4095))
        return -ENODEV;
    volatile u32 *r = p;
    r[0] = bytes;
    r[1] = 0x10001;
    r[2] = function;
    r[3] = -1;
    r[4] = 0;
    r[5] = 1; /* kernel driver */
    barrier();
    outl(port, phys(p));
    barrier();
    return (int)r[3];
}
static int ask(unsigned kind, unsigned words, u32 first, u32 second, u32 ack) {
    request[6] = first;
    request[7] = second;
    request[8] = 0;
    request[9] = ack;
    request[10] = request[11] = 0;
    return vbox_submit(request, 24 + words * 4, kind);
}
void vbox_start(void) {
    u32 dev = pci_find(0x80ee, 0xcafe);
    if (!dev)
        return;
    u32 bar = pci_get(dev, 16);
    if (!(bar & 1) || bar > 65535 || !(bar & ~3u))
        return;
    pci_set(dev, 4, (pci_get(dev, 4) & 65535) | 5);
    port = bar & ~3u;
    if (ask(GUEST, 2, 0x10004, 0x100, 0)) { /* Other x86-64 */
        logk("[link] VMMDev handshake unavailable\n");
        port = 0;
        return;
    }
    bridge.flags |= LINK_HOST;
    /* Absolute coordinates don't imply a visible cursor. Aster draws its
     * arrow in the framebuffer in both modes; don't advertise a dependency
     * on a host cursor. 48 bytes, no shape, Visible=0 hides the host layer. */
    if (!ask(MOUSE_SET, 3, ABS_INPUT | INDEPENDENT_XY, 0, 0)) {
        bridge.flags |= LINK_MOUSE;
        if (ask(POINTER_SHAPE, 6, 0, 0, 0))
            logk("[link] host cursor hide unavailable; keeping guest arrow\n");
    }
    int graphics = !!(bridge.flags & LINK_MODE);
    if (!ask(FEATURES, 2, graphics ? SUPPORTS_GRAPHICS : 0, graphics ? 0 : SUPPORTS_GRAPHICS, 0) && graphics)
        bridge.flags |= LINK_FIT;
    logk("[link] VMMDev %x graphics=%u absolute=%u\n", port, !!(bridge.flags & LINK_FIT),
         !!(bridge.flags & LINK_MOUSE));
}
/* A separate timer is needed: absolute motion need not send a PS/2 byte.
 * On a button/wheel packet get the coordinates immediately, before delivery. */
int vbox_position(int *x, int *y, int force) {
    static u64 deadline;
    static int mode;
    u64 t = now();
    if (!force && t < deadline)
        return mode;
    deadline = t + 7 * MS;
    if (ask(MOUSE_GET, 3, 0, 0, 0) || !(request[6] & HOST_ABS)) {
        bridge.flags &= ~LINK_ABS;
        return mode = 0;
    }
    *x = (min(request[7], 65535u) * hw.width) >> 16;
    *y = (min(request[8], 65535u) * hw.height) >> 16;
    if (!mode)
        logk("[link] absolute pointer active\n");
    bridge.flags |= LINK_ABS;
    return mode = 1;
}
void vbox_sync(void) {
    static u64 next;
    if (!port)
        return;
    if ((bridge.flags & LINK_FIT) && now() >= next) {
        next = now() + 50 * MS;
        /* Ack retrieves the newest pending hint, or repeats the previous
         * one. Zero on an axis means leave that axis unchanged. */
        if (!ask(HINT, 5, 0, 0, DISPLAY_CHANGE) && !request[10] && (request[6] || request[7])) {
            unsigned x = request[6] ? request[6] : (bridge.hint_w ? bridge.hint_w : hw.width);
            unsigned y = request[7] ? request[7] : (bridge.hint_h ? bridge.hint_h : hw.height);
            if (x != bridge.hint_w || y != bridge.hint_h) {
                bridge.hint_w = x;
                bridge.hint_h = y;
                ++bridge.hint_serial;
                logk("[link] host hint %ux%u\n", x, y);
            }
        }
    }
    shared_tick();
}
