#!/usr/bin/env python3
"""Synthetic persistent-storage experiment; no outside server or accounts.
Usage: python3 tests/ordinary.py Aster.vdi NEW_DIR. BOOTS=2 CASE=quota to
also attempt an oversized transaction. Use a directory named old-db only
for a reference build without ordinary persistence.
"""

from pathlib import Path as P
from http.server import ThreadingHTTPServer, BaseHTTPRequestHandler
import urllib.parse, sys, os, json, threading, time, re, hashlib, traceback
from driver import VM, require
from journey import inspect, K

HOME = "http://10.0.2.2:8765/"
trace = []


class Local(BaseHTTPRequestHandler):
    def do_GET(self):
        path = self.path.split("?")[0]
        if path == "/trace":
            arg = json.loads(urllib.parse.unquote(self.path.split("?")[-1]))
            trace.append(arg)
            print(arg, flush=True)
        data = (page if path == "/" else "").encode()
        self.send_response(200 if path in ["/", "/trace"] else 404)
        self.send_header("Content-Type", "text/html;charset=utf-8")
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def log_message(self, *args):
        pass


def event(m, kind, timeout=8):
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        for t in trace[m:]:
            if t[0] == kind:
                return t[1:]
        time.sleep(0.1)
    return []


fixture = """<!doctype html><meta charset=utf-8><title>远航 · 写入与核对</title>
<link rel=icon href="data:image/svg+xml,%3Csvg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 64 64'%3E%3Ccircle fill='%23fba429' cx='32' cy='32' r='32'/%3E%3C/svg%3E">
<style>body{margin:55px;background:#101f38;color:#f8fafb;font:18px sans-serif}pre{line-height:1.7;font:18px monospace;color:#9dddff}h1{font-size:27px}</style><h1>远航　/　客户端储存实验</h1><p>不含账号或真实数据　·　W 写入编号　R 核对　A 中止　X 超额</p><pre id=log></pre><script>
const post=(...v)=>{document.querySelector('pre').textContent+=JSON.stringify(v)+'\\n';fetch('/trace?'+encodeURIComponent(JSON.stringify(v)),{cache:'no-store'})};
let db,cache,n;const key='voyage';
function e(p){return new Promise((ok,no)=>{p.onsuccess=()=>ok(p.result);p.onerror=()=>no(p.error)})}
const value=n=>new Uint8Array(120003).fill(n);
const cookie=k=>document.cookie.split('; ').find(a=>a.startsWith(k+'='))?.split('=')[1];
async function read(){try{let result=await e(db.transaction('notes').objectStore('notes').get('item'));
let v=result?(result.a.length===120003&&result.a.every(i=>i===result.n)?result.n:-1):0;let c=cache?parseInt(await(await cache.match('/cache'))?.text()||0):-1;
post('read',v,+(localStorage.getItem(key)||0),+(cookie(key)||0),+(sessionStorage.getItem(key)||0),+(cookie('session')||0),c,!!localStorage.getItem('保留键'),location.port)}catch(x){post('error',x.message)}}
async function init(){let a=indexedDB.open('Sail',1);a.onupgradeneeded=()=>a.result.createObjectStore('notes');db=await e(a);db.onversionchange=()=>db.close();try{if('caches' in window)cache=await caches.open('Sail Cache')}catch{};post('cap',typeof indexedDB.databases,typeof navigator.storage?.persist,typeof caches,typeof navigator.serviceWorker);await read()}
window.addEventListener('keydown',async e0=>{try{let k=e0.key;if(!db)return;if(k=='r')return read();if(!['w','a','x'].includes(k))return;
let old=+(localStorage.getItem(key)||0),n=old+1;if(k=='w'){
 localStorage.setItem(key,''+n);localStorage.setItem('保留键','another');sessionStorage.setItem(key,''+n);document.cookie='voyage='+n+'; Max-Age=2592000; Path=/; SameSite=Lax';document.cookie='session='+n+'; Path=/'; if(cache)await cache.put('/cache',new Response(''+n));}
let t=db.transaction('notes','readwrite'),s=t.objectStore('notes');let b=s.put({n,a:k==='x'?new Uint8Array(69000000):value(n)},'item');
if(k=='a')b.onsuccess=()=>t.abort();t.onabort=()=>post('abort',t.error?.name||'explicit');t.oncomplete=()=>post('saved',n);
}catch(x){post('error',x.message)}});init().catch(x=>post('error',x.name));</script>"""
page = fixture


