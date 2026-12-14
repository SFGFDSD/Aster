#!/usr/bin/env python3
"""Aster offline exchange. Standard library; no device mount or in-place edit.

Turn the VM fully off. Do not pass an active parent of snapshots. Input disks
are opened only for reading. All outputs must be new directories. A migrated
or imported VM is usable only after the final OK marker has been written.
"""

from pathlib import Path
from urllib.parse import urlsplit
import argparse, contextlib, hashlib, json, os, re, shutil, stat, struct, subprocess, sys, time, unicodedata, uuid, zipfile
from prism import (
    DOCS,
    BANK,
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
# Deliberately narrow bridges. Same checked PrismFS v2, application identities
# and a v905 preferences reader. Neither a format tag nor an arbitrary --system can add a bridge.
DEV1 = "583e1b0416f74310e46d24c5e8bae12755a1c727ead03a8b59a3ecb9577169ce"
DEV2 = "602614ef99e867b8ebdf5ca2df0271da7175cdc2c8e68a74217fd9e648622b6b"

FOLD_100 = "9f9952c3e58b92fbc0fea00e125e1df0937be84f113f128869eb06813e9ebca3"
FOLD = "6ce90b0ee52dfcecd429b20e28d3ab6fe9701f8832155913477078f4b5a02b13"
UPGRADES = {"upgrade-dev1": DEV1, "upgrade-dev2": DEV2, "upgrade-0.10.0": FOLD_100}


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
        tag in (b"ASTERFS2", b"ASTERFS3") and n and INDEX + n < base and base % 8 == 0,
        "unknown system volume",
    )
    check(base + (DATA_SECTORS if tag == b"ASTERFS3" else 2 * BANK) <= d.sectors, "short volume")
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


