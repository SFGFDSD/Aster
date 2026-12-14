#!/usr/bin/env python3
"""Exercise disclosures in the ordinary profile. Rewriting is done by the
controlled page after a *verified* empty read. Count actual popup requests,
not just settings-file changes. No real site or personal values.
"""

from ordinary import *
import ordinary
from journey import checked

PAGE = """<!doctype html><meta charset=utf-8><title>回写校验</title>
<style>body{background:#eaf2fc;color:#102438;font:20px sans-serif;margin:52px}p{font-size:16px}</style>
<h1>本机资料 · 回写与弹窗测试</h1><p>只报告键是否存在。R 检查 W 写回 P 连续请求两个弹窗</p><output></output>
<script>
const report=(...t)=>{document.querySelector('output').textContent=t.join(' / ');fetch('/trace?'+encodeURIComponent(JSON.stringify(t)),{cache:'no-store'})};
const key='回写校验';const read=()=>report('read',+localStorage.getItem(key));
onkeydown=e=>{if(e.key=='r')read();if(e.key=='w'){localStorage.setItem(key,'1');read()}
if(e.key=='p'){setTimeout(()=>{report('attempt',1);window.open('/popup1')},2250);setTimeout(()=>{report('attempt',2);window.open('/popup2')},4900)}};
read();</script>"""


class Replay(Local):
    def do_GET(self):
        if self.path in ["/popup1", "/popup2"]:
            trace.append(["popup", self.path])
            print("popup navigation", self.path, flush=True)
            self.send_response(200)
            b = b"<!doctype html><title>One popup</title><p>One automatic request.</p>"
            self.send_header("Content-Length", str(len(b)))
            self.send_header("Content-Type", "text/html")
            self.end_headers()
            self.wfile.write(b)
            return
        super().do_GET()


def run(img, where):
    ordinary.page = PAGE
    with ThreadingHTTPServer(("127.0.0.1", 8765), Replay) as srv:
        threading.Thread(target=srv.serve_forever, daemon=True).start()
        with VM(P(img), where, net=True, ram=1536) as u:

            def tap(x, y, shot=None):
                u.click(x, y)
                u.wait(0.64)
                if shot:
                    u.shot(shot)

            def panel():
                tap(254, 105)
                m = u.mark()
                tap(377, 262)
                u.until(r"\[vault\] sources=.*exact=1 .*error=0", m)
                u.wait(0.6)

            u.keys("f1")
            u.wait(0.8)
            require(read(u, open_url(u)) == [0], "empty start")
            require(command(u, "w") == [1], "initial write")
            panel()
            tap(705, 321, "keys")
            tap(563, 278, "meta")
            u.keys("esc")
            u.wait(0.5)
            tap(997, 279, "item")
            m = u.mark()
            u.keys("ret")
            u.until(r"\[vault\] scope=1 type=1 remaining=0 verified=1", m)
            u.wait(0.71)
            u.shot("no-records")
            u.keys("alt-f4")
            u.wait(0.92)
            require(command(u, "r") == [0], "did not clear")
            require(command(u, "w") == [1], "write after clear")
            m = u.mark()
            panel()
            u.until(r"\[vault\] reappeared after empty read", m)
            u.shot("rewritten")
            tap(459, 609, "permissions")
            m = u.mark()
            tap(642, 361, "one")
            u.until(r"\[rules\] automatic popup=2", m)
            u.keys("alt-f4")
            u.wait(0.9)
            start = len(trace)
            u.keys("p")
            u.wait(10)
            u.shot("first-popup")
            got = trace[start:]
            print("events", got)
            require(
                [r for r in got if r[0] == "attempt"] == [["attempt", 1], ["attempt", 2]], "two attempts"
            )
            require([r for r in got if r[0] == "popup"] == [["popup", "/popup1"]], "not exactly one")
            require(u.text()[m:].count("[rules] used one automatic popup") == 1, "consumption")
            u.power()
        srv.shutdown()
    (P(where) / "observed.json").write_text(json.dumps(trace, indent=1))
    f = inspect(P(where) / "test.vdi")[2].files.get(K + b"Popups", b"")
    require(not any(f[:-4]), "one-off became permanent")


if __name__ == "__main__":
    run(*sys.argv[1:3])
