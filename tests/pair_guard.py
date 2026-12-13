#!/usr/bin/env python3
"""Interleaved page/picker guards, rejection paths and click ordering. Offline PS/2."""

from pathlib import Path
import sys, subprocess, argparse
from driver import VM, require, sha
from journey import R, snap, webpage, inspect, DOCS
from pair import MANY, create


def run(image, out, pace):
    origin = sha(image)
    out.mkdir(mode=0o700)
    pics = create(out / "demo") / "图 片"
    subprocess.run(
        [
            sys.executable,
            R / "tools/transfer.py",
            "import",
            image,
            out / "input",
            R / "examples/Pair.html",
            pics,
        ],
        check=True,
    )
    (disk,) = (out / "input").glob("*.vdi")
    baseline = inspect(disk)[2]
    with VM(disk, out / "run", ram=1040, pace=pace) as u:
        u.keys("f2")
        u.wait(0.7)
        u.click(243, 289)
        u.wait(0.55)
        m = u.mark()
        u.click(439, 304)
        u.wait(0.6)
        u.keys("ret")
        webpage(u, m)

        def start(single=False):
            m = u.mark()
            u.click(443 if single else 310, 318)
            u.until(r"\[picker\] open win=0 multiple=" + str(int(not single)), m, 10)
            u.wait(0.6)
            u.click(269, 311)
            u.wait(0.4)
            return m

        def none(m):
            require("submitted" not in u.text()[m:], "unrequested handoff")

        def cancel(m):
            u.until(r"\[picker\] cancelled count=0", m, 8)
            none(m)
            require(u.text()[m:].count("[picker] cancelled") == 1, "exactly one cancel per request")

        m = start()
        u.keys("ctrl-a", "ret")
        snap(u, "mixed")
        u.until("refused batch", m, 5)
        none(m)
        u.click(928, 663)
        cancel(m)
        snap(u, "back")
        m = start()
        u.click(452, 289)
        u.wait(0.4)
        u.keys("ctrl-a", "f5", "ret")
        snap(u, "reset")
        none(m)
        u.keys("esc")
        cancel(m)
        m = start()
        u.click(453, 291)
        u.click(451, 328)
        u.click(452, 362)
        snap(u, "armed")
        u.click(335, 61)
        cancel(m)
        snap(u, "new-tab")
        u.keys("ctrl-w")
        snap(u, "return")
        m = start()
        u.click(490, 63)
        u.keys("f5")
        cancel(m)
        webpage(u, m)
        snap(u, "reload")
        m = start(True)
        u.click(454, 292)
        u.wait(0.4)
        u.keys("ctrl-a", "ret")
        snap(u, "one-refused")
        none(m)
        u.keys("esc")
        cancel(m)
        m = start()
        u.click(462, 292)
        u.wait(0.39)
        # Toggle an extra row off again; last two are clicked in reverse order.
        u.click(453, 291)
        u.click(451, 291)
        u.click(451, 364)
        u.click(451, 326)
        snap(u, "reverse-two")
        none(m)
        u.click(1029, 662)
        u.until(r"\[picker\] submitted count=2", m, 6)
        snap(u, "receipt", 1.52)
        u.click(553, 320)
        u.until("received=61 expected=61", m, 8)
        u.wait(0.87)
        # Arrow range, Shift click, and Ctrl toggle. Keep modifier down
        # through mouse-up. The expected file bytes (and order) don't change.
        for method in ("keys", "shift", "ctrl"):
            m = start()
            u.click(462, 292)
            u.wait(0.44)
            u.click(451, 326)
            if method == "keys":
                u.keys("shift-down")
            else:
                u.move(451, 364)
                u.send("sendkey " + method + " 700")
                u.wait(0.09)
                u.button(1)
                u.button(0)
                u.wait(0.3)
            snap(u, "armed-" + method)
            none(m)
            u.keys("ret")
            u.until(r"\[picker\] submitted count=2", m, 7)
            snap(u, "receipt-" + method, 1.25)
            u.click(553, 320)
            u.until("received=61 expected=61", m, 8)
            u.wait(0.81)
        u.power()
    log = (out / "run/serial.log").read_text(errors="replace")
    require(
        log.count("[picker] submitted") == 4
        and log.count("[picker] cancelled") == 5
        and log.count("[picker] open") == 9,
        "counts",
    )
    got = inspect(out / "run/test.vdi")[2]
    for k, v in baseline.files.items():
        if k.startswith(DOCS + b"Inbox/"):
            require(v == got.files[k] and baseline.attrs[k] == got.attrs[k], "changed original")
    require(
        all(
            got.files[DOCS + b"Downloads/" + p + b"Pair.txt"] == MANY
            for p in [b"", b"1-", b"2-", b"3-"]
        )
        and sha(image) == origin,
        "order/readback",
    )
    print(
        "PASS mixed directory, explicit Cancel, F5, switch, navigation, single-only, reverse click + toggle + button, Shift, Ctrl, four ordered receipts"
    )


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("image", type=Path)
    p.add_argument("out", type=Path)
    p.add_argument("--pace", type=float, default=1)
    run(**vars(p.parse_args()))
