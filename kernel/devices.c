#include "core.h"
Info hw;
u32 pci_get(u32 b, int off) {
    outl(0xcf8, 0x80000000 | b | (off & 252));
    return inl(0xcfc);
}
void pci_set(u32 b, int off, u32 val) {
    outl(0xcf8, 0x80000000 | b | (off & 252));
    outl(0xcfc, val);
}
u32 pci_find(u16 v, u16 dev) {
    for (int i = 0; i < 2048; i++)
        if (pci_get(i << 8, 0) == (v | ((u32)dev << 16)))
            return i << 8;
    return 0;
}
static void enable(u32 b) {
    pci_set(b, 4, (pci_get(b, 4) & 65535) | 7);
}
/* Waits are bounded by the TSC clock, not by a fixed spin count. An
 * emulated or busy host can need far longer than a fixed number of port
 * reads to finish an ordinary request. A wait that gave up used to
 * disable bus-master DMA for the rest of the session, so the slower PIO
 * path then timed out too and a system read panicked into a dead halt.
 * Never re-enable interrupts here: a disk wait runs inside the single,
 * non-preemptible kernel and another task starting its own ATA command
 * would clobber the registers and the PRDT mid-transfer. */
#define ATA_WAIT (5 * NS) /* now() is in nanoseconds */
static int ata_spin(u64 deadline) {
    if (now() >= deadline)
        return 0;
    spin();
    return 1;
}
static int wait_ata(int ready) {
    u8 s = 0;
    u64 deadline = now() + ATA_WAIT;
    for (;;) {
        s = inb(0x1f7);
        if (!(s & 0x80)) {
            if (s & 0x21)
                return -EIO;
            if (!ready || (s & 8))
                return 0;
        }
        if (!ata_spin(deadline))
            return -ETIMEDOUT;
    }
}
static u16 bm;
static u32 prdt[2] AL(32);
static void ata_reset(void) {
    outb(0x3f6, 6);
    delay(10);
    outb(0x3f6, 2);
    delay(2000);
}
static void ide_cmd(u32 sector, u32 count) {
    outb(0x1f6, 0xe0 | (sector >> 24));
    inb(0x3f6);
    inb(0x3f6);
    inb(0x3f6);
    inb(0x3f6);
    outb(0x1f2, count);
    outb(0x1f3, sector);
    outb(0x1f4, sector >> 8);
    outb(0x1f5, sector >> 16);
}
static int dma_io(u32 sector, u32 count, u32 pa) {
    outb(bm, 8);
    outb(bm + 2, 6);
    prdt[0] = pa;
    prdt[1] = 0x80000000 | ((count * 512) & 65535);
    barrier();
    outl(bm + 4, phys(prdt));
    ide_cmd(sector, count);
    outb(0x1f7, 0xc8);
    outb(bm, 9);
    u8 st = 1;
    u64 deadline = now() + ATA_WAIT;
    for (;;) {
        st = inb(bm + 2);
        if ((st & 6) || !(st & 1))
            break;
        if (!ata_spin(deadline))
            break;
    }
    outb(bm, 8);
    outb(bm + 2, 6);
    if ((st & 1) && !(st & 6))
        return -ETIMEDOUT;
    if (wait_ata(0))
        return -EIO;
    barrier();
    return !(st & 3) ? 0 : -EIO;
}
static int pio_io(u32 sector, u32 count, void *data, int writing) {
    ide_cmd(sector, count);
    outb(0x1f7, writing ? 0x30 : 0x20);
    while (count--) {
        if (wait_ata(1))
            return -EIO;
        u32 words = 256;
        if (writing)
            asm volatile("rep outsw" : "+S"(data), "+c"(words) : "d"((u16)0x1f0) : "memory");
        else
            asm volatile("rep insw" : "+D"(data), "+c"(words) : "d"((u16)0x1f0) : "memory");
    }
    return wait_ata(0);
}
static void ide_init(void) {
    u32 dev = pci_find(0x8086, 0x7010);
    if (!dev)
        dev = pci_find(0x8086, 0x7111);
    if (dev) {
        enable(dev);
        bm = pci_get(dev, 32) & ~15u;
    }
    outb(0x3f6, 2);
    outb(0x1f6, 0xe0);
    delay(5);
    wait_ata(0);
    logk("IDE primary master %s %x\n", bm ? "bus master" : "PIO", bm);
}
int block_io(u32 sector, u32 count, void *data, int writing) {
    if (!count || count >= 256)
        return -EINVAL;
    u32 pa = phys(data);
    int dma = bm && !writing && count <= 128 && !(pa & 4095) && ((pa & 65535) + count * 512 <= 65536);
    for (int attempt = 0; attempt < 3; attempt++) {
        if (attempt)
            ata_reset();
        if (wait_ata(0))
            continue;
        if (dma) {
            int e = dma_io(sector, count, pa);
            if (!e)
                return 0;
            /* One slow or cancelled transfer is not a broken controller.
             * Reset the channel, complete this request in PIO, and keep
             * bus-master DMA available for the next one. */
            if (!attempt)
                logk("IDE DMA %s, retrying\n", e == -ETIMEDOUT ? "timeout" : "error");
            ata_reset();
            if (wait_ata(0))
                continue;
        }
        if (!pio_io(sector, count, data, writing))
            return 0;
    }
    return -EIO;
}
int flush_ide(void) {
    for (int attempt = 0; attempt < 2; attempt++) {
        if (attempt)
            ata_reset();
        if (wait_ata(0))
            continue;
        outb(0x1f7, 0xe7);
        if (!wait_ata(0))
            return 0;
    }
    return -EIO;
}
void disk_io(u32 sector, u32 count, void *data, int writing) {
    if (block_io(sector, count, data, writing) || (writing && flush_ide()))
        panic("system extent IO failed %u", sector);
}
static u32 *fb;
static int pitch;
/* For a sufficiently large, already linear VBoxVGA aperture only. Never
 * expose a physically padded line: VBox's screenshot API may consume a
 * tightly packed image even when its live view honours a different pitch. */
