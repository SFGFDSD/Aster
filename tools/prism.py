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

SECTOR = 512
INDEX = 2048
BANK = 32768
DOCS = b'/home/aster/Documents/'


def check(ok, msg):
    if not ok:
        raise ValueError(msg)


def fnv(data):
    h = 2166136261
    for b in data:
        h = ((h ^ b) * 16777619) & 0xffffffff
    return h


class Disk:
    def __init__(self, f):
        self.f = f
        self.length = f.seek(0, 2)
        self.blocks = None
        head = self._read(0, SECTOR)
        if struct.unpack_from('<I', head, 64)[0] == 0xbeda107f:
            version, hdr, typ = struct.unpack_from('<III', head, 68)
            check(version == 0x10001 and hdr >= 384 and typ in (1, 2),
                  'need standalone VDI 1.1 (no snapshot chain)')
            table, self.offset = struct.unpack_from('<2I', head, 340)
            size, self.unit, extra, count, allocated = struct.unpack_from('<Q4I', head, 368)
            check(self.unit == 1 << 20 and extra == 0 and 0 < count <= 32768 and
                  (size + self.unit - 1)//self.unit == count and allocated <= count,
                  'unsupported VDI block layout')
            check(table >= SECTOR and self.offset >= table + count*4 and
                  self.offset + allocated*self.unit <= self.length, 'truncated VDI')
            self.blocks = struct.unpack(f'<{count}I', self._read(table, count * 4))
            used = [b for b in self.blocks if b not in (0xfffffffe, 0xffffffff)]
            check(sorted(used) == list(range(allocated)), 'invalid VDI block map')
            self.length = size
        check(self.length % SECTOR == 0, 'partial sector')
        self.sectors = self.length//SECTOR

    def _read(self, offset, length):
        self.f.seek(offset)
        data = self.f.read(length)
        check(len(data) == length, 'short read')
        return data

    def at(self, sector, n=1):
        check(sector >= 0 and n >= 0 and sector+n <= self.sectors, 'extent outside image')
        pos, size = sector*SECTOR, n*SECTOR
        if self.blocks is None:
            return self._read(pos, size)
        parts = []
        while size:
            block, skip = divmod(pos, self.unit)
            length = min(self.unit - skip, size)
            host = self.blocks[block]
            if host in (0xfffffffe, 0xffffffff):
                parts.append(bytes(length))
            else:
                parts.append(self._read(self.offset+host*self.unit+skip, length))
            size -= length
            pos += length
        return b''.join(parts)


def records(table):
    check(len(table) % SECTOR == 0, 'short directory')
    for path, pos, size, mode, stamp, crc in struct.iter_unpack('<480sIIIQI8x', table):
        path, nul, _ = path.partition(b'\0')
        check(nul and path.startswith(b'/') and all(x not in (b'', b'.', b'..')
              for x in path[1:].split(b'/')), 'bad path')
        check(stat.S_ISDIR(mode) or stat.S_ISREG(mode), 'bad file type')
        check(not stat.S_ISDIR(mode) or size == 0, 'directory with payload')
        yield path, pos, size, mode, stamp, crc


@dataclass
class Snapshot:
    bank: int
    generation: int
    checked: bool
    files: dict


def read_bank(disk, start, number):
    header = disk.at(start)
    if not any(header):
        return None
    tag, count, version, gen, crc, guard = struct.unpack_from('<8s5I', header)
    check(tag == b'ASTBANK2' and count <= 96, 'bad bank header')
    check((version == 1 and fnv(header[:24]) == guard) or (version == 0 and not guard),
          'bad header checksum or unknown format')
    table = disk.at(start+1, count)
    check(fnv(table) == crc, 'bad document directory checksum')
    cursor = start+97
    files = {}
    for path, pos, size, mode, _, checksum in records(table):
        check(path.startswith(DOCS) and path not in files and pos == cursor, 'bad document extent')
        cursor += ((size + 4095)//4096)*8
        check(cursor <= start + BANK, 'document outside bank')
        data = disk.at(pos, (size+511)//512)[:size]
        check(not version or fnv(data) == checksum, f'bad payload checksum for {path!r}')
        files[path] = None if stat.S_ISDIR(mode) else data
    return Snapshot(number, gen, bool(version), files)


def recover(disk, base, clean=False):
    best = None
    failures = []
    for bank in (0, 1):
        start = base + bank*BANK
        if clean:
            for sector in range(start, start+BANK, 1024):
                check(disk.at(sector, 1024) == bytes(1024*SECTOR), 'personal data in bank')
        try:
            snap = read_bank(disk, start, bank)
        except ValueError as err:
            failures.append(bank)
            print(f'WARNING: ignoring bank {bank}: {err}', file=sys.stderr)
            continue
        if not snap:
            print('bank', bank, 'unpublished')
            continue
        print('bank', bank, 'generation', snap.generation, 'entries', len(snap.files),
              '(header + directory + data)' if snap.checked else '(legacy: directory only)')
        for path, data in snap.files.items():
            if data is not None:
                print(' ', repr(path[len(DOCS):]), len(data), 'bytes, SHA256',
                      hashlib.sha256(data).hexdigest())
        if best is None or 0 < (snap.generation - best.generation) % (1 << 32) < (1 << 31):
            best = snap
    check(not failures or best, 'no verified alternate generation')
    if best:
        print('Selected bank', best.bank, 'generation', best.generation,
              '(recovery)' if failures else '')
    return best, failures


def export(snap, dest: Path):
    """Create a new directory. Never use guest-supplied names as host paths."""
    check(snap, 'no published documents')
    dest.mkdir(mode=0o700, exist_ok=False)
    manifest = {}
    for n, (path, data) in enumerate(snap.files.items(), 1):
        if data is None:
            continue
        name = path[len(DOCS):].decode('utf-8', errors='replace')
        # No auto-executing .url, .html, or script extensions on the host.
        suffix = '.txt' if name.lower().endswith('.txt') else '.bin'
        slug = re.sub('[^a-zA-Z0-9_-]+', '_', name.rsplit('.', 1)[0])[:40].strip('_')
        out = f'{n:02d}-{slug or "file"}{suffix}'
        with (dest/out).open('xb') as f:
            f.write(data)
        manifest[out] = {'name': name, 'sha256': hashlib.sha256(data).hexdigest()}
    with (dest/'index.json').open('x', encoding='utf-8') as f:
        json.dump(manifest, f, ensure_ascii=False, indent=2)
        f.write('\n')
    print('Exported', len(manifest), 'files to', dest)
