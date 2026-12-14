#!/usr/bin/env python3
"""20 actual opens, edits, durable IndexedDB transactions, scrolls and closes.
Only the guest can advance the journal. No hooks into the local Board. Use a
clean disk and the default 1280x800 density. User-net visits loopback only.
"""

from pathlib import Path
from contextlib import contextmanager, suppress
import io
import sys
import time
import threading
import json
import re
from http.server import ThreadingHTTPServer, BaseHTTPRequestHandler
from PIL import Image, ImageDraw
from driver import VM, require, sha
from reader import setting, close
from journey import inspect, checked

HTML = Path(__file__).with_name("passage.html").read_bytes()
SRC = "http://10.0.2.2:8765/"
rows = []
images = []


def slide(i):
    im = Image.new("RGB", (384, 172))
    draw = ImageDraw.Draw(im)
    for y in range(172):
        draw.line((0, y, 384, y), (36 + 9 * i + y // 3, 70 + y // 2, 130 + i * 6 + y // 6))
    x0 = 90 + i * 16
    draw.ellipse((x0, 24, x0 + 58, 82), fill="#ffdfab")
    for j in (0, 1, 2):
        draw.polygon(
            [(0, 172)]
            + [(x, 47 + 26 * j + (i * 13 + x // 3 + 9 * j) % 31) for x in range(0, 385, 48)]
            + [(384, 172)],
            fill=("#45657e", "#294959", "#0d283d")[j],
        )
    out = io.BytesIO()
    im.save(out, "PNG")
    return out.getvalue()


class Ferry(BaseHTTPRequestHandler):
    count = 0

    def log_message(self, *_):
        pass

    def respond(self, mime, data):
        self.send_response(200)
        self.send_header("Content-Type", mime)
        self.send_header("Cache-Control", "no-store")
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        img = re.fullmatch(r"/isle/([0-9]{1,2})\.png", self.path)
        if self.path == "/":
            Ferry.count += 1
            self.respond("text/html; charset=utf-8", HTML.replace(b"SEQ", str(Ferry.count).encode()))
        elif img and int(img[1]) < len(images):
            self.respond("image/png", images[int(img[1])])
        else:
            self.send_error(404)

    def do_POST(self):
        size = int(self.headers.get("Content-Length", "0"))
        if not (self.path == "/sample" and 0 < size <= 1000):
            self.send_error(404)
            return
        item = json.loads(self.rfile.read(size))
        self.respond("text/plain", b"ok")
        rows.append(item)


def wait(n, phase, seconds):
    until = time.monotonic() + seconds
    while time.monotonic() < until:
        for r in rows:
            if r["t"] != n:
                continue
            require(not r["phase"].startswith("fail"), r["phase"])
            if r["phase"] == phase:
                return r
        time.sleep(0.09)
    raise TimeoutError(f"{n} {phase}")


def stats(u):
    samples = re.findall(
        r"\[sample\] (\d+) ms, (\d+) MiB free, .*?paints (\d+) processes (\d+) tasks (\d+) fds (\d+)",
        u.text(),
    )
    require(samples, "samples")
    return dict(zip(("ms", "free_MiB", "paints", "processes", "tasks", "fds"), map(int, samples[-1])))


@contextmanager
def preserve_failure(u, folder):
    # The page, inputs and storage contain fixed fixtures only. Never replay
    # an input silently or advance the round on a timeout.
    try:
        yield
    except Exception:
        (folder / "partial.json").write_text(json.dumps(rows, indent=2))
        with suppress(Exception):
            u.shot("interrupted")
        raise


def trial(image, folder):
    folder.mkdir(mode=0o700)
    origin = sha(image)
    seed = image
    images[:] = [slide(i) for i in range(12)]
    Ferry.count = 0
    rows.clear()
    report = []
    with ThreadingHTTPServer(("127.0.0.1", 8765), Ferry) as srv:
        threading.Thread(target=srv.serve_forever, daemon=True).start()
        for boot in ("run", "cold"):
            out = folder / boot
            with VM(seed, out, net=True, ram=1380) as u, preserve_failure(u, folder):
                if boot == "run":
                    setting(u, (982, 388), (986, 473), (974, 555))
                    u.until("dynamic=2 filter=2 text=1", limit=8)
                else:
                    u.until("dynamic=2 filter=2 text=1", limit=5)
                u.keys("f1")
                u.wait(1.14)
                u.move(693, 460)
                u.keys("ctrl-t", "ctrl-l")
                u.type(SRC)
                u.keys("ctrl-a", "ctrl-c")
                for n in range(1, 21) if boot == "run" else [21]:
                    start = u.seconds()
                    if n not in (1, 21):
                        u.keys("ctrl-t", "ctrl-l", "ctrl-v")
                    u.keys("ret")
                    r = wait(n, "ready", 39)
                    require(
                        r["prior"] == r["stored"] == n - 1 and r["images"] == 12 and r["paragraphs"] == 96,
                        "state and images",
                    )
                    require(
                        r["bytes"] == 8 << 20
                        and r["ink"] == 255
                        and r["dark"]
                        and not r["bridge"]
                        and r["scope"] == "undefined",
                        "styles, canvas, heap and isolated world",
                    )
                    entry = dict(n=n, load_s=round(u.seconds() - start, 3))
                    u.wait(0.31)
                    if n in (1, 10, 20, 21):
                        u.shot("open-" + str(n))
                    if boot == "run":
                        e = u.seconds()
                        u.type("log")
                        require(wait(n, "saved", 17)["length"] == 3, "editor")
                        entry["edit_and_commit_s"] = round(u.seconds() - e, 3)
                        # HMP mouse_move on this QEMU/PS2 path: +1 is towards
                        # the top (DOM deltaY -69). Confirm both wheel input
                        # and actual forward displacement, not a repaint.
                        u.wheel(-1)
                        u.wheel(-1)
                        scroll = wait(n, "scroll", 8)
                        require(scroll["dy"] > 0 and scroll["top"] >= 22, "wheel direction")
                        entry["first_scroll_px"] = scroll["top"]
                        if n in (1, 10, 20):
                            u.shot("scrolled-" + str(n))
                    u.keys("ctrl-w")
                    u.wait(0.72)
                    entry["cycle_s"] = round(u.seconds() - start, 3)
                    entry["last_periodic_sample"] = stats(u)
                    report.append(entry)
                    print(entry, flush=True)
                    (folder / "rounds.json").write_text(json.dumps(report, indent=2))
                    (folder / "journal.json").write_text(json.dumps(rows, indent=2))
                close(u)
                if boot == "run":
                    idle = [stats(u)]
                    u.wait(60)
                    idle.append(stats(u))
                    (folder / "idle.json").write_text(json.dumps(idle, indent=2))
                    u.shot("rest")
                    print("idle", idle, flush=True)
                u.power()
            seed = out / "test.vdi"
            tree = inspect(seed)[2]
            require(tree.checked and len(checked(tree, "History")) == 2304, "history deduplication")
        srv.shutdown()
    require(origin == sha(image) and Ferry.count == 21, "unexpected load or input change")
    print("PASS twenty edits, scrolls and closes plus a cold read")


if __name__ == "__main__":
    trial(*map(Path, sys.argv[1:]))
