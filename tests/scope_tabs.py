#!/usr/bin/env python3
"""No live websites. Two same-origin documents with different session data.
Exercise all-sites vs current, page 2, read-only details, cancel, exact keys,
blocked IDB (a pending delete is NOT cancellation), and partial inventory.
No clipboard probes. Successful readback of ALL remaining synthetic values
is independently compared with the next powered-off boot. Default 1280x800.
"""

import json, threading, sys, re
from pathlib import Path
import ordinary as host
from driver import VM, require, sha
from journey import inspect, snap
from http.server import ThreadingHTTPServer

PAGE = """<!doctype html><meta charset=utf-8><title>Seabirds · Two tabs</title><link rel=icon href="data:,">
<style>body{padding:30px;background:#113252;color:#f7fbff;font:21px sans-serif}</style><h2>海鸟 · 同源两页</h2><pre></pre>
<script>
let db;const here=location.hash==='#two'?2:1,over='x'.repeat(401);
const send=(...v)=>{document.querySelector('pre').textContent+=JSON.stringify(v)+'\\n';fetch('/trace?'+encodeURIComponent(JSON.stringify(v)),{cache:'no-store'})};
const id=i=>'item-'+String(i+1).padStart(2,'0');
async function read(){let mask=0,bad=0;
 for(let i=0;i<18;i++){
  let v=localStorage.getItem(id(i));if(v!==null){mask|=1<<i;if(v!=='v'+i)bad++}
 }
 const names=(await indexedDB.databases()).map(d=>d.name);
 send('read',here,+(sessionStorage.getItem('test')||0),localStorage.length,mask,bad,names.includes('KeepOpen'));
}
addEventListener('keydown',async e=>{
 if(e.key==='w'){
  sessionStorage.setItem('test',''+here);
  if(here===1){for(let i=0;i<18;i++)localStorage.setItem(id(i),'v'+i);
   let req=indexedDB.open('KeepOpen',1);req.onupgradeneeded=()=>req.result.createObjectStore('Test');
   db=await new Promise((a,b)=>{req.onsuccess=()=>a(req.result);req.onerror=b});
   db.onversionchange=()=>send('held',1);
  }
 }else if(e.key==='z'&&db){db.close();return send('closed',1)}
 else if(e.key==='x')localStorage.setItem(over,'partial');
 else if(e.key==='y')localStorage.removeItem(over);
 else if(e.key!=='r')return;
 await read();
});read();</script>"""
FULL = (1 << 18) - 1


