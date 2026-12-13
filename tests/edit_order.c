/* Host-only state machine test. Does not read or write a clipboard.
 * cc -std=c11 -Wall -Wextra -Werror tests/edit_order.c -o /tmp/.../order */
#include "../apps/edit_order.h"
#include <assert.h>
#include <stdio.h>
#ifdef NDEBUG
#error Run with assertions enabled
#endif
int main(void) {
    EditOrder q = {0};
    const int64_t t = 6000000000LL;
    uint32_t a = edit_issue(&q, EDIT_COPY_OUT, t);
    assert(q.input == a && q.offer == a && !edit_release(&q, t + 5999999));
    assert(edit_release(&q, t + 6000000) && !q.input && q.offer == a);
    /* A delayed response can finish its own command, not a later one. */
    assert(edit_response(&q, a, t + 44000000) == EDIT_DELIVER);
    assert(!q.offer && edit_response(&q, a, t + 44000001) == EDIT_IGNORE);
    a = edit_issue(&q, EDIT_COPY_OUT, t);
    assert(edit_release(&q, t + 6000001) && edit_revoke(&q));
    assert(edit_response(&q, a, t + 7000000) == EDIT_IGNORE);
    a = edit_issue(&q, EDIT_COPY_OUT, t);
    uint32_t b = edit_issue(&q, EDIT_COPY_OUT, t + 7700000);
    assert(edit_response(&q, a, t + 7800000) == EDIT_IGNORE);
    assert(q.input == b && q.offer == b);
    assert(edit_response(&q, b, t + 7900000) == EDIT_DELIVER && !q.input && !q.offer);
    a = edit_issue(&q, EDIT_COPY_OUT, t);
    assert(edit_response(&q, a, t + 90000000) == EDIT_EXPIRED && !q.offer);
    assert(!edit_revoke(&q));
    a = edit_issue(&q, EDIT_PASTE_IN, t);
    assert(!q.offer && !edit_release(&q, t + 2000000));
    assert(edit_response(&q, a, t + 3000000) == EDIT_IGNORE && !q.input);
    q.serial = UINT32_MAX;
    a = edit_issue(&q, EDIT_ORDINARY, t);
    assert(a == 1 && !q.offer && edit_release(&q, t + 1800000));
    assert(edit_response(&q, 0, t) == EDIT_IGNORE);
    puts("PASS delayed, duplicate, revoked, stale, replaced, expired, inbound and ordinary controls");
}
