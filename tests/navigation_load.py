#!/usr/bin/env python3
"""One machine per trial. Separate number of entries, live tabs and JS heap.
`long`: 300 distinct paths, check exact retained order and a second boot.
`history`: 100 distinct paths, then 4 touched 24 MiB arrays.
`off`: 100 distinct paths while history recording is off.
`same`: 100 loads with no-store at *one* URL, verify history deduplication.
`tabs`: 14 regular documents, attempt #15, close two and fill their slots
with a private document and an app. Try #15 again. No real site data.
The host echo includes 100 ms polling and virtual network, not key-to-paint.
"""

from ordinary import (
    P,
    Local,
    ThreadingHTTPServer,
    threading,
    trace,
    json,
    time,
    VM,
    require,
    event,
    re,
    inspect,
    K,
    HOME,
)
from journey import checked
from downloads import visit
import argparse

page = """<!DOCTYPE html><meta charset=utf-8><title>航程 : NUM</title><link rel=icon href="data:,">
<body style="background:#0e1624;color:#d2e7ff;font:21px sans-serif;margin:56px"><h1>航程 / NUM</h1>
<button style="width:240px;height:126px">下一站</button><p>Enter 下一站 · K 输入回声 · L 额外 24 MiB</p><pre></pre></body>
<script>const n=NUM;let b=[],r=document.querySelector('pre');const mark=a=>{r.textContent=a+' '+n+' '+Date.now();fetch('/trace?'+encodeURIComponent(JSON.stringify([a,n,b.length])),{cache:'no-store'})};document.querySelector('button').onclick=()=>location='/'+(n+1);onkeydown=e=>{if(e.key=='Enter')location='/'+(n+1);if(e.key=='k')mark('key');if(e.key=='l'){for(let j=0;j<24;j++)b.push(new Uint8Array(1<<20).fill(n+1));mark('load')}};onload=()=>mark('ready')</script>"""


class Voyage(Local):
    mode = "history"
    hit = 0
    arrivals = []
    onready = []

    def do_GET(self):
        n = self.path.lstrip("/") or "1"
        if not n.isdigit():
            if self.path.startswith("/trace?") and "ready" in self.path:
                type(self).onready.append(time.monotonic())
            return super().do_GET()
        cls = type(self)
        cls.hit += 1
        cls.arrivals.append(time.monotonic())
        if cls.mode == "same":
            require(self.path == "/", "path changed")
            n = str(cls.hit)
        data = page.replace("NUM", str(int(n)))
        if cls.mode == "same":
            data = data.replace("location='/'+(n+1)", "location.reload()")
        data = data.encode()
        self.send_response(200)
        self.send_header("Content-Type", "text/html;charset=utf-8")
        self.send_header("Cache-Control", "no-store")
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)


COLUMNS = "stage n observed_ms guest_ms free_MiB paints processes tasks fds generation entries bytes".split()