static u32 *pages;
static int page_y;
enum { PAGE_PIXELS = MODE_MAX_W * MODE_MAX_H };
/* One bounded scan-out cache, also used for restoring the software cursor.
 * It is never exposed as a writable map to an application. */
static u32 shadow[MODE_MAX_W * MODE_MAX_H] AL(4096);
static int force_frame;
static inline u32 *saved_line(int y) {
    return shadow + y * (pages ? MODE_MAX_W : hw.width);
}
HostLink bridge;
static u16 dispi(unsigned index) {
    outw(0x1ce, index);
    return inw(0x1cf);
}
static void set_dispi(unsigned index, unsigned val) {
    outw(0x1ce, index);
    outw(0x1cf, val);
}
static void identify_display(void) {
    /* Keep the firmware mode on any other card. Only accept an already live
     * linear DISPI framebuffer at the PCI aperture used by our VBE BIOS. */
    u32 dev = pci_find(0x80ee, 0xbeef);
    int step = !dev;
    if (step)
        dev = pci_find(0x1234, 0x1111);
    if (!dev || (pci_get(dev, 16) & ~15u) != phys(fb))
        return;
    u32 id = dispi(0), x = dispi(1), y = dispi(2), w = dispi(6), rows = dispi(7);
    logk("[scan] id=%x %ux%u stride=%u rows=%u\n", id, x, y, w, rows);
    if (!((id >= 0xb0c0 && id <= 0xb0c5) || (id >= 0xbe00 && id <= 0xbe03)) || x != (unsigned)hw.width ||
        y != (unsigned)hw.height || w != x || pitch != hw.width || rows < y || dispi(3) != 32 ||
        !(dispi(4) & 1))
        return;
    /* Conservative bound: do not assume 64 MiB just because our XML sets it. */
    bridge.video_bytes = min((u64)rows * w * 4, 0x100000000UL - phys(fb));
    /* Each half holds the maximum image. The upper page must begin on an
     * integral row of the NEXT mode; reserve one more line for rounding. */
    if (!step && bridge.video_bytes > (u64)(2 * PAGE_PIXELS + MODE_MAX_W) * 4 && !dispi(8) && !dispi(9)) {
        pages = fb;
        logk("[scan] VBoxVGA two packed pages, bytes=%u\n", (unsigned)bridge.video_bytes);
    }
    bridge.flags |= LINK_MODE | (step ? LINK_STEP8 : 0);
}
/* No DISPI reset, LFB clear, or width/virtual-width mismatch. VBoxVGA
 * sets virtual width to XRES itself. Always change pitch at offset zero
 * and grow height last so all intermediate spans fit in the aperture.
 * The IO writes are adjacent, not a promise of atomic host presentation. */
