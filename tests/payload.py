#!/usr/bin/env python3
"""Real guest downloads, including synchronous/delayed and immediate URL.revokeObjectURL.
Run: python3 tests/payload.py Aster.vdi NEW_DIR. No fixture code in the browser build.
"""

from ordinary import *
from transfer import DOCS
from driver import require

body = "Aster offline 123"
source = """<!doctype html><meta charset="utf-8"><title>下载与导出</title>
<style>body{background:#edf4ff;margin:40px;font:18px sans-serif}a,button{font:inherit;box-sizing:border-box;display:block;width:490px;height:60px;line-height:58px;text-align:center;border:0;background:#1b324b;color:white;margin-bottom:15px;border-radius:11px}</style>
<a href="/server.txt" download="server.txt">普通文件</a><button onclick="save('editor.txt',10000)">编辑器 · 稍后释放 Blob</button>
<button onclick="setTimeout(()=>save('desk.txt',0),1350)">桌面 · 异步读取并立即释放 Blob</button>
<a href="data:text/plain;charset=utf-8,Aster%20offline%20123" download="data.txt">Data URL</a>
<button onclick="setTimeout(()=>{save('once.txt',0);setTimeout(()=>save('twice.txt',0),620)},1220)">一个手势触发两次异步点击</button>
<button onclick="setTimeout(()=>{save('first.txt',0);save('second.txt',0)},100)">同一回调触发两次</button>
<script>function save(name,t){let a=document.createElement('a'),p=URL.createObjectURL(new Blob(['Aster offline 123'],{type:'text/plain'}));a.download=name;a.href=p;document.body.append(a);a.click();a.remove();if(t)setTimeout(()=>URL.revokeObjectURL(p),t);else URL.revokeObjectURL(p)}
setTimeout(()=>save('unsolicited.txt',0),400)</script>"""


class Downloads(BaseHTTPRequestHandler):
    def do_GET(self):
        attachment = self.path == "/server.txt"
        data = (body if attachment else source if self.path == "/" else "").encode()
        self.send_response(200 if data else 404)
        self.send_header(
            "Content-Type", "application/octet-stream" if attachment else "text/html;charset=utf-8"
        )
        self.send_header("Content-Length", str(len(data)))
        if attachment:
            self.send_header("Content-Disposition", 'attachment; filename="server.txt"')
        self.end_headers()
        self.wfile.write(data)

    def log_message(self, *args):
        pass


def run(img, where):
    w = P(where)
    with ThreadingHTTPServer(("127.0.0.1", 8765), Downloads) as srv:
        threading.Thread(target=srv.serve_forever, daemon=True).start()
        with VM(P(img), where, ram=1490, net=True) as u:
            u.keys("f1")
            u.wait(0.7)
            u.keys("ctrl-l")
            u.type(HOME)
            u.keys("ret")
            u.until("finished 10.0.2.2", limit=28)
            u.wait(1.45)
            u.shot("unattended")
            for i, name in enumerate(("server", "editor", "desk", "data", "once", "first")):
                m = u.mark()
                u.click(306, 199 + i * 75)
                u.wait(3.35)
                u.shot(name)
                print(
                    name,
                    [s for s in u.text()[m:].splitlines() if s.startswith(("[payload]", "[download]"))],
                )
            u.keys("ctrl-j")
            u.wait(0.65)
            u.shot("downloads")
            u.keys("esc")
            u.power()
        srv.shutdown()
    result = {
        k.split(b"/")[-1].decode(): b
        for k, b in inspect(w / "test.vdi")[2].files.items()
        if k.startswith(DOCS + b"Downloads/")
    }
    print("saved", list(result), "expected", hashlib.sha256(body.encode()).hexdigest())
    require(
        result
        == {name + ".txt": body.encode() for name in ("server", "editor", "desk", "data", "once", "first")},
        "one file per action; byte-for-byte",
    )


if __name__ == "__main__":
    run(*sys.argv[1:])
