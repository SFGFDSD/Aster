"""Read-only block access and document recovery for standalone Aster disks.

Accepted images: the raw disk made by disk.py or the standalone VDI 1.1 disk
made by qemu-img. Differencing images and host filesystem mounts are not used.
"""

from pathlib import Path
from dataclasses import dataclass
import hashlib
import json
import re
import stat
import struct
import sys
import zlib

SECTOR = 512
INDEX = 2048
BANK = 32768
DOCS = b"/home/aster/Documents/"


def check(ok, msg):
    if not ok:
        raise ValueError(msg)


def fnv(data):
    h = 2166136261
    for b in data:
        h = ((h ^ b) * 16777619) & 0xFFFFFFFF
    return h


class Disk:
    def __init__(self, f):
        self.f = f
        self.length = f.seek(0, 2)
        self.blocks = None
        head = self._read(0, SECTOR)
        if struct.unpack_from("<I", head, 64)[0] == 0xBEDA107F:
            version, hdr, typ = struct.unpack_from("<III", head, 68)
            check(
                version == 0x10001 and hdr >= 384 and typ in (1, 2) and not any(head[424:456]),
                "need standalone VDI 1.1 (no snapshot chain)",
            )
            table, self.offset = struct.unpack_from("<2I", head, 340)
            size, self.unit, extra, count, allocated = struct.unpack_from("<Q4I", head, 368)
            check(
                self.unit == 1 << 20
                and extra == 0
                and 0 < count <= 32768
                and (size + self.unit - 1) // self.unit == count
                and allocated <= count,
                "unsupported VDI block layout",
            )
            check(
                table >= SECTOR
                and self.offset >= table + count * 4
                and self.offset + allocated * self.unit <= self.length,
                "truncated VDI",
            )
            self.blocks = struct.unpack(f"<{count}I", self._read(table, count * 4))
            used = [b for b in self.blocks if b not in (0xFFFFFFFE, 0xFFFFFFFF)]
            check(sorted(used) == list(range(allocated)), "invalid VDI block map")
            self.length = size
        check(self.length % SECTOR == 0, "partial sector")
        self.sectors = self.length // SECTOR

    def _read(self, offset, length):
        self.f.seek(offset)
        data = self.f.read(length)
        check(len(data) == length, "short read")
        return data

    def at(self, sector, n=1):
        check(sector >= 0 and n >= 0 and sector + n <= self.sectors, "extent outside image")
        pos, size = sector * SECTOR, n * SECTOR
        if self.blocks is None:
            return self._read(pos, size)
        parts = []
        while size:
            block, skip = divmod(pos, self.unit)
            length = min(self.unit - skip, size)
            host = self.blocks[block]
            if host in (0xFFFFFFFE, 0xFFFFFFFF):
                parts.append(bytes(length))
            else:
                parts.append(self._read(self.offset + host * self.unit + skip, length))
            size -= length
            pos += length
        return b"".join(parts)


def records(table):
    check(len(table) % SECTOR == 0, "short directory")
    for path, pos, size, mode, stamp, crc in struct.iter_unpack("<480sIIIQI8x", table):
        path, nul, _ = path.partition(b"\0")
        check(
            nul
            and path.startswith(b"/")
            and all(x not in (b"", b".", b"..") for x in path[1:].split(b"/")),
            "bad path",
        )
        check(stat.S_ISDIR(mode) or stat.S_ISREG(mode), "bad file type")
        check(not stat.S_ISDIR(mode) or size == 0, "directory with payload")
        yield path, pos, size, mode, stamp, crc


@dataclass
class Snapshot:
    bank: int
    generation: int
    checked: bool
    files: dict
    attrs: dict = None
    nextid: int = 1


