#!/usr/bin/env python3
"""Fail-closed admission tests. Input must be the result of a throwaway
multi-boot test with synthetic IndexedDB data (no accounts or real data).
Writes simulated damage only on new offline copies, not on the input.
Example: python3 tests/profile_faults.py LAB.vdi NEW_DIR readonly database entries blocks
"""

from pathlib import Path
from driver import VM, require, sha
from journey import inspect, K
from transfer import DOCS, Disk, SLOT, CAP, PAGES, validation, publish
import hashlib, sys, threading, shutil, gc, json
from http.server import ThreadingHTTPServer, BaseHTTPRequestHandler


class Probe(BaseHTTPRequestHandler):
    seen = 0

    def do_GET(self):
        Probe.seen += 1
        self.send_response(200)
        self.send_header("Content-Length", "0")
        self.end_headers()

    def log_message(self, *args):
        pass


def profile(s):
    return {
        k.decode(): hashlib.sha256(x or b"").hexdigest()
        for k, x in s.files.items()
        if k.startswith(K + b"Profile/")
    }


def prepare(image, path, mode):
    _, base, s, f, bad = inspect(image)
    require(not bad and s.checked and s.generation > 1, "needs two valid roots")
    require(any(k.endswith(b"IndexedDB.sqlite3") for k in s.files), "missing synthetic profile")

    def add(k, data=None):
        require(k not in s.files, "path collision")
        s.files[k] = data
        s.attrs[k] = (1739706437, s.nextid)
        s.nextid += 1

    require(not path.exists(), "new scratch path")
    shutil.copyfile(image, path)
    if mode == "readonly":
        with path.open("r+b") as stream:
            d = Disk(stream)
            i, j = divmod((base + s.bank * SLOT) * 512, d.unit)
            require(d.blocks[i] < len(d.blocks), "root")
            where = d.offset + d.blocks[i] * d.unit + j + 36
            stream.seek(where)
            byte = stream.read(1)
            stream.seek(where)
            stream.write(bytes([byte[0] ^ 1]))
        _, _, s, _, bad = inspect(path, accept=True)
        require(bad, "expected fallback")
    elif mode == "database":
        k = next(k for k in s.files if k.endswith(b"IndexedDB.sqlite3"))
        # Corrupted SQLite, but valid Prism allocation and checksum.
        s.files[k] = b"corrupt-synthetic-index".ljust(4096, b"\002")
        publish(path, base, s)
    elif mode == "entries":
        add(DOCS + b"Fill")
        while len(s.files) < CAP:
            add(DOCS + b"Fill/" + str(len(s.files)).encode(), b"")
        publish(path, base, s)
    elif mode == "blocks":
        add(DOCS + b"Fill")
        pages = PAGES - validation(s)
        chunk = b"X" * (8 << 20)
        for i in range(0, pages, 2048):
            add(DOCS + b"Fill/" + str(i).encode(), chunk[: min(2048, pages - i) * 4096])
        require(validation(s) == PAGES, "not full")
        publish(path, base, s)
    else:
        raise ValueError(mode)
    print("case", mode, "items", len(s.files), "blocks", validation(s), flush=True)
    return profile(s)


def run(image, out, modes):
    d = Path(out)
    d.mkdir()
    image = Path(image)
    h = sha(image)
    with ThreadingHTTPServer(("127.0.0.1", 8765), Probe) as server:
        threading.Thread(target=server.serve_forever, daemon=True).start()
        for mode in modes:
            path = d / (mode + ".vdi")
            before = prepare(image, path, mode)
            gc.collect()
            Probe.seen = 0
            vm = VM(path, d / mode, ram=1610, net=True, pace=1.6 if mode == "blocks" else 1)
            with vm as u:
                u.pace = 1
                u.keys("f1")
                u.wait(0.85)
                u.keys("ctrl-l")
                u.type("http://10.0.2.2:8765/")
                u.keys("ret")
                u.wait(0.91)
                u.shot("status")
                u.wait(3)
                u.shot("refused")
                require(
                    Probe.seen == 0 and "exec " in u.text() and "WebKitWebProcess" not in u.text(),
                    "unexpected fallback",
                )
                u.keys("alt-f4")
                u.wait(0.7)
                u.power()
            _, _, snap, _, bad = inspect(d / mode / "test.vdi", accept=mode == "readonly")
            after = profile(snap)
            require(sha(image) == h and before == after, "protected bytes or input changed")
            print(
                mode,
                "blocked; no request, no WebProcess;",
                len(after),
                "profile entries unchanged",
                flush=True,
            )
            (d / mode / "protected.json").write_text(
                json.dumps(
                    dict(
                        case=mode,
                        requests=Probe.seen,
                        protected=len(after),
                        fallback=bool(bad),
                        input=sha(path),
                        output=sha(d / mode / "test.vdi"),
                    )
                )
            )
            del snap
            gc.collect()
            # Retain the original, logs, hashes and screen captures. Remove only
            # the two disposable media created above after the checks pass.
            path.unlink()
            (d / mode / "test.vdi").unlink()
        server.shutdown()


if __name__ == "__main__":
    run(sys.argv[1], sys.argv[2], sys.argv[3:])
