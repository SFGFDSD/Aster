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
static int wait_ata(int ready) {

    u8 s = 0;
    for (int i = 0; i < 2000000; i++) {
        s = inb(0x1f7);
        if (!(s & 0x80)) {
            if (s & 0x21)
                return -EIO;
            if (!ready || (s & 8))
                return 0;
        }
        spin();
    }
    return -ETIMEDOUT;
}
static u16 bm;
static u32 prdt[2] AL(32);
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
    if (wait_ata(0))
        return -EIO;
    outb(0x1f6, 0xe0 | (sector >> 24));
    inb(0x3f6);
    inb(0x3f6);
    inb(0x3f6);
    inb(0x3f6);
    if (dma) {
        outb(bm, 8);
        outb(bm + 2, 6);
        prdt[0] = pa;
        prdt[1] = 0x80000000 | ((count * 512) & 65535);
        barrier();
        outl(bm + 4, phys(prdt));
    }
    outb(0x1f2, count);
    outb(0x1f3, sector);
    outb(0x1f4, sector >> 8);
    outb(0x1f5, sector >> 16);
    if (dma) {
        outb(0x1f7, 0xc8);
        outb(bm, 9);
        u8 st = 1;
        for (int i = 0; i < 1000000; i++) {
            st = inb(bm + 2);
            if ((st & 6) || !(st & 1))
                break;
            spin();
        }
        outb(bm, 8);
        outb(bm + 2, 6);
        if (wait_ata(0))
            return -EIO;
        barrier();
        if (!(st & 3))
            return 0;
        bm = 0;
        logk("IDE fallback to PIO (%x)\n", st);
        return block_io(sector, count, data, 0);
    }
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
    if (wait_ata(0))
        return -EIO;
    return 0;
}
int flush_ide(void) {
    if (wait_ata(0))
        return -EIO;
    outb(0x1f7, 0xe7);
    return wait_ata(0);
}
void disk_io(u32 sector, u32 count, void *data, int writing) {
    if (block_io(sector, count, data, writing) || (writing && flush_ide()))
        panic("system extent IO failed %u", sector);
}
static u32 *fb;
static int pitch;
static u32 shadow[1280 * 800] AL(4096);
static const char *arrow[] = {
    "#",         "##",        "#.#",        "#..#",        "#...#",        "#....#",        "#.....#",
    "#......#",  "#.......#", "#........#", "#.........#", "#..........#", "#...........#", "#.......#####",
    "#....#..#", "#...##..#", "#..#  #..#", "#.#   #..#",  "##     #..#",  "#      #..#",   "        ##"};
static void pointer(int draw) {
    for (int y = hw.y; y < hw.height && y < hw.y + countof(arrow); y++) {
        const char *s = arrow[y - hw.y];
        for (int x = hw.x; x < hw.width && *s; x++, s++)
            if (*s != ' ')
                fb[y * pitch + x] = draw ? (*s == '#' ? 0xffffff : 0x16213a) : shadow[y * hw.width + x];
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
    if (hw.width > 1280 || hw.height > 800 || !hw.width)
        panic("invalid VBE mode");
    for (int y = 0; y < hw.height; y++)
        for (int x = 0; x < hw.width; x++) {
            int u = x - hw.x, v = y - hw.y;
            int a = (u * u + v * v);
            u32 c = 0x0d1525 + 0x010101 * (10 * (hw.height - y) / hw.height);
            if ((a < 1225 && a > 676) && !(u > 0 && v > 0))
                c = 0x66eed5;
            if (a < 72)
                c = 0xffd091;
            fb[y * pitch + x] = shadow[y * hw.width + x] = c;
        }
}
static void blit(u32 *s, int stride, int x, int y, int w, int h) {
    if (x < 0 || y < 0 || x >= hw.width || y >= hw.height || w < 1 || h < 1 || stride < w || stride > 8192)
        return;
    w = min(w, hw.width - x);
    h = min(h, hw.height - y);
    if (!USER_OK(s, ((h - 1) * stride + w) * 4))
        return;
    for (int j = 0; j < h; j++) {
        u32 *d = shadow + (y + j) * hw.width + x;
        const u32 *b = s + j * stride;
        int l = 0, r = w;
        while (l + 4 <= r && *(u64 *)(d + l) == *(u64 *)(b + l) && *(u64 *)(d + l + 2) == *(u64 *)(b + l + 2))
            l += 4;
        while (r - 2 >= l && *(u64 *)(d + r - 2) == *(u64 *)(b + r - 2))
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
static void input_tick(void) {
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
static int next, started;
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
static int fill(void) {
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
        barrier();
        outb(bus + 0x15, i);
        if (!started) {
            started = 1;
            outb(bus + 0x1b, 1);
        }
        next = (i + 1) & 31;
        n -= k;
        pushed += k / 2;
        hw.played += k / 2;
        if (pushed % 96000 < (u64)k / 2 || pushed <= 512)
            logk("[AC97] frames=%lu nonzero=%lu civ=%d queued=%d\n", pushed, nonzero, inb(bus + 0x14),
                 fill());
    }
    return bytes;
}
void devices_init(void) {
    video_init();
    ide_init();
    input_init();
    sound_init();
}
void dev_tick(void) {
    input_tick();
}
i64 native(int op, u64 a, u64 b, u64 c, u64 d, u64 e, u64 f) {
    switch (op) {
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