def read_bank(disk, start, number):
    header = disk.at(start)
    if not any(header):
        return None
    tag, count, version, gen, crc, guard = struct.unpack_from("<8s5I", header)
    check(tag == b"ASTBANK2" and count <= 96, "bad bank header")
    check(
        (version == 1 and fnv(header[:24]) == guard) or (version == 0 and not guard),
        "bad header checksum or unknown format",
    )
    table = disk.at(start + 1, count)
    check(fnv(table) == crc, "bad document directory checksum")
    cursor = start + 97
    files = {}
    attrs = {}
    for path, pos, size, mode, stamp, checksum in records(table):
        attrs[path] = (stamp, len(attrs) + 1)
        check(path.startswith(DOCS) and path not in files and pos == cursor, "bad document extent")
        cursor += ((size + 4095) // 4096) * 8
        check(cursor <= start + BANK, "document outside bank")
        data = disk.at(pos, (size + 511) // 512)[:size]
        check(not version or fnv(data) == checksum, f"bad payload checksum for {path!r}")
        files[path] = None if stat.S_ISDIR(mode) else data
    return Snapshot(number, gen, bool(version), files, attrs, len(attrs) + 1)


def recover(disk, base, clean=False):
    if disk.at(INDEX)[:8] == b"ASTERFS3":
        return recover2(disk, base, clean)
    best = None
    failures = []
    for bank in (0, 1):
        start = base + bank * BANK
        if clean:
            for sector in range(start, start + BANK, 1024):
                check(disk.at(sector, 1024) == bytes(1024 * SECTOR), "personal data in bank")
        try:
            snap = read_bank(disk, start, bank)
        except ValueError as err:
            failures.append(bank)
            print(f"WARNING: ignoring bank {bank}: {err}", file=sys.stderr)
            continue
        if not snap:
            print("bank", bank, "unpublished")
            continue
        print(
            "bank",
            bank,
            "generation",
            snap.generation,
            "entries",
            len(snap.files),
            "(header + directory + data)" if snap.checked else "(legacy: directory only)",
        )
        for path, data in snap.files.items():
            if data is not None:
                print(
                    " ",
                    repr(path[len(DOCS) :]),
                    len(data),
                    "bytes, SHA256",
                    hashlib.sha256(data).hexdigest(),
                )
        if best is None or 0 < (snap.generation - best.generation) % (1 << 32) < (1 << 31):
            best = snap
    check(not failures or best, "no verified alternate generation")
    if best:
        print(
            "Selected bank", best.bank, "generation", best.generation, "(recovery)" if failures else ""
        )
    return best, failures


def export(snap, dest: Path):
    """Create a new directory. Never use guest-supplied names as host paths."""
    check(snap, "no published documents")
    dest.mkdir(mode=0o700, exist_ok=False)
    manifest = {}
    for n, (path, data) in enumerate(snap.files.items(), 1):
        if data is None:
            continue
        name = path[len(DOCS) :].decode("utf-8", errors="replace")
        # No auto-executing .url, .html, or script extensions on the host.
        suffix = ".txt" if name.lower().endswith(".txt") else ".bin"
        slug = re.sub("[^a-zA-Z0-9_-]+", "_", name.rsplit(".", 1)[0])[:40].strip("_")
        out = f"{n:02d}-{slug or 'file'}{suffix}"
        with (dest / out).open("xb") as f:
            f.write(data)
        manifest[out] = {"name": name, "sha256": hashlib.sha256(data).hexdigest()}
    if snap.attrs and any(x is None for x in snap.files.values()):
        print("Use transfer.py for a complete tree with timestamps.")
    with (dest / "index.json").open("x", encoding="utf-8") as f:
        json.dump(manifest, f, ensure_ascii=False, indent=2)
        f.write("\n")
    print("Exported", len(manifest), "files to", dest)


# PrismFS v2. The record table still occupies one sector per name. CRC32
# covers meaningful metadata bytes and every allocated 4 KiB padded page.
SLOT = 6152
PAGES = 131072
CAP = 4096
DATA_SECTORS = 2 * SLOT + PAGES * 16
crc = zlib.crc32


def read_root(disk, base, num):
    start = base + SLOT * num
    h = disk.at(start)
    if not any(h):
        return None
    tag, n, fmt, gen, tc, np, mc, nextid, guard = struct.unpack_from("<8s8I", h)
    check(
        tag == b"PRISMC02"
        and fmt == 2
        and n <= CAP
        and np <= PAGES
        and nextid
        and crc(h[:36]) == guard,
        "invalid root",
    )
    table = disk.at(start + 8, n)
    vec = disk.at(start + 8 + CAP, (np + 63) // 64)[: np * 8]
    check(crc(table) == tc and crc(vec) == mc, "bad directory/map CRC")
    files = {}
    attrs = {}
    ids = set()
    blocks = set()
    ix = 0
    for i, (name, pos, size, mode, stamp, vc) in enumerate(records(table)):
        pid = struct.unpack_from("<Q", table, i * 512 + 504)[0]
        length = (size + 4095) // 4096
        check(
            name.startswith(DOCS)
            and all(len(s) <= 255 for s in name.split(b"/"))
            and stamp < 2**63
            and name not in files
            and 0 < pid < nextid
            and pid not in ids,
            "invalid path or object id",
        )
        check(
            pos == ix and ix + length <= np and crc(vec[ix * 8 : (ix + length) * 8]) == vc,
            "bad page range",
        )
        ids.add(pid)
        attrs[name] = (stamp, pid)
        payload = bytearray()
        for j in range(ix, ix + length):
            blk, pc = struct.unpack_from("<II", vec, j * 8)
            check(blk < 2 * PAGES and blk not in blocks, "bad block")
            blocks.add(blk)
            part = disk.at(base + 2 * SLOT + blk * 8, 8)
            check(crc(part) == pc, "payload damaged: " + repr(name))
            payload.extend(part)
        ix += length
        files[name] = None if stat.S_ISDIR(mode) else bytes(payload[:size])
    check(ix == np, "unused records")
    for name in files:
        parent = name.rsplit(b"/", 1)[0]
        check(parent == DOCS[:-1] or (parent in files and files[parent] is None), "missing parent")
    return Snapshot(num, gen, True, files, attrs, nextid)


def recover2(disk, base, clean=False):
    check(base + DATA_SECTORS <= disk.sectors, "incomplete v2 volume")
    if clean:
        for n in range(base, disk.sectors, 2048):
            count = min(2048, disk.sectors - n)
            check(disk.at(n, count) == bytes(count * 512), "used personal volume")
    best = None
    bad = []
    for i in range(2):
        try:
            s = read_root(disk, base, i)
        except ValueError as e:
            bad.append(i)
            print("WARNING: ignoring root", i, str(e), file=sys.stderr)
            continue
        if not s:
            continue
        print(
            "PrismFS 2 root",
            i,
            "generation",
            s.generation,
            "entries",
            len(s.files),
            "bytes",
            sum(len(x or b"") for x in s.files.values()),
        )
        if best is None or 0 < (s.generation - best.generation) % 2**32 < 2**31:
            best = s
    check(not bad or best, "no valid v2 root; do not write")
    check(best or not any(disk.at(base + 1)), "previously published volume has lost both roots")
    if best:
        print("Selected root", best.bank, "generation", best.generation)
    return best, bad
