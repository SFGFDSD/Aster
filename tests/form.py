#!/usr/bin/env python3
"""Real WebKit HTML multipart POST, bounded test data, loopback only.
Use a disposable clean VM in a separate network namespace with only lo up.
No outside URL, test hook, file dialog API, or personal data.
"""

from email import policy
from email.parser import BytesParser
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
import argparse, hashlib, json, subprocess, sys, threading
from driver import VM, require, sha
from journey import R, DOCS, inspect, snap
from sample import create

STYLE = """<!doctype html><html lang="zh-CN"><meta charset="utf-8"><title>灯廊 · 收件台</title>
<style>body{background:#112234;color:#eee;margin:0;padding:54px 60px;font:18px/1.65 sans-serif}
header{height:40px;color:#9fe6c6;font-weight:bold;letter-spacing:2px;font-size:15px}
label{display:block;width:220px;height:54px;text-align:center;color:#102636;background:#c6f991;
font-weight:bold;line-height:54px;border-radius:8px;cursor:pointer}p{color:#b3cada}
h1{margin:10px 0 22px;font-size:38px}pre{color:#aeedd6;font:17px/2 monospace}</style>
<header>ASTER　/　灯廊收件台　　回环测试</header>"""
FORM = (STYLE + """<form method="post" action="/receive" enctype="multipart/form-data">
<label for="photos">选择样图并发送</label>
<input id="photos" style="position:absolute;left:-600px" type="file" name="light" multiple
accept="image/jpeg" onchange="if(this.files.length)this.form.submit()"></form>
<p>仅用灯廊里的 2.jpg 和 10.jpg。确认后发送至隔离的本地测试服务，不访问外网。</p>""").encode()


def serve(ref):
    class Station(BaseHTTPRequestHandler):
        posts = []
        completed = threading.Event()
        visited = threading.Event()

        def log_message(self, fmt, *args):
            pass

        def reply(self, value, code=200):
            self.send_response(code)
            self.send_header("Content-Type", "text/html; charset=UTF-8")
            self.send_header("Cache-Control", "no-store")
            self.send_header("Content-Length", str(len(value)))
            self.end_headers()
            self.wfile.write(value)

        def do_GET(self):
            if self.path != "/":
                return self.reply(b"", 404)
            self.visited.set()
            self.reply(FORM)

        def do_POST(self):
            self.posts.append(None)
            self.connection.settimeout(8)
            h = self.headers.get("Content-Type", "")
            n = int(self.headers.get("Content-Length", "0"))
            if (
                self.path != "/receive"
                or not 1 <= n <= 50000
                or len(h) > 300
                or not h.startswith("multipart/form-data; boundary=")
                or "\r" in h
                or "\n" in h
            ):
                return self.reply(b"wrong request", 400)
            data = self.rfile.read(n)
            msg = BytesParser(policy=policy.default).parsebytes(
                ("Content-Type: " + h + "\r\n\r\n").encode("ascii") + data
            )
            files = [
                (
                    part.get_param("name", header="Content-Disposition"),
                    part.get_filename(),
                    part.get_content_type(),
                    part.get_payload(decode=True),
                )
                for part in msg.iter_parts()
            ]
            if msg.defects or files != ref or len(data) != n:
                return self.reply(b"wrong parts", 400)
            rows = [
                dict(name=name, mime=mt, bytes=len(body), sha256=hashlib.sha256(body).hexdigest())
                for field, name, mt, body in files
            ]
            self.posts[-1] = dict(
                method="POST", type="multipart/form-data", body_bytes=n, parts=rows
            )
            lines = "".join(
                f"{r['name']:<10} {r['bytes']} B    SHA-256  {r['sha256']}\n" for r in rows
            )
            self.reply(
                (
                    STYLE
                    + "<h1>收到两张，原件逐字节相同。</h1><pre>"
                    + lines
                    + "</pre><p>只收到一次 POST，两个同名表单字段，顺序与选择器一致。</p>"
                ).encode()
            )
            self.completed.set()

    return Station


def run(image, out, pace):
    h = sha(image)
    out.mkdir(mode=0o700)
    photos = create(out / "demo") / "图 片"
    wanted = [
        ("light", name, "image/jpeg", (photos / name).read_bytes()) for name in ("2.jpg", "10.jpg")
    ]
    require([len(x[-1]) for x in wanted] == [11581, 11848], "different fixtures")
    subprocess.run(
        [sys.executable, R / "tools/transfer.py", "import", image, out / "input", photos],
        check=True,
    )
    (disk,) = (out / "input").glob("*.vdi")
    initial = inspect(disk)[2]
    Station = serve(wanted)
    with ThreadingHTTPServer(("127.0.0.1", 0), Station) as server:
        site = f"http://10.0.2.2:{server.server_port}/"
        t = threading.Thread(target=server.serve_forever, daemon=True)
        t.start()
        try:
            with VM(disk, out / "run", net=True, ram=1056, pace=pace) as u:
                u.until("IPv4 10.0.2.15")
                u.keys("f1")
                u.wait(0.7)
                u.keys("ctrl-l")
                u.type(site)
                m = u.mark()
                u.keys("ret")
                u.until("finished 10.0.2.2 win=0", m, 64)
                require(Station.visited.is_set(), "no guest HTTP request")
                snap(u, "visit", 0.85)
                for cancel in (True, False):
                    m = u.mark()
                    u.click(264, 258)
                    u.until(r"\[picker\] open win=0 multiple=1", m, 9)
                    u.wait(0.6)
                    if cancel:
                        u.keys("esc")
                        u.until("cancelled count=0", m, 6)
                        snap(u, "cancel")
                        require(not Station.posts, "cancel sent a request")
                        continue
                    u.click(244, 288)
                    u.wait(0.4)
                    u.click(441, 269)
                    u.wait(0.35)
                    u.click(439, 305)
                    u.click(439, 340)
                    snap(u, "two")
                    u.keys("ret")
                    u.until("submitted count=2", m, 9)
                    snap(u, "sending", 1.0)
                    require(Station.completed.wait(16), "no verified multipart response")
                    u.until("finished 10.0.2.2 win=0", m, 42)
                    snap(u, "received", 1.14)
                u.power()
        finally:
            server.shutdown()
            t.join(5)
    require(len(Station.posts) == 1 and Station.posts[0], "expected exactly one successful POST")
    after = inspect(out / "run/test.vdi")[2]
    require(sha(image) == h, "original changed")
    for k, v in initial.files.items():
        if k.startswith(DOCS + b"Inbox/"):
            require(after.files[k] == v and after.attrs[k] == initial.attrs[k], "fixture changed")
    report = json.dumps(Station.posts, indent=2) + "\n"
    (out / "received.json").write_text(report)
    print(
        report,
        "PASS cancel: zero POST. Confirm: one multipart POST, both JPEG bodies and original order verified.",
    )


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("image", type=Path)
    p.add_argument("out", type=Path)
    p.add_argument("--pace", type=float, default=1)
    run(**vars(p.parse_args()))