static int select_page(int w, int h, int y) {
    int current = dispi(2);
    if (current > h)
        set_dispi(2, h);
    if (!y)
        set_dispi(9, 0);
    set_dispi(1, w);
    if (y)
        set_dispi(9, y);
    if (current < h)
        set_dispi(2, h);
    return (dispi(4) & 1) && dispi(1) == w && dispi(2) == h && dispi(3) == 32 && dispi(6) == w &&
           dispi(7) >= y + h && !dispi(8) && dispi(9) == y;
}
static int program(int w, int h) {
    set_dispi(4, 0);
    set_dispi(1, w);
    set_dispi(2, h);
    set_dispi(3, 32);
    set_dispi(6, w);
    set_dispi(8, 0);
    set_dispi(9, 0);
    set_dispi(4, 0xc1); /* enable, linear, preserve visible pixels */
    return (dispi(4) & 1) && dispi(1) == w && dispi(2) == h && dispi(3) == 32 && dispi(6) == w &&
           dispi(7) >= h;
}

static const char *arrow[] = {
    "#",         "##",        "#.#",        "#..#",        "#...#",        "#....#",        "#.....#",
    "#......#",  "#.......#", "#........#", "#.........#", "#..........#", "#...........#", "#.......#####",
    "#....#..#", "#...##..#", "#..#  #..#", "#.#   #..#",  "##     #..#",  "#      #..#",   "        ##"};
static void pointer(int draw) {
    for (int y = hw.y; y < hw.height && y < hw.y + countof(arrow); y++) {
        const char *s = arrow[y - hw.y];
        for (int x = hw.x; x < hw.width && *s; x++, s++)
            if (*s != ' ')
                fb[y * pitch + x] = draw ? (*s == '#' ? 0xffffff : 0x101010) : saved_line(y)[x];
    }
}
static void video_init(void) {
    u8 *m = ptr(0x9000);
    pitch = *(u16 *)(m + 16) / 4;
    hw.width = *(u16 *)(m + 18);
    hw.height = *(u16 *)(m + 20);
    fb = ptr(*(u32 *)(m + 40));
    hw.x = hw.width / 2;
    hw.y = hw.height / 2;
    logk("VBE linear %dx%d XRGB stride=%d at %p\n", hw.width, hw.height, pitch, fb);
    if (hw.width > MODE_MAX_W || hw.height > MODE_MAX_H || hw.width < MODE_MIN_W || hw.height < MODE_MIN_H ||
        pitch < hw.width || pitch > 8192 || !phys(fb) ||
        phys(fb) + (u64)pitch * hw.height * 4 > 0x100000000UL)
        panic("invalid VBE mode");
    identify_display();
    for (int y = 0; y < hw.height; y++)
        for (int x = 0; x < hw.width; x++) {
            int u = x - hw.x, v = y - hw.y;
            int a = (u * u + v * v);
            u32 c = 0x0d1525 + 0x010101 * (10 * (hw.height - y) / hw.height);
            if ((a < 1225 && a > 676) && !(u > 0 && v > 0))
                c = 0x66eed5;
            if (a < 72)
                c = 0xffd091;
            fb[y * pitch + x] = saved_line(y)[x] = c;
        }
    pointer(1);
}
static void blit(u32 *s, int stride, int x, int y, int w, int h) {
    if (x < 0 || y < 0 || x >= hw.width || y >= hw.height || w < 1 || h < 1 || stride < w || stride > 8192)
        return;
    w = min(w, hw.width - x);
    h = min(h, hw.height - y);
    if (!USER_OK(s, ((h - 1) * stride + w) * 4))
        return;
    int fresh = force_frame;
    if (!x && !y && w == hw.width && h == hw.height)
        force_frame = 0;
    for (int j = 0; j < h; j++) {
        u32 *d = saved_line(y + j) + x;
        const u32 *b = s + j * stride;
        int l = 0, r = w;
        while (!fresh && l + 4 <= r && *(u64 *)(d + l) == *(u64 *)(b + l) &&
               *(u64 *)(d + l + 2) == *(u64 *)(b + l + 2))
            l += 4;
        while (!fresh && r - 2 >= l && *(u64 *)(d + r - 2) == *(u64 *)(b + r - 2))
            r -= 2;
        if (r <= l)
            continue;
        memcpy(d + l, b + l, (r - l) * 4);
        u32 *to = fb + (y + j) * pitch + x + l;
        d += l;
        u64 n = r - l;
        asm volatile("rep movsl" : "+D"(to), "+S"(d), "+c"(n)::"memory");
    }
    pointer(1);
}
static Event events[256];
static int er, ew, ext, wheel, mc;
static int pointer_gain = 100, rest_x, rest_y;
static u8 mp[4];
int has_event(void) {
    return er != ew;
}
static void queue(Event e) {
    e.ms = now() / MS;
    if (e.type == 1 && er != ew) {
        Event *last = events + ((ew + 255) & 255);
        if (last->type == 1 && !last->delta && e.buttons == last->buttons) {
            *last = e;
            return;
        }
    }
    events[ew] = e;
    ew = (ew + 1) & 255;
    if (er == ew)
        er = (er + 1) & 255;
    wake();
}
/* Keep the current front page intact. Prepare the next frame from the
 * cursor-free shadow, retaining old glyphs at their original scale. Only
 * newly exposed strips of the shadow can change before read-back succeeds.
 * During the short register sequence the low page can be addressed with
 * either width; pre-fill any extra tail without touching current pixels. */
