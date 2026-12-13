#!/usr/bin/env python3
"""T03/T10/T12/T13. Same HTTP origin, database name, store, key and index
in two installed apps and a normal browser. Only a PS/2 driver; the fixture
itself uses the unmodified IndexedDB API. No EMU-side data injection.
"""

from pathlib import Path
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from PIL import Image
import argparse, hashlib, io, json, queue, re, shutil, sqlite3, struct, tempfile, threading
from driver import VM, require, sha
from journey import checked, inspect, snap, K
from downloads import HOME, visit
from replica import close
from transfer import CAP, DOCS, publish

PAGE = """<!doctype html><meta charset=utf-8><title>雨帘 · NAME</title>
<style>body{margin:52px;background:#122d36;color:white;font:19px sans-serif}h1{font-size:30px}
p{line-height:1.8;color:#c1e0eb}b{color:#cdf99e}pre{font:20px monospace;color:#e9f9a0}</style>
<h1>雨帘 · NAME</h1><p>IndexedDB / 单库 · 唯一索引 · 二进制与文件<br>
<b>B</b> 字节　<b>W</b> 另带文件　 <b>A</b> 中止覆盖　 <b>X</b> 超额覆盖　 <b>R</b> 重读</p>
<pre id=log></pre><script>
const label='NAME', key=17, size=393217, extra=49165;
const report=(step,token=0)=>{document.querySelector('#log').textContent+=step+'  '+token+'\\n';
 fetch('/result/'+label+'/'+step+'/'+token,{cache:'no-store'})};
function fail(e){report('failed-'+(e?.name||'unknown'))}
function bytes(n,s){return Uint8Array.from({length:n},(_,i)=>(s+i*37+(i>>9))&255)}
function same(a,b){return a.length===b.length&&a.every((x,i)=>x===b[i])}
let db,busy=true,openDB=indexedDB.open('Rain',3);
openDB.onerror=()=>fail(openDB.error);
openDB.onupgradeneeded=()=>{const store=openDB.result.createObjectStore('notes',{keyPath:'key'});
 store.createIndex('byName','name',{unique:true})};
openDB.onsuccess=()=>{db=openDB.result;read()};
function read(){busy=true;
 const tx=db.transaction('notes','readonly'),s=tx.objectStore('notes');
 const a=s.get(key),b=s.index('byName').getKey(label),c=s.count();
 tx.onabort=()=>fail(tx.error);
 tx.oncomplete=async()=>{try{let v=a.result;
  if(v===undefined&&c.result===0){busy=false;report('empty');return}
  if(label==='Birch'&&v?.name==='Amber'&&b.result===undefined&&c.result===1){busy=false;report('ordinary-Amber',v.seed);return}
  if(!v||v.name!==label||v.key!==key||b.result!==key||c.result!==1||!(v.data instanceof Uint8Array)||
   !same(v.data,bytes(size,v.seed)))throw Error();
  if(v.binaryOnly){busy=false;report('bytes',v.seed);return}
  if(!(v.file instanceof Blob)||v.file.type!=='application/test'||
   !same(new Uint8Array(await v.file.arrayBuffer()),bytes(extra,v.seed+1)))throw Error();
  busy=false;report('verified',v.seed);
 }catch(e){fail(e)}};
}
function change(k){busy=true;
 const seed=crypto.getRandomValues(new Uint32Array(1))[0]||1;
 const item={key,name:label,seed,binaryOnly:k==='b',data:k==='x'?new Uint8Array(34*1024*1024):bytes(size,seed)};
 if(k==='w')item.file=new Blob([bytes(extra,seed+1)],{type:'application/test'});
 const tx=db.transaction('notes','readwrite'),put=tx.objectStore('notes').put(item);
 tx.onabort=()=>{document.querySelector('#log').textContent+=(tx.error?.message||'rollback')+'\\n';busy=false;report('abort-'+(tx.error?.name||'explicit'))};
 tx.oncomplete=()=>{busy=false;report('committed',seed)};
 if(k==='a')put.onsuccess=()=>tx.abort();
}
addEventListener('keydown',e=>{if(busy||e.repeat||e.ctrlKey||e.altKey)return;
 try{const k=e.key.toLowerCase();if(k==='r')read();else if(['a','w','x','b'].includes(k))change(k)}catch(e){fail(e)}});
</script>"""


