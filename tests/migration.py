#!/usr/bin/env python3
"""Supplemental, reproducible host CLI cases. Generates synthetic v1 and v0
personal banks (not a bootable 0.8 OS). Supply an unbooted standalone 0.10 disk.
All destructive testing is limited to fixtures or newly created output copies.
"""

from pathlib import Path
import json, struct, os, sys, subprocess, tempfile, zipfile
from contextlib import redirect_stdout
import io

R = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(R / "tools"))
from prism import BANK, INDEX, DOCS, SLOT, Disk, fnv, check
from transfer import inspect, filehash

STAMP = 1709222399
OLD = INDEX + 8


def fixture(p, damage=0, version=1, reserved=False):
    # Serialize independently from the 0.10 writer. No system files are needed.
    with p.open("xb") as f:
        f.truncate((OLD + 2 * BANK) * 512)
        f.seek(INDEX * 512)
        f.write(struct.pack("<8sII", b"ASTERFS2", 1, OLD))
        for i in range(2):
            items = {
                "作品": None,
                "作品/空 目录": None,
                "作品/图.bin": bytes(range(256)) * 16 + b"!",
                "作品/index.html": b"<p>A</p>" if i == 0 else b"<p>B</p>",
                ".Board.json": '[{"title":"我的作品","stage":1}]'.encode(),
                ".volume": b"43",
                "Bookmark.url": b"https://example.org/",
            }
            if reserved:
                items[".aster"] = b"legacy"
            if damage == 3:
                continue
            pos = OLD + i * BANK
            at = pos + 97
            records = b""
            for name, data in items.items():
                payload = data or b""
                mode = 0o40755 if data is None else 0o100644
                records += struct.pack(
                    "<480sIIIQIQ",
                    DOCS + name.encode(),
                    at,
                    len(payload),
                    mode,
                    STAMP,
                    fnv(payload) if version else 0,
                    0,
                )
                f.seek(at * 512)
                f.write(payload)
                at += (len(payload) + 4095) // 4096 * 8
            header = struct.pack("<8s4I", b"ASTBANK2", len(items), version, i + 1, fnv(records))
            f.seek(pos * 512)
            f.write(header + struct.pack("<I", fnv(header) if version else 0))
            f.seek((pos + 1) * 512)
            f.write(records)
            if (i and damage) or damage == 2:
                f.seek((pos + 1) * 512)
                f.write(b"x")
    return items


def cli(tag, *args, rc=0, tool="transfer"):
    q = subprocess.run(
        [sys.executable, str(R / "tools" / (tool + ".py")), *args], capture_output=True, text=True
    )
    print(
        tag,
        "exit",
        q.returncode,
        ((q.stderr if rc else q.stdout).strip().splitlines() or [""])[-1][:150],
        flush=True,
    )
    if q.returncode != rc:
        raise RuntimeError(q.stdout + "\n" + q.stderr)


def read(p):
    with redirect_stdout(io.StringIO()):
        return inspect(p, True, True, True)[2]


