#!/usr/bin/env python3
"""Cold read from a page's real IndexedDB filesystem, *not* localStorage.
Run from Source with a dedicated WORK tree, a NEW results dir and a local
copy of the page matching tests/pair.py. The HTML is NOT part of the OS.
No outside services, credentials, persisted keys or real files. The link
uses the lab-only HTTPS fixture as in secure_origin.py. Site code chooses
its own backend. The observer never writes during readback, even on error.
"""

from pathlib import Path
import json, tempfile, threading, sys
from driver import VM, require, sha
import secure_origin as tls
from pair import ORIGINAL
from journey import inspect, K

PROBE = """<meta http-equiv="Content-Security-Policy" content="default-src 'self' data: blob: 'unsafe-inline' 'unsafe-eval';connect-src 'self' data: blob:"><script>
(()=>{
 const name='Coast-017.txt', text='Aster offline 123';
 const send=(...v)=>fetch('/event?'+encodeURIComponent(JSON.stringify(v)),{cache:'no-store'});
 addEventListener('load',()=>{
  const t=setInterval(async()=>{
   if(!document.querySelector('.desktop-icon')||!SYSTEM.fs||!SYSTEM.desktopPath)return;
   clearInterval(t);
   const fs=SYSTEM.fs,root=SYSTEM.desktopPath,file=root+'/'+name;
   const check=()=>fs.readdir(root,(e,ls)=>{
    if(e)return send('read',false,-1,false,false);
    const n=ls.filter(s=>s===name).length;
    if(!n)return send('read',true,0,false,false);
    fs.readFile(file,'utf8',(err,a)=>send('read',!err,n,a===text,typeof a==='string'&&a.length===17));
   });
   let allowed=false;
   addEventListener('keydown',e=>{
    if(!e.isTrusted || e.repeat)return;
    if(e.key==='w'&&allowed){allowed=false;fs.writeFile(file,text,err=>{if(!err)refreshDesktop();send('write',!err)})}
    if(e.key==='r')check();
   },true);
   let result='missing';try{result=await navigator.storage.persisted()}catch{}
   await send('api',isSecureContext,typeof navigator.storage?.persist,result,root==='/desktop');
   allowed=location.pathname==='/' && !document.querySelector('[data-filename="'+name+'"]');
   check();
  },450);
 });
})();</script>"""


def run(work, output, source, port=8855):
    port = int(port)
    require(1024 <= port <= 65535, "unprivileged port")
    src = Path(source)
    require(sha(src) == ORIGINAL, "wrong page fixture")
    w = Path(work).resolve()
    out = Path(output).resolve()
    out.mkdir()
    tls.PAGE = src.read_text().replace("<head>", "<head>" + PROBE, 1)
    binary = w / "root/system/aster"
    h = sha(binary)
    ca = w / "root" / tls.BUNDLE
    org = sha(ca)
    hits = []
    with tempfile.TemporaryDirectory() as t, tls.ThreadingHTTPServer(("127.0.0.1", port), tls.Lab) as srv:
        lab = Path(t).resolve()
        require(not lab.is_relative_to(w), "separate temp directory required")
        ctx = tls.fixture(w, lab)
        srv.socket = ctx.wrap_socket(srv.socket, server_side=True)
        threading.Thread(target=srv.serve_forever, daemon=True).start()
        img = lab / "testing.vdi"
        url = "https://10.0.2.2:%d/" % port
        for i in range(3):
            d = out / str(i)
            with VM(img, d, net=True, ram=1530) as u:

                def check(stage, start, blank=False):
                    ans = tls.read_event(start, "read", 66)
                    u.wait(1.4)
                    u.shot(stage)
                    if stage != "result":
                        cap = tls.read_event(start, "api", 4)
                        require(
                            cap and cap[:2] == [True, "function"] and type(cap[2]) is bool and cap[3],
                            "secure API and default desktop",
                        )
                    require(
                        ans == ([True, 0, False, False] if blank else [True, 1, True, True]),
                        "wrong bytes, count or status: " + stage,
                    )
                    hits.append([i, stage, *ans])
                    print("application", i, stage, ans, flush=True)

                def launch(blank=False):
                    u.keys("f1")
                    u.wait(0.8)
                    u.keys("ctrl-l")
                    u.type(url)
                    m = len(tls.rows)
                    u.keys("ret")
                    check("initial" if i or blank else "reopened", m, blank)

                launch(i == 0)
                if i == 0:
                    m = len(tls.rows)
                    u.keys("w")
                    require(tls.read_event(m, "write", 18) == [True], "write callback")
                    u.wait(1.6)
                    m = len(tls.rows)
                    u.keys("r")
                    check("result", m)
                    m = len(tls.rows)
                    u.keys("f5")
                    check("reload", m)
                    u.keys("alt-f4")
                    u.wait(1.45)
                    launch()
                if i == 1:
                    u.click(254, 105)
                    u.wait(0.6)
                    m = u.mark()
                    u.click(370, 261)
                    u.until(r"\[vault\] sources=.*exact=1 .*partial=0 error=0", m, 22)
                    u.wait(0.7)
                    u.shot("summary")
                    u.click(711, 402)
                    u.wait(0.68)
                    u.shot("databases")
                    u.keys("alt-f4")
                    u.wait(1.2)
                u.power()
            img = d / "test.vdi"
            s = inspect(img)[2]
            require(
                any(
                    k.startswith(K + b"Profile/Data/IndexedDB/") and k.endswith(b"IndexedDB.sqlite3")
                    for k in s.files
                ),
                "missing database",
            )
        srv.shutdown()
    require(
        sum(v[0] == "write" for v in tls.rows) == 1 and h == sha(binary) and org == sha(ca),
        "unexpected write or source mutation",
    )
    (out / "persistence.json").write_text(
        json.dumps(dict(rows=tls.rows, hits=hits, ca=org, binary=h, page=ORIGINAL), indent=1)
    )
    print("PASS real desktop, single 17-byte synthetic write, reload, browser reopened, two cold reads")


if __name__ == "__main__":
    run(*sys.argv[1:])