# Two distinguishable images on the same origin, delivered in different ways.
# An installed entry is bound to the full address, not just the hostname.
COLORS = [(232, 144, 28, 255), (16, 158, 202, 255)]


def artwork(s, i, alive):
    number = 101 + i
    name = "Icon-" + str(number)
    if not alive:
        require(K + name.encode() not in s.files, "orphaned uninstall icon")
        return
    data = checked(s, name)
    url = HOME + ("Amber", "Birch")[i]
    require(
        len(data) == 40 + 64 * 64 * 4
        and data[:8] == struct.pack("<4sI", b"ASi2", number)
        and data[8:40] == hashlib.sha256(url.encode()).digest(),
        "wrong icon binding or size",
    )
    center = 40 + 4 * (32 * 64 + 32)
    require(data[center : center + 4] == bytes(COLORS[i]), "wrong site pixels")
    print("PASS", name, "CRC + URL + center RGBA", COLORS[i])


class Endpoint(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def do_GET(self):
        if self.path in ("/amber.png", "/favicon.ico"):
            ico = self.path == "/favicon.ico"
            stream = io.BytesIO()
            Image.new("RGBA", (64, 64), COLORS[int(ico)]).save(stream, "ICO" if ico else "PNG")
            data = stream.getvalue()
            self.send_response(200)
            self.send_header("Content-Type", "image/x-icon" if ico else "image/png")
            self.send_header("Cache-Control", "no-store")
            self.send_header("Content-Length", str(len(data)))
            self.end_headers()
            self.wfile.write(data)
            return
        if self.path in ("/Amber", "/Birch"):
            html = PAGE.replace("NAME", self.path[1:])
            if self.path == "/Amber":
                html = html.replace("<title>", '<link rel="icon" href="/amber.png"><title>')
            data = html.encode()
            self.send_response(200)
            self.send_header("Content-Type", "text/html; charset=utf-8")
            self.send_header("Cache-Control", "no-store")
            self.send_header("Content-Length", str(len(data)))
            self.end_headers()
            self.wfile.write(data)
            return
        row = re.fullmatch(r"/result/(Amber|Birch)/([a-zA-Z-]{1,48})/(\d{1,10})", self.path)
        if row:
            label, status, value = row.groups()
            self.server.events.put((label, status, int(value)))
        self.send_response(204 if row else 404)
        self.end_headers()


def expect(u, server, label, what, seed=None, timeout=30):
    try:
        event = server.events.get(timeout=timeout * u.pace)
    except queue.Empty:
        u.shot("no-reply")
        raise AssertionError("missing fixture response " + what) from None
    print("IDB", *event, flush=True)
    u.message("IDB %s %s %u" % event)
    if event[:2] != (label, what) or seed is not None and event[2] != seed:
        u.shot("unexpected-reply")
        raise AssertionError((event, label, what, seed))
    return event[2]


def start(u, server, i, value, tag):
    label = ("Amber", "Birch")[i]
    m = u.mark()
    u.click(55, 318 + 96 * i)
    u.until(r"finished 10.0.2.2 win=\d+ app=", m, 50)
    expect(u, server, label, "verified" if value else "empty", value)
    snap(u, tag + "-" + label, 0.84)


def write(u, server, label, ordinary=False):
    u.keys("b" if ordinary else "w")
    token = expect(u, server, label, "committed")
    require(token > 0, "expected fresh random token")
    u.keys("r")
    expect(u, server, label, "bytes" if ordinary else "verified", token)
    return token


def work(u, server, values):
    u.until("IPv4 10.0.2.15")
    u.keys("f1")
    u.wait(0.55)
    for label in ("Amber", "Birch"):
        visit(u, HOME + label)
        expect(
            u,
            server,
            label,
            "empty" if label == "Amber" else "ordinary-Amber",
            values.get("ordinary", 0),
        )
        if label == "Amber":
            values["ordinary"] = write(u, server, label, True)
            snap(u, "ordinary-written")
        u.keys("ctrl-shift-a")
        u.wait(0.65)
        u.keys("ctrl-a")
        u.type(label)
        u.keys("ret")
        snap(u, "registered-" + label, 1.4)
    start(u, server, 0, 0, "new")
    values["Amber"] = write(u, server, "Amber")
    snap(u, "committed-Amber")
    close(u)
    start(u, server, 0, values["Amber"], "reopened")
    u.keys("a")
    expect(u, server, "Amber", "abort-explicit")
    u.keys("r")
    expect(u, server, "Amber", "verified", values["Amber"])
    snap(u, "aborted")
    u.keys("x")
    expect(u, server, "Amber", "abort-QuotaExceededError", timeout=60)
    u.keys("r")
    expect(u, server, "Amber", "verified", values["Amber"])
    snap(u, "quota-preserved")
    start(u, server, 1, 0, "new")
    values["Birch"] = write(u, server, "Birch")
    require(len(set(values.values())) == 3, "shared token")
    snap(u, "both-live")
    u.power()


def cold(u, server, values, cleared):
    u.until("IPv4 10.0.2.15")
    if not cleared:
        u.keys("f1")
        u.wait(0.7)
        visit(u, HOME + "Amber")
        expect(u, server, "Amber", "empty", 0)
        snap(u, "ordinary-reset")
        u.keys("alt-f4")
        u.wait(1.3)
    start(u, server, 0, 0 if cleared else values["Amber"], "cold")
    close(u)
    start(u, server, 1, values["Birch"], "cold")
    close(u)
    u.keys("f6")
    u.wait(0.88)
    u.click(291, 460)
    snap(u, "storage")
    if not cleared:
        u.click(623, 241)
        u.click(693, 326)
        snap(u, "preview-clear")
        u.keys("ret")
        snap(u, "removed", 1.1)
    else:
        u.click(1012, 294)
        snap(u, "preview-uninstall")
        u.keys("ret")
        snap(u, "uninstalled", 1.1)
    u.power()


def audit(image, step):
    s = inspect(image)[2]
    sites = checked(s, "Sites")
    require(
        not any(k.startswith(K + b"State-") or k.endswith(b"-shm") for k in s.files),
        "unexpected localStorage or transient WAL index on disk",
    )
    for i in range(2):
        enabled, number = struct.unpack_from("<ii", sites, i * 2680)
        alive = step != "after" or i == 0
        require(bool(enabled) == alive and (not alive or number == 101 + i), "registry mismatch")
        artwork(s, i, alive)
        root = K + b"IDB-%d" % (101 + i)
        keys = [k for k in s.files if k == root or k.startswith(root + b"/")]
        if (step == "cold" and not i) or not alive:
            require(not keys, "cleared app files remain")
            continue
        dbs = [k for k in keys if k.endswith(b"/IndexedDB.sqlite3")]
        require(len(dbs) == 1, "expected real WebKit DB")
        db = dbs[0]
        exist = step == "work" or i == 1
        blobs = [k for k in keys if k.endswith(b".blob")]
        require(
            len(blobs) == int(exist) and (not exist or len(s.files[blobs[0]]) == 49165),
            "blob missing or orphaned",
        )
        # Inspect only a separate copy of this synthetic repository, WAL included.
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "IndexedDB.sqlite3"
            path.write_bytes(s.files[db])
            wal = s.files.get(db + b"-wal", b"")
            if wal:
                Path(str(path) + "-wal").write_bytes(wal)

            # Only WebKit can compare IDB keys. Refuse any comparison here;
            # quick_check is a structural check, not index verification.
            def unsupported(a, b):
                raise AssertionError("unexpected use of WebKit collation")

            c = sqlite3.connect(path)
            c.create_collation("IDBKEY", unsupported)
            try:
                require(c.execute("PRAGMA quick_check").fetchall() == [("ok",)], "SQLite consistency")
                count = c.execute("SELECT count(*) FROM Records NOT INDEXED").fetchone()[0]
                require(count == int(exist), "wrong number of records")
            finally:
                c.close()
        print(
            "PASS",
            step,
            "ID",
            101 + i,
            "main",
            len(s.files[db]),
            "WAL",
            len(wal),
            "records",
            count,
            "blobs",
            len(blobs),
        )


def live(u, server, values):
    # Independent fork of the first S5 image. Clear an open application
    # through its own menu; the other store must still be readable.
    u.until("IPv4 10.0.2.15")
    start(u, server, 0, values["Amber"], "live")
    u.click(1060, 84)
    snap(u, "menu")
    u.click(1071, 293)
    snap(u, "permissions")
    u.click(1015, 450)
    snap(u, "prompt")
    m = u.mark()
    u.keys("ret")
    u.until("app=101 cleanup=complete", m, 16)
    snap(u, "after-clear")
    start(u, server, 0, 0, "cleared")
    start(u, server, 1, values["Birch"], "unchanged")
    # No private screenshots. An acknowledged read, not a timer, proves
    # that the private page actually ran both times.
    u.keys("f1")
    u.wait(0.85)
    for turn in range(2):
        m = u.mark()
        u.keys("ctrl-shift-n")
        u.wait(0.85)
        u.keys("ctrl-l")
        u.type(HOME + "Birch")
        u.keys("ret")
        expect(u, server, "Birch", "empty", 0)
        u.wait(1.05)
        if not turn:
            values["private"] = write(u, server, "Birch", True)
        require("finished 10.0.2.2" not in u.text()[m:], "private URL on serial")
        close(u)
    print("PASS private store fresh on both opens, including after private write")
    u.power()


def no_room(d, ram, pace):
    # Fill directory slots without changing any part of the real databases.
    dst = d / "full.vdi"
    shutil.copyfile(d / "work/test.vdi", dst)
    _, base, s, _, _ = inspect(dst)
    for j in range(CAP - len(s.files)):
        k = DOCS + b"Inbox/fill%d" % j
        require(k not in s.files, "name collision")
        s.files[k] = b""
        s.attrs[k] = (1797033600, s.nextid)
        s.nextid += 1
    publish(dst, base, s)
    with VM(dst, d / "full", ram=ram, pace=pace) as u:
        m = u.mark()
        u.click(55, 318)
        snap(u, "protected", 0.84)
        u.wait(2.2)
        require(
            "WebKitWebProcess" not in u.text()[m:] and "WebKitNetworkProcess" not in u.text()[m:],
            "near-full store passed to WebKit",
        )
        u.power()
    t = inspect(d / "full/test.vdi")[2]
    require(len(t.files) == CAP, "changed number of files")
    for tree in (s, t):
        require(
            any(k.startswith(K + b"IDB-") and k.endswith(b".blob") for k in tree.files),
            "missing fixture",
        )

    def stores(tree):
        return {
            k: (v, tree.attrs[k])
            for k, v in tree.files.items()
            if k.startswith(K + b"IDB-") or k.startswith(DOCS + b"Inbox/fill")
        }

    require(stores(s) == stores(t), "at-capacity attempt changed store bytes or metadata")
    print("PASS 4096-entry admission refusal; DB, WAL, blobs, fillers, times and IDs unchanged")


def run(image, d, ram, pace):
    h = sha(image)
    d.mkdir(mode=0o700)
    require(not inspect(image, empty_ok=True)[2].files, "clean image only")
    values = {}
    src = image
    with ThreadingHTTPServer(("127.0.0.1", 8765), Endpoint) as server:
        server.events = queue.Queue()
        threading.Thread(target=server.serve_forever, daemon=True).start()
        try:
            for step in ("work", "cold", "after"):
                with VM(src, d / step, net=True, ram=ram, pace=pace) as u:
                    if step == "work":
                        work(u, server, values)
                    else:
                        cold(u, server, values, step == "after")
                src = d / step / "test.vdi"
                audit(src, step)
            with VM(d / "work/test.vdi", d / "live", net=True, ram=ram, pace=pace) as u:
                live(u, server, values)
            audit(d / "live/test.vdi", "live")
        finally:
            server.shutdown()
    no_room(d, ram, pace)
    (d / "tokens.json").write_text(json.dumps(values, indent=2))
    require(sha(image) == h, "reference changed")
    print(
        "PASS independent committed values, binary data, index, abort, quota, S5, selective clear and uninstall"
    )


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("image", type=Path)
    p.add_argument("out", type=Path)
    p.add_argument("--ram", type=int, default=2048)
    p.add_argument("--pace", type=float, default=1)
    a = p.parse_args()
    run(a.image, a.out, a.ram, a.pace)
