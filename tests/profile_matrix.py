#!/usr/bin/env python3
"""Only disposable synthetic data. WebKit engine group vs two IPs, same-origin
installed application and exact source; revoke, cancel, reload and cold read.
Usage: python3 tests/profile_matrix.py Aster.vdi NEW_DIR. Requires socat.
"""

from ordinary import *
from journey import checked
from driver import sha

PEER = HOME.replace(".2:8765", ".8:8765")


def run(img, where):
    w = P(where)
    w.mkdir()
    src = P(img)
    with ThreadingHTTPServer(("127.0.0.1", 8765), Samples) as srv:
        threading.Thread(target=srv.serve_forever, daemon=True).start()
        for i in range(2):
            d = w / str(i)
            with VM(src, d, net=True, ram=1620, second_host=True) as u:

                def snap(s, t=0.44):
                    u.wait(t)
                    u.shot(s)

                def click(x, y, s=None, t=0.35):
                    u.click(x, y)
                    u.wait(t)
                    if s:
                        u.shot(s)

                def step(code, s, t=13):
                    start = u.mark()
                    u.keys(code)
                    u.until(r"\[vault\] " + s, start, t)
                    u.wait(0.8)

                def app(cold):
                    click(32, 772, "shelf")
                    m = len(trace)
                    click(84, 406)
                    r = read(u, m)
                    snap("installed")
                    print("independent app", r, flush=True)
                    if cold:
                        require(r[:3] == [1, 1, 0], "independent store lost or inherited cookies")
                    else:
                        require(r[:3] == [0, 0, 0], "ordinary contents leaked into an app")
                        require(command(u, "w", "saved"), "app transaction")
                        require(command(u, "r")[:3] == [1, 1, 1], "app read")
                        u.wait(1.5)
                    u.keys("alt-f4")
                    u.wait(2.4)

                u.keys("f1")
                u.wait(0.8)
                a = read(u, open_url(u, HOME))
                snap("primary")
                if i:
                    require(a[:3] == [0, 0, 0] and not a[6], "engine group not cleared")
                    r = read(u, open_url(u, PEER))
                    snap("other")
                    require(r[:3] == [1, 1, 1] and r[6], "wrong site cleared")
                    app(True)
                    u.power()
                else:
                    require(a[:3] == [0, 0, 0], "use a fresh disk")
                    require(command(u, "w", "saved"), "primary")
                    u.keys("ctrl-shift-a")
                    snap("add", 1.25)
                    u.keys("ret")
                    snap("added", 2.3)
                    app(False)
                    r = read(u, open_url(u, PEER))
                    require(r[:3] == [0, 0, 0], "shared host?")
                    require(command(u, "w", "saved"), "other host")
                    r = read(u, open_url(u))
                    require(r[:3] == [1, 1, 1], "return")
                    click(254, 105)
                    click(376, 261, "inventory", 2.5)
                    click(461, 608, "permission")
                    click(791, 362, "allowed")
                    click(955, 362, "blocked")
                    click(507, 362, "revoked")
                    click(640, 362, "once")
                    click(801, 362, "grant")
                    require(
                        re.findall(r"\[rules\] automatic popup=(-?\d+)", u.text())[-5:]
                        == ["1", "-1", "0", "2", "1"],
                        "explicit choices",
                    )
                    click(453, 191, "back")
                    click(805, 321, "class")
                    click(974, 612, "cancelled")
                    u.keys("esc")
                    snap("unchanged")
                    click(463, 194, "summary")
                    click(964, 610, "source-confirm")
                    step("ret", r"scope=3 type=-1 remaining=0 verified=1", 22)
                    snap("empty")
                    click(459, 607, "still-granted")
                    click(457, 190)
                    click(455, 192, "all", 2)
                    # Two origin entries precede two engine groups; IPs sort numerically in this fixture.
                    click(698, 358, "group", 2)
                    click(956, 611, "group-confirm")
                    step("ret", r"scope=4 type=-1 remaining=0 verified=1", 22)
                    snap("group-check")
                    u.keys("alt-f4")
                    u.wait(1)
                    m = len(trace)
                    u.keys("f5")
                    r = read(u, m)
                    print("reloaded", r)
                    require(r[:3] == [0, 0, 0] and not r[6], "reloaded")
                    u.power()
            src = d / "test.vdi"
            s = inspect(src)[2]
            require(any(checked(s, "Popups")), "grant must stay")
        srv.shutdown()
    (w / "events.json").write_text(json.dumps(trace, ensure_ascii=False, indent=1))


if __name__ == "__main__":
    run(*sys.argv[1:3])
