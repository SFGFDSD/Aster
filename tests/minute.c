/* Compile only the live and recorded time formatters, not a second clock. */
#include "aster.h"
#include <assert.h>
struct tm date;

int main(void) {
    setenv("TZ", "UTC0", 1);
    tzset();
    char want[64], first[64], second[64], record[64];
    time_t t = 1709164800; /* 2024-02-29, 00:00 UTC */
    for (int i = 0; i < 1440; ++i, t += 60) {
        assert(localtime_r(&t, &date));
        assert(date.tm_mday == 29);
        int h = i / 60, m = i % 60;
        for (int format = 0; format <= 1; format++) {
            cfg.military = format;
            if (format)
                FMT(want, "%02d:%02d", h, m);
            else
                FMT(want, "%s %d:%02d", h < 12 ? "上午" : "下午", h % 12 ? h % 12 : 12, m);
            display_clock(first, sizeof first);
            /* A different date in a file listing must not affect the rail. */
            display_stamp(record, sizeof record, 1709251200);
            assert(!strcmp(record, "2024-03-01 00:00"));
            display_clock(second, sizeof second);
            assert(!strcmp(want, first) && !strcmp(first, second));
        }
    }
    puts("PASS 2880 clock pairs, AM/PM and 24h; independent record across leap day");
    return 0;
}
