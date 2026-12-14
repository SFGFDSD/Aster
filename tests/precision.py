#!/usr/bin/env python3
"""Real mouse/PS2 tests for least-scope storage actions (1280x800).
An independent port shares Cookie but not the database or DOM storage.
Clear+restrict is opt-in. The independent verification uses a second cold
boot from the same branch, with original input always opened read-only.
"""

from ordinary import *
from journey import checked
import ordinary


def run(img, where):
    d = P(where)
    d.mkdir()
    src = P(img)
    # Exactly one cookie to delete, no assumption on sort order. Two separate
    # local keys including CJK. onversionchange closes the synthetic DB.
    ordinary.page = fixture.replace("document.cookie='session='+n+'; Path=/';", "")
    peer = HOME.replace("8765", "8766")
    with (
        ThreadingHTTPServer(("127.0.0.1", 8765), Samples) as srv,
        ThreadingHTTPServer(("127.0.0.1", 8766), Samples) as twin,
    ):
        for s in [srv, twin]:
            threading.Thread(target=s.serve_forever, daemon=True).start()
        for phase in range(2):
            w = d / str(phase)
            with VM(src, w, net=True, ram=1490) as u:

                def tap(x, y, name="", delay=0.51):
                    u.click(x, y)
                    u.wait(delay)
                    if name:
                        u.shot(name)

                def props(name):
                    tap(254, 105)
                    m = u.mark()
                    tap(379, 257)
                    u.until(r"\[vault\] sources=.*exact=1 .*error=0", m, 20)
                    u.wait(0.7)
                    u.shot(name)

                def enter(name, op, group):
                    m = u.mark()
                    u.keys("ret")
                    u.until(r"\[vault\] scope=%d type=%d remaining=0 verified=1" % (op, group), m, 24)
                    u.wait(0.74)
                    u.shot(name)

                def drop(group, op, label):
                    tap(686, 279 + 41 * group, label)
                    tap(973, 279 if op == 1 else 611, label + "-confirm")
                    enter(label + "-done", op, group)
                    tap(458, 191, label + "-after")

                def blocked():
                    m = open_url(u)
                    u.wait(2.7)
                    u.shot("limited")
                    require(not trace[m:], "navigation was not blocked")

                u.keys("f1")
                u.wait(0.72)
                if not phase:
                    require(read(u, open_url(u, peer))[:3] == [0] * 3, "clean")
                    require(command(u, "w", "saved"), "write peer")
                    require(read(u, open_url(u))[:3] == [0, 0, 1], "cookie across ports")
                    require(command(u, "w", "saved"), "write primary")
                    require(command(u, "r")[:3] == [1] * 3, "primary")
                    props("inventory")
                    require("[vault] indexed tables=1" in u.text(), "no read-only IDB table count")
                    tap(673, 404, "db-list")
                    m = u.mark()
                    tap(550, 282, "tables")
                    u.until(r"btn=1 .* k=600[0-9]", m)
                    m = u.mark()
                    tap(558, 281, "table-info")
                    u.until(r"btn=1 .* k=8000", m)
                    u.keys("esc")
                    u.wait(0.5)
                    tap(458, 191, "db-list-again")
                    tap(459, 190, "inventory-again")
                    tap(458, 193, "all-sources", 1.42)
                    m = u.mark()
                    tap(951, 608, "every-cookie", 1.54)
                    u.until(r"\[vault\] sources=.*items=1 exact=2 .*error=0", m, 18)
                    tap(628, 275, "cookie-info")
                    u.keys("esc")
                    u.wait(0.55)
                    tap(984, 282, "jar-cancel")
                    u.keys("esc")
                    u.wait(0.4)
                    u.keys("alt-f4")
                    u.wait(0.82)
                    require(command(u, "r")[:3] == [1, 1, 1], "detail view or cancelled a deletion")
                    props("before-cookie")
                    drop(0, 1, "cookie")
                    u.keys("alt-f4")
                    u.wait(0.83)
                    require(command(u, "r")[:3] == [1, 1, 0], "cookie only")
                    props("after-cookie")
                    drop(3, 1, "database")
                    u.keys("alt-f4")
                    u.wait(0.86)
                    m = len(trace)
                    u.keys("f5")
                    r = read(u, m)
                    require(r[:3] == [0, 1, 0] and r[6], "IDB only; opening empty DB ok")
                    props("after-idb")
                    drop(1, 2, "local")
                    u.keys("alt-f4")
                    u.wait(0.79)
                    r = command(u, "r")
                    require(r[:3] == [0] * 3 and not r[6] and r[3] == 1, "local only")
                    u.shot("after-class")
                    r = read(u, open_url(u, peer))
                    require(r[:3] == [1, 1, 0] and r[6], "lost separate origin")
                    read(u, open_url(u))
                    require(command(u, "w", "saved"), "second write")
                    props("before-restrict")
                    tap(846, 612, "opt-in")
                    u.keys("esc")
                    u.wait(0.58)
                    u.shot("opt-out")
                    tap(846, 612)
                    enter("saved-rule", 6, -1)
                    u.keys("alt-f4")
                    u.wait(0.88)
                    blocked()
                else:
                    blocked()
                    u.keys("ctrl-shift-n")
                    u.wait(0.8)
                    r = read(u, open_url(u))
                    require(r[:5] == [0] * 5, "private still separate")
                    u.shot("private")
                    u.keys("alt-f4")
                    u.wait(1)
                    r = read(u, open_url(u, peer))
                    require(
                        r[:3] == [1, 1, 1] and r[6],
                        "different origin or shared Cookie unexpectedly cleared",
                    )
                    u.keys("f6")
                    u.wait(1.8)
                    tap(293, 550, "all", 2)
                    tap(640, 276, "held", 2)
                    tap(464, 611, "policy")
                    m = u.mark()
                    tap(947, 523, "revoked")
                    u.until(r"\[rules\] audio=0 private-only=0", m, 6)
                    u.keys("alt-f4")
                    u.wait(0.74)
                    r = read(u, open_url(u))
                    require(r[:3] == [0, 0, 1] and not r[6], "restriction reversal, cookie retention")
                    u.shot("back")
                u.power()
            src = w / "test.vdi"
            snap = inspect(src)[2]
            require(
                bool(any(checked(snap, "OriginRules"))) == (not phase),
                "rule should be persistent until removed",
            )
        srv.shutdown()
        twin.shutdown()
    (d / "readings.json").write_text(json.dumps(trace, indent=1))


if __name__ == "__main__":
    run(*sys.argv[1:])
