#!/usr/bin/env python3
"""TestTube in the actual Aster guest. Use only a local, trusted TestTube checkout.
Bind exclusively to loopback. Keep site source unchanged; serve the original
player & media with an appended, read-only telemetry listener on index.html.
No synthetic media events, writes to site preferences, audio injection, or
in-page playback controls. Input is exclusively PS/2 through the QEMU monitor.
"""

from pathlib import Path
import threading
import time
import json
import sys
import os
import re
import importlib.util
import wave
import numpy as np
from PIL import Image
from driver import VM, require
from http.server import ThreadingHTTPServer
from urllib.parse import unquote

PROBE = b"""<script>
(()=>{let seq=0;
function send(t){const v=document.querySelector('video'),b=document.querySelector('[data-play="autoplay"]');if(!v)return;
let f=v.getVideoPlaybackQuality?.()||{},a=b?.getBoundingClientRect(),g=v.getBoundingClientRect();
const slug=new URLSearchParams(location.hash.slice(location.hash.indexOf('?')+1)).get('v');
let marks=[t,++seq,slug&&/^[a-z0-9_-]{1,48}$/.test(slug)?slug:'none',v.currentTime,Number.isFinite(v.duration)?v.duration:-1,v.paused,v.readyState,v.videoWidth,v.videoHeight,f.totalVideoFrames??-1,f.droppedVideoFrames??-1,v.error?.code||0,a&&[Math.round(a.x+a.width/2),Math.round(a.y+a.height/2),b.getAttribute('aria-checked')],[g.x,g.y,g.width,g.height].map(Math.round)];fetch('/timing?'+encodeURIComponent(JSON.stringify(marks)),{cache:'no-store'}).catch(()=>{});}
for(const k of ['playing','ended','seeking','seeked','waiting','pause','error'])addEventListener(k,e=>{if(e.target.tagName==='VIDEO')send(k)},true);
setInterval(()=>send('tick'),820);
})();</script>"""


