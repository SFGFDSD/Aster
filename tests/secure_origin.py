#!/usr/bin/env python3
"""Secure-context storage probe on a LAB-ONLY copy of a current build tree.
Usage: python3 tests/secure_origin.py WORK NEW_DIR [port]
Only the scratch runtime trusts a disposable CA restricted to this test.
No modified production file, host certificate changes, accounts, external
requests, exceptions to TLS verification, or exported server keys.
"""

from pathlib import Path
import json, os, ssl, subprocess, sys, shutil, tempfile, threading, time
from urllib.parse import unquote
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from driver import VM, sha, require
from journey import inspect, K

ROOT = Path(__file__).resolve().parents[1]
BUNDLE = Path("etc/ssl/certs/ca-certificates.crt")
PAGE = """<!DOCTYPE html><html lang=zh><meta charset=utf-8><title>离线航线 · 安全上下文</title>
<style>body{background:#101f38;color:#e4f6ff;font:17px sans-serif;margin:48px}pre{white-space:pre-wrap;color:#9dddff}</style>
<h2>离线航线　/　HTTPS</h2>仅限实验盘 · 本地合成数据　W 写入　R 核对　P 询问引擎<pre></pre>
<script>
const name='Offline-Sail',sw=navigator.serviceWorker,storage=navigator.storage;
const post=(...v)=>{document.querySelector('pre').textContent+=JSON.stringify(v)+'\\n';return fetch('/event?'+encodeURIComponent(JSON.stringify(v)),{cache:'no-store'})};
const attempt=async f=>{try{return await f()}catch(e){return e.name}};
async function read(){
 await post('asset',await attempt(()=>fetch('/asset').then(r=>r.text()).then(s=>s.slice(0,4))));
 let text=await attempt(async()=> (await (await caches.match('/blue'))?.text()) || '-');
 let regs=await attempt(async()=> (await sw.getRegistrations()).length);
 let keys=await attempt(async()=>await caches.keys());
 let file=await attempt(async()=>await (await (await(await storage.getDirectory()).getFileHandle('sail.txt')).getFile()).text());
 let keep=await attempt(()=>storage.persisted());
 await post('estimate',await attempt(async()=>{let {usage,quota}=await storage.estimate();return [usage,quota]}));
 await post('read',text,keys,regs,file,keep,localStorage.test||'-');
}
onkeydown=async e=>{
 if(e.key=='r')return read();
 if(e.key=='p')return post('persist',await attempt(()=>storage.persist()),await attempt(()=>storage.persisted()));
 if(e.key!=='w')return;
 localStorage.test='9';
 let data=await attempt(async()=>{let c=await caches.open(name);await c.put('/blue',new Response('outside-9'));return true});
 let file=await attempt(async()=>{let f=await(await storage.getDirectory()).getFileHandle('sail.txt',{create:true});let a=await f.createWritable();await a.write('ship-9');await a.close();return true});
 await post('write',data,file);
 if(sw)await post('sw',await attempt(async()=>{await sw.register('/sail.js',{scope:'/static/'});return true}));
 await read();
};
post('cap',isSecureContext,typeof caches,typeof storage?.persist,typeof sw,typeof storage?.getDirectory).then(read);
</script></html>"""
rows = []
resources = []


class Lab(BaseHTTPRequestHandler):
    def do_GET(self):
        if self.path == "/asset":
            resources.append(len(rows))
            b = ("r%03d" % len(resources) + "-" * 68127).encode()
            self.send_response(200)
            self.send_header("Content-Type", "text/plain")
            self.send_header("Content-Length", str(len(b)))
            self.send_header("Cache-Control", "public,max-age=3600")
            self.end_headers()
            self.wfile.write(b)
            return
        if self.path.startswith("/event?"):
            row = json.loads(unquote(self.path.split("?", 1)[1]))
            rows.append(row)
            print("secure", row, flush=True)
        data = (
            PAGE
            if self.path == "/"
            else 'self.addEventListener("install",()=>self.skipWaiting())'
            if self.path == "/sail.js"
            else ""
        ).encode()
        self.send_response(200 if data or self.path.startswith("/event?") else 404)
        self.send_header("Content-Length", str(len(data)))
        self.send_header("Cache-Control", "no-store")
        self.send_header(
            "Content-Type", "text/javascript" if self.path.endswith(".js") else "text/html;charset=utf-8"
        )
        self.end_headers()
        self.wfile.write(data)

    def log_message(self, *args):
        pass


