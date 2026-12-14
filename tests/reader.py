#!/usr/bin/env python3
"""Real PS/2, two HTTP origins (different ports), only synthetic content.
No external ad requests or overrides. Images, fetch, script and frame URLs
match actual upstream rules; check their origin and the full list separately.
"""

import argparse
import collections
import contextlib
import json
import io
import threading
import time
from pathlib import Path as P
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from PIL import Image
from driver import VM, require
from downloads import visit
from journey import inspect, checked

PAGE = P(__file__).with_name("reader_page.html").read_bytes()
image = io.BytesIO()
Image.new("RGB", (1, 1), (0, 98, 122)).save(image, "GIF")
ROUTES = {
    "/": ("text/html; charset=UTF-8", PAGE),
    "/aclib.js": ("text/javascript", b"window.first=1"),
    "/static/js/pages/dialogAd.js": ("text/javascript", b"window.second=1"),
    "/aclib.jsx": ("text/javascript", b"window.look=1"),
    "/aclib.js/assets/js/advertisement.js": ("text/javascript", b"window.permitted=1"),
    "/article.js": ("text/javascript", b"window.story=1"),
    "/avshow_cn1.gif": ("image/gif", image.getvalue()),
    "/topad.html": ("text/html", b"<!doctype html><script>parent.sub=1</script>"),
    "/openrtb2/auction": ("text/plain", b"yes"),
}
ports = [8765, 8766]
calls = []
observed = []


class Local(BaseHTTPRequestHandler):
    def log_message(self, *a):
        pass

    def send(self, mime, body):
        self.send_response(200)
        self.send_header("Content-Type", mime)
        self.send_header("Cache-Control", "no-store")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        if self.path not in ROUTES:
            self.send_error(404)
            return
        calls.append((self.server.server_port, self.path, self.headers.get("User-Agent")))
        mime, data = ROUTES[self.path]
        if self.path == "/":
            data = data.replace(b"TICKET", str(len(calls)).encode())
        self.send(mime, data)

    def do_POST(self):
        if self.path != "/sample" or not 1 <= int(self.headers.get("Content-Length", 0)) <= 2048:
            self.send_error(404)
            return
        data = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
        observed.append((self.server.server_port, data))
        self.send("text/plain", b"ok")


@contextlib.contextmanager
def local():
    with contextlib.ExitStack() as stack:
        for port in ports:
            srv = stack.enter_context(ThreadingHTTPServer(("127.0.0.1", port), Local))
            threading.Thread(target=srv.serve_forever, daemon=True).start()
            stack.callback(srv.shutdown)
        yield


def panel(u):
    u.keys("f6")
    u.wait(0.8)
    u.click(278, 592)
    u.wait(1.4)


def close(u):
    u.keys("alt-f4")
    u.wait(0.87)


def setting(u, *points):
    panel(u)
    for p in points:
        u.click(*p)
        u.wait(0.32)
    close(u)


def site(u, i, photo=None, private=False):
    off = 23 if private else 0
    u.click(254 + off, 106 + off)
    u.wait(0.54)
    if photo:
        u.shot(photo)
    u.click(378 + off, [303, 334, 365, 396][i] + off - (31 if private else 0))
    u.wait(0.88)


NORMAL = (
    "Mozilla/5.0 (X11; Aster x86_64) AppleWebKit/605.1.15 (KHTML, like Gecko) Version/60.5 Safari/605.1.15"
)
CUSTOM = "AsterLab/12.1"
BLOCK = ("/aclib.js", "/static/js/pages/dialogAd.js", "/avshow_cn1.gif", "/topad.html", "/openrtb2/auction")
KEEP = ("/", "/article.js", "/aclib.jsx", "/aclib.js/assets/js/advertisement.js")


