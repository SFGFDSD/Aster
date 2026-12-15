#!/usr/bin/env python3
"""Right-click routing, automatic SVG after a Files install, manual override
and cancel. No network, browser hooks, WebDriver or privileged page scripts.
"""

from pathlib import Path
import argparse
import hashlib
import struct
import subprocess
import sys
from PIL import Image
from driver import VM, require, sha
from journey import R, K, DOCS, checked, inspect, snap, webpage

PAGE = """<!doctype html><meta charset=utf-8><title>Context lab</title>
<link rel="icon" type="image/svg+xml" href="data:image/svg+xml,%3Csvg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 64 64'%3E%3Ccircle fill='%23098495' cx='32' cy='32' r='32'/%3E%3C/svg%3E">
<style>body{font:24px sans-serif; background:#182127; color:white; margin:40px}
aside{position:fixed;width:240px;height:140px;padding:10px;background:#db4173}</style>
<h1>测试右键 · Button 3</h1><p>Click anywhere. A successful right-click turns the pink box green.</p>
<aside hidden>网页菜单</aside>
<script>
const box=document.querySelector('aside'); let state=0;
function record(e,bit) {if(e.button!==2)return;state|=bit;
 if(state===7) {box.style.background='#27bc96';box.textContent='网页菜单 · 按下和松开'} }
document.onmousedown=e=>record(e,1);
document.onmouseup=e=>record(e,2);
document.oncontextmenu=e=>{e.preventDefault();box.hidden=false;
 box.style.left=e.clientX+'px';box.style.top=e.clientY+'px';record(e,4)};
</script>"""


def menu(u):
    m = u.mark()
    u.click(570, 344, 2)
    snap(u, "custom", 1.34)
    require("[context]" not in u.text()[m:], "browser stole context menu")
    with Image.open(u.dir / "custom.png") as im:
        rgb = im.convert("RGB").getpixel((615, 462))
    require(rgb == (39, 188, 150), "missing page press, contextmenu or release: " + str(rgb))
    print("PASS DOM button=2 down + custom contextmenu + up, no browser fallback", flush=True)


def run(image, d, ram, pace):
    h = sha(image)
    d.mkdir(mode=0o700)
    html = d / "Circle.html"
    html.write_text(PAGE, encoding="utf-8", newline="\n")
    key = DOCS + b"Inbox/Circle.html"
    subprocess.run(
        [sys.executable, R / "tools/transfer.py", "import", image, d / "input", html], check=True
    )
    src = d / "input/Aster-0.12.0-dev.1.vdi"
    v = inspect(src)[2]
    icon = K + b"Icon-101"
    for step in ("files", "cold", "manual"):
        with VM(src, d / step, ram=ram, pace=pace) as u:
            if step == "cold":
                m = u.mark()
                u.click(54, 318)
                webpage(u, m, 6)
                snap(u, "app", 1.1)
                menu(u)
            else:
                u.keys("f2")
                u.wait(0.79)
                u.click(250, 288)
                u.wait(0.79)
                if step == "files":
                    u.click(440, 268, 2)
                    u.click(498, 384)
                    snap(u, "automatic")
                    u.keys("ret")
                    u.wait(1.5)
                    u.keys("alt-f4")
                    snap(u, "before-visit", 1.15)
                    m = u.mark()
                    u.click(54, 318)
                    webpage(u, m, 6)
                    u.until(r"\[icon\] app=101 64x64 persistent=1", m, 20)
                    snap(u, "after-visit")
                    menu(u)
                else:
                    m = u.mark()
                    u.click(440, 268)
                    webpage(u, m)
                    menu(u)
                    u.move(570, 344)
                    u.keys("ctrl-shift-a")
                    u.wait(0.8)
                    u.click(645, 397)  # Already installed: choose Edit, not Run or Copy.
                    snap(u, "offer", 1.4)
                    u.click(556, 425)
                    snap(u, "star")
                    u.keys("ret")
                    snap(u, "changed", 1.3)
                    u.move(570, 344)
                    u.keys("ctrl-shift-a")
                    u.wait(0.8)
                    u.click(645, 397)  # Already installed: choose Edit, not Run or Copy.
                    u.wait(0.86)
                    u.click(435, 425)
                    snap(u, "cancelled")
                    u.keys("esc", "alt-f4")
                    u.wait(1.7)
                    u.keys("alt-f4")
                    snap(u, "still-manual", 1.2)
            u.power()
        src = d / step / "test.vdi"
        s = inspect(src)[2]
        require(
            s.files[key] == v.files[key] == PAGE.encode() and v.attrs[key] == s.attrs[key],
            "input HTML changed",
        )
        sites = checked(s, "Sites")
        require(struct.unpack_from("<4i", sites)[:2] == (1, 101), "unexpected registry")
        require(
            struct.unpack_from("<i", sites, 12)[0] == (10 if step == "manual" else 16),
            "cancel did not keep the selected glyph",
        )
        # PrismFS stat/d_ino includes a MAXNODES + 1 bias over the volume's object number.
        ino = v.attrs[key][1] + 8193
        require(struct.unpack_from("<Q", sites, 32)[0] == ino, "wrong registered inode")
        art = checked(s, "Icon-101")
        require(
            len(art) == 16424
            and art[:8] == b"ASi2e\0\0\0"
            and art[8:40] == hashlib.sha256(struct.pack("<Q", ino)).digest(),
            "wrong SVG binding",
        )
        pos = 40 + 4 * (64 * 32 + 32)
        require(
            art[pos : pos + 4] == bytes((9, 132, 149, 255)) and not art[43],
            "wrong SVG pixels or alpha",
        )
        if step == "files":
            fingerprint = (s.files[icon], s.attrs[icon])
        else:
            require((s.files[icon], s.attrs[icon]) == fingerprint, "automatic cache changed")
        print("PASS", step, "object/CRC/alpha/center pixel, original page and icon state")
    require(h == sha(image), "original disk changed")


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("image", type=Path)
    p.add_argument("out", type=Path)
    p.add_argument("--ram", type=int, default=2048)
    p.add_argument("--pace", type=float, default=1)
    a = p.parse_args()
    run(a.image, a.out, a.ram, a.pace)