static int change_page(int w, int h) {
    int offset = page_y ? 0 : (PAGE_PIXELS + w - 1) / w;
    if ((u64)(offset + h) * w * 4 >= bridge.video_bytes)
        return -EINVAL;
    u32 *next = pages + offset * w;
    int low_count = page_y ? w * h : hw.width * hw.height;
    int mid_count = min(h, hw.height) * (page_y ? hw.width : w);
    if (mid_count > low_count)
        memset(pages + low_count, 0x14, (mid_count - low_count) * 4);
    for (int y = 0; y < h; ++y) {
        int keep = y < hw.height ? min(w, hw.width) : 0;
        u32 *src = saved_line(y);
        if (w > keep)
            memset(src + keep, 0x14, (w - keep) * 4);
        memcpy(next + y * w, src, w * 4);
    }
    asm volatile("sfence" ::: "memory");
    if (!select_page(w, h, offset)) {
        int restored = select_page(hw.width, hw.height, page_y);
        logk("[scan] page rejected %dx%d restore=%d\n", w, h, restored);
        if (!restored)
            bridge.flags &= ~(LINK_MODE | LINK_FIT);
        force_frame = 1;
        return -EIO;
    }
    fb = next;
    page_y = offset;
    return 0;
}
/* Keep the last cursor-free frame visible through the first re-layout.
 * Do not stretch glyphs. Copy in the safe direction for overlapping strides;
 * a row scratch keeps near-equal sizes linear even on a software CPU. */
