#ifndef ASTER_API_H
#define ASTER_API_H
#include <stdint.h>
/* The native Aster surface and device ABI. */
enum { AS_INFO = 900, AS_PRESENT, AS_EVENT, AS_AUDIO, AS_VOLUME, AS_POWER, AS_TRACE };
typedef struct {
    int width, height, x, y, buttons, ram_total, ram_free;
    uint32_t ip, gw, rx, tx, played;
    int volume, pcm, fs_used, fs_max;
    uint64_t uptime;
} Info;
typedef struct {
    int type, x, y, buttons, delta, code, down;
    uint64_t ms;
} Event;
#endif