def validate(rows, mode, out):
    def check(
        name, ident, night, dark, requests, hide, text, filled=False, video=False, port=8765, old=False
    ):
        row = rows[name]
        d = row["dom"]
        r = row["requests"]
        require(d and row["port"] == port, name + ": wrong document/origin")
        require(not d["bridge"] and d["api"] == d["chrome"] == "undefined", name + ": page-world leak")
        require(bool(d["night"]) == night and bool(d["marker"]) == dark, name + ": colour preferences")
        require(
            d["body"] == ("rgb(24, 26, 27)" if dark else "rgb(255, 255, 255)"), name + ": light or dark DOM"
        )
        require(d["form"] == (3 if filled else 0) and d["typed"] == filled, name + ": real input")
        require(d["fontsize"] == ("18px" if text else "16px"), name + ": text")
        require(d["video"] == ("scale-down" if video else "contain"), name + ": video")
        require(
            all(k in r for k in KEEP) and d["keep"] and d["look"] and d["allow"],
            name + ": normal asset or exception",
        )
        require(all((k not in r) == requests for k in BLOCK), name + ": HTTP evidence")
        require(
            all(d[k] == (not requests) for k in ("base", "zh", "img", "frame", "hit")),
            name + ": effects of blocking",
        )
        require(d["ad"] == ("none" if hide else "block"), name + ": cosmetic mode")
        require(ident in d["js"] and row["header"] == (NORMAL if old else d["js"]), name + ": header vs JS")

    if mode == "first":
        check("initial", NORMAL, 1, 0, 0, 0, 0)
        check("filled", NORMAL, 1, 0, 0, 0, 0, 1)
        check("light", NORMAL, 0, 0, 0, 0, 0, 1)
        check("night", NORMAL, 0, 1, 0, 0, 0, 1)
        check("mutate", NORMAL, 0, 1, 0, 0, 0, 1)
        require(
            rows["night"]["dom"]["dyn"] != rows["mutate"]["dom"]["dyn"] != "rgb(255, 250, 220)",
            "new style not adapted",
        )
        require(
            rows["light"]["dom"]["native"] != rows["filled"]["dom"]["native"], "native colour preference"
        )
        computer = "Windows NT 10.0"
        check("before-reload", computer, 0, 1, 0, 1, 1, 1, old=True)
        require(
            rows["initial"]["dom"]["ticket"] == rows["before-reload"]["dom"]["ticket"], "unexpected reload"
        )
        check("desktop", computer, 0, 1, 1, 1, 1)
        check("video", computer, 0, 1, 1, 1, 1, video=True)
        check("restored", computer, 0, 1, 1, 1, 1)
        check("paused-dark", computer, 0, 0, 1, 1, 1)
        check("paused-ad", computer, 0, 0, 0, 0, 1)
        check("android", "Android 10", 0, 0, 0, 0, 1)
        check("custom-ua", CUSTOM, 0, 0, 0, 0, 1)
        check("paused-text", CUSTOM, 0, 0, 0, 0, 0)
        check("second", CUSTOM, 0, 1, 1, 1, 1, port=8766)
        check("first-again", CUSTOM, 0, 0, 0, 0, 0)
        require(rows["paused-text"]["dom"]["ticket"] == rows["first-again"]["dom"]["ticket"], "wrong tab")
        check("reset", CUSTOM, 0, 1, 1, 1, 1)
        check("request-only", CUSTOM, 0, 1, 1, 0, 1)
        check("site-exception", CUSTOM, 0, 0, 0, 0, 1, port=8766)
        check("cross-origin", CUSTOM, 0, 1, 1, 1, 1)
        check("return-origin", CUSTOM, 0, 0, 0, 0, 1, port=8766)
        check("link-to-a", CUSTOM, 0, 1, 1, 1, 1)
        check("link-to-b", CUSTOM, 0, 0, 0, 0, 1, port=8766)
        order = ["site-exception", "cross-origin", "return-origin", "link-to-a", "link-to-b"]
        tickets = [rows[tag]["dom"]["ticket"] for tag in order]
        require(all(a < b for a, b in zip(tickets, tickets[1:])), "stale result from earlier document")

        def pixels(n):
            with Image.open(out / (n + ".png")) as im:
                return im.crop((884, 238, 1129, 332)).tobytes()

        require(pixels("initial") == pixels("night") == pixels("desktop"), "canvas changed")
    elif mode == "cold":
        check("initial", CUSTOM, 0, 1, 1, 1, 1)
        check("exception", CUSTOM, 0, 0, 0, 0, 1, port=8766)
        check("private", CUSTOM, 0, 1, 1, 1, 1, port=8766)
        check("paused-private", CUSTOM, 0, 0, 1, 1, 1, port=8766)
        check("new-private", CUSTOM, 0, 1, 1, 1, 1, port=8766)
        check("app", NORMAL, 0, 0, 0, 0, 0)
        check("reopened-app", NORMAL, 0, 0, 0, 0, 0)
        check("after-app", CUSTOM, 0, 1, 1, 1, 1)
        for phase in ("off", "removed", "reinstalled", "enabled"):
            check("bundle-" + phase, CUSTOM, 0, 1, 1, 1, phase == "enabled")
            require(
                rows["after-app"]["dom"]["ticket"] == rows["bundle-" + phase]["dom"]["ticket"],
                "style action reloaded page",
            )
        check("follow-dark", CUSTOM, 1, 1, 1, 1, 1)
        check("follow-light", CUSTOM, 0, 0, 1, 1, 1)
        check("native", NORMAL, 1, 0, 0, 0, 0)
    else:
        raise ValueError(mode)
    print("PASS browser assertions:", mode, len(rows), flush=True)


