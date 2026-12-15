#!/usr/bin/env python3
"""T02/T03/T13. Rebuild the *synthetic* first S5 from indexed.py on a
clean disk of the same build. Compare the whole tree and start both apps.
The ZIP is an inventory/backup, NOT the input to rebuild. Never feed this
script a personal machine. Use isolated, trusted QA paths only.
"""

from pathlib import Path
import argparse
import json
import queue
import subprocess
import sys
import threading
from http.server import ThreadingHTTPServer
from driver import VM, sha, require
from indexed import audit, Endpoint, start
from journey import inspect, R
from transfer import tree_info


def read(p):
    return json.loads(p.read_bytes())


def run(image, indexed, out, ram, pace):
    disk = indexed / "work/test.vdi"
    old, clean = sha(disk), sha(image)
    values = read(indexed / "tokens.json")
    require(
        set(values) == {"ordinary", "Amber", "Birch", "private"}
        and all(type(n) is int and 0 < n < 2**32 for n in values.values()),
        "incomplete synthetic fixture",
    )
    require(
        read(indexed / "work/test.json")["input"] == clean
        and read(indexed / "cold/test.json")["input"] == old
        and read(indexed / "live/test.json")["input"] == old,
        "wrong inputs",
    )
    require(not inspect(image, empty_ok=True)[2].files, "not clean")
    audit(disk, "work")
    src = inspect(disk)[2]
    rows = tree_info(src)
    out.mkdir(mode=0o700)

    def invoke(name, *args):
        subprocess.run([sys.executable, "-B", R / "tools" / name, *args], check=True)

    print("Source", old, "clean", clean, flush=True)
    backup = out / "inventory"
    invoke("transfer.py", "export", disk, backup, "--all")
    invoke("check_exchange.py", "verify", backup)
    export = read(backup / "manifest.json")["entries"]
    require(
        export == [dict(row, member=row["path"]) for row in rows],
        "export does not match personal volume",
    )
    # This is the supported same-build procedure on a healthy source. Do
    # not skip the matching fixed-region check or force damaged generations.
    invoke("transfer.py", "rebuild", disk, image, out / "plan", "--plan")
    invoke("transfer.py", "rebuild", disk, image, out / "machine")
    plan = read(out / "plan/plan.json")
    receipt = read(out / "machine/manifest.json")
    require(
        rows == plan["entries"] == receipt["entries"]
        and receipt["input_sha256"] == old
        and receipt["base_sha256"] == clean,
        "plan, receipt or input mismatch",
    )
    rebuilt = out / "machine/Aster-0.12.0-dev.1.vdi"
    dst = inspect(rebuilt)[2]
    require(
        src.files == dst.files
        and src.attrs == dst.attrs
        and src.nextid == dst.nextid
        and sha(rebuilt) != old,
        "changed bytes, times, or IDs, or reused input",
    )
    print(
        "PASS",
        len(rows),
        "entries: inventory, preflight, rebuild and full tree including any WAL and Blob files",
    )
    audit(rebuilt, "work")
    with ThreadingHTTPServer(("127.0.0.1", 8765), Endpoint) as server:
        server.events = queue.Queue()
        threading.Thread(target=server.serve_forever, daemon=True).start()
        try:
            with VM(rebuilt, out / "cold", net=True, ram=ram, pace=pace) as u:
                u.until("IPv4 10.0.2.15")
                start(u, server, 0, values["Amber"], "restored")
                start(u, server, 1, values["Birch"], "restored")
                u.power()
        finally:
            server.shutdown()
    audit(out / "cold/test.vdi", "work")
    require((sha(disk), sha(image)) == (old, clean), "inputs changed")
    print(
        "PASS rebuilt VM: two original tokens, indexes, bytes and Blob files in WebKit; inputs immutable"
    )


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("image", type=Path)
    p.add_argument("indexed", type=Path)
    p.add_argument("out", type=Path)
    p.add_argument("--ram", type=int, default=2048)
    p.add_argument("--pace", type=float, default=1)
    a = p.parse_args()
    run(a.image, a.indexed, a.out, a.ram, a.pace)
