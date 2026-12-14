#!/usr/bin/env python3
"""Offline playback of an independently supplied, digest-checked web desktop.

The guest sees only the local fixture. The observer records coordinates,
preventDefault, counts, selection lengths and the type of trusted pointer
events. No access to clipboard contents. Use only clean cloned test media.
"""

from ordinary import *
from downloads import visit
from driver import sha
from pair import ORIGINAL
import ordinary

PROBE = """<meta http-equiv="Content-Security-Policy" content="default-src 'self' data: blob: 'unsafe-inline' 'unsafe-eval';connect-src 'self' data: blob:"><script>
(()=>{const send=(...a)=>fetch('/trace?'+encodeURIComponent(JSON.stringify(a)),{cache:'no-store'});
addEventListener('load',()=>{
 const n=document.createElement('input');n.style='position:fixed;z-index:2000000;right:60px;bottom:72px;width:232px;padding:8px;background:#fcf5ec;color:#333;user-select:text';n.placeholder='Test field';document.body.append(n);
 n.oninput=()=>send('length',n.value.length);n.oncopy=()=>send('copy',n.selectionEnd-n.selectionStart);
 const timer=setInterval(()=>{if(!document.querySelector('.desktop-icon'))return;clearInterval(timer);let r=n.getBoundingClientRect();send('ready',Math.round(r.x+r.width/2),Math.round(r.y+r.height/2))},400);
});
for(const t of ['mousedown','mouseup'])addEventListener(t,e=>{if(e.button===2&&e.isTrusted)send(t,e.clientX,e.clientY)},true);
addEventListener('contextmenu',e=>setTimeout(()=>{const menu=document.getElementById('context-menu');send('ctx',e.clientX,e.clientY,e.defaultPrevented,!!(menu&&menu.offsetWidth&&menu.clientHeight),e.isTrusted)},220),true);
})();</script>"""


def run(image, dest, source):
    src = P(source)
    require(sha(src) == ORIGINAL, "use the reference HTML, not a live site")
    ordinary.page = src.read_text().replace("<head>", "<head>" + PROBE, 1)
    with ThreadingHTTPServer(("127.0.0.1", 8765), Local) as srv:
        threading.Thread(target=srv.serve_forever, daemon=True).start()
        with VM(P(image), dest, net=True, ram=1660) as u:

            def start(m):
                v = event(m, "ready", 25)
                require(len(v) == 2, "desktop did not start")
                u.wait(2.2)
                return v

            def test(name, point=(470, 146), fallback=False):
                x, y = point
                start = len(trace)
                log = u.mark()
                u.move(x + dx, y + dy)
                u.send("mouse_button 2")
                u.wait(0.36)
                u.shot(name + "-down")
                require("[context]" not in u.text()[log:], "opened on down")
                u.send("mouse_button 0")
                u.wait(0.2)
                u.shot(name + "-up")
                a = event(start, "ctx", 7)
                u.wait(0.95)
                u.shot(name)
                events = trace[start:]
                seen = u.text()[log:].count("[context]")
                print("menu", name, "browser", seen, "DOM", a, flush=True)
                require(
                    a and a[4] and a[:2] == [x, y] and a[2] == (not fallback) and (a[3] or fallback),
                    "page ownership",
                )
                require(seen == int(fallback), "duplicate or missing native menu")
                for t in ["mousedown", "mouseup", "ctx"]:
                    require(
                        len([r for r in events if r[0] == t and r[1:3] == [x, y]]) == 1,
                        "event routing: " + t,
                    )
                if fallback:
                    u.keys("esc")
                    u.wait(0.4)
                u.click(dx + 812, dy + 106)
                u.wait(0.53)

            def paste():
                u.click(dx + field[0], dy + field[1])
                mark = len(trace)
                u.keys("ctrl-v")
                require(event(mark, "length", 6) == [11], "native clipboard did not reach page")
                u.wait(0.5)

            dx, dy = 93, 129
            u.keys("f1")
            u.wait(0.95)
            visit(u)
            field = start(0)
            test("empty")
            u.keys("f3")
            u.wait(0.85)
            u.type("words.txt")
            u.keys("tab")
            u.type("a few words")
            u.keys("ctrl-s", "ctrl-a")
            u.wait(0.57)
            u.shot("without-copy")
            u.keys("alt-tab")
            u.wait(0.8)
            test("selected")
            u.keys("f3")
            u.wait(0.8)
            u.keys("ctrl-a", "ctrl-c")
            u.wait(0.66)
            u.shot("copied")
            u.keys("alt-tab")
            u.wait(0.7)
            test("notes")
            paste()
            u.shot("pasted")
            m = len(trace)
            u.keys("ctrl-a", "ctrl-c")
            require(event(m, "copy", 7) == [11], "selection")
            test("web")
            test("cleared")
            test("edit", field, True)
            u.keys("ctrl-shift-a")
            u.wait(1.8)
            u.shot("add")
            u.keys("ret")
            u.wait(2.2)
            u.click(31, 772)
            u.wait(0.7)
            u.shot("shelf")
            m = len(trace)
            u.click(84, 406)
            field = start(m)
            dx, dy = 116, 106
            u.shot("standalone")
            test("installed")
            paste()
            u.keys("ctrl-a", "ctrl-c")
            u.wait(0.65)
            test("app-copy")
            test("app-edit", field, True)
            u.keys("alt-f4")
            u.wait(2)
            u.power()
        srv.shutdown()
    (P(dest) / "trace.json").write_text(json.dumps(trace, indent=1))


if __name__ == "__main__":
    run(*sys.argv[1:])