def run(work, clean):
    src = work / "old.raw"
    items = fixture(src)
    h = filehash(src)
    bad = work / "one-bad.raw"
    fixture(bad, 1)
    both = work / "both.raw"
    fixture(both, 2)
    legacy = work / "legacy.raw"
    fixture(legacy, 0, 0)
    empty = work / "empty.raw"
    fixture(empty, 3)
    reserved = work / "conflict.raw"
    fixture(reserved, reserved=True)
    new = work / "migrated"
    p = new / "Aster-0.10.0.vdi"

    def test(label, file, dest, *flags, rc=0):
        old = filehash(file)
        cli(label, "migrate", file, clean, work / dest, *flags, rc=rc)
        check(filehash(file) == old, "old data changed")
        if rc and (work / dest).exists() and dest != "migrated":
            check(not (work / dest / "OK").exists(), "partial marked usable")

    test("read-only preflight", src, "plan", "--plan")
    plan = json.loads((work / "plan/plan.json").read_bytes())
    check(
        plan["source_generation"] == 2
        and len(plan["entries"]) == len(items)
        and len(plan["legacy_state"]) == 3
        and len(list((work / "plan").iterdir())) == 1,
        "bad preflight",
    )
    test("two valid v1 commits", src, "migrated")
    v = read(p)
    for k, data in items.items():
        name = DOCS + k.encode()
        check(v.files[name] == data and v.attrs[name][0] == STAMP, "wrong old data")
    test("never overwrite", src, "migrated", rc=1)
    check(read(p).files == v.files, "destination changed")
    test("single failure no opt-in", bad, "bad", rc=1)
    test("alternate recovery", bad, "recovered", "--recover")
    check(
        read(work / "recovered/Aster-0.10.0.vdi").files[DOCS + "作品/index.html".encode()] == b"<p>A</p>",
        "fallback failed",
    )
    test("both generations damaged", both, "broken", "--recover", rc=1)
    test("old v0 needs consent", legacy, "old-legacy", rc=1)
    test("old v0 explicitly accepted", legacy, "accepted", "--legacy")
    test("reserved name", reserved, "collide", rc=1)
    test("uninitialized", empty, "blank")
    cli("reject dirty migration target", "migrate", src, p, work / "dirty", rc=1)
    demo = work / "新作品"
    demo.mkdir()
    (demo / "空").mkdir()
    (demo / "index.html").write_bytes(b"<p>C</p>")
    for a in [*demo.iterdir(), demo]:
        os.utime(a, (STAMP, STAMP))
    imp = work / "in"
    cli("import directory", "import", p, imp, demo)
    pi = imp / "Aster-0.10.0.vdi"
    cli("duplicate import", "import", pi, work / "dupe", demo, rc=1)
    link = work / "symbolic"
    link.symlink_to(demo)
    cli("refuse link", "import", pi, work / "link", link, rc=1)
    cli("refuse empty outbox", "export", pi, work / "no-out", rc=1)
    cli("export both trees", "export", pi, work / "all", "--all")
    with zipfile.ZipFile(work / "all/Personal.zip") as z:
        check(not z.testzip() and len(z.infolist()) == len(v.files) + 4, "bad output zip")
        for n in ("作品/空 目录/", "Inbox/新作品/空/", "Inbox/新作品/index.html"):
            e = z.getinfo(n)
            check(
                struct.unpack_from("<I", e.extra, 5)[0] == STAMP
                and e.date_time == (2024, 2, 29, 23, 59, 58),
                "time lost",
            )
    cli("v2 intact CLI", pi, tool="verify")
    cli("v2 used disk not clean", pi, "--clean", rc=1, tool="verify")
    # Corrupt only a copy made by this script, using a direct offset in its VDI.
    with pi.open("r+b") as f:
        d = Disk(f)
        base = struct.unpack_from("<I", d.at(INDEX), 12)[0]

        def corrupt(n):
            block, off = divmod((base + n * SLOT) * 512, d.unit)
            offset = d.offset + d.blocks[block] * d.unit + off + 36
            f.seek(offset)
            b = f.read(1)
            f.seek(offset)
            f.write(bytes([b[0] ^ 0x10]))
            f.flush()

        corrupt(0)
        cli("v2 recovery status", pi, rc=2, tool="verify")
        cli("degraded needs permission", "export", pi, work / "noconfirm", "--all", rc=1)
        cli("verified v2 fallback export", "export", pi, work / "confirm", "--all", "--recover")
        cli("rebuild refused without --recover", "rebuild", pi, clean, work / "norebuild", rc=1)
        cli("fallback to new clone", "rebuild", pi, clean, work / "rebuild", "--recover")
        r = read(work / "rebuild/Aster-0.10.0.vdi")
        check(r.files == v.files and r.attrs == v.attrs, "v2 binding/time lost")
        corrupt(1)
        cli("no v2 alternate", pi, rc=1, tool="verify")
        cli("corrupt v2 cannot export", "export", pi, work / "nope", "--all", "--recover", rc=1)
    check(filehash(src) == h, "source damaged")
    print("PASS T02, T04, T07 synthetic migration, host round trip, refusal and CLI recovery.")


if __name__ == "__main__":
    clean = Path(sys.argv[1])
    original = filehash(clean)
    if len(sys.argv) == 3:
        path = Path(sys.argv[2])
        path.mkdir(mode=0o700)
        run(path, clean)
    else:
        with tempfile.TemporaryDirectory() as name:
            run(Path(name), clean)
    check(filehash(clean) == original, "input changed")
    print("Unchanged source:", original)
