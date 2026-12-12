#!/usr/bin/env python3
"""T10/T12. Disposable HTTP on two ports. An unsolicited window request
is checked using a second fixture fetch. No external website, credentials,
engine automation or shortcuts in the guest. Inspect the resulting VM files.
"""

from pathlib import Path
import argparse, json, struct, time
from driver import VM, require, sha
from downloads import HOME, visit, fixture
from journey import K, checked, inspect, snap

GATE = HOME + "gate"
OTHER = GATE.replace("8765", "8767")


def probe(u, log, load, name, remember, permit):
    n = len(log.read_text())
    mark = u.mark()
    if load == "visit":
        visit(u, GATE)
    else:
        if load == "app":
            u.click(55, 318)
        else:
            u.keys("f5")
        u.until("finished 10.0.2.2 win=" + ("0" if load == "browser" else "6"), mark, 50)
    end = time.monotonic() + 12 * u.pace
    while time.monotonic() < end:
        new = log.read_text()[n:]
        if "GET /attempt\n" in new and (not permit or "GET /landing\n" in new):
            break
        time.sleep(0.15)
    snap(u, name, 1.8)
    new = log.read_text()[n:]
    require(new.count("GET /attempt\n") == 1, "missing actual popup attempt " + name)
    require(
        new.count("GET /recalled\n") == int(remember)
        and new.count("GET /fresh\n") == int(not remember),
        "origin data issue " + name,
    )
    require(new.count("GET /landing\n") == int(permit), "permission or routing issue " + name)
    print("PASS", name, "recalled=", remember, "automatic new tab=", permit, flush=True)
    if permit:
        u.until("finished 10.0.2.2 win=0", mark, 26)
        u.keys("ctrl-w")
        u.wait(0.75)


def grant(u, key):
    u.click(1060, 84)
    snap(u, key + "-menu")
    u.click(1071, 293)
    snap(u, key + "-permission")
    u.click(1015, 418)
    snap(u, key + "-applied")


def work(u, log):
    u.until("IPv4 10.0.2.15")
    u.keys("f1")
    u.wait(0.55)
    probe(u, log, "visit", "ordinary-default", False, False)
    u.click(255, 106)
    u.click(353, 232)
    snap(u, "browser-granted")
    probe(u, log, "browser", "ordinary-granted", True, True)
    u.keys("ctrl-shift-a")
    u.wait(0.55)
    u.keys("ctrl-a")
    u.type("Gate")
    u.keys("ret")
    snap(u, "registration", 1.3)
    probe(u, log, "app", "app-does-not-inherit", False, False)
    grant(u, "app")
    u.keys("f1")
    u.wait(0.5)
    u.click(255, 106)
    snap(u, "independent")
    u.click(353, 232)
    snap(u, "browser-revoked")
    probe(u, log, "browser", "ordinary-blocked", True, False)
    u.click(55, 318)
    u.wait(0.5)
    probe(u, log, "reload", "app-grant-still-valid", True, True)
    u.click(55, 318)
    snap(u, "at-s5")
    u.power()


def cold(u, log):
    u.until("IPv4 10.0.2.15")
    probe(u, log, "app", "app-cold-restore", True, True)
    u.keys("f6")
    u.wait(0.7)
    u.click(277, 453)
    snap(u, "list")
    u.click(585, 248)
    snap(u, "revoke-menu")
    u.click(679, 364)
    snap(u, "revoked")
    u.keys("alt-f4")
    u.click(55, 318)
    u.wait(0.75)
    probe(u, log, "reload", "revoked-from-settings", True, False)
    grant(u, "prepare-switch")
    m = u.mark()
    u.keys("alt-f4")
    u.until("exit .*WebKitWebProcess status 0", m, 20)
    u.wait(1)
    u.click(55, 318, 2)
    u.click(116, 373)
    snap(u, "edit")
    u.keys("tab", "ctrl-a")
    u.type(OTHER)
    u.keys("ret")
    snap(u, "review-new-origin")
    u.keys("ret")
    snap(u, "switch-identity")
    u.keys("ret")
    snap(u, "after-change", 1)
    probe(u, log, "app", "new-port-fresh-and-blocked", False, False)
    u.power()


def read(d, number):
    s = inspect(d / "test.vdi")[2]
    a = checked(s, "Sites")
    enabled, ident, flags = struct.unpack_from("<iii", a)
    require(
        enabled == 1 and ident == number and bool(flags & 32) == (ident == 101),
        "stale or missing permission",
    )
    require(
        (GATE if ident == 101 else OTHER).encode() + b"\0" in a and not any(checked(s, "Popups")),
        "browser permissions leaked",
    )
    for k in range(101, number + 1):
        require(
            json.loads(s.files[K + f"State-{k}".encode()]) == [["mark", "A" if k == 101 else "B"]],
            "lost or wrong website data",
        )
    print("PASS registry and separate disk records through ID", ident, "browser exception list empty")


def run(image, d, ram, pace):
    h = sha(image)
    d.mkdir(mode=0o700)
    require(not inspect(image, empty_ok=True)[2].files, "clean image only")
    for j, action in enumerate((work, cold)):
        name = action.__name__
        out = d / name
        log = d / (name + "-http.log")
        with fixture(log):
            with VM(d / "work/test.vdi" if j else image, out, net=True, ram=ram, pace=pace) as u:
                action(u, log)
        read(out, 101 + j)
    require(sha(image) == h, "input changed")


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("image", type=Path)
    p.add_argument("out", type=Path)
    p.add_argument("--ram", type=int, default=2048)
    p.add_argument("--pace", type=float, default=1)
    a = p.parse_args()
    run(a.image, a.out, a.ram, a.pace)
