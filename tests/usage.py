#!/usr/bin/env python3
"""T05. Offline accounting for the published generation behind a storage screenshot.
Take the exact independent VM copy at shutdown, before any later boot or change.
Only aggregates are printed. Does not inspect host free space or report on cache RAM.
"""

import argparse, sys
from pathlib import Path
from driver import require, sha

R = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(R / "tools"))
from transfer import DOCS, CAP, PAGES, inspect, validation


def account(disk, expect):
    before = sha(disk)
    tag, _, s, fp, errors = inspect(disk)
    require(
        tag == b"ASTERFS3"
        and fp == (R / "docs/SYSTEM.id").read_text().strip()
        and not errors
        and s.checked,
        "not a checked reference generation",
    )
    pages = validation(s)
    names = ("documents+desktop", "downloads", "trash", "apps+settings", "exchange")
    groups = [0] * len(names)
    logical = 0
    for key, body in s.files.items():
        require(key.startswith(DOCS), "not a user path")
        top = key[len(DOCS) :].split(b"/", 1)[0]
        g = {b"Downloads": 1, b"Trash": 2, b"Applications": 3, b"Inbox": 4, b"Outbox": 4}.get(
            top, 3 if top.startswith(b".") else 0
        )
        n = len(body or b"")
        groups[g] += ((n + 4095) // 4096) * 4096
        logical += n
    n = len(s.files)
    used = sum(groups)
    space = 4096 * PAGES
    require(used == 4096 * pages and sha(disk) == before, "incorrect sum or disk changed")
    print("Container SHA-256:", before)
    print("Published generation:", s.generation, "items:", n, "left:", CAP - n)
    print("logical:", logical, "allocated:", used, "available:", space - used, "bytes")
    print(
        "percent of volume: %.2f. Available MiB: %.2f."
        % (used * 100 / space, (space - used) / 2**20)
    )
    for key, val in zip(names, groups):
        print(key, val, "B / %.1f KiB / %.1f%% of used" % (val / 1024, 100 * val / max(used, 1)))
    if expect:
        require(
            expect == [s.generation, n, logical, used, *groups],
            "different values: check timestamp of screenshot",
        )
        print("PASS accounting matches all supplied values")


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("disk", type=Path)
    p.add_argument(
        "--expect",
        nargs=9,
        type=int,
        help="generation, count, logical B, allocated B, 5 groups in display order (B)",
    )
    a = p.parse_args()
    account(a.disk, a.expect)