static void retain_view(int w, int h) {
    static u32 row[MODE_MAX_W] AL(64);
    int old = hw.width, rows = min(h, hw.height), keep = min(w, old);
    if (w != old) {
        if (w > old)
            memset(row + keep, 0x14, (w - keep) * 4);
        for (int j = 0; j < rows; j++) {
            int y = w > old ? rows - j - 1 : j;
            memcpy(row, shadow + old * y, keep * 4);
            memcpy(shadow + w * y, row, w * 4);
        }
    }
    if (h > rows)
        memset(shadow + w * rows, 0x14, w * (h - rows) * 4);
    memcpy(fb, shadow, w * h * 4);
}
static int resolution(u64 w, u64 h) {
    if (!(bridge.flags & LINK_MODE))
        return -ENODEV;
    if (w < MODE_MIN_W || h < MODE_MIN_H || w > MODE_MAX_W || h > MODE_MAX_H ||
        w * h * 4 > bridge.video_bytes || ((bridge.flags & LINK_STEP8) && w % 8))
        return -EINVAL;
    if (w == (u64)hw.width && h == (u64)hw.height)
        return 0;
    /* Do not split a gesture, or interpret queued clicks in a new coordinate space. */
    if (hw.buttons || has_event())
        return -EAGAIN;
    pointer(0);
    if (pages) {
        int status = change_page(w, h);
        if (status) {
            pointer(1);
            return status;
        }
    } else {
        /* A single linear page on the conservative path. */
        u64 old = (u64)hw.width * hw.height;
        if (w * h > old)
            memset(fb + old, 0x14, (w * h - old) * 4);
        if (!program(w, h)) {
            int restored = program(hw.width, hw.height);
            logk("[scan] rejected %ux%u restore=%d\n", (u32)w, (u32)h, restored);
            force_frame = 1;
            if (!restored)
                bridge.flags &= ~(LINK_MODE | LINK_FIT);
            else {
                retain_view(hw.width, hw.height);
                pointer(1);
            }
            return -EIO;
        }
        retain_view(w, h);
    }
    hw.x = hw.x * w / hw.width;
    hw.y = hw.y * h / hw.height;
    hw.width = w;
    pitch = w;
    hw.height = h;
    pointer(1);
    force_frame = 1; /* never compare against pixels from the old geometry */
    logk("[scan] applied %dx%d XRGB stride=%d offset_y=%d\n", hw.width, hw.height, pitch, page_y);
    return 0;
}
static void kcmd(u16 port, u8 v) {
    for (int i = 0; i < 10000 && (inb(0x64) & 2); i++)
        spin();
    outb(port, v);
}
static int kget(void) {
    u64 t = now() + MS * 15;
    while (!(inb(0x64) & 1)) {
        if (now() > t)
            return -1;
        spin();
    }
    return inb(0x60);
}
static int mouse(u8 v) {
    kcmd(0x64, 0xd4);
    kcmd(0x60, v);
    return kget();
}
static void input_init(void) {
    kcmd(0x64, 0xad);
    kcmd(0x64, 0xa7);
    while (inb(0x64) & 1)
        inb(0x60);
    kcmd(0x64, 0x60);
    kcmd(0x60, 0x44);
    kcmd(0x64, 0xae);
    kcmd(0x64, 0xa8);
    kcmd(0x60, 0xf4);
    kget();
    mouse(0xf6);
    mouse(0xf3);
    mouse(200);
    mouse(0xf3);
    mouse(100);
    mouse(0xf3);
    mouse(80);
    mouse(0xf2);
    wheel = kget() == 3;
    mouse(0xf4);
    logk("PS/2 keyboard + mouse (%d byte)\n", 3 + wheel);
}
/* VMMDev supplies position; the PS/2 device remains the ordered source
 * of button transitions and wheel ticks, also when integration is active. */