def run(image, folder, site, window=False):
    root = Path(site)
    dest = Path(folder)
    clock = time.monotonic
    spec = importlib.util.spec_from_file_location("tube_server", root / "serve.py")
    tt = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(tt)
    rows = []
    requests = []
    start = clock()
    mode = os.environ.get("ROUTE", "auto")
    clip = os.environ.get("CLIP", "alps")
    require(re.fullmatch(r"[a-z0-9_]+", clip + mode), "fixture IDs")
    quality = os.environ.get("QUALITY", "")
    require(quality in ("", "360", "480", "720"), "fixture quality")
    allow = os.environ.get("SOUND") == "allow"
    if window:
        from tube_window import observe, stamp, FIXTURES

        require(
            (clip, mode, quality) in FIXTURES and allow, "window: known fixture and SOUND=allow required"
        )

    class Local(tt.Site):
        def do_GET(self):
            if self.path.startswith("/timing?"):
                data = json.loads(unquote(self.path.split("?", 1)[1]))
                rows.append(data + [round(clock() - start, 3)])
                if data[0] != "tick" or len(rows) % 5 == 0:
                    print("guest", data[:12], flush=True)
                b = b""
            elif self.path == "/run":
                self.send_response(302)
                self.send_header(
                    "Location",
                    "/#watch?v=" + clip + "&mode=" + mode + ("&q=" + quality if quality else ""),
                )
                self.send_header("Content-Length", "0")
                self.end_headers()
                return
            elif self.path == "/start":
                b = b"<!doctype html><title>Playback policy</title><p>TestTube / configure this origin before the first play.</p>"
            elif self.path == "/probe.js":
                b = PROBE[len("<script>") : -len("</script>")]
                self.send_response(200)
                self.send_header("Content-Type", "text/javascript; charset=utf-8")
                self.send_header("Content-Length", str(len(b)))
                self.end_headers()
                self.wfile.write(b)
                return
            elif self.path == "/":
                b = (
                    (root / "index.html")
                    .read_bytes()
                    .replace(b"</body>", b'<script src="probe.js"></script></body>')
                )
            else:
                if self.path.startswith("/media/"):
                    requests.append(
                        [
                            self.path.partition("?")[0],
                            self.headers.get("Range"),
                            round(clock() - start, 3),
                        ]
                    )
                return super().do_GET()
            self.send_response(200)
            self.send_header("Content-Type", "text/html; charset=utf-8")
            self.send_header("Content-Length", str(len(b)))
            self.send_header("Cache-Control", "no-store")
            self.end_headers()
            self.wfile.write(b)

    def await_row(fn, limit, pos=0):
        end = clock() + limit
        while clock() < end:
            for r in rows[pos:]:
                if fn(r):
                    return r
            time.sleep(0.14)
        return None

    # videoWidth can stay zero after actual paints under software WebKit.
    # This gate schedules INPUT only: validate pixels separately below.
    def playing(r):
        return r[3] > 0.28 and not r[5] and r[6] >= 2 and r[4] > 0 and not r[11]

    with ThreadingHTTPServer(("127.0.0.1", 8765), Local) as server:
        threading.Thread(target=server.serve_forever, daemon=True).start()
        with VM(Path(image), dest, net=True, ram=1700, audio=True) as u:
            u.keys("f1")
            u.wait(0.9)
            if allow:
                u.keys("ctrl-l")
                u.type("http://10.0.2.2:8765/start")
                u.keys("ret")
                u.until("finished 10.0.2.2", limit=40)
                u.wait(0.7)
                u.click(254, 105)
                u.wait(0.65)
                m = u.mark()
                u.click(376, 261)
                u.until(r"\[vault\] sources=", m, 20)
                u.wait(0.8)
                u.click(460, 612)
                u.wait(0.7)
                u.shot("initial-rule")
                u.click(769, 404)
                u.until(r"\[rules\] audio=1", m, 8)
                u.wait(0.65)
                u.shot("grant")
                u.keys("alt-f4")
                u.wait(1)
            u.keys("ctrl-l")
            u.type("http://10.0.2.2:8765/run")
            u.keys("ret")
            await_row(lambda r: r[4] > 0, 60)
            u.shot("loaded")
            first_key = False
            first_seek = None
            frame = await_row(playing, 18)
            if not frame and rows and rows[-1][5]:
                first_key = True
                u.keys("k")
                frame = await_row(playing, 22, len(rows))
            u.shot("first")
            print("initial frame", frame, flush=True)
            if window:
                trace = observe(u, start, (clip, mode, quality))
            elif frame:
                box = frame[12]
                if box and box[2] == "false":
                    x, y = box[:2]
                    u.move(x + 93, y + 129)
                    u.wait(0.36)
                    u.click(x + 93, y + 129)
                    u.wait(0.45)
                u.shot("player")
                u.wait(1)
                u.shot("later")
                j = len(rows)
                u.keys("2")
                r = await_row(lambda r: r[2] == frame[2] and r[0] == "seeked", 55, j)
                first_seek = next(
                    (v for v in rows[j:] if v[0] == "seeking" and v[2] == frame[2]),
                    None,
                )
                print("after seek", r, flush=True)
                u.shot("seek")
                u.wait(4)
                u.shot("after")
                j = len(rows)
                u.keys("9")
                u.wait(1.3)
                u.shot("near-end")
                ended = await_row(lambda r: r[0] == "ended" and r[2] == frame[2], 40, j)
                u.wait(0.8)
                u.shot("end")
                second = await_row(lambda r: playing(r) and r[2] != frame[2], 65, j)
                print("end event", ended, "second", second, flush=True)
                # A two-second interval alone is inconclusive on a TCG machine.
                # Retain that pair AND sample a fixed extended window. Never seek,
                # retry or inject play during the automatic transition.
                u.shot("auto")
                u.wait(2.5)
                u.shot("next")
                u.wait(2.0)
                u.shot("next2")
                extra = []
                if second:
                    for n in range(4):
                        u.wait(3.25)
                        u.shot("motion" + str(n))
                        extra.append("motion" + str(n))
                        if rows[-1][2] != second[2] or rows[-1][0] == "ended":
                            break
                    if rows[-1][2] == second[2] and not rows[-1][5]:
                        u.keys("k")
                        u.wait(0.6)
                elif rows and rows[-1][5] and rows[-1][2] != frame[2]:
                    print(
                        "next initially paused, testing manual play separately",
                        flush=True,
                    )
                    k = len(rows)
                    u.keys("k")
                    manual = await_row(playing, 23, k)
                    print("manual", manual, flush=True)
                    u.wait(2)
                    u.shot("manual")
                    u.wait(3)
                    u.shot("manual2")
            u.keys("alt-f4")
            u.wait(1.25)
            u.power()
        server.shutdown()
    (dest / "samples.json").write_text(json.dumps({"media": requests, "events": rows}, indent=1))
    print("GET count", len(requests), "first 5", requests[:5])
    with wave.open(str(dest / "orbit.wav")) as wav:
        hz = wav.getframerate()
        channels = wav.getnchannels()
        pcm = (
            np.frombuffer(wav.readframes(wav.getnframes()), dtype="<i2")
            .reshape((-1, channels))
            .astype(float)
        )
        power = np.sqrt(np.mean(pcm * pcm, axis=0)) if pcm.size else np.zeros(channels)
        audio_s = 0.1 * sum(
            b.size > 0 and np.max(abs(b)) > 100 for b in np.array_split(pcm, max(1, len(pcm) // (hz // 10)))
        )
    result = {
        "hz": hz,
        "channels": channels,
        "rms": power.round(1).tolist(),
        "above_floor_s": round(audio_s, 2),
        "active": bool(frame),
        "sound_rule": allow,
        "clip": clip,
        "mode": mode,
        "quality": quality or "auto",
    }
    if window:
        result["manual_first"] = first_key
        result["player_area"] = frame[13] if frame else None
        result["dom_resolution"] = frame[7:9] if frame else None
        stamp(dest, result, trace, rows)
        return
    if frame:

        def pixels(n):
            x, y, w, h = frame[13]
            return np.asarray(
                Image.open(dest / (n + ".png"))
                .convert("RGB")
                .crop(
                    (
                        93 + x + w // 5,
                        129 + y + h // 5,
                        93 + x + 4 * w // 5,
                        129 + y + 4 * h // 5,
                    )
                )
            ).astype(float)

        def difference(n, m):
            # Ignore central play overlay, control bar, borders and timing text.
            a = pixels(n)
            b = pixels(m)
            w = a.shape[1]
            d = np.mean(abs(a - b), axis=2)
            return np.hstack([d[:, : w // 3], d[:, 2 * w // 3 :]])

        pairs = [
            ("first", "player"),
            ("later", "after"),
            ("first", "after"),
            ("after", "near-end"),
            ("next", "next2"),
        ]
        pairs += [("auto", "next")] + [("next2", name) for name in extra]
        result["crops"] = {
            "-".join(q): [round(float(d.mean()), 3), round(float((d > 6).mean()), 3)]
            for q in pairs
            for d in [difference(*q)]
        }
        delta = max(d[0] for k, d in result["crops"].items() if not k.startswith(("next", "auto")))
        next_delta = max(d[0] for k, d in result["crops"].items() if k.startswith(("next", "auto")))
        result.update(
            next_delta=next_delta,
            manual_first=first_key,
            seek_request=first_seek and first_seek[3],
            seek_return=r and r[3],
            seek_seconds=round(r[-1] - first_seek[-1], 3) if first_seek and r else None,
        )
        result["next_advance"] = round(
            max(
                [v[3] - second[3] for v in rows if second and second[2] == v[2] and v[-1] > second[-1]]
                or [0]
            ),
            3,
        )
        result.update(
            next_frames_max=max([row[9] for row in rows if second and row[2] == second[2]] or [0]),
            first=frame[2],
            dom_resolution=frame[7:9],
            player_area=frame[13],
            delta=round(delta, 2),
            second=second and second[2],
            seen_end=bool(ended),
            seek=bool(
                first_seek
                and r
                and abs(first_seek[3] - 0.20 * first_seek[4]) < 0.2
                and abs(r[3] - 0.20 * r[4]) < max(1.5, 0.1 * r[4])
            ),
            frames_max=max(row[9] for row in rows if row[2] == frame[2]),
            drops_max=max(row[10] for row in rows if row[2] == frame[2]),
        )
    print("measurement", result)
    (dest / "result.json").write_text(json.dumps(result, indent=2))
    require(
        frame
        and delta > 1
        and result["frames_max"] > 1
        and result["seek"]
        and audio_s > 1
        and second
        and ended
        and result["next_frames_max"] > 1
        and result["next_advance"] > 0.5
        and result["next_delta"] > 0.1,
        "check playback samples",
    )


if __name__ == "__main__":
    require(
        len(sys.argv) == 4 or (len(sys.argv) == 5 and sys.argv[4] == "--continuous"),
        "use: tube_guest.py UNUSED_IMAGE NEW_DIR TRUSTED_LOCAL_SITE [--continuous]",
    )
    run(*sys.argv[1:4], window=len(sys.argv) == 5)
