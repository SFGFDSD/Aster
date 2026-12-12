/* Test build only. Linked by tests/faults.py; never in the shipping kernel. */
#include "core.h"
extern int __real_block_io(u32, u32, void *, int);
extern int __real_flush_ide(void);
static int commits, phase, mode;
int __wrap_block_io(u32 sector, u32 n, void *p, int writing) {
    if (!writing)
        return __real_block_io(sector, n, p, 0);
    if (n == 1 && !memcmp(p, (u8[512]){}, 512)) {
        commits++;
        phase = 0;
        if (commits == 2) {
            u8 buf[512];
            __real_block_io(1800, 1, buf, 0);
            mode = buf[0];
            logk("[inject] mode %u\n", mode);
        }
    }
    if (commits == 2) {
        if (mode == 1 && n == 8) {
            __real_block_io(sector, 2, p, 1);
            return -EIO;
        }
        if (mode == 2 && phase == 1 && n != 8)
            return -EIO;
        if (mode == 4 && phase == 2 && n == 1)
            return -EIO;
    }
    return __real_block_io(sector, n, p, 1);
}
int __wrap_flush_ide(void) {
    if (commits == 2) {
        phase++;
        if (mode == 3 && phase == 2)
            return -EIO;
        if (mode == 5 && phase == 3)
            return -EIO;
    }
    return __real_flush_ide();
}
