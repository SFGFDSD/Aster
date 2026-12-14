#!/usr/bin/env python3
"""1280x800 full boot, real WebKit context menu; no outside traffic.
Usage: python3 tests/context_link.py Aster.vdi NEW_DIR [--baseline].
The old build is expected to miss the new-tab request, never the window.
"""

import json
import sys
import threading
import time
import urllib.parse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from driver import VM, require

ROOT = "http://10.0.2.2:8765/"
PATH = "trip/day%201?where=31&order=b%2Fa#board"
PAGE = """<!doctype html><meta charset=utf-8><title>远行 · 路线索引</title>
<style>body{margin:45px;color:#eff4ff;background:#102441;font:20px sans-serif}a{display:block;width:480px;padding:28px;color:#ceefff;background:#284f73;border-radius:14px}</style>
<a href="trip/day%201?where=31&amp;order=b%2Fa#board">游记　/　查看第一天的路线</a>
<p>此页留在原处。目标应在另一个标签或窗口打开。</p>"""
DETAIL = """<!doctype html><meta charset=utf-8><title>第一天 · 游记</title><style>body{margin:52px;color:#1d304a;background:#eff5ff;font:20px sans-serif}</style>
<h2 id=board>第一天　/　抵达海岸</h2><p>已到达链接指定的页面。</p><code></code>"""
PROBE = """<script>
function seen(s){fetch('/seen?'+encodeURIComponent(s),{cache:'no-store'})}
let code=document.querySelector('code');if(code) code.textContent=location.href;
seen(location.href); addEventListener('keydown',e=>{if(e.key==='j')seen('key:'+location.href)})
</script>"""
# Only known synthetic locations are compared. Never serialize URLs.
EVENTS = {
    ROOT: "origin",
    ROOT + PATH: "destination",
    "key:" + ROOT: "key-origin",
    "key:" + ROOT + PATH: "key-destination",
}
log = []


class Local(BaseHTTPRequestHandler):
    def do_GET(self):
        data = b""
        ok = True
        if self.path.startswith("/seen?"):
            row = urllib.parse.unquote(self.path.split("?", 1)[1])
            log.append(EVENTS.get(row, "unexpected"))
            print(log[-1], flush=True)
        elif self.path in ("/", "/" + PATH.split("#")[0]):
            data = ((PAGE if self.path == "/" else DETAIL) + PROBE).encode()
        else:
            ok = False
        self.send_response(200 if ok else 404)
        self.send_header("Cache-Control", "no-store")
        self.send_header("Content-Type", "text/html; charset=UTF-8")
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def log_message(self, *args):
        pass


def saw(m, s, n=13):
    limit = time.monotonic() + n
    while time.monotonic() < limit:
        if EVENTS[s] in log[m:]:
            return True
        time.sleep(0.1)
    return False


def run(image, folder, legacy=False):
    results = {}
    log.clear()
    with ThreadingHTTPServer(("127.0.0.1", 8765), Local) as server:
        threading.Thread(target=server.serve_forever, daemon=True).start()
        with VM(Path(image), folder, net=True, ram=1580) as u:

            def source():
                u.wait(0.75)
                u.keys("ctrl-l")
                u.type(ROOT)
                m = len(log)
                u.keys("ret")
                require(saw(m, ROOT), "index")
                u.wait(0.8)

            def route(name, row):
                u.click(283, 232, 2)
                u.wait(0.75)
                u.shot(name + "-menu")
                m = len(log)
                u.click(380, 255 + 31 * row)
                ok = saw(m, ROOT + PATH, 6 if legacy else 16)
                u.wait(0.7)
                u.shot(name + "-target")
                if ok:
                    m = len(log)
                    u.keys("j")
                    ok = saw(m, "key:" + ROOT + PATH, 3)
                u.keys("ctrl-w" if row == 0 else "alt-f4")
                u.wait(0.8)
                m = len(log)
                u.keys("j")
                back = saw(m, "key:" + ROOT, 4)
                u.shot(name + "-source")
                print(name, "destination", ok, "original", back, flush=True)
                results[name] = [ok, back]

            u.keys("f1")
            source()
            route("tab", 0)
            route("window", 1)
            if not legacy:
                u.keys("ctrl-t")
                u.wait(0.7)
                u.shot("blank")
                u.keys("ctrl-w")
                u.wait(0.7)
                u.keys("ctrl-shift-n")
                source()
                route("private", 0)
                u.keys("alt-f4")
                u.wait(0.7)
            u.power()
        server.shutdown()
    (Path(folder) / "context-link.json").write_text(
        json.dumps(dict(results=results, events=log), indent=2)
    )
    require(results["window"] == [True, True], "window regression")
    require(results["tab"] == [not legacy, True], "tab target or original")
    if not legacy:
        require(results["private"] == [True, True], "private navigation")


if __name__ == "__main__":
    run(*sys.argv[1:3], legacy="--baseline" in sys.argv)