def fixture(w, d):
    def tool(cmd, *arg):
        subprocess.run(
            cmd.split() + list(arg), cwd=d, stdin=subprocess.DEVNULL, stderr=subprocess.PIPE, check=True
        )

    # Neither key is put in the guest. The only listener is 127.0.0.1.
    tool(
        "openssl req -new -newkey rsa:2048 -nodes -x509 -days 2 -subj /CN=Aster-Disposable-Test -keyout ca.key -out ca.pem",
        "-addext",
        "basicConstraints=critical,CA:TRUE,pathlen:0",
        "-addext",
        "nameConstraints=critical,permitted;IP:10.0.2.2/255.255.255.255",
    )
    tool("openssl req -new -newkey rsa:2048 -nodes -subj /CN=10.0.2.2 -keyout local.key -out local.csr")
    (d / "ext").write_text(
        "subjectAltName=IP:10.0.2.2\nkeyUsage=critical,digitalSignature,keyEncipherment\nextendedKeyUsage=serverAuth\nbasicConstraints=critical,CA:FALSE\n"
    )
    tool(
        "openssl x509 -req -days 1 -in local.csr -CA ca.pem -CAkey ca.key -set_serial 10 -out local.pem -extfile ext"
    )
    (d / "ca.key").unlink()
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ctx.load_cert_chain(d / "local.pem", d / "local.key")
    (d / "local.key").unlink()
    shutil.copytree(w / "root", d / "root", symlinks=True)
    out = d / "root" / BUNDLE
    require(out.resolve() == out and not out.samefile(w / "root" / BUNDLE), "certificate copy")
    out.chmod(0o600)
    out.write_bytes((d / "ca.pem").read_bytes())
    out.chmod(0o644)
    shutil.copyfile(w / "kernel.bin", d / "kernel.bin")
    tool(sys.executable, str(ROOT / "tools/disk.py"), str(d))
    shutil.rmtree(d / "root")
    tool("qemu-img convert -f raw -O vdi aster.raw testing.vdi")
    (d / "aster.raw").unlink()
    return ctx


def read_event(start, kind="read", timeout=28):
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        for row in rows[start:]:
            if row[0] == kind:
                return row[1:]
        time.sleep(0.12)
    return []


def run(work, output, port=8765):
    port = int(port)
    require(1024 <= port <= 65535, "unprivileged loopback port required")
    w = Path(work).resolve()
    out = Path(output).resolve()
    out.mkdir(mode=0o700)
    certfile = w / "root" / BUNDLE
    org = sha(certfile)
    h = sha(w / "root/system/aster")
    with tempfile.TemporaryDirectory() as t, ThreadingHTTPServer(("127.0.0.1", port), Lab) as srv:
        lab = Path(t).resolve()
        require(not lab.is_relative_to(w), "use a separate temp directory")
        ctx = fixture(w, lab)
        srv.socket = ctx.wrap_socket(srv.socket, server_side=True)
        threading.Thread(target=srv.serve_forever, daemon=True).start()
        img = lab / "testing.vdi"
        for step in range(3):
            d = out / str(step)
            with VM(img, d, ram=1510, net=True) as u:
                u.keys("f1")
                u.wait(0.9)
                u.keys("ctrl-l")
                u.type("https://10.0.2.2:%d/" % port)
                start = len(rows)
                u.keys("ret")
                b = read_event(start)
                u.wait(0.71)
                u.shot("site")
                require(b and rows[start][:2] == ["cap", True], "secure context")
                if step == 0:
                    start = len(rows)
                    u.keys("w")
                    after = read_event(start)
                    require(after and after[-1] == "9", "write")
                    u.wait(1.8)
                    start = len(rows)
                    u.keys("r")
                    after = read_event(start)
                    u.wait(0.7)
                    u.shot("write")
                    if rows[0][3] == "function":
                        start = len(rows)
                        u.keys("p")
                        print("persist request", read_event(start, "persist", 10))
                        u.wait(0.7)
                        u.shot("request")
                elif step == 1:
                    require(b[-1] == "9", "secure LS cold read")
                    print("hot/cold", after, b)
                    require(after[:4] == b[:4], "cold storage result changed")
                else:
                    require(
                        b[:3] == ["-", [], 0] and b[-1] == "9",
                        "secure removal did not survive or removed wrong data",
                    )
                u.click(254, 105)
                u.wait(0.45)
                u.shot("secure")
                m = u.mark()
                u.click(370, 261)
                u.until(r"\[vault\] sources=", m, 24)
                u.wait(0.9)
                u.shot("overview")
                if step == 1:
                    require(
                        b[:3] == ["outside-9", ["Offline-Sail"], 1], "need both cache and service worker"
                    )
                    for name, at, kind, group in [("cache", 443, 1, 4), ("service", 483, 2, 5)]:
                        u.click(759, at)
                        u.wait(0.5)
                        u.shot(name)
                        u.click(967, 279 if kind == 1 else 611)
                        u.wait(0.55)
                        u.shot(name + "-confirm")
                        m = u.mark()
                        u.keys("ret")
                        u.until(r"\[vault\] scope=%d type=%d remaining=0 verified=1" % (kind, group), m, 22)
                        u.wait(0.72)
                        u.shot(name + "-done")
                        u.click(459, 194)
                        u.wait(0.42)
                u.click(481, 610)
                u.wait(0.8)
                u.shot("rules")
                u.click(945, 481)
                u.wait(0.76)
                u.shot("budget")
                u.keys("esc")
                u.wait(0.5)
                u.keys("alt-f4")
                u.wait(1)
                if step == 1:
                    start = len(rows)
                    u.keys("r")
                    live = read_event(start)
                    require(live[:3] == ["-", [], 0] and live[-1] == "9", "live storage after removals")
                    u.wait(0.78)
                    u.shot("removed")
                u.power()
            img = d / "test.vdi"
            s = inspect(img)[2]
            print("private files", len([k for k in s.files if k.startswith(K + b"Profile")]))
        srv.shutdown()
    (out / "https.json").write_text(
        json.dumps(
            dict(rows=rows, http_fetch_at_event=resources, production_application=h, production_ca=org),
            indent=1,
        )
    )
    require(sha(certfile) == org and sha(w / "root/system/aster") == h, "production inputs changed")


if __name__ == "__main__":
    run(*sys.argv[1:])