def run(img, out, mode):
    calls.clear()
    observed.clear()
    result = {}
    with local():
        with VM(img, out, net=True, ram=1450) as u:

            def snap(label, port=8765, wait=1.4):
                u.move(1148, 610)
                u.wait(wait)
                u.shot(label)
                j = next((i for i in range(len(calls) - 1, -1, -1) if calls[i][:2] == (port, "/")), None)
                require(j is not None, label + ": missing HTML request")
                last = next((v for p, v in reversed(observed) if p == port and v["ticket"] == j + 1), None)
                row = dict(
                    port=port,
                    header=calls[j][2],
                    requests=collections.Counter(path for p, path, a in calls[j:] if p == port),
                    dom=last,
                )
                result[label] = row
                (out / "report.json").write_text(json.dumps(result, ensure_ascii=False, indent=2))
                print(
                    label,
                    str(row["header"])[:32],
                    "paths",
                    len(row["requests"]),
                    "GETs",
                    sum(row["requests"].values()),
                    {
                        k: last[k]
                        for k in [
                            "ticket",
                            "night",
                            "marker",
                            "ad",
                            "fontsize",
                            "form",
                            "video",
                            "look",
                            "allow",
                        ]
                        if last and k in last
                    },
                    flush=True,
                )

            def refresh(label, port=8765, key="f5"):
                m = u.mark()
                n = len(observed)
                j = len(calls)
                if isinstance(key, tuple):
                    u.click(*key)
                else:
                    u.keys(key)
                try:
                    u.until("finished 10.0.2.2", m, 46)
                except TimeoutError:
                    u.shot("interrupted-" + label)
                    # Only booleans / fixture event counts; do not log key values.
                    fields = ("ticket", "taps", "routeKeys", "edit")
                    witness = [{k: v[k] for k in fields} for p, v in observed[-6:]]
                    (out / "interrupted.json").write_text(json.dumps(witness))
                    raise
                require(any(p == port and path == "/" for p, path, _ in calls[j:]), label + ": stale HTTP")
                end = time.monotonic() + 6
                while n == len(observed) and time.monotonic() < end:
                    u.wait(0.12)
                snap(label, port, 1.8)

            def priv(label):
                u.keys("ctrl-shift-n")
                u.wait(1)
                u.keys("ctrl-l")
                u.type("http://10.0.2.2:8766/")
                n = len(observed)
                u.keys("ret")
                end = time.monotonic() + 21
                while n == len(observed) and time.monotonic() < end:
                    u.wait(0.22)
                snap(label, 8766, 2.5)

            u.keys("f1")
            u.wait(1.03)
            visit(u)
            snap("initial", wait=2.1)
            if mode == "first":
                u.click(314, 541)
                u.type("abc")
                u.wait(0.9)
                snap("filled")
                panel(u)
                u.shot("settings")
                u.click(784, 308)
                u.wait(0.9)
                close(u)
                snap("light")
                panel(u)
                u.click(982, 388)
                u.wait(1)
                u.shot("dynamic")
                close(u)
                snap("night", wait=2.6)
                u.click(690, 226)
                u.keys("j")
                snap("mutate")
                panel(u)
                u.click(986, 473)
                u.click(974, 555)
                u.click(659, 224)
                u.wait(0.7)
                u.shot("on")
                close(u)
                snap("before-reload")
                refresh("desktop")
                u.keys("ctrl-m")
                snap("video")
                u.keys("ctrl-m")
                snap("restored")
                site(u, 0, "menu")
                snap("paused-dark")
                site(u, 1, "menu2")
                refresh("paused-ad")
                setting(u, (819, 226))
                refresh("android")
                panel(u)
                u.click(966, 225)
                u.wait(0.58)
                u.shot("custom")
                u.keys("ctrl-a")
                u.type(CUSTOM)
                u.keys("ret")
                u.wait(0.75)
                close(u)
                refresh("custom-ua")
                site(u, 2)
                snap("paused-text")
                visit(u, "http://10.0.2.2:8766/", fresh=True)
                snap("second", 8766, 2.1)
                u.keys("ctrl-tab")
                snap("first-again")
                site(u, 3, "reset-site")
                refresh("reset")
                setting(u, (899, 472))
                refresh("request-only")
                setting(u, (984, 472))
                u.keys("ctrl-tab")
                u.wait(1)
                site(u, 0)
                site(u, 1)
                refresh("site-exception", 8766)
                u.click(687, 239)
                # Confirm the click on this document before the keyboard round
                # trip. A receipt from the other tab is not sufficient.
                ticket = result["site-exception"]["dom"]["ticket"]
                end = time.monotonic() + 5
                while time.monotonic() < end:
                    if any(
                        p == 8766 and v["ticket"] == ticket and v["taps"] and not v["edit"]
                        for p, v in observed
                    ):
                        break
                    u.wait(0.1)
                else:
                    u.shot("missing-tap")
                    raise TimeoutError("site-exception: no document tap")
                refresh("cross-origin", 8765, "c")
                refresh("return-origin", 8766, "c")
                # Repeat with ordinary links navigated by PS/2, not script
                # assignments and not direct calls to the browser API.
                for src, label, port in [
                    ("return-origin", "link-to-a", 8765),
                    ("link-to-a", "link-to-b", 8766),
                ]:
                    x, y = result[src]["dom"]["peer"]
                    require(50 < x < 530 and 0 < y < 75, "link outside header")
                    refresh(label, port, (93 + x, 129 + y))
            if mode == "cold":
                panel(u)
                u.shot("settings")
                u.click(891, 146)
                u.wait(0.7)
                u.shot("exceptions")
                u.click(977, 145)
                close(u)
                visit(u, "http://10.0.2.2:8766/", fresh=True)
                snap("exception", 8766, 2)
                priv("private")
                site(u, 0, "menu-private", private=True)
                snap("paused-private", 8766)
                close(u)
                priv("new-private")
                close(u)
                u.keys("ctrl-w")
                u.wait(1.5)
                u.keys("ctrl-shift-a")
                u.wait(0.7)
                u.shot("install")
                u.keys("ctrl-a")
                u.type("Harbor")
                u.keys("ret")
                u.wait(1.6)
                close(u)
                u.shot("app-icon")
                for title in ["app", "reopened-app"]:
                    m = u.mark()
                    u.click(54, 318)
                    u.until(r"finished 10.0.2.2 .*app=\d+", m, 38)
                    snap(title, wait=2.35)
                    close(u)
                    u.wait(2)
                u.keys("f1")
                u.wait(0.9)
                visit(u)
                snap("after-app", wait=2)
                setting(u, (902, 560))
                snap("bundle-off")
                panel(u)
                u.click(973, 561)
                for pos, label in [(390, "reader"), (475, "network"), (561, "style")]:
                    u.click(524, pos)
                    u.wait(0.65)
                    u.shot("detail-" + label)
                    if label != "style":
                        u.click(985, 146)
                        u.wait(0.53)
                u.click(979, 644)
                u.wait(0.54)
                u.shot("remove")
                m = u.mark()
                u.keys("ret")
                u.until("filter=2 text=2", m, 8)
                u.wait(0.67)
                u.shot("removed")
                close(u)
                snap("bundle-removed")
                setting(u, (963, 560))
                snap("bundle-reinstalled")
                setting(u, (971, 560))
                snap("bundle-enabled")
                setting(u, (983, 306), (894, 392))
                snap("follow-dark")
                setting(u, (789, 306))
                snap("follow-light")
                panel(u)
                u.click(975, 142)
                u.wait(0.87)
                u.shot("reset-page")
                u.keys("ret")
                u.wait(0.72)
                close(u)
                refresh("native")
            u.power()
    data = checked(inspect(out / "test.vdi")[2], "WebOptions")
    if mode == "first":
        require(
            b"http://10.0.2.2:8766" in data and b"http://10.0.2.2:8765" not in data, "persisted origins"
        )
    else:
        require(
            data[:4] == bytes([1, 0, 0, 0]) and not any(data[4:]), "reset, hidden origins or private leak"
        )
    validate(result, mode, out)
    print("finished, live reports:", len(observed))


if __name__ == "__main__":
    p = argparse.ArgumentParser()
    p.add_argument("img", type=P)
    p.add_argument("out", type=P)
    p.add_argument("mode", nargs="?", default="first", choices=["first", "cold"])
    run(**vars(p.parse_args()))
