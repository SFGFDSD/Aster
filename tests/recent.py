#!/usr/bin/env python3
"""Live 23/24/25 recent entries. No clipboard reads outside the guest.
Compare the counter directly with history on the same framebuffer, then open
both ends of the bounded list. Only anonymous fixture numbers leave the page.
"""

from pathlib import Path
import sys
import json
import threading
from PIL import Image
from navigation_load import Voyage, VM, ThreadingHTTPServer, trace, require, event, HOME
from journey import inspect, checked


def run(image, out):
    trace.clear()
    Voyage.hit = 0
    Voyage.mode = "history"
    counts = {}
    with ThreadingHTTPServer(("127.0.0.1", 8765), Voyage) as srv:
        threading.Thread(target=srv.serve_forever, daemon=True).start()
        with VM(image, out, net=True, ram=1400) as u:

            def frame(name):
                u.move(762, 157)
                u.wait(0.61)
                u.shot(name)
                with Image.open(out / (name + ".png")) as im:
                    counts[name] = (
                        im.crop((114, 661, 157, 688)).convert("RGB").tobytes()
                    )

            def seen(m, slot):
                hit = event(m, "ready", 26)
                require(
                    hit and hit[0] == slot, "expected numbered fixture " + str(slot)
                )
                u.wait(0.64)

            u.keys("f1")
            u.wait(1.25)
            u.keys("ctrl-l")
            u.type(HOME)
            u.keys("ctrl-a", "ctrl-c", "esc")
            for j in range(1, 26):
                u.keys("ctrl-t", "ctrl-l", "ctrl-v")
                u.type(str(j))
                m = len(trace)
                u.keys("ret")
                seen(m, j)
                u.keys("ctrl-w")
                u.wait(0.62)
                if j >= 23:
                    u.keys("ctrl-h")
                    frame("past-" + str(j))
                    u.keys("esc")
                    u.wait(0.41)
                    if j == 23:
                        u.shot("closed")
                    u.click(968, 525)
                    frame("recent-" + str(j))
                    if j < 25:
                        u.keys("esc")
                    print("checked panels after", j, flush=True)
            for _ in range(6):
                u.click(1141, 678)
            frame("tail")
            m = len(trace)
            u.click(326, 604)
            seen(m, 2)
            u.shot("oldest")
            m = len(trace)
            u.keys("ctrl-shift-t")
            seen(m, 25)
            u.shot("newest")
            u.keys("alt-f4")
            u.wait(1)
            u.power()
        srv.shutdown()
    require(
        counts["past-23"] == counts["recent-23"]
        and counts["past-24"] == counts["recent-24"] == counts["recent-25"],
        "live counters disagree",
    )
    require(
        len({counts["past-" + str(j)] for j in (23, 24, 25)}) == 3, "counter location"
    )
    order = [r[1] for r in trace if r[0] == "ready"]
    require(order == [*range(1, 26), 2, 25], "list edges")
    data = checked(inspect(out / "test.vdi")[2], "History")
    require(len(data) == 27 * 2304, "separate visit count")
    (out / "visits.json").write_text(json.dumps(order))
    print("PASS counts and real reopens of #2 and #25, distinct from 27 visits")


if __name__ == "__main__":
    run(*map(Path, sys.argv[1:]))