static int position(int force) {
    int x = hw.x, y = hw.y;
    int absolute = vbox_position(&x, &y, force);
    if (x != hw.x || y != hw.y) {
        pointer(0);
        hw.x = x;
        hw.y = y;
        rest_x = rest_y = 0;
        pointer(1);
        queue((Event){.type = 1, .x = x, .y = y, .buttons = hw.buttons});
    }
    return absolute;
}
static void input_tick(void) {
    if (bridge.flags & LINK_MOUSE)
        position(0);
    for (int i = 0; i < 128; i++) {
        int s = inb(0x64);
        if (!(s & 1))
            return;
        int ch = inb(0x60);
        if (!(s & 32)) {
            if (ch == 0xe0) {
                ext = 128;
                continue;
            }
            int k = (ch & 127) + ext;
            ext = 0;
            queue((Event){.type = 2, .code = k, .down = !(ch & 128)});
            continue;
        }
        if (!mc && !(ch & 8))
            continue;
        mp[mc++] = ch;
        if (mc < 3 + wheel)
            continue;
        mc = 0;
        int dx = mp[1] - ((mp[0] & 16) ? 256 : 0), dy = mp[2] - ((mp[0] & 32) ? 256 : 0);
        int scroll = wheel ? (int8_t)(mp[3] << 4) >> 4 : 0;
        if (!(bridge.flags & LINK_MOUSE) || !position(1)) {
            pointer(0);
            rest_x += dx * pointer_gain;
            rest_y += dy * pointer_gain;
            dx = rest_x / 100;
            dy = rest_y / 100;
            rest_x -= 100 * dx;
            rest_y -= 100 * dy;
            hw.x = max(0, min(hw.width - 1, hw.x + dx));
            hw.y = max(0, min(hw.height - 1, hw.y - dy));
            pointer(1);
        }
        int btn = mp[0] & 7;
        queue((Event){
            .type = btn == hw.buttons ? 1 : 3, .x = hw.x, .y = hw.y, .buttons = btn, .delta = scroll});
        hw.buttons = btn;
    }
}
/* Intel ICH AC'97: circular PCM-out descriptor chain, 16-bit stereo 48 kHz. */
static u16 mixer, bus;
static struct PACK {
    u32 addr, count;
} bdl[32] AL(128);
static int16_t samples[32][1024] AL(4096);
static int next, started, priming;
static u64 prime_until;
static unsigned launches;
static u64 pushed, nonzero;
static void sound_init(void) {
    u32 dev = pci_find(0x8086, 0x2415);
    hw.volume = 75;
    if (!dev) {
        logk("No AC97 controller\n");
        return;
    }
    enable(dev);
    mixer = pci_get(dev, 16) & ~3;
    bus = pci_get(dev, 20) & ~3;
    if (!bus || !mixer)
        return;
    outl(bus + 0x2c, 2);
    delay(5000);
    outw(mixer, 0);
    delay(1000);
    outw(mixer + 0x26, 0);
    outw(mixer + 2, 0);
    outw(mixer + 0x18, 0x0808);
    outw(mixer + 0x2a, 1);
    outw(mixer + 0x2c, 48000);
    outb(bus + 0x1b, 2);
    delay(200);
    for (int i = 0; i < 32; i++)
        bdl[i].addr = phys(samples[i]);
    outl(bus + 16, phys(bdl));
    hw.pcm = 1;
    logk("AC97 %x:%x 48000Hz stereo S16LE\n", mixer, bus);
}
/* A clocked producer submits the next buffer *at* its timestamp. Starting
 * a DMA ring with just the first half-buffer leaves no scheduling margin:
 * exhausting LVI halts the engine and the codec may insert silence. Publish
 * a short run of consecutive descriptors in one LVI write instead. This
 * works both at cold start and after an idle device reached the old LVI.
 * Never hold a short sound forever: the single-CPU device tick releases
 * the partial batch even if the producer sleeps or exits. */