def run(image, out, mode):
    Voyage.mode = mode
    total = 300 if mode == "long" else 100
    Voyage.hit = 0
    trace.clear()
    Voyage.arrivals.clear()
    Voyage.onready.clear()
    visits = []

    def interval(n, button):
        # Monotonic time at the host; no clock conversion or virtual time.
        # Ends at the instant this handler receives each request, no event polling.
        require(len(Voyage.arrivals) == len(Voyage.onready) == n, "request count")
        hit = Voyage.arrivals[-1]
        ready = Voyage.onready[-1]
        require(button <= hit <= ready, "nonmonotonic visit")
        visits.append(
            dict(
                n=n,
                key_to_get_ms=round(1000 * (hit - button), 2),
                get_to_onload_beacon_ms=round(1000 * (ready - hit), 2),
                key_to_beacon_ms=round(1000 * (ready - button), 2),
            )
        )

    with ThreadingHTTPServer(("127.0.0.1", 8765), Voyage) as srv:
        threading.Thread(target=srv.serve_forever, daemon=True).start()
        with VM(image, out, net=True, ram=1480 if mode == "tabs" else 1450) as u:
            stats = []

            def measure(which, n, press="k"):
                u.wait(0.29)
                m = len(trace)
                start = time.monotonic()
                u.send("sendkey " + press + " 72")
                ack = event(m, "key" if press == "k" else "load", 9)
                ms = round(1000 * (time.monotonic() - start))
                require(ack and ack[0] == (1 if mode == "tabs" else n), "lost input")
                u.wait(3.16)
                u.shot(which + str(n) + ("-" + str(ack[1]) if which == "heap" else ""))
                rows = re.findall(
                    r"\[sample\] (\d+) ms, (\d+) MiB free, .*?paints (\d+) processes (\d+) tasks (\d+) fds (\d+)",
                    u.text(),
                )
                vols = re.findall(
                    r"Prism commit (\d+), (\d+) records, (\d+) bytes", u.text()
                )
                data = [which, n, ms, *map(int, rows[-1]), *map(int, vols[-1])]
                print("measure", data, flush=True)
                stats.append(dict(zip(COLUMNS, data)))
                (out / "numbers.json").write_text(json.dumps(stats, indent=2))

            if mode == "off":
                u.keys("f6")
                u.wait(2.2)
                u.click(278, 390)
                u.wait(0.6)
                m = u.mark()
                u.click(978, 330)
                u.until("btn=1 win=4 a=202 k=13", m, 5)
                u.wait(0.68)
                u.shot("off")
                u.keys("alt-f4")
                u.wait(0.86)
            u.keys("f1")
            u.wait(0.85)
            visit(u)
            require(event(0, "ready", 14)[0] == 1, "first visit")
            if mode == "tabs":
                # Create a desktop shortcut, without opening an app view yet.
                u.keys("ctrl-shift-a")
                u.wait(0.68)
                u.keys("ctrl-a")
                u.type("Spare")
                u.keys("ret")
                u.wait(1.65)
                u.shot("saved-app")
                u.keys("ctrl-l", "ctrl-a", "ctrl-c", "esc")
                u.wait(0.49)
                measure(mode, 1)
                for n in range(2, 15):
                    u.keys("ctrl-t", "ctrl-l", "ctrl-v")
                    mark = u.mark()
                    m = len(trace)
                    u.keys("ret")
                    require(event(m, "ready", 16), "limit at " + str(n))
                    u.until("finished 10.0.2.2", mark, 17)
                    u.wait(0.6)
                    if n in (4, 8, 10, 12, 13, 14):
                        measure(mode, n)

                def denied(caption, loads):
                    mark = u.mark()
                    u.keys("ctrl-t")
                    u.until(r"\[slots\] refused page at capacity=14", mark, 5)
                    u.wait(0.56)
                    u.shot(caption)
                    require(Voyage.hit == loads, "a refused page sent a request")

                denied("extra", 14)
                u.keys("ctrl-tab")
                u.wait(1.1)
                for _ in range(2):
                    u.keys("ctrl-w")
                    u.wait(0.95)
                u.shot("twelve")
                # A real page in each freed slot; the private log deliberately
                # has no URL or navigation details. Use the test server beacon.
                u.keys("ctrl-shift-n")
                u.wait(0.91)
                u.keys("ctrl-l")
                u.type(HOME)
                m = len(trace)
                u.keys("ret")
                require(event(m, "ready", 32) == [1, 0], "private slot")
                u.wait(1)
                u.shot("private")
                u.keys("f1")
                u.wait(0.91)
                mark = u.mark()
                m = len(trace)
                u.click(54, 318)
                u.until(r"finished 10.0.2.2 .*app=\d+", mark, 38)
                require(event(m, "ready", 12) == [1, 0], "app slot")
                u.wait(1)
                u.shot("app")
                u.keys("f1")
                u.wait(0.97)
                denied("mixed-extra", 16)
                measure("mixed", 14)
                print(
                    "PASS 12 ordinary + 1 private + 1 app; page 15 denied both times",
                    flush=True,
                )
                for j in range(3):
                    u.keys("alt-f4")
                    u.wait(1.85)
                u.wait(6)
                u.shot("closed")
                u.power()
            else:
                for n in range(2, total + 1):
                    m = len(trace)
                    mark = u.mark()
                    button = time.monotonic()
                    u.keys("ret")
                    ready = event(m, "ready", 14)
                    require(ready and ready[0] == n, "navigate " + str(n))
                    interval(n, button)
                    u.until("finished 10.0.2.2", mark, 15)
                    u.wait(0.09)
                    if n % 10 == 0:
                        (out / "onload.json").write_text(json.dumps(visits, indent=2))
                    if n in (15, 49, 50, 51, 75, 100, 149, 150, 151, 300):
                        measure(mode, n)
                (out / "onload.json").write_text(json.dumps(visits, indent=2))
                if mode == "history":
                    for i in range(4):
                        measure("heap", 100, "l")
                    measure("end", 100)
                u.keys("ctrl-h")
                u.wait(0.7)
                u.shot("list")
                u.keys("esc")
                u.power()
        srv.shutdown()
    tree = inspect(out / "test.vdi")[2]
    # Resource hints can outnumber history rows even under Cache-Control:no-store.
    # Inspect metadata only; do not export any request keys or cookie contents.
    sub = [v for k, v in tree.files.items() if b"/SubResources/" in k and v]
    details = dict(
        entries=len(tree.files),
        subresources=len(sub),
        meta_bytes=sum(map(len, sub)),
        cookies=K + b"Profile/Cookies.sqlite" in tree.files,
        hsts=K + b"Profile/Cache/hsts-storage.sqlite" in tree.files,
    )
    print("resource records", details)
    (out / "audit.json").write_text(json.dumps(details, indent=2))
    if "http-cache=volatile" in (out / "serial.log").read_text(errors="replace"):
        require(
            not sub and details["cookies"] and details["hsts"],
            "HTTP cache vs durable storage",
        )
    size = len(checked(tree, "History")) if K + b"History" in tree.files else 0
    expected = {"long": 150, "history": 100, "off": 0, "same": 1, "tabs": 1}[mode]
    print(mode, "real loads", Voyage.hit, "history bytes excluding CRC", size)
    require(size == 2304 * expected, "wrong history size")
    if mode == "long":

        def check_order(tree):
            # 24-byte record header, title (150), UTF-8 URI (2050), folder (80).
            data = checked(tree, "History")
            paths = [
                data[i + 174 : i + 2224].split(b"\0", 1)[0].decode()
                for i in range(0, len(data), 2304)
            ]
            require(
                paths == [HOME + str(n) for n in range(300, 150, -1)],
                "retained history order",
            )
            print("Verified history 300..151, newest first; no duplicates or holes.")

        check_order(tree)
        # Restart offline, display Ctrl+H, close without navigating, inspect again.
        with VM(out / "test.vdi", out / "restart", net=False, ram=1100) as u:
            u.keys("f1")
            u.wait(0.85)
            u.keys("ctrl-h")
            u.wait(1.2)
            u.shot("history")
            u.keys("esc")
            u.wait(0.55)
            u.power()
        check_order(inspect(out / "restart/test.vdi")[2])
    require(Voyage.hit == (16 if mode == "tabs" else total), "load count")


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("image", type=P)
    ap.add_argument("out", type=P)
    ap.add_argument("mode", choices=["long", "history", "tabs", "same", "off"])
    run(**vars(ap.parse_args()))
