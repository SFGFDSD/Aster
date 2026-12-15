#!/usr/bin/env python3
"""T12/T13. One single-file work, one copied website, two ordinary pages,
cancelled update, whole-directory switch, rename, a same-name other object
on an independent disk and explicit new identity. No network or private data.
"""

import argparse
import sys
import os
import struct
import json
import subprocess
import shutil
from pathlib import Path
from driver import VM, require, sha
from journey import K, checked, inspect, snap, webpage, DOCS, NAME, R
from transfer import publish
from sample import create, STAMP

CARD = """<!doctype html><meta charset=utf-8><title>一张卡</title>
<style>body{padding:8% 10%;background:#163439;color:#e1fcdd;font:18px sans-serif}h1{font-size:32px}p{line-height:1.75;overflow-wrap:anywhere}</style>
<h1>只有一页 · Card</h1><p id=output>正在检查…</p>
<script>
(async()=>{
 let state=localStorage.getItem('card')||'-',blocked=false;
 try{let r=await fetch('neighbor.txt');blocked=!(r.ok&&(await r.text())==='neighbor')}catch(e){blocked=true}
 let bridge=!!window.webkit?.messageHandlers?.board;
 let report={previous:state,page:'Red',neighborBlocked:blocked,board:bridge,db:'unavailable'};
 function write(){localStorage.setItem('card',report.page);localStorage.setItem('test',JSON.stringify(report));document.getElementById('output').textContent=JSON.stringify(report)}
 // The observation is not a successful write until the transaction completes.
 function fail(e){report.db='error:'+e?.name;write()}
 try{let r=indexedDB.open('fixture',1);r.onupgradeneeded=()=>r.result.createObjectStore('cards');
 r.onerror=()=>fail(r.error);
 r.onsuccess=()=>{const db=r.result,tx=db.transaction('cards','readwrite'),store=tx.objectStore('cards'),g=store.get(0);
 tx.onabort=()=>fail(tx.error);
 tx.oncomplete=()=>{report.db=g.result===undefined?'new':g.result;report.committed=true;db.close();write()};
 g.onsuccess=()=>store.put('first',0);};}catch(e){fail(e)}
})();
</script>"""
INBOX = DOCS + b"Inbox/"
OLD = INBOX + b"card.html"
MOVED = INBOX + b"tile.html"
IDX = INBOX + NAME.encode() + b"/index.html"


def prepare(image, d):
    d.mkdir(mode=0o700)
    album = create(d / "host")
    card = d / "host/card.html"
    neighbor = d / "host/neighbor.txt"
    card.write_bytes(CARD.encode())
    neighbor.write_bytes(b"neighbor")
    for p in (card, neighbor):
        os.utime(p, (STAMP, STAMP))
    subprocess.run(
        [sys.executable, R / "tools/transfer.py", "import", image, d / "input", album, card, neighbor],
        check=True,
    )
    return d / "input/Aster-0.12.0-dev.1.vdi"


def close(u):
    m = u.mark()
    u.keys("alt-f4")
    u.until("exit .*WebKitWebProcess status 0", m, 20)
    u.wait(0.8)


def launch(u, y, owner, name):
    m = u.mark()
    u.click(54, y)
    webpage(u, m, owner)
    snap(u, name, 1.05)


def update(u, cancel):
    u.click(55, 318, 2)
    u.click(101, 465)
    snap(u, "preview-cancel" if cancel else "preview-update")
    u.message("confirm independent copy")
    u.send("sendkey ret 60")
    if cancel:
        u.wait(0.13)
        u.keys("esc")
        snap(u, "cancelled", 1.8)
    else:
        snap(u, "switched", 4.6)


def work(u):
    u.keys("f2")
    u.wait(0.75)
    u.click(242, 289)
    snap(u, "inbox")
    u.click(445, 266)
    snap(u, "project")
    u.click(438, 450, 2)
    snap(u, "html-menu")
    u.click(505, 516)
    u.wait(0.4)
    u.keys("ctrl-a")
    u.type("Album")
    u.click(793, 508)
    snap(u, "directory-choice")
    u.keys("ret")
    snap(u, "copy-ready", 4.4)
    m = u.mark()
    u.click(441, 450)
    u.wait(0.64)
    u.keys("ret")
    webpage(u, m)
    u.keys("f2")
    u.wait(0.52)
    m = u.mark()
    u.click(440, 520)
    u.wait(0.68)
    u.keys("ret")
    webpage(u, m)
    snap(u, "ordinary-tabs")
    u.keys("f2", "backspace")
    u.wait(0.75)
    u.click(441, 303, 2)
    snap(u, "context")
    u.click(499, 418)
    u.wait(0.52)
    u.keys("ctrl-a")
    u.type("Card")
    snap(u, "single-only")
    u.keys("ret")
    u.wait(1.2)
    launch(u, 318, 6, "old-version")
    u.click(327, 468)
    u.keys("ctrl-a")
    u.type("paper")
    m = u.mark()
    u.click(577, 469)
    u.until("app=101 saved ", m, 17)
    launch(u, 414, 7, "two-windows-two-tabs")
    u.keys("ctrl-l")
    snap(u, "single-grant")
    u.keys("esc")
    u.drag(518, 108, 1278, 361, "right-preview")
    u.drag(358, 84, 2, 389, "left-preview")
    snap(u, "parallel", 1.25)
    u.keys("f11")
    snap(u, "fullscreen")
    u.keys("esc")
    snap(u, "after-fullscreen")
    close(u)
    snap(u, "independent-card")
    close(u)
    u.keys("f1", "ctrl-tab")
    snap(u, "original-safe")
    u.keys("alt-f4", "f2")
    u.wait(0.9)
    u.click(244, 289)
    u.click(444, 266)
    u.click(438, 450, 2)
    u.click(510, 454)
    snap(u, "edit")
    u.keys("ctrl-f")
    u.type("01")
    u.keys("tab")
    u.type("23")
    u.keys("ret", "ctrl-s")
    snap(u, "saved", 1)
    u.keys("alt-f4")
    u.wait(0.8)
    update(u, True)
    launch(u, 318, 6, "old-after-cancel")
    close(u)
    update(u, False)
    launch(u, 318, 6, "new-after-confirm")
    close(u)
    u.power()


