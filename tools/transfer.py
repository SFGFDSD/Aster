#!/usr/bin/env python3
"""Aster offline exchange. Standard library; no device mount or in-place edit.

Turn the VM fully off. Do not pass an active parent of snapshots. Input disks
are opened only for reading. All outputs must be new directories. A rebuilt
or imported VM is usable only after the final OK marker has been written.
"""

from pathlib import Path
import argparse
import contextlib
import hashlib
import json
import os
import re
import shutil
import stat
import struct
import subprocess
import sys
import time
import unicodedata
import uuid
import zipfile
from prism import (
    DOCS,
    records,
    SLOT,
    CAP,
    PAGES,
    DATA_SECTORS,
    INDEX,
    Disk,
    Snapshot,
    check,
    crc,
    recover,
    read_root,
)
from verify import fingerprint, check_vm

INBOX = DOCS + b"Inbox"
OUTBOX = DOCS + b"Outbox"
BASE = Path(__file__).resolve().parent

# Only the current release is a target. The immutable marker is for version
# selection, not authentication; pass --system to pin the whole system area.
def current_release(d):
    tag,n,base=struct.unpack_from('<8sII',d.at(INDEX))
    check(tag == b'ASTERFS3' and 0<n<=3968 and INDEX+n<base,'invalid system area')
    found=[(at,size) for name,at,size,mode,_,_ in records(d.at(INDEX+1,n)) if name == b'/system/Release']
    check(len(found)==1,'expected a fresh 0.12.0-dev.1 installation')
    at,size=found[0]
    check(INDEX+n<at<base and size==len(b'0.12.0-dev.1\n') and d.at(at)[:size]==b'0.12.0-dev.1\n','not an Aster 0.12.0-dev.1 disk')


def filehash(path):
    h = hashlib.sha256()
    with path.open("rb") as f:
        for part in iter(lambda: f.read(1 << 20), b""):
            h.update(part)
    return h.hexdigest()


def clean_name(name):
    check(
        name not in ("", ".", "..")
        and not any(ord(c) < 32 or c in '\\/:<>|*?"' for c in name)
        and name[-1] not in ". "
        and len(name.encode("utf8")) <= 255
        and not re.fullmatch(r"(CON|PRN|AUX|NUL|COM[0-9]|LPT[0-9])", name.split(".")[0].upper()),
        "unsafe or non-portable name: " + repr(name),
    )
    return name


def guest_name(path):
    check(path.startswith(DOCS) and len(path) < 480, "path outside personal volume or too long")
    return "/".join(clean_name(s) for s in path[len(DOCS) :].decode("utf8").split("/"))


def header(d):
    tag, n, base = struct.unpack_from("<8sII", d.at(INDEX))
    check(
        tag==b"ASTERFS3" and n and INDEX + n < base and base % 8 == 0,
        "unknown system volume",
    )
    check(base + DATA_SECTORS <= d.sectors, "short volume")
    return tag, base


def tree_info(snap):
    rows = []
    for k in sorted(snap.files):
        name = guest_name(k)
        data = snap.files[k]
        stamp, oid = snap.attrs[k]
        rows.append(
            {
                "path": name,
                "mtime_utc": stamp,
                "id": oid,
                "type": "dir" if data is None else "file",
                "bytes": 0 if data is None else len(data),
                "sha256": None if data is None else hashlib.sha256(data).hexdigest(),
            }
        )
    return rows


def validation(snap):
    check(len(snap.files) <= CAP, "personal volume exceeds 4096 entries")
    pages = 0
    ids = set()
    for k, x in snap.files.items():
        guest_name(k)
        parent = k.rsplit(b"/", 1)[0]
        check(
            parent == DOCS[:-1] or (parent in snap.files and snap.files[parent] is None),
            "missing or invalid parent of " + repr(k),
        )
        stamp, oid = snap.attrs[k]
        check(
            0 <= stamp <= 0x7FFFFFFFFFFFFFFF and 0 < oid < snap.nextid and oid not in ids,
            "invalid id/time",
        )
        ids.add(oid)
        pages += (len(x or b"") + 4095) // 4096
    check(pages <= PAGES and snap.nextid < 2**32, "not enough personal blocks or ids")
    return pages


