#ifndef ASTER_API_H
#define ASTER_API_H
#include <stdint.h>
/* AS_INFO (900) writes only the original 72-byte record. New clients
 * use AS_QUERY(&info, sizeof info, ASTER_INFO_VERSION). */
#define ASTER_INFO_VERSION 2u
#define AS_ICON_PREFIX "/.aster/Icon-"
#define AS_INDEX_PREFIX "/.aster/IDB-"
#define AS_IDB_ORIGIN_MIB 32u
#define AS_WEB_TMP "/tmp/.as-web-"
/* PID 1 only. Numeric IDs, not caller-supplied paths. */
enum { WEB_SCRATCH = 1, WEB_DATA = 2, WEB_REMOVE = 3 };
enum { VOL_READ = 1, VOL_WRITE = 2, VOL_PERSIST = 4, VOL_RENAME = 8, VOL_MTIME = 16, VOL_UNMOUNT = 32 };
typedef struct {
    char root[40];
    unsigned flags, unit, items, limit;
    uint64_t capacity, allocated, available, max_file, metadata, rollback;
} Volume;
typedef struct {
    uint64_t logical, allocated;
    uint32_t folders, files;
} Usage;
/* The native Aster surface and device ABI. */
enum {
    AS_INFO = 900,
    AS_PRESENT,
    AS_EVENT,
    AS_AUDIO,
    AS_VOLUME,
    AS_POWER,
    AS_TRACE,
    AS_POINTER,
    AS_VOLUMES,
    AS_DISKUSE,
    AS_QUERY,
    AS_CLEAN_WEB
};
typedef struct {
    int width, height, x, y, buttons, ram_total, ram_free;
    uint32_t ip, gw, rx, tx, played;
    int volume, pcm, fs_used, fs_max;
    uint64_t uptime;
    int fs_alloc, fs_entries, fs_limit, fs_health, fs_generation;
    int processes, tasks, descriptors;
    int nic; /* 0 not found, 1 cable disconnected, 2 carrier up */
} Info;
typedef struct {
    int type, x, y, buttons, delta, code, down;
    uint64_t ms;
} Event;
#endif
