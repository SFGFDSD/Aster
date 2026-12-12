#include "core.h"
void *memset(void *d, int v, size_t n) {
    void *r = d;
    size_t q = n / 8;
    n &= 7;
    asm volatile("rep stosq" : "+D"(d), "+c"(q) : "a"((u8)v * 0x0101010101010101UL) : "memory");
    asm volatile("rep stosb" : "+D"(d), "+c"(n) : "a"((u8)v) : "memory");
    return r;
}
void *memcpy(void *d, const void *s, size_t n) {
    void *r = d;
    size_t q = n / 8;
    n &= 7;
    asm volatile("rep movsq" : "+D"(d), "+S"(s), "+c"(q)::"memory");
    asm volatile("rep movsb" : "+D"(d), "+S"(s), "+c"(n)::"memory");
    return r;
}
void *memmove(void *d, const void *s, size_t n) {
    if (d <= s || d >= s + n)
        return memcpy(d, s, n);
    u8 *a = d;
    const u8 *b = s;
    while (n)
        n--, a[n] = b[n];
    return d;
}
int memcmp(const void *a, const void *b, size_t n) {
    const u8 *x = a, *y = b;
    while (n--) {
        int c = *x++ - *y++;
        if (c)
            return c;
    }
    return 0;
}
void *memchr(const void *a, int v, size_t n) {
    const u8 *p = a;
    while (n--)
        if (*p++ == (u8)v)
            return (void *)p - 1;
    return NULL;
}
size_t strlen(const char *s) {
    const char *a = s;
    while (*a)
        a++;
    return a - s;
}
size_t strnlen(const char *s, size_t n) {
    size_t i = 0;
    while (i < n && s[i])
        i++;
    return i;
}
char *strchr(const char *s, int c) {
    do {
        if (*s == (char)c)
            return (char *)s;
    } while (*s++);
    return NULL;
}
char *strrchr(const char *s, int c) {
    const char *z = NULL;
    do {
        if (*s == (char)c)
            z = s;
    } while (*s++);
    return (char *)z;
}
int strcmp(const char *a, const char *b) {
    while (*a && *a == *b)
        a++, b++;
    return (u8)*a - (u8)*b;
}
int strncmp(const char *a, const char *b, size_t n) {
    while (n && *a && *a == *b)
        a++, b++, n--;
    return n ? (u8)*a - (u8)*b : 0;
}
int equ(const char *a, const char *b) {
    return !strcmp(a, b);
}
int prefix(const char *s, const char *p) {
    return !strncmp(s, p, strlen(p));
}
int number(const char *s) {
    int x = 0;
    while (*s >= '0' && *s <= '9')
        x = x * 10 + *s++ - '0';
    return x;
}
char *cpy(char *d, const char *s, size_t n) {
    if (!n)
        return d;
    size_t k = strnlen(s, n - 1);
    memmove(d, s, k);
    d[k] = 0;
    return d;
}
/* COM1 is optional, including on user-created VMs without a UART. */
void putsn(const char *s, size_t n) {
    static int absent;
    if (absent)
        return;
    while (n--) {
        int budget = 200000;
        u8 status;
        while (!((status = inb(0x3fd)) & 32)) {
            if (!--budget) {
                absent = 1;
                return;
            }
            spin();
        }
        if (status == 0xff) {
            absent = 1;
            return;
        }
        outb(0x3f8, *s++);
    }
}
static int format(char *b, int n, const char *fmt, va_list ap) {
    int k = 0;
#define EMIT(c)                                                                                              \
    do {                                                                                                     \
        if (k < n - 1)                                                                                       \
            b[k++] = (c);                                                                                    \
        else                                                                                                 \
            goto end;                                                                                        \
    } while (0)
    for (; *fmt; fmt++) {
        if (*fmt != '%') {
            EMIT(*fmt);
            continue;
        }
        fmt++;
        int pad = 0;
        while (*fmt >= '0' && *fmt <= '9')
            pad = pad * 10 + *fmt++ - '0';
        int l = 0;
        while (*fmt == 'l' || *fmt == 'z')
            fmt++, l = 1;
        if (*fmt == 's') {
            const char *s = va_arg(ap, const char *);
            if (!s)
                s = "(nil)";
            while (*s) {
                EMIT(*s);
                s++;
            }
            continue;
        }
        if (*fmt == 'c') {
            EMIT(va_arg(ap, int));
            continue;
        }
        if (*fmt == '%') {
            EMIT('%');
            continue;
        }
        int base = *fmt == 'p' || *fmt == 'x' ? 16 : 10;
        u64 x = (l || *fmt == 'p') ? va_arg(ap, u64) : va_arg(ap, unsigned);
        if (*fmt == 'd') {
            i64 y = l ? (i64)x : (int)x;
            if (y < 0) {
                EMIT('-');
                x = -(u64)y;
            }
        }
        char buf[32];
        int e = 0;
        do {
            buf[e++] = "0123456789abcdef"[x % base];
            x /= base;
        } while (x);
        while (e < pad && e < 32)
            buf[e++] = '0';
        while (e) {
            e--;
            EMIT(buf[e]);
        }
    }
end:
    if (n)
        b[k] = 0;
    return k;
#undef EMIT
}
int text(char *b, int n, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int k = format(b, n, fmt, ap);
    va_end(ap);
    return k;
}
void logk(const char *f, ...) {
    char buf[1024];
    va_list ap;
    va_start(ap, f);
    int k = format(buf, sizeof buf, f, ap);
    va_end(ap);
    putsn(buf, k);
}
void panic(const char *f, ...) {
    char buf[1024];
    va_list ap;
    va_start(ap, f);
    int k = format(buf, sizeof buf, f, ap);
    va_end(ap);
    logk("\n!! ASTER ");
    putsn(buf, k);
    logk("\n");
    for (;;)
        asm volatile("cli; hlt");
}
static u64 origin, mhz;
u64 wall;
static int rtc(int index) {
    outb(0x70, index);
    return inb(0x71);
}
static int rtcdata(int index, int binary) {
    int a = rtc(index);
    return binary ? a : ((a >> 4) * 10 + (a & 15));
}
static u64 date(void) {
    while (rtc(10) & 128)
        spin();
    int bin = rtc(11) & 4;
    int y = rtcdata(9, bin) + 2000, m = rtcdata(8, bin), d = rtcdata(7, bin), h = rtcdata(4, bin),
        a = rtcdata(2, bin), s = rtcdata(0, bin);
    if (m < 1 || m > 12 || d < 1)
        return EPOCH;
    int days = (y - 1970) * 365 + (y - 1969) / 4 + d - 1;
    int md[] = {0, 31, 28 + !(y % 4), 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    for (int i = 1; i < m; i++)
        days += md[i];
    logk("RTC %d-%02d-%02d %02d:%02d:%02d UTC\n", y, m, d, h, a, s);
    return (u64)days * 86400 + h * 3600 + a * 60 + s;
}
static void time_init(void) {
    outb(0x61, inb(0x61) & ~3);
    outb(0x43, 0xb0);
    outb(0x42, 23864 & 255);
    outb(0x42, 23864 >> 8);
    u64 a = tsc();
    outb(0x61, (inb(0x61) & ~2) | 1);
    while (!(inb(0x61) & 32))
        spin();
    origin = tsc();
    mhz = (origin - a + 10000) / 20000;
    if (!mhz)
        mhz = 1000;
    wall = date() * NS;
    outb(0x43, 0x36);
    outb(0x40, 2386 & 255);
    outb(0x40, 2386 >> 8);
}
u64 now(void) {
    u64 x = tsc() - origin;
    return (x / mhz) * 1000 + (x % mhz) * 1000 / mhz;
}
u64 clk(int id) {
    return now() + ((id == 0 || id == 5 || id == 8 || id == 11) ? wall : 0);
}
void delay(unsigned us) {
    u64 until = tsc() + mhz * us;
    while (tsc() < until)
        spin();
}
u64 tsread(const struct timespec *t) {
    return !t || t->tv_sec > 4500000000L ? MAXTIME : t->tv_sec < 0 ? 0 : (u64)t->tv_sec * NS + t->tv_nsec;
}
void tswrite(struct timespec *t, u64 ns) {
    if (t)
        t->tv_sec = ns / NS, t->tv_nsec = ns % NS;
}
/* A ChaCha20 generator seeded from the virtual hardware RNG when available. */
static u32 key[16] = {0x61707865, 0x3320646e, 0x79622d32, 0x6b206574};
static u32 rbuf[16];
static int rn, hw_rng;
static inline u32 rol(u32 n, int k) {
    return (n << k) | (n >> (32 - k));
}
#define Q(a, b, c, d)                                                                                        \
    do {                                                                                                     \
        x[a] += x[b];                                                                                        \
        x[d] = rol(x[d] ^ x[a], 16);                                                                         \
        x[c] += x[d];                                                                                        \
        x[b] = rol(x[b] ^ x[c], 12);                                                                         \
        x[a] += x[b];                                                                                        \
        x[d] = rol(x[d] ^ x[a], 8);                                                                          \
        x[c] += x[d];                                                                                        \
        x[b] = rol(x[b] ^ x[c], 7);                                                                          \
    } while (0)
void seed(u64 a) {
    for (int i = 4; i < 16; i++) {
        u32 v = 0;
        if (hw_rng)
            for (int j = 0; j < 10; j++) {
                u8 ok;
                asm volatile("rdrand %0; setc %1" : "=r"(v), "=qm"(ok));
                if (ok)
                    break;
            }
        a ^= tsc();
        a ^= a << 13;
        a ^= a >> 7;
        a ^= a << 17;
        key[i] ^= a ^ v;
    }
    rn = 0;
}
u32 random32(void) {
    if (!rn) {
        u32 *x = rbuf;
        memcpy(x, key, 64);
        for (int j = 0; j < 10; j++) {
            Q(0, 4, 8, 12);
            Q(1, 5, 9, 13);
            Q(2, 6, 10, 14);
            Q(3, 7, 11, 15);
            Q(0, 5, 10, 15);
            Q(1, 6, 11, 12);
            Q(2, 7, 8, 13);
            Q(3, 4, 9, 14);
        }
        for (int i = 0; i < 16; i++)
            x[i] += key[i];
        if (!++key[12])
            key[13]++;
        rn = 16;
    }
    return rbuf[--rn];
}
#undef Q
static u64 gdt[7] = {0, 0x00af9a000000ffff, 0x00cf92000000ffff, 0x00cff2000000ffff, 0x00affa000000ffff};
struct PACK {
    u32 res;
    u64 rsp[3], res2, ist[7], res3;
    u16 res4, iomap;
} tss;
static struct PACK {
    u16 lo, cs;
    u8 ist, attr;
    u16 mid;
    u32 hi, z;
} idt[256];
static u8 emergency[32768] AL(16);
void kstack(u64 sp) {
    top = sp;
    tss.rsp[0] = sp;
}
static void cpu_init(void) {
    u64 p = (u64)&tss;
    tss.iomap = 104;
    tss.ist[0] = (u64)emergency + sizeof emergency;
    gdt[5] = 103 | ((p & 0xffffff) << 16) | (0x89UL << 40) | ((p & 0xff000000) << 32);
    gdt[6] = p >> 32;
    struct PACK {
        u16 lim;
        u64 base;
    } gd = {sizeof gdt - 1, (u64)gdt}, id = {sizeof idt - 1, (u64)idt};
    gdt_set(&gd);
    for (int i = 0; i < 48; i++) {
        u64 a = ((u64 *)vectors)[i];
        idt[i] = (typeof(idt[0])){a, 8, i == 8, 0x8e, a >> 16, a >> 32, 0};
    }
    asm volatile("lidt %0" ::"m"(id));
    wmsr(0xc0000081, (8UL << 32) | (19UL << 48));
    wmsr(0xc0000082, (u64)syscall_gate);
    wmsr(0xc0000084, 0x44700);
    outb(0x20, 17);
    outb(0xa0, 17);
    outb(0x21, 32);
    outb(0xa1, 40);
    outb(0x21, 4);
    outb(0xa1, 2);
    outb(0x21, 1);
    outb(0xa1, 1);
    outb(0x21, 0xfe);
    outb(0xa1, 0xff);
    u32 c, revision;
    asm volatile("cpuid" : "=c"(c), "=a"(revision) : "a"(1) : "ebx", "edx");
    hw_rng = c & (1u << 30);
}
void kmain(void) {
    outb(0x3f9, 0);
    outb(0x3fb, 0x80);
    outb(0x3f8, 1);
    outb(0x3f9, 0);
    outb(0x3fb, 3);
    outb(0x3fa, 0xc7);
    outb(0x3fc, 3);
    logk("\nAster / x86-64    kernel entry\n");
    cpu_init();
    time_init();
    seed(wall);
    logk("PIT 500Hz / TSC %lu MHz / RNG %s\n", mhz, hw_rng ? "RDRAND" : "timing only");
    vm_init();
    devices_init();
    fs_init();
    net_init();
    sched_init();
    start();
}
long strtol(const char *s, char **end, int base) {
    while (*s == ' ' || *s == '\t')
        s++;
    int neg = *s == '-';
    if (neg || *s == '+')
        s++;
    if (!base)
        base = 10;
    unsigned long v = 0;
    while (*s) {
        int d = *s >= '0' && *s <= '9' ? *s - '0' : (*s | 32) - 'a' + 10;
        if (d < 0 || d >= base)
            break;
        v = v * base + d;
        s++;
    }
    if (end)
        *end = (char *)s;
    return neg ? -v : v;
}