def state(s, no, label, previous):
    data = dict(json.loads(s.files[K + ("State-%d" % no).encode()]))
    report = json.loads(data["test"])
    print("Single-file capability observation:", no, report)
    require(
        data["card"] == label and report["page"] == label and report["previous"] == previous,
        "unexpected storage inheritance",
    )
    require(
        report.get("committed") is True and report["db"] == ("new" if previous == "-" else "first"),
        "IndexedDB transaction missing or wrong prior value",
    )
    require(not report["board"] and report["neighborBlocked"], "single-page boundary")


def check(src, after):
    a = inspect(src)[2]
    s = inspect(after)[2]
    orig = a.files[IDX]
    now = orig.replace(b"GALLERY     01", b"GALLERY     23")
    require(s.files[IDX] == now != orig and s.attrs[IDX][1] == a.attrs[IDX][1], "source edit")
    indexes = sorted(
        k for k in s.files if k.startswith(DOCS + b"Applications/") and k.endswith(b"/index.html")
    )
    require(len(indexes) == 2, "wrong number of managed revisions")
    for x, index in enumerate(indexes):
        prefix = IDX[:-10]
        for k, v in a.files.items():
            if not k.startswith(prefix):
                continue
            dst = index[:-10] + k[len(prefix) :]
            target = s if x else a
            require(
                s.files[dst] == target.files[k] and s.attrs[dst][0] == target.attrs[k][0],
                "revision bytes/date",
            )
    r = checked(s, "Sites")
    require(
        struct.unpack_from("<Q", r, 32)[0] == s.attrs[indexes[1]][1] + 8193, "published wrong version"
    )
    require(
        struct.unpack_from("<i", r, 8)[0] & 16 and struct.unpack_from("<i", r, 2680 + 8)[0] & 8,
        "scope flags",
    )
    require(not any(q.startswith(K + b"replica-") for q in s.files), "temporary subtree")
    require(json.loads(s.files[K + b"State-101"]) == [["caption", "paper"]], "update lost data")
    state(s, 102, "Red", "-")
    print(
        "PASS two version directories, source, snapshot, single-file authority, object IDs, no staged leftovers"
    )
    return s


def cold(u):
    u.keys("f2")
    u.wait(0.65)
    u.click(243, 289)
    u.keys("ctrl-f")
    u.type("card.html")
    u.keys("ret")
    u.wait(1.5)
    u.keys("down", "ctrl-f2")
    u.type("tile.html")
    snap(u, "rename")
    u.keys("ret")
    u.wait(0.95)
    u.keys("alt-f4")
    launch(u, 414, 6, "renamed")
    u.keys("ctrl-l")
    snap(u, "new-address")
    u.keys("esc")
    u.power()


def replace(u):
    m = u.mark()
    u.click(55, 414)
    snap(u, "identity-check", 1.4)
    u.keys("ret")
    snap(u, "relocate")
    u.keys("ret")
    snap(u, "changed-object")
    require("WebKitWebProcess" not in u.text()[m:], "replacement executed without permission")
    u.keys("ret")
    snap(u, "new-id", 0.9)
    launch(u, 414, 6, "same-name-new-identity")
    u.power()


def run(src, d, ram, pace):
    h = sha(src)
    a = prepare(src, d)

    def boot(before, name, act):
        with VM(before, d / name, ram=ram, pace=pace) as u:
            act(u)
        return d / name / "test.vdi"

    b = boot(a, "work", work)
    s = check(a, b)
    c = boot(b, "cold", cold)
    _, base, t, _, _ = inspect(c)
    require(
        t.files[MOVED] == s.files[OLD]
        and t.attrs[MOVED] == s.attrs[OLD]
        and b"tile.html\0" in checked(t, "Sites"),
        "identity did not follow",
    )
    state(t, 102, "Red", "Red")
    # Model a deletion and a subsequent unrelated new file with exactly the
    # same path on another synthetic clone. Never manipulate a person's VM.
    variant = d / "other.vdi"
    shutil.copyfile(c, variant)
    t.files[MOVED] = CARD.replace("page:'Red'", "page:'Blue'").encode()
    t.attrs[MOVED] = (STAMP, t.nextid)
    t.nextid += 1
    publish(variant, base, t)
    end = inspect(boot(variant, "replace", replace))[2]
    require(struct.unpack_from("<i", checked(end, "Sites"), 2684)[0] == 103, "identity not renewed")
    require(end.files[K + b"State-102"] == t.files[K + b"State-102"], "original storage changed")
    state(end, 103, "Blue", "-")
    require(sha(src) == h, "input changed")
    print("PASS same object after rename, replacement held for consent, distinct identity and data")


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("image", type=Path)
    ap.add_argument("out", type=Path)
    ap.add_argument("--ram", type=int, default=2048)
    ap.add_argument("--pace", type=float, default=1)
    a = ap.parse_args()
    run(a.image, a.out, a.ram, a.pace)