class Samples(Local):
    def do_GET(self):
        if self.path in ["/b", "/c"]:
            self.path = "/"
        return super().do_GET()


def open_url(u, url=HOME):
    u.keys("ctrl-l")
    u.type(url)
    m = len(trace)
    u.keys("ret")
    return m


def read(u, m, t=21):
    v = event(m, "read", t)
    if not v:
        u.shot("unreadable")
        print(u.text()[-1000:])
        raise RuntimeError("not read")
    u.wait(0.45)
    return v


def command(u, k, which="read", t=12):
    m = len(trace)
    u.keys(k)
    r = event(m, which, t)
    u.wait(0.35)
    return r


def sample(img, where):
    w = P(where)
    w.mkdir()
    src = P(img)
    mode = os.getenv("CASE", "full")
    old = "old" in P(where).name
    with ThreadingHTTPServer(("127.0.0.1", 8765), Samples) as srv:
        threading.Thread(target=srv.serve_forever, daemon=True).start()
        for i in range(int(os.getenv("BOOTS", "3"))):
            d = w / str(i)
            with VM(src, d, net=True, ram=1600) as u:
                u.keys("f1")
                u.wait(0.78)
                v = read(u, open_url(u))
                u.shot("before")
                print("before boot", i, v)
                if not old and i > 0:
                    require(v[:5] == [i, i, i, 0, 0], "cold")
                if not i and mode == "full":
                    require(v[:5] == [0] * 5, "new")
                if mode != "load":
                    require(command(u, "w", "saved", 20), "write")
                    v = command(u, "r")
                    u.shot("after")
                    require(v[:5] == [1 if old else i + 1] * 5, "readback")
                    if not i and mode == "full":
                        a = command(u, "a", "abort")
                        require(a, "abort")
                        require(command(u, "r") == v, "rollback")
                        u.wait(0.5)
                        mm = len(trace)
                        u.keys("f5")
                        new = read(u, mm)
                        require(new == v, "reload")
                        u.shot("reload")
                        u.keys("ctrl-t", "ctrl-tab")
                        u.wait(0.5)
                        u.keys("ctrl-w")
                        u.wait(0.8)
                        print("after tab close", read(u, open_url(u)))
                        u.keys("alt-f4")
                        u.wait(0.94)
                        u.keys("f1")
                        u.wait(0.7)
                        v = read(u, open_url(u))
                        print("after browser closed", v)
                        u.shot("closed")
                        u.keys("ctrl-shift-n")
                        u.wait(1)
                        v = read(u, open_url(u))
                        require(v[:5] == [0] * 5, "privacy")
                        require(command(u, "w", "saved", 14), "write-private")
                        v = command(u, "r")
                        u.shot("private")
                        u.keys("alt-f4")
                        u.wait(1)
                        u.keys("ctrl-shift-n")
                        u.wait(0.75)
                        v = read(u, open_url(u))
                        require(v[:5] == [0] * 5, "private reset")
                        u.keys("alt-f4")
                        u.wait(1)
                    if mode == "quota":
                        require(command(u, "x", "abort", 65), "quota did not abort")
                        require(command(u, "r") == v, "rollback quota")
                        u.shot("abort")
                u.power()
            src = d / "test.vdi"
            files = inspect(src)[2].files
            lst = {n.decode(): len(x or b"") for n, x in files.items() if n.startswith(K + b"Profile")}
            print("disk", len(lst), sum(lst.values()), [x.split("/")[-1] for x in lst if lst[x]][:14])
            (d / "db.json").write_text(json.dumps(lst, indent=1))
            require(not any(n.endswith("-shm") for n in lst), "shm on disk")
        srv.shutdown()
    (w / "rows.json").write_text(json.dumps(trace))


if __name__ == "__main__":
    sample(*sys.argv[1:])