def inspect(path, accept=False, legacy=False, empty_ok=False):
    check(path.is_file() and not path.is_symlink(), "input must be a regular disk image")
    with path.open("rb") as f:
        disk = Disk(f)
        tag, base = header(disk)
        s, bad = recover(disk, base)
        check(not bad or accept, "damaged generation; verify backups and use --recover explicitly")
        check(
            s is None or s.checked or legacy,
            "legacy directory-only checksum; verify bytes and use --legacy",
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


def legacy_state(snapshot):
    # Importing an invalid 0.8 preference must never destroy its original byte
    # representation. Make a second, inert copy if the shell could later replace it.
    notes = {}
    for name in (".volume", ".Board.json", "Bookmark.url"):
        key = DOCS + name.encode()
        if key not in snapshot.files:
            continue
        data = snapshot.files[key]
        ok = False
        try:
            if data is not None and len(data) < 61440:
                text = data.decode("utf8").strip()
                if name == ".Board.json":
                    tasks = json.loads(text)
                    ok = (
                        isinstance(tasks, list)
                        and len(tasks) <= 60
                        and all(
                            isinstance(t, dict)
                            and isinstance(t.get("title"), str)
                            and type(t.get("stage")) is int
                            and 0 <= t["stage"] <= 2
                            for t in tasks
                        )
                    )
                elif name == ".volume":
                    ok = bool(re.fullmatch("[0-9]{1,3}", text)) and int(text) <= 100
                else:
                    for line in text.splitlines():
                        u = line.strip().removeprefix("URL=")
                        parts = urlsplit(u)
                        if (
                            u.startswith(("http://", "https://"))
                            and parts.hostname
                            and parts.username is None
                            and len(u.encode()) < 2050
                        ):
                            ok = True
                            break
        except (ValueError, UnicodeError, RecursionError):
            pass
        notes[name] = "eligible for guest import" if ok else "invalid; preserved, check manually"
        if not ok and data is not None:
            dest = DOCS + ("Recovered-" + name.lstrip(".") + ".bin").encode()
            check(dest not in snapshot.files, "recovery name already in use; export --all first")
            snapshot.files[dest] = data
            snapshot.attrs[dest] = (snapshot.attrs[key][0], snapshot.nextid)
            snapshot.nextid += 1
            notes[name] += "; extra copy " + guest_name(dest)
    return notes


def make_vm(args):
    migrate = args.operation in ("migrate", "rebuild", *UPGRADES)
    source = args.disk
    target = args.clean if migrate else args.disk
    oldhash = filehash(source)
    targethash = filehash(target) if migrate else oldhash
    tag, base, s, system, bad = inspect(target, empty_ok=True)
    check(tag == b"ASTERFS3", "target must be an Aster 0.10.1 VDI")
    check(system not in UPGRADES.values(), "use 0.10.1 as target; older releases are sources only")
    with target.open("rb") as f:
        d = Disk(f)
        check(
            d.blocks is not None and d._read(76, 4) == bytes((1, 0, 0, 0)),
            "target must be dynamic VDI",
        )
    if args.system:
        check(args.system.read_text("ascii").strip() == system, "unexpected target system digest")
    old_system = system
    prev = s.generation
    notes = {}
    checked = True
    if migrate:
        check(not s.files and not s.generation, "migration needs unbooted 0.10.1 target")
        is_old = args.operation == "migrate"
        upgrade = UPGRADES.get(args.operation)
        if upgrade:
            check(system == FOLD and not bad, "expected an unbooted 0.10.1 release target")
            check(not args.recover and not args.legacy, "no recovery override for upgrades")
        otag, _, old, old_system, bad = inspect(source, args.recover, args.legacy, is_old)
        check(otag == (b"ASTERFS2" if is_old else b"ASTERFS3"), "wrong source disk format")
        if args.source_system:
            check(
                args.source_system.read_text("ascii").strip() == old_system,
                "source fingerprint does not match",
            )
        prev = old.generation
        checked = old.checked
        if is_old:
            for path in old.files:
                head = path[len(DOCS) :].split(b"/")[0]
                check(
                    head != b".aster"
                    and not (
                        path == DOCS + head
                        and head
                        in (
                            b"Desktop",
                            b"Trash",
                            b"Downloads",
                            b"Inbox",
                            b"Outbox",
                            b"Applications",
                        )
                        and old.files[path] is not None
                    ),
                    "reserved name collision; keep original disk and use export --all",
                )
            notes = legacy_state(old)
        elif upgrade:
            check(
                old_system == upgrade and old.checked and old.generation and not bad,
                f"{args.operation} needs its matching, checked source with personal data",
            )
        else:
            check(
                old_system == system,
                "rebuild needs identical system sectors; use the matching upgrade or export",
            )
        s.files = old.files
        s.attrs = old.attrs
        s.nextid = old.nextid
    else:
        ingest(s, args.items)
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
        source_system_sha256=old_system,
        source_generation=prev,
        source_payload_checked=checked,
        recovered=bool(bad),
        source_intact=True,
        estimated_allocation=pages * 4096,
        entries_left=CAP - len(rows) - reserve,
        legacy_state=notes,
    )
    with destination(args.out) as out:
        if args.plan:
            check(
                filehash(source) == oldhash and (not migrate or filehash(target) == targethash),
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
        img = out / "Aster-0.10.1.vdi"
        vm = img.with_suffix(".vbox")
        with target.open("rb") as f, partial.open("xb") as g:
            shutil.copyfileobj(f, g, 1 << 20)
        check(filehash(partial) == targethash, "source is being modified")
        v = publish(partial, base, s)
        check(rows == tree_info(v), "hash/time verification failed")
        with partial.open("rb") as f:
            check(fingerprint(Disk(f), base) == system, "fixed area changed")
        check(
            filehash(source) == oldhash and (not migrate or filehash(target) == targethash),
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
    tag, _, s, system, bad = inspect(args.disk, args.recover, args.legacy)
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
                legacy=not s.checked,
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
    for name in ("import", "export", "migrate", "rebuild", *UPGRADES):
        p = sub.add_parser(name)
        p.add_argument("disk", type=Path)
        if name in ("migrate", "rebuild", *UPGRADES):
            p.add_argument(
                "--source-system", type=Path, help="trusted fixed sectors digest of the original"
            )
            p.add_argument("clean", type=Path, help="unbooted 0.10.1 VDI")
        p.add_argument("out", type=Path, help="NEW output directory; never an existing directory")
        if name == "import":
            p.add_argument("items", nargs="+", type=Path, help="copy to Inbox")
        if name in UPGRADES:
            p.set_defaults(recover=False, legacy=False)
        elif name != "import":
            p.add_argument("--recover", action="store_true", help="accept one failed generation")
            p.add_argument("--legacy", action="store_true", help="accept v0 (unchecked payload)")
        if name != "export":
            p.add_argument(
                "--plan", action="store_true", help="only write a preflight manifest, no VM"
            )
            p.add_argument("--system", type=Path, help="trusted 0.10.1 SYSTEM.id")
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
