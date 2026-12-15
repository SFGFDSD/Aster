#!/usr/bin/env python3
"""Use real guest tab pixels and a temporary loopback fixture, not JS return values.
The colour is present only in the linked PNG. Each path must be visited once;
no script has access to Aster, and the harness never injects any page data.
"""

from contextlib import ExitStack
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
import io
import json
import sys
import threading
import time

from PIL import Image

from driver import VM, require
from journey import checked, inspect

PORTS = (8765, 8765, 8766, 8765, 8766, 8765, 8766, 8765, 8766)
COLORS = (
    (243, 89, 20),
    (20, 218, 107),
    (211, 50, 237),
    (245, 195, 23),
    (38, 198, 244),
    None,
    (224, 36, 128),
    (83, 226, 27),
    (244, 37, 38),
)
PAGES = [f"http://10.0.2.2:{port}/{i}" for i, port in enumerate(PORTS)]


def icon(rgb):
    b = io.BytesIO()
    Image.new("RGB", (64, 64), rgb).save(b, "PNG")
    return b.getvalue()


def page(i):
    href = f"/art{i}.png" if COLORS[i] else "data:,"
    destination = PAGES[i + 1] if i not in (6, 8) else ""
    html = f'''<!doctype html><meta charset=utf-8><title>岛屿 {i + 1}</title>
    <link rel="icon" href="{href}">
    <style>body{{background:#0c1826;color:#dfeeff;font:21px sans-serif;margin:50px}}</style>
    <h1>岛屿 {i + 1}</h1><p>按回车到下一页</p><script>
    const next="{destination}";
    onkeydown=e=>{{if(next&&e.key==='Enter') location.href=next}};
    onload=()=>{{ const bad=window.webkit?.messageHandlers?.board ||
      window.webkit?.messageHandlers?.rightClick || typeof window.DarkReader!=='undefined';
      fetch(bad?'/unexpected':'/ready{i}',{{cache:'no-store'}})}}
    </script>'''
    return html.encode()


class Pier(BaseHTTPRequestHandler):
    def log_message(self, *_):
        pass

    def do_GET(self):
        code, data, mime = 404, b"", "text/plain"
        for i, port in enumerate(PORTS):
            if self.server.server_port != port:
                continue
            if self.path == f"/{i}":
                self.server.html.append(i)
                code, data, mime = 200, page(i), "text/html; charset=utf-8"
            elif self.path == f"/art{i}.png" and COLORS[i]:
                self.server.art.append(i)
                code, data, mime = 200, icon(COLORS[i]), "image/png"
            elif self.path == f"/ready{i}":
                self.server.ready.append(i)
                code = 204
        if self.path == "/unexpected":
            self.server.unexpected = True
        self.send_response(code)
        self.send_header("Content-Type", mime)
        self.send_header("Content-Length", str(len(data)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(data)


def counts(u, name):
    u.shot(name)
    with Image.open(u.dir / (name + ".png")) as source:
        patch = source.convert("RGB").crop((120, 46, 416, 163))
        hist = {v: n for n, v in patch.getcolors(296 * 117)}
    return [hist.get(v, 0) if v else 0 for v in COLORS]


def check(u, trials, i, servers, restore=False):
    srv = servers[PORTS[i]]
    end = time.monotonic() + 22
    while i not in srv.ready:
        require(not srv.unexpected, "unexpected interface in page")
        require(time.monotonic() < end, "no page signal")
        u.wait(0.1)
    u.wait(1.5 if not COLORS[i] else 0.6)
    key = "restored" if restore else f"page-{i + 1}"
    hits = counts(u, key)
    # A browser-generated 16 x 16 picture has a solid centre. Private windows
    # may overlap the ordinary one. The underlying ordinary badge is allowed.
    while COLORS[i] and hits[i] < 100 and time.monotonic() < end:
        u.wait(0.25)
        hits = counts(u, key)
    require(srv.html.count(i) == srv.ready.count(i) == 1, "extra visit")
    if COLORS[i]:
        require(i in srv.art and hits[i] >= 100, "missing tab badge")
    allowed = (i, 6) if i >= 7 else (i,)
    require(all(v < 10 for j, v in enumerate(hits) if j not in allowed), "old badge")
    if not COLORS[i]:
        require(not any(hits), "fallback retains icon")
    row = dict(
        stage=key, port=PORTS[i], private=i >= 7, pixels=hits[i], png=srv.art.count(i)
    )
    print(row, flush=True)
    trials.append(row)
    (u.dir / "badges.json").write_text(json.dumps(trials, indent=2))


def start(u, i):
    u.keys("ctrl-l")
    u.type(PAGES[i])
    u.keys("ret")


def run(disk, folder):
    with ExitStack() as stack:
        servers = {}
        for port in sorted(set(PORTS)):
            srv = stack.enter_context(ThreadingHTTPServer(("127.0.0.1", port), Pier))
            srv.html, srv.ready, srv.art, srv.unexpected = [], [], [], False
            threading.Thread(target=srv.serve_forever, daemon=True).start()
            stack.callback(srv.shutdown)
            servers[port] = srv
        trials = []
        with VM(disk, folder, net=True, ram=1380) as u:
            u.keys("f1")
            u.wait(0.9)
            for i in range(9):
                if i == 7:
                    u.keys("ctrl-shift-n")
                    u.wait(1)
                if i in (0, 7):
                    start(u, i)
                else:
                    u.keys("ret")
                check(u, trials, i, servers)
            u.keys("alt-f4")
            u.wait(1.1)
            check(u, trials, 6, servers, restore=True)
            u.keys("alt-f4")
            u.wait(1.2)
            u.power()
        for srv in servers.values():
            require(not srv.unexpected, "page saw an internal channel")
    tree = inspect(folder / "test.vdi")[2]
    history = checked(tree, "History")
    require(tree.checked and len(history) == 7 * 2304, "ordinary history size")
    paths = [
        history[j + 174 : j + 2224].split(b"\0", 1)[0]
        for j in range(0, len(history), 2304)
    ]
    require(
        paths == [s.encode() for s in reversed(PAGES[:7])], "ordinary / private history"
    )
    print(
        "PASS visible site icons, fallback, private pair, restored ordinary tab and seven records"
    )


if __name__ == "__main__":
    require(len(sys.argv) == 3, "use: tab_art.py UNUSED_IMAGE NEW_DIR")
    run(*map(Path, sys.argv[1:]))