def inspect(path, accept=False, empty_ok=False):
    check(path.is_file() and not path.is_symlink(), "input must be a regular disk image")
    with path.open("rb") as f:
        disk = Disk(f)
        tag, base = header(disk)
        s, bad = recover(disk, base)
        check(not bad or accept, "damaged generation; verify backups and use --recover explicitly")
        check(
            s is None or s.checked,
            "unchecked payload not supported",
        )
        if s is None:
            check(empty_ok, "no published data")
            # Empty headers with a nonzero page pool are not a clean image.
            for pos in range(base, disk.sectors, 2048):
                n = min(2048, disk.sectors - pos)
                check(
                    disk.at(pos, n) == bytes(n * 512),
                    "unpublished data: stop and recover the old disk",
                )
            s = Snapshot(0, 0, True, {}, {}, 1)
        validation(s)
        return tag, base, s, fingerprint(disk, base), bad


class CopyWriter:
    """Writes only a private new copy of a standalone, dynamic VDI 1.1."""

    def __init__(self, f):
        d = Disk(f)
        self.f = f
        check(
            d.blocks is not None and struct.unpack_from("<I", d._read(0, 512), 76)[0] == 1,
            "need a standalone dynamic VDI",
        )
        check(not any(d._read(424, 32)), "linked VDI not supported")
        self.offset = d.offset
        self.unit = d.unit
        self.map = list(d.blocks)
        self.table = struct.unpack("<I", d._read(340, 4))[0]
        self.used = sum(v < 0xFFFFFFFE for v in self.map)
        self.start = header(d)[1]
        self.length = d.length
        check(self.offset + self.used * self.unit == f.seek(0, 2), "unexpected trailer in VDI")
        f.seek(392)
        f.write(uuid.uuid4().bytes_le + uuid.uuid4().bytes_le)

    def write(self, sector, data):
        p = sector * 512
        check(sector >= self.start and p + len(data) <= self.length, "write outside data area")
        data = memoryview(data)
        while data:
            block, q = divmod(p, self.unit)
            amt = min(len(data), self.unit - q)
            if self.map[block] >= 0xFFFFFFFE:
                self.map[block] = self.used
                self.used += 1
                self.f.truncate(self.offset + self.unit * self.used)
            self.f.seek(self.offset + self.map[block] * self.unit + q)
            check(self.f.write(data[:amt]) == amt, "short output write")
            data = data[amt:]
            p += amt

    def flush(self):
        self.f.seek(self.table)
        self.f.write(struct.pack("<%dI" % len(self.map), *self.map))
        self.f.seek(388)
        self.f.write(struct.pack("<I", self.used))
        self.f.flush()
        os.fsync(self.f.fileno())


