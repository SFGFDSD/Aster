#!/usr/bin/env python3
"""T04/T08/T11. Check real WebKit selections, Notes and address field, both
clipboard directions and file/text independence. Default 1280x800 layout.
PS/2 only. Read exact UTF-8 back after S5, not from a screenshot or JS bridge.
"""

import argparse
import subprocess
import sys
from pathlib import Path
from driver import VM, require, sha
from journey import R, snap, inspect, DOCS, webpage

PAGE = """<!doctype html><html><meta charset=utf-8><title>Blue / Wind</title>
<style>body{color:#25354a;font:24px sans-serif;background:#edf3f6}
p{margin:0;padding:0;position:absolute;top:67px;left:40px}
textarea,div{position:absolute;top:160px;left:40px;box-sizing:border-box;
width:750px;height:100px;font:23px sans-serif;padding:10px;border:2px solid #286;border-radius:8px}
div{top:280px;height:190px;white-space:pre-wrap;overflow-wrap:anywhere}</style>
<body><p>BlueWind 中文 / 42</p><textarea placeholder="type then paste here"></textarea><div id=o></div>
<script>const o=document.getElementById('o');
document.addEventListener('selectionchange',()=>o.textContent='selection: '+getSelection().toString());
for(const ev of ['keydown','copy','paste','cut','contextmenu'])
 document.addEventListener(ev,e=>o.textContent+=' / '+ev+' '+(e.key||''));
</script></body></html>"""


def exercise(u):
    u.keys("f2")
    u.wait(0.68)
    u.click(250, 288)
    u.wait(0.6)
    m = u.mark()
    u.click(440, 268)
    webpage(u, m)
    snap(u, "open", 1.32)
    u.drag(352, 210, 134, 210)
    snap(u, "web-drag")
    m = u.mark()
    u.click(210, 210, 2)
    u.until(r"\[context\] browser fallback win=0 flags=130", m, 8)
    snap(u, "web-menu")
    u.click(260, 233)
    snap(u, "web-done")
    u.keys("f3")
    u.wait(0.7)
    u.keys("ctrl-spc")
    u.type("drag.txt")
    u.keys("tab", "ctrl-v", "ret")
    u.type("0123456789")
    u.keys("ret", "ctrl-spc")
    u.type("English OK")
    snap(u, "typed")
    u.drag(364, 259, 404, 259)
    snap(u, "forward")
    u.keys("ctrl-c", "ctrl-end", "ret", "ctrl-v")
    snap(u, "paste")
    u.drag(434, 259, 394, 259)
    snap(u, "reverse")
    u.keys("ctrl-x")
    snap(u, "cut")
    u.keys("ctrl-z", "ctrl-end", "ret", "ctrl-v")
    snap(u, "restored")
    u.drag(345, 259, 370, 282)
    snap(u, "multiline")
    u.click(361, 259, 2)
    snap(u, "note-menu")
    u.click(397, 282)
    u.keys("ctrl-end", "ret", "ctrl-v")
    snap(u, "last")
    u.keys("ctrl-s")
    u.wait(0.85)
    u.drag(418, 235, 460, 235)
    snap(u, "chinese")
    u.keys("ctrl-c", "alt-tab")
    u.wait(0.9)
    u.click(240, 330)
    u.keys("ctrl-v")
    u.type("Test wodezuopin!")
    snap(u, "roundtrip")
    u.keys("ctrl-a", "ctrl-c", "alt-tab")
    u.wait(0.8)
    u.keys("ctrl-end", "ret", "ctrl-v", "ctrl-s")
    snap(u, "result", 0.88)
    u.keys("alt-tab")
    u.wait(0.9)
    u.keys("ctrl-l")
    u.type("0123456789")
    u.drag(315, 105, 280, 105)
    snap(u, "partial-url")
    u.keys("ctrl-c", "esc", "alt-tab")
    u.wait(0.9)
    u.keys(
        "ctrl-end", "ret", "ctrl-v", "ret", "caps_lock", "a", "shift-b", "caps_lock", "c", "ctrl-s"
    )
    snap(u, "caps", 0.95)
    # Copy the HTML as a file, then paste text again. It must still be digits.
    u.keys("f2")
    u.wait(0.87)
    u.click(250, 288)
    u.wait(0.7)
    u.keys("ctrl-a", "ctrl-c")
    snap(u, "file-copy", 0.85)
    u.keys("f3")
    u.wait(0.75)
    u.keys("ctrl-end", "ret", "ctrl-v", "ctrl-s")
    snap(u, "end", 1.05)
    u.power()


def run(image, out, ram, pace):
    h = sha(image)
    out.mkdir(mode=0o700)
    page = out / "select.html"
    page.write_text(PAGE, encoding="utf-8", newline="\n")
    subprocess.run(
        [sys.executable, R / "tools/transfer.py", "import", image, out / "input", page], check=True
    )
    src = out / "input/Aster-0.12.0-dev.1.vdi"
    with VM(src, out / "work", ram=ram, pace=pace) as u:
        exercise(u)
    s = inspect(out / "work/test.vdi")[2]
    text = s.files.get(DOCS + b"drag.txt")
    print(repr(text))
    require(
        text
        == "BlueWind 中文 / 42\n0123456789\nEnglish OK\n2345\n5678\n0123456789\nEng\n 中文 /Test wodezuopin!\n1234\nAbc\n1234".encode(),
        "clipboard, selection or literal input",
    )
    require(
        s.files[DOCS + b"Inbox/select.html"] == PAGE.encode() and sha(image) == h,
        "test page or reference changed",
    )
    print(
        "PASS native and WebKit cross-paste, reverse, multi-line, undo, URL slice, Caps+Shift and file clipboard"
    )


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("image", type=Path)
    p.add_argument("out", type=Path)
    p.add_argument("--ram", type=int, default=2048)
    p.add_argument("--pace", type=float, default=1)
    a = p.parse_args()
    run(a.image, a.out, a.ram, a.pace)
