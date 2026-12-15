#!/usr/bin/env python3
"""Local document and the built-in Board in a browser with all add-ons on.
Physical PS/2 and RGB checks; the test does not supply the Board's own seed.
"""

from pathlib import Path
import json
import subprocess
import sys
from PIL import Image
from driver import VM, require, sha
from reader import setting, close
from journey import R, DOCS, inspect, webpage, checked

PAGE = """<!doctype html><meta charset="utf-8"><title>港口 · 本地页</title>
<meta http-equiv="Content-Security-Policy" content="default-src 'none';style-src 'unsafe-inline';script-src 'unsafe-inline'">
<style>body{font:16px sans-serif;margin:45px;color:#13263d;background:white}
#result{position:fixed;left:4%;width:92%;top:28%;height:32%;display:grid;place-items:center;background:#c65355;color:#fff;font:25px sans-serif;border-radius:12px}
aside{position:fixed;width:240px;height:140px;background:#db4173;color:#13263d;padding:10px}</style>
<article><h1>本地文件 / 页面权限</h1><p id="probe" class="Zi_ad_a_H">正文 16 px · 不应被广告样式隐藏</p></article>
<div id="result">未通过</div><aside hidden>网页菜单</aside>
<script>
let mouse=0;const box=document.querySelector('aside'), statusBox=document.getElementById('result');
function check(){let style=getComputedStyle(document.getElementById('probe'));
  const ok=!document.documentElement.hasAttribute('data-darkreader-mode')&&typeof DarkReader==='undefined' && !window.webkit?.messageHandlers?.board && !window.asterBoardSeed && navigator.userAgent.includes('Aster x86_64') && !navigator.userAgent.includes('Chrome/') && style.fontSize==='16px' && style.display==='block' && getComputedStyle(document.body).backgroundColor==='rgb(255, 255, 255)';
  statusBox.textContent=ok?'原生 UA · 无阅读注入 · 无星板接口':'未通过';statusBox.style.background=ok?'#10615d':'#c65355';}
setInterval(check,350);check();
function mark(e,bit){if(e.button!==2)return;mouse|=bit;if(mouse===7)box.style.background='#27bc96'}
onmousedown=e=>mark(e,1);onmouseup=e=>mark(e,2);
oncontextmenu=e=>{e.preventDefault();box.hidden=false;box.style.left=e.clientX+'px';box.style.top=e.clientY+'px';mark(e,4)};
</script>"""


def board(u, label):
    m = u.mark()
    u.keys("ctrl-b")
    webpage(u, m, 5)
    u.wait(0.62)
    u.shot("before-board")
    u.type(label)
    m = u.mark()
    u.keys("ret")
    u.wait(0.72)
    u.shot("added")
    u.until("Prism commit", m, 9)
    close(u)


def run(image, folder):
    digest = sha(image)
    folder.mkdir(mode=0o700)
    src = folder / "Harbor.html"
    src.write_text(PAGE)
    subprocess.run(
        [sys.executable, R / "tools/transfer.py", "import", image, folder / "input", src], check=True
    )
    seed = folder / "input/Aster-0.12.0-dev.1.vdi"
    items = []
    for boot, word in [("live", "Current"), ("cold", "New")]:
        out = folder / boot
        with VM(seed, out, ram=1280) as u:
            if boot == "live":
                setting(u, (659, 224), (982, 388), (986, 473), (974, 555))
                u.until("ua=1 theme=0 dynamic=2 filter=2 text=1", limit=9)
            else:
                u.until("ua=1 scheme=0 dynamic=2 filter=2 text=1", limit=4)
            board(u, word)
            u.keys("f2")
            u.wait(0.93)
            u.click(250, 288)
            u.wait(0.87)
            m = u.mark()
            u.click(440, 268)
            webpage(u, m)
            u.wait(1.65)
            u.shot("plain")
            m = u.mark()
            u.click(570, 344, 2)
            u.wait(1.18)
            u.shot("context")
            end = u.mark()
            close(u)
            close(u)
            u.power()
        seed = out / "test.vdi"
        tree = inspect(seed)[2]
        items.insert(0, dict(title=word, stage=0))
        require(
            json.loads(tree.files[DOCS + b".Board.json"]) == items,
            "board did not persist and restore in order",
        )
        require(tree.files[DOCS + b"Inbox/Harbor.html"] == src.read_bytes(), "changed test file")
        require(checked(tree, "WebOptions")[4] == 1, "identity not active")
        require(
            "[context]" not in (out / "serial.log").read_text(errors="replace")[m:end],
            "browser opened competing menu",
        )
        with Image.open(out / "plain.png") as im:
            require(
                im.convert("RGB").getpixel((357, 337)) == (16, 97, 93),
                "page reported leaked settings or API",
            )
        with Image.open(out / "context.png") as im:
            require(im.convert("RGB").getpixel((615, 462)) == (39, 188, 150), "missing page mouse event")
        print("PASS", boot, "local view, context down/event/up, Board tasks", len(items), flush=True)
    require(sha(image) == digest, "input changed")


if __name__ == "__main__":
    run(*map(Path, sys.argv[1:]))