def publish(copy, base, s):
    validation(s)
    with copy.open("r+b") as f:
        d = Disk(f)
        old = read_root(d, base, s.bank)
        used = set()
        if old:
            n = sum((len(v or b"") + 4095) // 4096 for v in old.files.values())
            vec = d.at(base + s.bank * SLOT + 8 + CAP, (n + 63) // 64)[: n * 8]
            used = {b for b, _ in struct.iter_unpack("<II", vec)}
            del old
        free = (i for i in range(2 * PAGES) if i not in used)
        out = CopyWriter(f)
        slot = base + (1 - s.bank) * SLOT
        out.write(slot, bytes(512))
        out.flush()
        records = bytearray()
        pages = bytearray()
        for path, data in s.files.items():
            idx = len(pages) // 8
            directory = data is None
            buf = memoryview(data if not directory else b"")
            for i in range(0, len(buf), 4096):
                block = next(free)
                payload = bytes(buf[i : i + 4096]).ljust(4096, b"\0")
                out.write(base + 2 * SLOT + block * 8, payload)
                pages.extend(struct.pack("<II", block, crc(payload)))
            stamp, oid = s.attrs[path]
            records.extend(
                struct.pack(
                    "<480sIIIQIQ",
                    path,
                    idx,
                    len(buf),
                    0o40755 if directory else 0o100644,
                    stamp,
                    crc(pages[idx * 8 :]),
                    oid,
                )
            )
        out.write(slot + 8, records)
        out.write(slot + 8 + CAP, pages)
        out.flush()
        h = struct.pack(
            "<8s7I",
            b"PRISMC02",
            len(s.files),
            2,
            (s.generation + 1) % 2**32,
            crc(records),
            len(pages) // 8,
            crc(pages),
            s.nextid,
        )
        out.write(slot, (h + struct.pack("<I", crc(h))).ljust(512, b"\0"))
        out.flush()
        out.write(base + 1, b"PRISMW02".ljust(512, b"\0"))
        out.flush()
    with copy.open("rb") as f:
        d = Disk(f)
        v = read_root(d, base, 1 - s.bank)
        check(
            v
            and v.files == s.files
            and v.attrs == s.attrs
            and v.generation == (s.generation + 1) % 2**32,
            "copy failed round trip",
        )
    return v


def ingest(s, inputs):
    allocated = validation(s)
    now = int(time.time())

    def add(path, ts, value):
        nonlocal allocated
        guest_name(path)
        check(path not in s.files, "name already exists: " + guest_name(path))
        allocated += (len(value or b"") + 4095) // 4096
        check(allocated <= PAGES and len(s.files) < CAP, "not enough space or directory entries")
        s.files[path] = value
        s.attrs[path] = (ts, s.nextid)
        s.nextid += 1

    if INBOX not in s.files:
        add(INBOX, now, None)
    check(s.files[INBOX] is None, "Inbox exists but is not a directory")

    def visit(src, parent, depth):
        st = src.lstat()
        check(
            depth < 50
            and not src.is_symlink()
            and not getattr(src, "is_junction", lambda: False)(),
            "link or deep tree refused",
        )
        check(not (getattr(st, "st_file_attributes", 0) & 0x400), "reparse point refused")
        path = parent + b"/" + clean_name(src.name).encode("utf8")
        ts = st.st_mtime_ns // 1_000_000_000
        check(ts >= 0, "pre-1970 time not representable")
        if stat.S_ISDIR(st.st_mode):
            add(path, ts, None)
            for p in sorted(src.iterdir()):
                visit(p, path, depth + 1)
            after = src.lstat()
            check(
                os.path.samestat(st, after) and after.st_mtime_ns == st.st_mtime_ns,
                "input directory changed",
            )
        else:
            check(
                stat.S_ISREG(st.st_mode) and st.st_size <= (PAGES - allocated) * 4096,
                "unsupported type or not enough capacity",
            )
            with src.open("rb") as f:
                after = os.fstat(f.fileno())
                check(os.path.samestat(st, after), "input changed")
                content = f.read(st.st_size + 1)
                check(
                    len(content) == st.st_size
                    and os.fstat(f.fileno()).st_mtime_ns == st.st_mtime_ns,
                    "input changed",
                )
            add(path, ts, content)

    for p in inputs:
        check(p.absolute() == p.resolve(strict=True), "indirect input path refused")
        visit(p.absolute(), INBOX, 0)
    s.attrs[INBOX] = (now, s.attrs[INBOX][1])
    validation(s)


def report(out, meta, rows):
    with (out / "manifest.json").open("x", encoding="utf-8") as f:
        json.dump(
            dict(
                meta,
                format="aster-transfer-2",
                mtime="UTC seconds; subsecond precision not represented",
                entries=rows,
            ),
            f,
            ensure_ascii=False,
            indent=2,
        )
        f.write("\n")
    with (out / "SHA256SUMS").open("x", encoding="utf-8") as f:
        for p in sorted(out.iterdir()):
            if p.is_file() and p.name != "SHA256SUMS":
                f.write(f"{filehash(p)}  {p.name}\n")
    (out / "OK").write_text("Verified. See manifest.json and SHA256SUMS.\n", encoding="ascii")


@contextlib.contextmanager
def destination(path):
    path.mkdir(mode=0o700, parents=False, exist_ok=False)
    try:
        yield path
    except BaseException:
        print("FAILED: incomplete directory; do not start or use it:", path, file=sys.stderr)
        raise


def make_vm(args):
    rebuild=args.operation=='rebuild'
    source=args.disk
    target=args.clean if rebuild else source
    oldhash=filehash(source)
    targethash=filehash(target) if rebuild else oldhash
    tag,base,s,system,bad=inspect(target,empty_ok=True)
    with target.open('rb') as f:
        d=Disk(f)
        current_release(d)
        check(d.blocks is not None and d._read(76,4)==bytes((1,0,0,0)), 'target must be dynamic VDI')
    if args.system:
        check(args.system.read_text('ascii').strip()==system,'unexpected target system digest')
    prev=s.generation
    if rebuild:
        # Same fixed sectors only. This is recovery, never an upgrade path.
        check(not s.files and not s.generation,'recovery needs the unbooted original')
        _,_,original,other,bad=inspect(source,args.recover)
        check(other==system,'recovery requires identical system sectors; no upgrades')
        if args.source_system:
            check(args.source_system.read_text('ascii').strip()==other,'unexpected source system digest')
        prev=original.generation
        s.files=original.files
        s.attrs=original.attrs
        s.nextid=original.nextid
    else:
        ingest(s,args.items)
    rows = tree_info(s)
    pages = validation(s)
    reserve = sum(
        DOCS + n not in s.files
        for n in (b".aster", b"Inbox", b"Outbox", b"Trash", b"Desktop", b"Downloads")
    )
    check(len(rows) + reserve <= CAP, "not enough entries to initialize desktop folders")
    summary = dict(
        operation=args.operation,
        input_sha256=oldhash,
        base_sha256=targethash,
        system_sha256=system,
        source_system_sha256=system,
        source_generation=prev,
        source_payload_checked=True,
        recovered=bool(bad),
        source_intact=True,
        estimated_allocation=pages * 4096,
        entries_left=CAP - len(rows) - reserve,
    )
    with destination(args.out) as out:
        if args.plan:
            check(
                filehash(source) == oldhash and (not rebuild or filehash(target) == targethash),
                "input changed",
            )
            with (out / "plan.json").open("x", encoding="utf-8") as f:
                json.dump(
                    dict(summary, format="aster-plan-2", mtime="UTC seconds", entries=rows),
                    f,
                    ensure_ascii=False,
                    indent=2,
                )
            print(
                "Plan only; no VM created.",
                len(rows),
                "entries,",
                pages * 4096,
                "allocated bytes,",
                summary["entries_left"],
                "entries left. Review:",
                out / "plan.json",
            )
            return
        partial = out / "new.vdi.part"
        img = out / "Aster-0.12.0-dev.1.vdi"
        vm = img.with_suffix(".vbox")
        with target.open("rb") as f, partial.open("xb") as g:
            shutil.copyfileobj(f, g, 1 << 20)
        check(filehash(partial) == targethash, "source is being modified")
        v = publish(partial, base, s)
        check(rows == tree_info(v), "hash/time verification failed")
        with partial.open("rb") as f:
            check(fingerprint(Disk(f), base) == system, "fixed area changed")
        check(
            filehash(source) == oldhash and (not rebuild or filehash(target) == targethash),
            "input changed while copying",
        )
        partial.rename(img)
        subprocess.run([sys.executable, str(BASE / "vm.py"), str(img), str(vm)], check=True)
        with img.open("rb") as f:
            check_vm(vm, img, f)
        report(out, dict(summary, generation=v.generation), rows)
    print(
        "OK:",
        len(rows),
        "entries; SHA-256, timestamps, IDs, VM reference and read-only originals verified:",
        vm,
    )


def make_export(args):
    digest = filehash(args.disk)
    _, _, s, system, bad = inspect(args.disk, args.recover)
    with args.disk.open("rb") as f:
        current_release(Disk(f))
    if args.system:
        check(args.system.read_text("ascii").strip() == system, "unexpected system digest")
    prefix = DOCS if args.all else OUTBOX + b"/"
    rows = []
    seen = set()
    for row in tree_info(s):
        k = DOCS + row["path"].encode("utf8")
        if not k.startswith(prefix):
            continue
        rel = k[len(prefix) :].decode("utf8")
        key = unicodedata.normalize("NFC", rel).casefold()
        check(key not in seen, "non-portable duplicate when exporting")
        seen.add(key)
        row["member"] = rel
        rows.append(row)
    check(rows, "empty Outbox (use --all to back up the whole personal volume)")
    with destination(args.out) as out:
        zpath = out / "Personal.zip" if args.all else out / "Outbox.zip"
        with zipfile.ZipFile(zpath, "x", zipfile.ZIP_DEFLATED) as z:
            for r in rows:
                data = s.files[DOCS + r["path"].encode()]
                ts = r["mtime_utc"]
                isdir = data is None
                name = r["member"] + ("/" if isdir else "")
                t = time.gmtime(min(max(315532800, ts + 8 * 3600), 4354819198))
                zi = zipfile.ZipInfo(name, t[:6])
                zi.create_system = 3
                zi.external_attr = ((0o40755 if isdir else 0o100644) << 16) | (16 if isdir else 0)
                if ts <= 0xFFFFFFFF:
                    zi.extra = struct.pack("<HHBI", 0x5455, 5, 1, ts)
                else:
                    print("WARNING: exact UTC in manifest only:", name)
                z.writestr(
                    zi,
                    data or b"",
                    compress_type=zipfile.ZIP_STORED if isdir else zipfile.ZIP_DEFLATED,
                )
        with zipfile.ZipFile(zpath) as z:
            for r in rows:
                nm = r["member"]
                d = r["type"] == "dir"
                zi = z.getinfo(nm + ("/" if d else ""))
                check(
                    zi.is_dir() == d
                    and (d or hashlib.sha256(z.read(zi)).hexdigest() == r["sha256"]),
                    "bad exported member",
                )
                ts = r["mtime_utc"]
                check(
                    ts > 0xFFFFFFFF or struct.unpack_from("<I", zi.extra, 5)[0] == ts,
                    "bad timestamp",
                )
        check(filehash(args.disk) == digest, "disk changed while exporting")
        report(
            out,
            dict(
                operation="export",
                system_sha256=system,
                input_sha256=digest,
                generation=s.generation,
                recovered=bool(bad),
                source_intact=True,
            ),
            rows,
        )
    print(
        "OK:",
        len(rows),
        "members. No files extracted or executed. Review names before extracting:",
        zpath,
    )


def main():
    api = argparse.ArgumentParser(description=__doc__)
    sub = api.add_subparsers(dest="operation", required=True)
    for name in ("import", "export", "rebuild"):
        p = sub.add_parser(name)
        p.add_argument("disk", type=Path)
        if name=="rebuild":
            p.add_argument(
                "--source-system", type=Path, help="trusted fixed sectors digest of the original"
            )
            p.add_argument("clean", type=Path, help="unbooted 0.12.0-dev.1 VDI")
        p.add_argument("out", type=Path, help="NEW output directory; never an existing directory")
        if name == "import":
            p.add_argument("items", nargs="+", type=Path, help="copy to Inbox")
        if name != "import":
            p.add_argument("--recover", action="store_true", help="accept one failed generation")
        if name != "export":
            p.add_argument(
                "--plan", action="store_true", help="only write a preflight manifest, no VM"
            )
        p.add_argument("--system", type=Path, help="trusted 0.12.0-dev.1 SYSTEM.id")
        if name == "export":
            p.add_argument("--all", action="store_true", help="include hidden and private records")
    a = api.parse_args()
    if a.operation == "export":
        make_export(a)
    else:
        make_vm(a)


if __name__ == "__main__":
    try:
        main()
    except (
        OSError,
        ValueError,
        UnicodeError,
        struct.error,
        OverflowError,
        MemoryError,
        subprocess.CalledProcessError,
        zipfile.BadZipFile,
    ) as e:
        sys.exit("Stopped: " + str(e))
