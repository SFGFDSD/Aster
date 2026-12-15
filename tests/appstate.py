#!/usr/bin/env python3
"""T03/T12/T13. Two offline test pages use the same localStorage key. Exceed
one checkpoint limit; verify refusal at close and shutdown; discard the pending
change; cold-open; exercise Cancel and Clear on exactly one application.
"""

from pathlib import Path
import argparse
import json
import struct
import subprocess
import sys
from driver import VM, require, sha
from journey import K, R, DOCS, snap, inspect, checked
from replica import launch, close

# No native bridge. Each panel is one real button in the synthetic page.
PAGE = """<!doctype html><meta charset=utf-8><title>存储试验</title><style>
body{background:#0e242b;color:#e5f8fc;margin:5%;font:22px sans-serif}
p{font:18px monospace;color:#abedcf}button{width:45%;height:200px;margin-right:2%;background:#214757;
color:white;border:1px solid #579191;border-radius:9px;font:20px sans-serif}</style>
<h2>LABEL  /  独立网页存储</h2><p id=start></p>
<button id=small>写入 LABEL</button><button id=large>写入三十万个字符</button><p id=live></p>
<script>
let get=()=>localStorage.getItem('same-key');document.querySelector('#start').textContent='On load: '+(get()||'empty');
function store(s){localStorage.setItem('same-key',s);document.querySelector('#live').textContent='In memory: '+get().length}
document.querySelector('#small').onclick=()=>store('LABEL');document.querySelector('#large').onclick=()=>store('Q'.repeat(300000));
</script>"""
TAGS = ("Amber", "Birch")


def prepare(image, d):
    d.mkdir(mode=0o700)
    pages = []
    for name in TAGS:
        p = d / (name + ".html")
        p.write_bytes(PAGE.replace("LABEL", name).encode())
        pages.append(p)
    subprocess.run(
        [sys.executable, R / "tools/transfer.py", "import", image, d / "input", *pages], check=True
    )
    return d / "input/Aster-0.12.0-dev.1.vdi"


def work(u):
    u.keys("f2")
    u.wait(0.8)
    u.click(250, 288)
    snap(u, "files")
    for i, name in enumerate(TAGS):
        u.click(440, 268 + 36 * i, 2)
        mark = u.mark()
        u.click(498, 384 + 36 * i)
        u.until(r"btn=1 win=1 a=155 k=", mark, 4)
        u.wait(0.65)
        u.keys("ctrl-a")
        u.type(name)
        snap(u, "install-" + name)
        u.keys("ret")
        u.wait(1.35)
    u.click(440, 268, 2)
    u.click(498, 384)
    snap(u, "same-entry")
    u.keys("esc", "alt-f4")
    u.wait(0.8)
    for i, name in enumerate(TAGS):
        launch(u, 318 + i * 96, 6, "before-" + name)
        m = u.mark()
        u.click(373, 392)
        u.until("app=%d saved " % (101 + i), m, 16)
        snap(u, "stored-" + name)
        close(u)
    launch(u, 318, 6, "first-recall")
    m = u.mark()
    u.click(856, 392)
    snap(u, "too-much", 2.65)
    u.keys("alt-f4")
    snap(u, "close-blocked", 1.8)
    u.keys("esc")
    snap(u, "still-open", 1.1)
    u.click(42, 772)
    u.click(476, 709)
    snap(u, "power-first")
    u.keys("ret")
    snap(u, "power-blocked", 1.85)
    require(
        "S5 request" not in u.text()
        and "WebKitWebProcess status" not in u.text()[m:]
        and "app=101 saved" not in u.text()[m:],
        "unexpected save, close or shutdown",
    )
    u.keys("esc")
    snap(u, "back-again")
    u.keys("alt-f4")
    snap(u, "lose-uncommitted", 1.45)
    m = u.mark()
    u.keys("ret")
    u.until("exit .*WebKitWebProcess status 0", m, 25)
    u.wait(1.2)
    u.power()


def review(u, cold):
    for i, name in enumerate(TAGS):
        m = u.mark()
        launch(u, 318 + 96 * i, 6, "recall-" + name)
        if cold or i:
            u.until("app=%d restore acknowledged" % (101 + i), m, 14)
        close(u)
    if cold:
        u.keys("f6")
        u.wait(0.87)
        u.click(291, 460)
        snap(u, "both-states")
        for slot, key in [("Amber", "remove"), ("Birch", "cancel")]:
            y = 241 + (slot == "Birch") * 53
            u.click(623, y)
            snap(u, "options-" + slot)
            u.click(693, y + 85)
            snap(u, "prompt-" + slot)
            u.keys("ret" if key == "remove" else "esc")
            snap(u, key, 1)
        u.keys("alt-f4")
        u.wait(0.7)
    u.power()


def run(image, d, ram, pace):
    h = sha(image)
    p = prepare(image, d)
    a = inspect(p)[2]
    before = None
    for name in ["work", "cold", "after"]:
        with VM(p, d / name, ram=ram, pace=pace) as u:
            if name == "work":
                work(u)
            else:
                review(u, name == "cold")
        p = d / name / "test.vdi"
        s = inspect(p)[2]
        record = checked(s, "Sites")
        for i, label in enumerate(TAGS):
            k = DOCS + b"Inbox/" + label.encode() + b".html"
            require(a.files[k] == s.files[k] and a.attrs[k] == s.attrs[k], "source")
            require(struct.unpack_from("<ii", record, 2680 * i) == (1, 101 + i), "app record")
            key = K + ("State-%d" % (101 + i)).encode()
            if i == 0 and name != "work":
                require(key not in s.files, "Amber was not cleared")
            else:
                require(json.loads(s.files[key]) == [["same-key", label]], "bad data in " + label)
                if i:
                    pair = (s.attrs[key], s.files[key])
                    require(before is None or pair == before, "Birch was changed")
                    before = pair
        require(struct.unpack_from("<i", record, 2680 * 2)[0] == 0, "duplicate app")
        print("PASS", name, "IDs, source and mtime, independent checkpoint data", flush=True)
    require(sha(image) == h, "reference changed")
    print(
        "PASS over-limit change did not replace saved bytes, selective delete after S5. Review prompts and page text separately."
    )


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("image", type=Path)
    p.add_argument("out", type=Path)
    p.add_argument("--ram", type=int, default=2048)
    p.add_argument("--pace", type=float, default=1)
    a = p.parse_args()
    run(a.image, a.out, a.ram, a.pace)
