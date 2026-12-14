#!/usr/bin/env python3
"""A downloaded HTML fixture is not part of the OS or of the source archive.
python3 tests/desktop_export.py Aster.vdi new_results /path/to/verified/index.html

Use a clean throwaway copy. Local HTTP only. Supply the matching, unmodified
24 CodeMirror 5.65.16 CDN resources in the sibling directory cm5/, in the
layout listed in tests/cm5.sha256. The test never downloads anything from
the Internet, and does not substitute the editor or its export handler. The observer creates the small
file, reports element rectangles, menu state and event types; the two actual
downloads must come from the site's own handlers and real guest input.
"""

from pathlib import Path as P
import time, sys, json, threading, hashlib, urllib.parse
from http.server import ThreadingHTTPServer, BaseHTTPRequestHandler
from driver import VM, require, sha
from journey import inspect, DOCS
from downloads import visit
from pair import ORIGINAL

PROBE = """<meta http-equiv="Content-Security-Policy" content="default-src 'self' data: blob: 'unsafe-inline' 'unsafe-eval';connect-src 'self' data: blob:"><script>
(()=>{let report=(...q)=>fetch('/r?'+encodeURIComponent(JSON.stringify(q)),{cache:'no-store'}).catch(()=>{});
let pos=n=>{let b=n.getBoundingClientRect();return [Math.round(b.x+b.width/2),Math.round(b.y+b.height/2)]};
let check=(nm,self)=>{let i=setInterval(()=>{let el=self();if(!el||!el.offsetWidth)return;clearInterval(i);setTimeout(()=>report(nm,...pos(el)),600)},430)};
addEventListener('error',e=>report('error',e.lineno));
addEventListener('load',()=>{let t=setInterval(()=>{try{if(!SYSTEM.fs||!SYSTEM.desktopPath||!document.querySelector('.desktop-icon'))return;clearInterval(t);
SYSTEM.fs.writeFile(SYSTEM.desktopPath+'/trial.md','Aster offline 123',e=>{report('fixture',!e);refreshDesktop()})}catch{}},500);
check('file',()=>document.querySelector('.desktop-icon[data-filename="trial.md"]'));
check('export',()=>document.querySelector('.editor-app .CodeMirror')&&document.querySelector('.edx button[data-r="export"]'));
check('device',()=>document.querySelector('.sys-dialog-radio input[value="device"]')?.closest('label'));
check('name',()=>document.querySelector('.sys-dialog-field[data-name="name"] input'));
check('ok',()=>document.querySelector('.sys-dialog-btn.primary[data-act="ok"]'));
});
document.addEventListener('contextmenu',e=>setTimeout(()=>report('ctx',e.defaultPrevented,...Array.from(document.querySelectorAll('#context-menu .context-item'),i=>[i.innerText.trim(),...pos(i)])),290),true);
})();</script>"""


def run(image, out, source):
    source = P(source)
    require(sha(source) == ORIGINAL, "wrong offline page")
    cdn = "https://cdnjs.cloudflare.com/ajax/libs/codemirror/5.65.16/"
    files = {}
    for line in P(__file__).with_name("cm5.sha256").read_text().splitlines():
        digest, name = line.split("  ")
        require(not P(name).is_absolute() and ".." not in P(name).parts, "invalid asset name")
        b = (source.parent / "cm5" / name).read_bytes()
        require(digest == hashlib.sha256(b).hexdigest(), "wrong CodeMirror resource: " + name)
        files["/cm/" + name] = b
    require(len(files) == 24, "CDN dependency count")
    page = source.read_text().replace(cdn, "/cm/", 1).replace("<head>", "<head>" + PROBE, 1).encode()
    events = []

    class Local(BaseHTTPRequestHandler):
        def do_GET(self):
            log = self.path.startswith("/r?")
            data = page if self.path == "/" else files.get(self.path, b"")
            mime = (
                "text/css"
                if self.path.endswith(".css")
                else "application/javascript"
                if self.path.endswith(".js")
                else "text/html"
            )
            if log:
                value = json.loads(urllib.parse.unquote(self.path.split("?", 1)[1]))
                events.append(value)
                print(value, flush=True)
            self.send_response(200 if log or data else 404)
            self.send_header("Content-Type", mime + "; charset=utf-8")
            self.send_header("Content-Length", str(len(data)))
            self.end_headers()
            self.wfile.write(data)

        def log_message(self, *args):
            pass

    def wait(name, start=0, seconds=18):
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            for a in events[start:]:
                if a[0] == name:
                    return a[1:]
            time.sleep(0.15)
        return None

    with ThreadingHTTPServer(("127.0.0.1", 8765), Local) as srv:
        threading.Thread(target=srv.serve_forever, daemon=True).start()
        with VM(P(image), P(out), net=True, ram=1660) as u:

            def tap(pair, btn=1):
                require(pair and len(pair) == 2, "expected a measured control")
                x, y = pair
                require(0 < x < 1094 and 0 < y < 573, "outside document")
                u.click(x + 93, y + 129, btn)
                u.wait(0.72)

            def select(name, key):
                start = len(events)
                serial = u.mark()
                tap(file, 2)
                c = wait("ctx", start)
                u.shot(key)
                require(c and c[0] and "[context]" not in u.text()[serial:], "duplicate or missing menu")
                tap(next((a[1:] for a in c[1:] if a[0] == name), None))

            def downloaded(s, label):
                u.wait(2)
                u.shot(label)
                u.until(r"\[download\] state=2 received=17", s, 14)

            u.keys("f1")
            u.wait(0.9)
            visit(u)
            file = wait("file", seconds=55)
            u.wait(1.2)
            u.shot("desktop-file")
            require(file, "no source")
            s = u.mark()
            select("下载", "menu1")
            downloaded(s, "device1")
            u.wait(1.3)
            select("用代码编辑器打开", "menu2")
            pos = wait("export", seconds=48)
            u.wait(1)
            u.shot("editor")
            tap(pos)
            device = wait("device", seconds=15)
            u.wait(0.8)
            u.shot("dialog")
            tap(device)
            tap(wait("name"))
            u.keys("ctrl-a")
            u.type("edit.md")
            u.wait(0.7)
            u.shot("export-file")
            s = u.mark()
            tap(wait("ok"))
            downloaded(s, "device2")
            u.keys("ctrl-j")
            u.wait(0.9)
            u.shot("files")
            u.keys("esc")
            u.wait(0.7)
            u.power()
        srv.shutdown()
    snap = inspect(P(out) / "test.vdi")[2]
    names = {
        k.split(b"/")[-1].decode(): v for k, v in snap.files.items() if k.startswith(DOCS + b"Downloads/")
    }
    require(
        names == {"trial.md": b"Aster offline 123", "edit.md": b"Aster offline 123"},
        "two independent files and exact content",
    )
    hashes = {k: hashlib.sha256(v).hexdigest() for k, v in names.items()}
    print(hashes)
    (P(out) / "exports.json").write_text(json.dumps(hashes, indent=2))


if __name__ == "__main__":
    run(*sys.argv[1:])