def run(image, out, port=8857):
    image = Path(image)
    out = Path(out)
    out.mkdir()
    before = sha(image)
    h = image
    port = int(port)
    require(1024 <= port <= 65535, "unprivileged loopback port")
    root = "http://10.0.2.2:%d/" % port
    host.page = PAGE
    with ThreadingHTTPServer(("127.0.0.1", port), host.Samples) as srv:
        threading.Thread(target=srv.serve_forever, daemon=True).start()
        for boot in range(2):
            d = out / str(boot)
            with VM(h, d, net=True, ram=1340) as u:

                def tap(x, y, k=None, name="", delay=0.57):
                    m = u.mark()
                    u.click(x, y)
                    u.wait(delay)
                    if name:
                        u.shot(name)
                    if k is not None:
                        u.until(r"btn=1 win=4 a=244 k=" + str(k) + r"\b", m, 5)

                def inventory(name, partial=0):
                    tap(254, 105)
                    m = u.mark()
                    tap(370, 261)
                    u.until(r"\[vault\] sources=.*exact=1 .*visible=1 partial=%d error=0" % partial, m, 22)
                    snap(u, name)

                def read(key="r"):
                    v = host.command(u, key, "read", 14)
                    require(v and not v[4], "missing read or modified payload")
                    return v

                def submitted(group, shot):
                    m = u.mark()
                    u.keys("ret")
                    u.until(r"\[vault\] scope=1 type=%d remaining=0 verified=1" % group, m, 18)
                    snap(u, shot)
                    tap(987, 235, 20, shot + "-receipt")
                    u.keys("esc")
                    u.wait(0.62)

                def hide():
                    u.keys("alt-f4")
                    u.wait(0.95)

                def swap():
                    u.keys("ctrl-tab")
                    u.wait(1.12)

                u.keys("f1")
                u.wait(0.85)
                start = host.read(u, host.open_url(u, root))
                if boot:
                    require(
                        start == [1, 0, 17, mask, 0, False], "unexpected cold values or remaining database"
                    )
                    u.shot("cold")
                    u.power()
                else:
                    require(start == [1, 0, 0, 0, 0, False], "expected new profile")
                    require(read("w") == [1, 1, 18, FULL, 0, True], "tab 1")
                    u.keys("ctrl-t")
                    u.wait(0.62)
                    # Move to the same origin via a distinct path (not history restore).
                    host.page = PAGE.replace("location.hash==='#two'?2:1", "location.pathname==='/b'?2:1")
                    v = host.read(u, host.open_url(u, root + "b"))
                    require(v == [2, 0, 18, FULL, 0, True], "tab 2 initial")
                    require(read("w") == [2, 2, 18, FULL, 0, True], "tab 2")
                    u.keys("f6")
                    u.wait(2.05)
                    m = u.mark()
                    tap(278, 550)
                    u.until(r"\[vault\] sources=.*exact=0 .*error=0", m, 23)
                    snap(u, "all")
                    m = u.mark()
                    tap(600, 280, 100)
                    u.until(r"\[vault\] multiple documents", m, 14)
                    u.until(r"\[vault\] sources=.*exact=1 .*visible=0 .*error=0", m, 20)
                    snap(u, "no-implicit-tab")
                    hide()
                    inventory("tab2")
                    tap(650, 360, 4002, "tab2-session")
                    tap(987, 280, 2018, "tab2-confirm")
                    submitted(2, "tab2-erased")
                    hide()
                    require(read() == [2, 0, 18, FULL, 0, True], "target session survived or LS changed")
                    swap()
                    require(read() == [1, 1, 18, FULL, 0, True], "other session changed")
                    inventory("tab1")
                    tap(642, 318, 4001, "page1")
                    tap(512, 610, 4, "page2")
                    tap(590, 281, 6008, "key-info")
                    u.keys("tab", "end", "delete", "q", "esc")
                    u.wait(0.76)
                    tap(980, 281, 2008, "cancel")
                    u.keys("esc")
                    u.wait(0.65)
                    hide()
                    require(read() == [1, 1, 18, FULL, 0, True], "cancelled item removed")
                    inventory("repeat")
                    tap(642, 318, 4001)
                    u.keys("pgdn")
                    snap(u, "second-keyboard")
                    tap(980, 281, 2008, "confirm")
                    submitted(1, "erased")
                    hide()
                    v = read()
                    mask = v[3]
                    require(
                        v[:3] == [1, 1, 17] and mask == FULL ^ (1 << 8) and v[5],
                        "wrong key count or collateral loss",
                    )
                    require(read("x") == [1, 1, 18, mask, 0, True], "long synthetic key")
                    inventory("partial", 1)
                    tap(676, 323, 4001, "partial-list")
                    # A partial list must never offer an actionable delete.
                    m = u.mark()
                    tap(982, 281, name="partial-detail")
                    require(" k=2" not in u.text()[m:], "partial deletion control")
                    u.keys("esc")
                    hide()
                    require(read() == [1, 1, 18, mask, 0, True], "partial inspection changed data")
                    require(read("y") == [1, 1, 17, mask, 0, True], "long-key cleanup changes")
                    inventory("idb")
                    tap(600, 403, 4003, "db-list")
                    tap(980, 281, name="blocked-confirm")
                    m = u.mark()
                    j = len(host.trace)
                    u.keys("ret")
                    require(host.event(j, "held", 12) == [1], "blocking connection not observed")
                    u.until(
                        r"\[vault\] (?:scope=1 type=3 remaining=\d|timeout pending=1) verified=0", m, 38
                    )
                    snap(u, "blocked")
                    require("verified=1" not in u.text()[m:], "claimed success while blocked")
                    hide()
                    require(host.command(u, "z", "closed", 12) == [1], "database close")
                    u.wait(1.6)
                    require(read() == [1, 1, 17, mask, 0, False], "delayed deletion or changed LS values")
                    swap()
                    require(read() == [2, 0, 17, mask, 0, False], "other page did not see shared updates")
                    inventory("final")
                    u.drag(1067, 674, 862, 597)
                    snap(u, "narrow")
                    hide()
                    u.power()
            h = d / "test.vdi"
            require(inspect(h)[2].checked, "powered off volume")
        srv.shutdown()
    require(sha(image) == before, "original changed")
    (out / "measurements.json").write_text(
        json.dumps(dict(input=before, removed=(FULL ^ mask).bit_length(), events=host.trace), indent=2)
    )
    print(
        "PASS same-origin tabs, paginated key, detail/cancel, partial read, blocked IDB did not report success, later completion and second boot"
    )


if __name__ == "__main__":
    run(*sys.argv[1:])
