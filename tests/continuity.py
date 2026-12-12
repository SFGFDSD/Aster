#!/usr/bin/env python3
"""T10/T12. URLs are disposable QEMU user-net data. Real PS/2, no JS helper.
Test a second bookmark, independent pin, opt-in session, no automatic requests,
private marker, browser vs. installed site, and restoring a single chosen tab.
"""

from pathlib import Path
import argparse, time
from driver import VM, require
from downloads import fixture, visit, HOME
from journey import checked, snap, inspect, save_book

NEXT = HOME + "next"
MARK = "quietmarker812"


def work(u, log):
    u.until("IPv4 10.0.2.15")
    u.keys("f6")
    u.wait(0.6)
    u.click(266, 415)
    u.click(1000, 285)
    snap(u, "opt-in")
    u.keys("alt-f4", "f1")
    visit(u)
    save_book(u, "Alpha", "Tests")
    u.keys("ctrl-shift-a")
    u.wait(0.5)
    u.keys("ctrl-a")
    u.type("Mail")
    snap(u, "add-site")
    u.keys("ret")
    snap(u, "registration", 1.5)
    # Pin is deliberately different from the bookmark that will survive.
    u.click(226, 64, 2)
    snap(u, "tab-menu")
    u.click(289, 118)
    snap(u, "pinned")
    visit(u, NEXT, fresh=True)
    save_book(u, "Beta", "Tests")
    u.keys("ctrl-shift-o")
    snap(u, "two")
    u.click(1089, 273)
    snap(u, "editor")
    u.keys("tab", "tab", "ctrl-a")
    u.type("Reading")
    u.keys("ret")
    snap(u, "moved")
    u.click(1144, 219)
    snap(u, "delete-alpha")
    u.keys("ret")
    snap(u, "beta-alone")
    u.click(335, 161)
    u.type("Reading")
    snap(u, "filter")
    u.keys("esc", "esc", "ctrl-w")
    snap(u, "one-tab")
    m = u.mark()
    u.keys("ctrl-shift-t")
    u.until("finished 10.0.2.2 win=0", m)
    snap(u, "reopened")
    u.keys("ctrl-tab")
    snap(u, "pinned-unchanged")
    u.keys("ctrl-f")
    u.type("Cedar")
    u.keys("ret")
    snap(u, "find")
    u.keys("esc")
    # The serial console MUST NOT acknowledge private URLs. Verify the network
    # hit at the throwaway HTTP fixture, which strips the query before logging.
    requests = log.read_text().count("GET /\n")
    u.keys("ctrl-shift-n")
    u.wait(0.75)
    u.keys("ctrl-l")
    u.type(HOME + "?" + MARK)
    m = u.mark()
    u.keys("ret")
    end = time.monotonic() + 25 * u.pace
    while log.read_text().count("GET /\n") <= requests and time.monotonic() < end:
        time.sleep(0.2)
    require(log.read_text().count("GET /\n") > requests, "private page never requested")
    snap(u, "private", 2)
    require("finished 10.0.2.2" not in u.text()[m:], "private visit printed to serial")
    u.keys("alt-f4")
    u.wait(1.8)
    # Online identity with separate site context. Crossing ports must not replace it.
    m = u.mark()
    u.click(55, 318)
    u.until("finished 10.0.2.2 win=6 app=", m, 38)
    snap(u, "parallel")
    u.keys("ctrl-l")
    snap(u, "untrusted-http")
    u.keys("esc")
    m = u.mark()
    u.click(773, 240)
    u.until("finished 10.0.2.2 win=0", m, 40)
    snap(u, "outside")
    u.keys("ctrl-w")
    u.wait(0.6)
    u.click(55, 318)
    snap(u, "still-app")
    u.keys("alt-f4")
    u.wait(2)
    u.keys("f1", "ctrl-h")
    snap(u, "history")
    u.click(1060, 161)
    snap(u, "clear")
    u.click(1111, 241)
    snap(u, "cleared", 1)
    u.keys("esc")
    snap(u, "browser-untouched")
    u.power()


def read(d, cold):
    s = inspect(d / "test.vdi")[2]
    bm = checked(s, "Bookmarks")
    hist = checked(s, "History")
    prev = checked(s, "Session")
    p = checked(s, "Pins")
    require(
        len(bm) == 2304
        and b"Beta\0" in bm
        and b"Reading\0" in bm
        and NEXT.encode() + b"\0" in bm
        and b"Tests" not in bm,
        "surviving bookmark",
    )
    require(
        len(p) == 2304 and HOME.encode() + b"\0" in p and b"Mail\0" in checked(s, "Sites"),
        "pin or site removed",
    )
    require(len(prev) == (2304 if cold else 4608) and NEXT.encode() + b"\0" in prev, "session choice")
    require(len(hist) == (2304 if cold else 0), "history clearing")
    require(
        not any(MARK.encode() in (v or b"") for v in s.files.values())
        and MARK.encode() not in (d / "serial.log").read_bytes(),
        "private marker leak",
    )
    print(
        "PASS history, pin, on-demand session, Beta/Reading, site, no marker; active records",
        len(s.files),
        flush=True,
    )
    return bm, p


def cold(u, log):
    u.until("IPv4 10.0.2.15")
    u.keys("f1")
    snap(u, "choose", 2.2)
    require(
        "WebKitWebProcess" not in u.text() and "GET " not in log.read_text(), "unsolicited web request"
    )
    m = u.mark()
    u.click(313, 270)
    u.until("finished 10.0.2.2", m, 35)
    snap(u, "selected")
    u.keys("ctrl-shift-o")
    snap(u, "surviving")
    u.keys("esc")
    u.power()


def run(im, d, ram, pace):
    d.mkdir(mode=0o700)
    with fixture(d / "http.log"):
        with VM(im, d / "work", ram=ram, net=True, pace=pace) as u:
            work(u, d / "http.log")
    before = read(d / "work", False)
    log = d / "on-demand.log"
    with fixture(log):
        with VM(d / "work/test.vdi", d / "cold", ram=ram, net=True, pace=pace) as u:
            cold(u, log)
    require(
        "GET /next\n" in log.read_text() and "GET /\n" not in log.read_text(), "wrong session loaded"
    )
    require(before == read(d / "cold", True), "pin/bookmark changed")
    print("PASS one selected session page only; no unselected homepage fetched")


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("image", type=Path)
    ap.add_argument("output", type=Path)
    ap.add_argument("--ram", type=int, default=2048)
    ap.add_argument("--pace", type=float, default=1)
    a = ap.parse_args()
    run(a.image, a.output, a.ram, a.pace)