static void launch_pcm(void) {
    barrier();
    outb(bus + 0x15, (next + 31) & 31);
    if (!started) {
        started = 1;
        outb(bus + 0x1b, 1);
    }
    launches++;
    priming = 0;
}
static int fill(void) {
    if (priming)
        return priming;
    if (!started)
        return 0;
    u16 sr = inw(bus + 0x16);
    if ((sr & 1) && (sr & 4))
        return 0;
    return (next - inb(bus + 0x14)) & 31;
}
static int audio(const int16_t *s, int bytes) {
    if (!hw.pcm)
        return -ENODEV;
    if (bytes < 0 || bytes % 4 || bytes > 1024 * 1024 || !USER_OK(s, bytes))
        return -EINVAL;
    int n = bytes / 2;
    while (n) {
        u64 deadline = now() + 200 * MS;
        while (fill() > 12) {
            if (now() > deadline)
                return -EIO;
            sleep_ns(2 * MS);
        }
        int k = min(n, 1024), i = next;
        for (int j = 0; j < k; j++) {
            int val = *s++ * hw.volume / 100;
            samples[i][j] = val;
            if (val)
                nonzero++;
        }
        bdl[i].count = k;
        int idle = !priming && !fill();
        next = (i + 1) & 31;
        if (idle || priming) {
            if (idle)
                prime_until = now() + 80 * MS;
            /* 8 * 512 stereo frames at most, below the normal ring limit. */
            if (++priming == 8)
                launch_pcm();
        } else {
            barrier();
            outb(bus + 0x15, i);
        }
        n -= k;
        pushed += k / 2;
        hw.played += k / 2;
        if (pushed % 96000 < (u64)k / 2 || pushed <= 512)
            logk("[AC97] frames=%lu nonzero=%lu civ=%d queued=%d starts=%d\n", pushed, nonzero,
                 inb(bus + 0x14), fill(), launches);
    }
    return bytes;
}
void devices_init(void) {
    video_init();
    ide_init();
    input_init();
    sound_init();
    vbox_start();
}
void dev_tick(void) {
    if (priming && now() >= prime_until)
        launch_pcm();
    input_tick();
    /* A host can request the text we already offered while pid 1 is
     * rendering, blocked on I/O or asleep. Don't make the host wait for
     * the next desktop AS_LINK. This is the same non-reentrant device
     * tick used for PS/2, on our single CPU. No new sharing permission. */
    if (bridge.flags & LINK_HOST)
        shared_tick();
}
i64 native(int op, u64 a, u64 b, u64 c, u64 d, u64 e, u64 f) {
    switch (op) {
        case AS_LINK:
            if (P->pid != 1)
                return -EPERM;
            if (b != sizeof bridge || !USER_OK(a, sizeof bridge))
                return -EINVAL;
            vbox_sync();
            memcpy((void *)a, &bridge, sizeof bridge);
            return 0;
        case AS_RESOLUTION: return P->pid == 1 ? resolution(a, b) : -EPERM;
        case AS_HOSTTEXT: return P->pid == 1 ? shared_text(a, b, c) : -EPERM;
        case AS_CLEAN_WEB: return P->pid == 1 ? clean_web(a, b) : -EPERM;
        case AS_DISKUSE: return diskuse(a, (Usage *)b);
        case AS_VOLUMES: return volumes((Volume *)a, b);
        case AS_POINTER:
            if (P->pid != 1 || a < 40 || a > 220)
                return -EINVAL;
            pointer_gain = a;
            return 0;
        case AS_INFO:
        case AS_QUERY: {
            _Static_assert(offsetof(Info, fs_alloc) == 72, "legacy Info size");
            size_t n = op == AS_QUERY ? sizeof hw : offsetof(Info, fs_alloc);
            if (op == AS_QUERY && (b < n || c != ASTER_INFO_VERSION))
                return -EINVAL;
            if (!USER_OK(a, n))
                return -EFAULT;
            volume_info();
            hw.ram_free = nfree / 256;
            hw.ram_total = ntotal / 256;
            hw.uptime = now() / MS;
            memcpy((void *)a, &hw, n);
            return 0;
        }
        case AS_PRESENT:
            if (P->pid != 1)
                return -EPERM;
            blit((void *)a, b, c, d, e, f);
            return 0;
        case AS_EVENT:
            if (P->pid != 1)
                return -EPERM;
            if (!USER_OK(a, sizeof(Event)))
                return -EFAULT;
            input_tick();
            if (!has_event())
                return 0;
            *(Event *)a = events[er];
            er = (er + 1) & 255;
            return 1;
        case AS_AUDIO: return audio((void *)a, b);
        case AS_VOLUME:
            if (P->pid != 1)
                return -EPERM;
            hw.volume = min(100UL, a);
            return hw.volume;
        case AS_POWER:
            if (P->pid != 1)
                return -EPERM;
            if (sync_docs() && !b)
                return -EIO;
            logk("[Aster] %s request, forced=%u, generation=%u\n", a == 1 ? "reset" : "S5", (u32)b,
                 hw.fs_generation);
            if (a == 1) {
                kcmd(0x64, 0xfe);
                return 0;
            }
            outw(0x604, 0x2000);
            outw(0x4004, 0x3400);
            outw(0xb004, 0x2000);
            return 0;
        case AS_TRACE: logk("[trace] %d %p %p %p\n", cur->tid, a, b, c); return 0;
    }
    return -ENOSYS;
}
