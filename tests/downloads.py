#!/usr/bin/env python3
"""T11: controlled WebKit downloads (including an actual truncated HTTP body),
file chooser, TLS rejection, DHCP recovery and an origin exception. No outside
site or credentials. Interactive checks need the 1280x800 default layout.
"""

from pathlib import Path
import argparse, subprocess, sys, hashlib, contextlib, time
from driver import VM, require
from desktop import letters
from transfer import inspect, DOCS
from loopback import PAYLOAD
from journey import checked, snap

R = Path(__file__).resolve().parents[1]
HOME = "http://10.0.2.2:8765/"


@contextlib.contextmanager
def fixture(log):
    with log.open("xb") as f:
        p = subprocess.Popen([sys.executable, "-u", R / "tests/loopback.py"], stdout=f, stderr=f)
        try:
            deadline = time.monotonic() + 15
            while "Test bytes" not in log.read_text() and time.monotonic() < deadline:
                require(p.poll() is None, "fixture ports unavailable, see " + str(log))
                time.sleep(0.12)
            require("Test bytes" in log.read_text(), "server did not start")
            yield
        finally:
            if p.poll() is None:
                p.terminate()
                p.wait(5)


def visit(u, url=HOME, where="win=0", fresh=False):
    if fresh:
        u.keys("ctrl-t")
    u.keys("ctrl-l")
    u.type(url)
    m = u.mark()
    u.keys("ret")
    u.until("finished 10.0.2.2 " + where, m, 65)
    u.wait(0.9)


def wait_site(log, s, delay=12):
    deadline = time.monotonic() + delay
    while time.monotonic() < deadline and s not in log.read_text():
        time.sleep(0.12)
    require(s in log.read_text(), s)


def exercise(u, d):
    log = d / "http.log"
    u.until("IPv4 10.0.2.15")
    u.keys("f1")
    u.wait(0.5)
    u.keys("ctrl-l")
    letters(u, proof="address-letters")
    snap(u, "phrase")
    u.keys("esc")
    visit(u)
    u.shot("fixture")
    u.move(1058, 106)
    snap(u, "toolbar-hint", 1.1)
    for x, name in [(180, "package"), (288, "unknown"), (517, "large"), (420, "slow")]:
        m = u.mark()
        u.click(x, 263)
        wait_site(log, "GET /" + name + "\n")
        if x < 300:
            u.until("Prism commit", m, 18)
        if name == "large":
            u.until(r"\[download\] stopped", m, 15)
        snap(u, name, 1)
    u.keys("ctrl-j")
    snap(u, "in-progress", 1)
    m = u.mark()
    u.click(1043, 381)
    u.until(r"\[download\] stopped", m)
    snap(u, "cancelled")
    u.keys("esc")
    u.wait(0.6)
    m = u.mark()
    u.click(953, 260)
    wait_site(log, "retry: only 8192 bytes sent")
    u.until(r"\[download\] stopped", m, 30)
    u.keys("ctrl-j")
    snap(u, "was-cut")
    m = u.mark()
    u.click(1043, 438)
    u.until("Prism commit", m, 25)
    snap(u, "retried", 1)
    u.keys("esc")
    u.wait(0.55)
    # Cancel once; the synthetic page must not send any bytes yet.
    u.click(194, 348)
    snap(u, "chooser-cancel")
    u.keys("alt-f4")
    u.wait(0.7)
    u.click(602, 351)
    snap(u, "not-sent")
    require("POST" not in log.read_text(), "posted without a selection")
    u.click(194, 348)
    u.wait(0.52)
    u.click(247, 252)
    snap(u, "chooser")
    u.click(440, 268)
    snap(u, "chosen")
    u.click(602, 352)
    wait_site(log, "POST 98314 bytes identical")
    snap(u, "posted")
    u.click(255, 106)
    snap(u, "origin")
    u.click(353, 232)
    snap(u, "allow")
    u.click(255, 106)
    snap(u, "allowed")
    u.keys("esc")
    u.keys("f6")
    u.wait(0.7)
    u.click(272, 417)
    snap(u, "preferences")
    u.click(674, 578)
    snap(u, "exceptions")
    u.click(759, 635)
    snap(u, "revoke")
    u.keys("ret")
    snap(u, "revoked")
    u.keys("alt-f4")
    u.keys("f6")
    u.wait(0.55)
    u.click(286, 330)
    snap(u, "up")
    m = u.mark()
    u.send("set_link nat off")
    u.until("E1000 carrier down", m)
    snap(u, "wire-out", 1.1)
    m = u.mark()
    u.send("set_link nat on")
    u.until("E1000 carrier up", m)
    u.until("IPv4 10.0.2.15", m)
    snap(u, "new-lease", 1)
    u.keys("alt-f4")
    m = u.mark()
    u.keys("f5")
    u.until("finished 10.0.2.2 win=0", m)
    snap(u, "online-again", 1)
    u.click(863, 260)
    snap(u, "bad-certificate", 4.6)
    u.keys("ctrl-j")
    snap(u, "manager")
    u.keys("esc")
    u.power()


def check(d):
    http = (d / "http.log").read_text()
    require(
        http.count("GET /retry\n") == 2 and http.count("POST") == 1 and "stream cancelled" in http,
        "partial response, retry, cancel or upload",
    )
    s = inspect(d / "work/test.vdi")[2]
    expected = {DOCS + b"Downloads/" + x + b"Cedar.bin": PAYLOAD for x in (b"", b"1-", b"2-")}
    require(
        {k: v for k, v in s.files.items() if k.startswith(DOCS + b"Downloads/")} == expected,
        "unexpected download, bytes or overwrite",
    )
    print(
        "3 checked downloads of",
        len(PAYLOAD),
        "bytes each, SHA-256",
        hashlib.sha256(PAYLOAD).hexdigest(),
    )
    require(not any(checked(s, "Popups")), "exception not revoked")
    print(
        "PASS checked download hashes + 8192 byte interruption & retry, POST identical, cancelled stream, carrier, lease and cleared exception. Inspect the certificate and UI frames separately."
    )


def run(img, d, ram, pace):
    d.mkdir(mode=0o700)
    with fixture(d / "http.log"):
        with VM(img, d / "work", net=True, ram=ram, pace=pace) as u:
            exercise(u, d)
    check(d)


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("image", type=Path)
    ap.add_argument("output", type=Path)
    ap.add_argument("--ram", type=int, default=2048)
    ap.add_argument("--pace", type=float, default=1)
    a = ap.parse_args()
    run(a.image, a.output, a.ram, a.pace)
