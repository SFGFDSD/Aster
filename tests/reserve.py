#!/usr/bin/env python3
"""T11: four thousand and ninety-six occupied entries. A real file transfer
must fail despite free blocks. Private ephemeral session on localhost fixture.
Only the synthetic clone is written; there is no external HTTP endpoint.
"""

from pathlib import Path
import argparse
from driver import VM, sha, require
from retention import prepare
from downloads import HOME, fixture, wait_site
from journey import inspect, snap


def run(image, d, ram, pace):
    h = sha(image)
    src = prepare(image, d)
    log = d / "http.log"
    with fixture(log), VM(src, d / "work", ram=ram, net=True, pace=pace) as u:
        u.until("IPv4 10.0.2.15")
        u.keys("f1")
        u.wait(0.6)
        u.keys("ctrl-shift-n")
        snap(u, "private")
        u.keys("ctrl-l")
        u.type(HOME + "package")
        m = u.mark()
        u.keys("ret")
        wait_site(log, "GET /package\n", delay=60)
        u.until(r"\[download\] stopped", m, 40)
        u.until(r"\[download\] state=3 received=0 expected=98314", m, 12)
        snap(u, "not-enough-entries", 0.2)
        u.keys("ctrl-j")
        snap(u, "not-completed", 0.6)
        u.keys("esc", "alt-f4")
        u.wait(1)
        u.keys("alt-f4")
        u.wait(0.9)
        u.keys("f6")
        u.wait(0.85)
        u.click(285, 375)
        snap(u, "storage")
        u.keys("alt-f4")
        u.wait(0.9)
        u.power()
    a = inspect(src)[2]
    b = inspect(d / "work/test.vdi")[2]
    require(
        len(a.files) == 4096 and a.files == b.files and a.attrs == b.attrs,
        "unexpected publication or removal",
    )
    require(sha(image) == h, "original changed")
    print(
        "PASS download denied at the entry ceiling; received=0. All 4096 objects, contents, identities and mtimes retained."
    )


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("image", type=Path)
    p.add_argument("out", type=Path)
    p.add_argument("--ram", type=int, default=2048)
    p.add_argument("--pace", type=float, default=1)
    a = p.parse_args()
    run(a.image, a.out, a.ram, a.pace)
