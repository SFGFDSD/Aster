#!/usr/bin/env python3
"""Real web / Notes 1:1 framebuffer specimens. Use two clean input images.
Usage: python3 tests/typescreen.py Aster.vdi NEW_DIR [--extended]
Optional --baseline retains the earlier 0.10.1 control (not the 0.11 reference). Never copy preferences between versions.
"""

from http.server import ThreadingHTTPServer
from pathlib import Path as P
import re
import sys
import threading

import ordinary
from ordinary import Local
from driver import VM, require
from journey import inspect
from downloads import visit
from transfer import DOCS

SAMPLE = "中文标点：夜航，远潮。 Aster 0123456789\nLatin 中文混排 / WiFi 5G • cafe\u0301 42\n便笺  文件  浏览器  预览  取消  应用"


def twice(u, x, y):
    u.move(x, y)
    u.message("double click")
    for i in range(2):
        u.send("mouse_button 1")
        u.wait(0.06)
        u.send("mouse_button 0")
        u.wait(0.084)
    u.wait(0.5)


def specimen(dark, light, sample=SAMPLE):
    return (
        """<!doctype html><meta charset=UTF-8><title>文字校样 · 17 px</title>
    <style>body{margin:0}textarea{box-sizing:border-box;display:block;resize:none;padding:18px 22px;width:100%%;height:155px;letter-spacing:0;font:400 17px / 26px sans-serif;border:0;outline:none}
    body,textarea{color:#%s;background:#%s}textarea+textarea{color:#%s;background:#%s}</style>"""
        % (*dark, *light)
        + "".join("<textarea readonly spellcheck=false>" + sample + "</textarea>" for i in range(2))
    )


def run(img, where, ref=False, extended=False):
    require(not (ref and extended), "extended test needs the new build")
    sample = SAMPLE + ("\n设置  器窗国目重   Il1 / O0 / 8B   臺灣香港" if extended else "")
    ordinary.page = (
        specimen(("e7eff2", "192932"), ("172724", "f4f7f4"))
        if ref
        else specimen(("eff5ff", "0b192a"), ("141e33", "f2f5fb"), sample)
    )
    with ThreadingHTTPServer(("127.0.0.1", 8765), Local) as srv:
        threading.Thread(target=srv.serve_forever, daemon=True).start()
        with VM(P(img), where, net=True, ram=1410) as u:

            def snap(n, delay=0.74):
                u.wait(delay)
                u.shot(n)

            u.keys("f1")
            u.wait(0.75)
            visit(u)
            u.click(243, 156)
            u.keys("ctrl-a", "ctrl-c")
            snap("sample")
            u.click(243, 156)
            u.wait(0.4)
            u.drag(571, 63, 3, 401, "web-left")
            u.wait(1)
            u.keys("f3")
            u.wait(0.9)
            u.type("type.txt")
            u.keys("tab", "ctrl-v", "ctrl-s")
            u.wait(0.65)
            u.drag(589, 139, 1275, 377, "notes-right")
            u.move(1221, 606)
            snap("dark100", 1.7)
            if not ref:
                # Select Han with prose punctuation immediately after the run.
                twice(u, 684, 116)
                snap("han")
                u.keys("ctrl-c", "ctrl-end", "ret", "ctrl-v", "ctrl-s")
                snap("piece")
                if extended:
                    # Select 4 complete 17 px CJK cells. Cut, verify changed display,
                    # undo and append the cut bytes after the original sample.
                    u.drag(665, 118, 731, 118)
                    snap("range")
                    u.keys("ctrl-x")
                    snap("cut")
                    u.keys("ctrl-z")
                    snap("undo")
                    u.keys("ctrl-end", "ret", "ctrl-v", "ctrl-s")
                    snap("reused")
            u.keys("ctrl-end")
            u.wait(0.5)
            for level in range(3):
                factor = 1 + level * 0.1
                offset = (int(1280 / factor) - 862) // 2
                dy = max(0, (int(800 / factor) - 54 - 610) // 2)
                u.keys("f6")
                snap("prefs" + str(level), 1.6)
                if ref:
                    u.click(round((offset + 651) * factor), round((dy + 535) * factor))
                else:
                    if level == 0:
                        u.click(883, 188)
                        u.wait(0.52)
                    u.click(
                        round((offset + [569, 745, 394][level]) * factor), round((dy + 382) * factor)
                    )
                    u.wait(1.0)
                    u.keys("ret")
                snap("scale" + str(level), 1.0)
                u.keys("alt-f4")
                u.wait(0.5)
                u.move(1221, 606)
                snap(["dark110", "dark120", "back"][level], 1.5)
            u.keys("f6")
            u.wait(1.15)
            if ref:
                u.click(550, 435)
            else:
                u.click(467, 189)
                u.wait(0.57)
                u.click(536, 355)
                u.wait(1.2)
                u.keys("right", "right", "right", "2")
                u.wait(1.0)
                u.keys("ret")
            u.wait(1)
            u.keys("alt-f4")
            u.wait(1.02)
            u.move(1102, 619)
            snap("light100", 1.5)
            if extended:
                # The layout tab is active. Re-enter fine controls once, then
                # use the exact same target positions as for the dark preset.
                for level in range(3):
                    factor = 1 + level * 0.1
                    offset = (int(1280 / factor) - 862) // 2
                    dy = max(0, (int(800 / factor) - 54 - 610) // 2)
                    u.keys("f6")
                    u.wait(1.18)
                    if not level:
                        u.click(883, 188)
                        u.wait(0.68)
                    u.click(
                        round((offset + [569, 745, 394][level]) * factor), round((dy + 382) * factor)
                    )
                    u.wait(0.97)
                    u.keys("ret")
                    snap("pale-settings-" + str(level), 1)
                    u.keys("alt-f4")
                    u.move(1221, 606)
                    snap(["light110", "light120", "light-back"][level], 1.6)
            u.keys("f6")
            u.wait(1.3)
            if ref:
                u.click(529, 602)
            else:
                u.click(881, 190)
                u.wait(0.74)
                u.click(944, 514)
                u.wait(0.74)
                u.keys("ret")
            snap("choice", 1)
            u.keys("alt-f4")
            u.move(1223, 604)
            snap("large", 1.2)
            u.keys("f6")
            u.wait(1.2)
            if not ref:
                u.click(468, 189)
                u.wait(0.6)
                u.click(693, 255)
                u.wait(1)
                u.keys("ret")
            u.keys("alt-f4")
            u.wait(0.85)
            u.power()
        srv.shutdown()
    d = P(where)
    saved = inspect(d / "test.vdi")[2].files.get(DOCS + b"type.txt")
    print("saved byte count", len(saved or b""))
    require(
        saved == (sample + ("" if ref else "\n中文标点") + ("\n中文标点" if extended else "")).encode(),
        "text / double click readback",
    )
    if not ref:
        log = (d / "serial.log").read_text()
        require(all(("density=" + str(d)) in log for d in range(3)), "scale")
        require(re.search(r"\[style\].*preset=3 .*bar=1", log), "light baseline")
        require("k=308" in log, "large font choice")


if __name__ == "__main__":
    run(*sys.argv[1:3], ref="--baseline" in sys.argv, extended="--extended" in sys.argv)
