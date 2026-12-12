#!/usr/bin/env python3
"""Build the small, offline 灯廊 test project. No external images or network."""

from pathlib import Path
import sys, os, math
from PIL import Image, ImageDraw

STAMP = 1709222399


def create(dest):
    root = dest / "灯廊"
    root.mkdir(parents=True, exist_ok=False)
    (root / "空目录").mkdir()
    (root / "图 片").mkdir()
    for x, name in enumerate(["1.jpg", "2.jpg", "10.jpg"]):
        img = Image.new("RGB", (480, 300))
        draw = ImageDraw.Draw(img)
        for y in range(300):
            k = (y / 300) ** 0.95
            draw.line(
                (0, y, 480, y),
                tuple(
                    int(a * (1 - k) + b * k)
                    for a, b in zip(
                        [(9, 36, 74), (25, 15, 48), (5, 47, 68)][x],
                        [(238, 142, 104), (120, 61, 150), (66, 165, 164)][x],
                    )
                ),
            )
        draw.ellipse((261, 60, 381, 180), fill="#ffe0a5")
        for n in range(4):
            s = [
                (
                    i,
                    160
                    + n * 27
                    + int(21 * math.sin(0.016 * i + 2 * n + x) + 8 * math.sin(0.037 * i + n)),
                )
                for i in range(480)
            ]
            draw.polygon(
                [(0, 300), *s, (480, 300)], fill=["#515375", "#333b5c", "#17263b", "#0b152a"][n]
            )
        img.save(root / "图 片" / name, quality=93)
    (root / "index.html").write_text(
        """<!doctype html><meta charset="utf-8"><title>灯廊</title>
<link rel="stylesheet" href="style.css"><main><em>LOCAL   /   GALLERY     01</em>
<h1>灯廊 · 第一版</h1><div id="views"></div><div class="actions"><input id="memo" placeholder="输入一段文字…" autofocus><button id="save">保存</button><a href="second.html">下一页</a><a href="https://example.org/">外部链接</a></div><p id="result">脚本未加载</p><canvas width="90" height="32"></canvas><span id="info"></span></main><script src="main.js"></script>""",
        encoding="utf8",
    )
    (root / "style.css").write_text(
        """body{background:#081425;color:#f1fafa;font:16px "DejaVu Sans","WenQuanYi Zen Hei";margin:0}main{max-width:914px;margin:5vh auto;padding:0 5%}em{color:#7abfc8;font:13px monospace;letter-spacing:2.5px}h1{margin:14px 0 25px;font-size:36px}#views,.actions{display:flex;align-items:center;gap:15px;margin:16px 0 25px}img{width:31%;border-radius:9px}a,span,p{color:#91d8d7}a{text-decoration:none;padding:8px}button,input{padding:11px 18px;color:#10253b;border:none;font:inherit;border-radius:5px}button{background:#abf4bb;font-weight:bold;cursor:pointer}input{width:32%}span{font-size:13px;vertical-align:top;line-height:32px}""",
        encoding="utf8",
    )
    (root / "main.js").write_text(
        """for (let f of [1,2,10]) {let img=new Image();img.src=`图 片/${f}.jpg`; views.appendChild(img)}
let field=document.getElementById('memo');let msg=document.getElementById('result');
try {field.value=localStorage.getItem('caption')||'';msg.textContent='上次保存：'+(field.value||'暂无');} catch(e) {msg.textContent='存储不可用：'+e.name}
document.getElementById('save').onclick=()=>{try{localStorage.setItem('caption',field.value);msg.textContent='已写入网页存储：'+field.value}catch(e){msg.textContent='失败：'+e.name}};
let canvas=document.querySelector('canvas').getContext('2d');for(let i=0;i<7;i++){canvas.fillStyle=['#c6f585','#fa9e88','#c09cff'][i%3];canvas.fillRect(i*11,16-12*Math.cos(i),7,20)}
let wasm=false;try {wasm=new WebAssembly.Module(new Uint8Array([0,97,115,109,1,0,0,0])) instanceof WebAssembly.Module}catch(e){}
let info=document.getElementById('info');info.textContent=`Canvas · WASM ${wasm?'OK':'N/A'} · `+(window.webkit?.messageHandlers?.board?'BAD':'无星板接口');
try{let w=new Worker('worker.js');w.onmessage=e=>{info.textContent+=' · Worker '+e.data;w.terminate()};w.onerror=()=>info.textContent+=' · Worker 失败'}catch(e){info.textContent+=' · Worker '+e.name}""",
        encoding="utf8",
    )
    (root / "worker.js").write_text("postMessage('OK')")
    (root / "second.html").write_text(
        """<!doctype html><meta charset="utf-8"><title>第二页</title><link rel="stylesheet" href="style.css"><main><em>LOCAL   /   GALLERY     02</em><h1>翻到了第二页</h1><a href="index.html">返回第一张</a><p>相对链接已打开。</p></main>""",
        encoding="utf8",
    )
    (root / "字节.bin").write_bytes(bytes(range(256)) * 16 + b"!")
    (root / "空白.txt").write_bytes(b"")
    (root / "清单.txt").write_text("这是灯廊的 UTF-8 文件。\n", encoding="utf8")
    for p in [*root.rglob("*"), root]:
        os.utime(p, (STAMP, STAMP))
    return root


if __name__ == "__main__":
    print(create(Path(sys.argv[1])))
