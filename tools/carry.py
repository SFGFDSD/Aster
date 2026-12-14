#!/usr/bin/env python3
"""A small, optional second delivery route for a bandwidth-limited connection.

The input is the exact UNBOOTED distribution VDI named by the kit
(0.10.0, dev.2 or 0.8), never a personal volume or a saved machine.
This is NOT migration. Reassemble byte-identical pristine 0.10.1 files into a new
folder. Always compare the .xz and output hashes with the release manifest.
No 7-Zip or QEMU required once the original VDI has been extracted.
"""

from pathlib import Path
import argparse, hashlib, lzma, os, struct, sys

BASES = {
    "0.10.0": "c2c24c74e22cc8052d4d55c5f4e5408751d2f024ffac367924ddc1a624f74d77",
    "0.9.0-dev.2": "5c1cff895ed72907b375b38e08705a0aa75369dad02691bae3941d840ad3aaf5",
    "0.8": "f52ea6d1031cbbbd65ebb5f333d9c94f8ecf7a00469f1fecce12b650083a7d02",
}
N = 4096
MAGIC = b"ASTER10K"


def check(ok, message):
    if not ok:
        raise ValueError(message)


def digest(f):
    f.seek(0)
    h = hashlib.sha256()
    while part := f.read(1 << 20):
        h.update(part)
    return h.digest()


def exact(f, n):
    b = f.read(n)
    check(len(b) == n, "truncated input")
    return b


def blocks(f):
    f.seek(0)
    while part := f.read(N):
        yield part


def encode(src, clean, kit):
    from verify import inspect, profile

    disk = clean / "Aster.vdi"
    vm = clean / "Aster.vbox"
    ref = clean / "SYSTEM.id"
    profile(vm)
    check(inspect(disk, True, None, vm, ref) == 0, "not a clean release")
    xml = vm.read_bytes()
    sid = ref.read_text("ascii").strip()
    version = digest(src)
    lookup = {hashlib.sha256(b).digest(): i for i, b in enumerate(blocks(src))}
    with disk.open("rb") as target, lzma.open(kit, "xb", preset=5) as z:
        z.write(
            MAGIC + version + bytes.fromhex(sid) + digest(target) + hashlib.sha256(xml).digest()
        )
        z.write(struct.pack("<QI", disk.stat().st_size, len(xml)) + xml)
        offset = count = -1
        for block in blocks(target):
            j = lookup.get(hashlib.sha256(block).digest(), -1) if len(block) == N else -1
            if j >= 0 and offset >= 0 and j == offset + count:
                count += 1
                continue
            if offset >= 0:
                z.write(struct.pack("<iI", offset, count))
            if j < 0:
                z.write(struct.pack("<iI", -1, len(block)) + block)
            offset = j
            count = 1
        if offset >= 0:
            z.write(struct.pack("<iI", offset, count))
    print("Wrote", kit, kit.stat().st_size, "bytes. Verify separately.")


def decode(src, kit, dest):
    with lzma.open(kit, "rb") as z:
        check(exact(z, 8) == MAGIC, "not an Aster 0.10 rebuild kit")
        base = exact(z, 32)
        check(base.hex() in BASES.values() and base == digest(src), "base does not match this kit")
        sid, vdi, vm = exact(z, 32).hex(), exact(z, 32), exact(z, 32)
        size, n = struct.unpack("<QI", exact(z, 12))
        check(0 < size < 512 * 1024 * 1024 and 10 < n < 65536, "unexpected output size")
        xml = exact(z, n)
        check(hashlib.sha256(xml).digest() == vm, "altered profile")
        dest.mkdir(mode=0o700)
        tmp = dest / "unverified.part"
        with tmp.open("x+b") as output:
            left = size
            while left:
                j, r = struct.unpack("<iI", exact(z, 8))
                amt = r if j == -1 else r * N
                check(j >= -1 and 0 < amt <= left, "bad range")
                if j < 0:
                    check(amt <= N, "oversized literal")
                    output.write(exact(z, amt))
                else:
                    src.seek(j * N)
                    remaining = amt
                    while remaining:
                        n = min(1 << 20, remaining)
                        output.write(exact(src, n))
                        remaining -= n
                left -= amt
            output.flush()
            os.fsync(output.fileno())
            check(not z.read(1) and digest(output) == vdi, "wrong disk digest")
        check(digest(src) == base, "source changed")
        tmp.rename(dest / "Aster.vdi")
        for name, data in [
            ("SYSTEM.id", (sid + "\n").encode()),
            ("SHA256SUMS", (vdi.hex() + "  Aster.vdi\n" + vm.hex() + "  Aster.vbox\n").encode()),
            ("Aster.vbox", xml),
        ]:
            with (dest / name).open("xb") as f:
                f.write(data)
        print("OK:", dest / "Aster.vbox", "\nDisk SHA-256:", vdi.hex(), "\nProfile:", vm.hex())


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("original", type=Path, help="unmodified distribution VDI (0.10.0, dev.2 or 0.8)")
    ap.add_argument("kit", type=Path, help=".xz rebuild kit")
    ap.add_argument(
        "directory", type=Path, help="NEW folder (or the clean release folder with --pack)"
    )
    ap.add_argument("--pack", action="store_true", help="maintainers only: create a new kit")
    args = ap.parse_args()
    check(
        args.original.is_file() and not args.original.is_symlink(),
        "need the original, unbooted disk",
    )
    with args.original.open("rb") as src:
        check(
            digest(src).hex() in BASES.values(),
            "wrong base: extract a fresh 0.10.0, dev.2 or 0.8 distribution; do not use an installed VM",
        )
        if args.pack:
            encode(src, args.directory, args.kit)
        else:
            decode(src, args.kit, args.directory)


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, lzma.LZMAError, EOFError, struct.error) as e:
        sys.exit("Stopped: " + str(e))
