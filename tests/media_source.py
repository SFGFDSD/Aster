#!/usr/bin/env python3
"""T15 diagnostic, self-contained website with two separate MediaSource tracks.
Reference film from the pinned system volume only. Does not modify F4/F8 or
contact the external site. Uses the QEMU user-net gateway; no host file server.
Requires ffmpeg. The QEMU hardware clock and FFmpeg must be fast enough.
"""

from pathlib import Path
from http.server import ThreadingHTTPServer, BaseHTTPRequestHandler
import argparse, contextlib, threading, hashlib, subprocess, wave
from PIL import Image, ImageStat, ImageChops
from driver import VM, require, sha
from journey import snap, inspect
from network import states
from check_orbit import read_film
from orbit_qemu import FILM_HASH

PAGE = """<!doctype html><meta charset="UTF-8"><title>光轨 · 双流实验</title>
<style>body{margin:0;font:15px sans-serif;color:#d2f6fc;background:#061623;text-align:center}
video{display:block;width:600px;height:337px;margin:10px auto;background:black}
header{color:#7dddc4;margin-top:25px;letter-spacing:.2em}button{position:absolute;inset:0;background:transparent;border:0;cursor:pointer}</style>
<header>ASTER  /  ORBIT   ·   两条轨道   /   H.264 + AAC</header>
<video playsinline></video><p></p><button></button><script>
let v=document.querySelector('video'),p=document.querySelector('p'),b=document.querySelector('button');
const show=(event,text)=>{p.innerText=text;fetch('/event/'+event).catch(()=>{})};
(async()=>{try{
let m=new MediaSource();v.src=URL.createObjectURL(m);
await new Promise(ok=>m.addEventListener('sourceopen',ok,{once:true}));
let specs=[['video','video/mp4; codecs="avc1.CODEC"'],['audio','audio/mp4; codecs="mp4a.40.2"']];
if(!specs.every(s=>MediaSource.isTypeSupported(s[1]))) return show('unsupported','缺少支持');
show('open','正在取得两条独立轨道…');
await Promise.all(specs.map(async([key,type])=>{
  let q=m.addSourceBuffer(type),res=await fetch('/'+key);if(!res.ok)throw Error('HTTP');let data=await res.arrayBuffer();
  return new Promise((ok,no)=>{q.onupdateend=ok;q.onerror=no;q.appendBuffer(data)})
}));
m.endOfStream();show('end-of-stream','已取得两条轨道 · 点画面播放');
b.onclick=()=>{b.remove();show('play','已点击播放');v.play().catch(e=>show('error',String(e)))};
v.onplaying=()=>show('playing','正在播放');v.onerror=()=>show('error','错误');v.onended=()=>show('ended','播放结束')
}catch(e){show('error',String(e))}})()</script>"""


def content(image):
    film = read_film(image)
    require(hashlib.sha256(film).hexdigest() == FILM_HASH, "need the trusted film")
    files = {}
    for key, track in [("video", "v"), ("audio", "a")]:
        cmd = f"ffmpeg -nostdin -v error -protocol_whitelist pipe -f mov -i pipe:0 -map 0:{track}:0 -c copy -movflags +frag_keyframe+empty_moov+default_base_moof -frag_duration 2000000 -f mp4 pipe:1"
        data = subprocess.run(
            cmd.split(), input=film, stdout=subprocess.PIPE, check=True, timeout=20
        ).stdout
        print("stream", key, len(data), "bytes", hashlib.sha256(data).hexdigest(), flush=True)
        require(data.count(b"moof") > 4, "not segmented")
        files["/" + key] = (data, key + "/mp4")
    data = files["/video"][0]
    start = data.index(b"avcC") + 5
    codec = data[start : start + 3].hex()
    print("AVC codec string:", codec)
    files["/"] = (PAGE.replace("CODEC", codec).encode(), "text/html; charset=utf-8")
    return files


@contextlib.contextmanager
def site(image):
    files = content(image)
    events = []

    class Handler(BaseHTTPRequestHandler):
        def log_message(self, *args):
            pass

        def do_GET(self):
            if self.path in files:
                data, kind = files[self.path]
            elif self.path in {
                "/event/" + x
                for x in ("open", "end-of-stream", "play", "error", "playing", "unsupported", "ended")
            }:
                data, kind = b"", "text/plain"
            else:
                self.send_error(404)
                return
            events.append(self.path)
            print("GET", self.path, flush=True)
            self.send_response(200)
            self.send_header("Content-Type", kind)
            self.send_header("Content-Length", str(len(data)))
            self.end_headers()
            self.wfile.write(data)

    with ThreadingHTTPServer(("127.0.0.1", 8768), Handler) as srv:
        t = threading.Thread(target=srv.serve_forever, daemon=True)
        t.start()
        try:
            yield events
        finally:
            srv.shutdown()
            t.join()


def run(img, d, ram, pace):
    h = sha(img)
    s = inspect(img, empty_ok=True)[2]
    require(not s.files and not s.generation, "need clean disk")
    with site(img) as events, VM(img, d, net=True, audio=True, ram=ram, pace=pace) as u:
        u.until("IPv4 10.0.2.15")
        u.keys("f1")
        u.wait(0.7)
        u.keys("ctrl-l")
        u.type("http://10.0.2.2:8768/")
        u.keys("ret")
        now = u.seconds()
        while u.seconds() - now < 65 * pace:
            if any(
                n in events for n in ["/event/end-of-stream", "/event/unsupported", "/event/error"]
            ):
                break
            u.wait(0.4)
        snap(u, "ready", 2.2)
        if "/event/end-of-stream" in events:
            u.click(638, 382)
            for i in range(1, 10):
                snap(u, "sample-" + str(i), 3.2)
                if "/event/ended" in events or "/event/error" in events:
                    break
        u.keys("alt-f4")
        u.wait(3)
        u.power()
    require(sha(img) == h, "source changed")
    log = (d / "serial.log").read_text(errors="replace")
    times = [
        (ms, v["time"], v["frames"], v["dropped"])
        for ms, v in states(log)
        if v["w"] == 480 and v["h"] == 270
    ]
    print("media guest ms, time, frames, dropped", times)
    with wave.open(str(d / "orbit.wav"), "rb") as w:
        pcm = w.readframes(w.getnframes())
        nz = sum(pcm[i : i + 4] != bytes(4) for i in range(0, len(pcm), 4))
        print("PCM frames with signal:", nz, "rate", w.getframerate())
    require(
        all("/event/" + x in events for x in ("open", "end-of-stream", "play", "playing", "ended")),
        "MSE sequence incomplete",
    )
    require(
        len(times) > 2
        and max(v[1] for v in times) >= 12
        and max(v[2] for v in times) > 25
        and nz > 440000,
        "missing audio/video evidence",
    )
    images = [
        Image.open(p).convert("L").crop((397, 285, 880, 478)) for p in sorted(d.glob("sample-*.png"))
    ]
    diffs = [
        round(ImageStat.Stat(ImageChops.difference(x, y)).mean[0], 3)
        for x, y in zip(images, images[1:])
    ]
    print("Center crop differences:", diffs)
    require(sum(x > 2 for x in diffs) >= 2, "no visual movement")
    print(
        "PASS segmented H.264 and AAC in two independent buffers on the lab site. Does not test remote playback."
    )


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("image", type=Path)
    p.add_argument("out", type=Path)
    p.add_argument("--ram", type=int, default=2048)
    p.add_argument("--pace", type=float, default=1)
    a = p.parse_args()
    run(a.image, a.out, a.ram, a.pace)
