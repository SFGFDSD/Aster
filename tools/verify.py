#!/usr/bin/env python3
"""Offline checker for Aster VDI or raw images. Never boots or writes the disk.
--clean requires an empty document area (use only before the first boot).
--system ID_FILE checks all fixed sectors against a known digest, even after saves.
--export NEW_DIR saves a safe, numbered copy of the latest valid generation.
Exit status: 0 intact, 1 invalid, 2 degraded but a valid alternate was found.
"""

import argparse
import hashlib
from pathlib import Path
import ssl
import struct
import sys
import uuid
from xml.etree import ElementTree as ET

from prism import BANK, DATA_SECTORS, DOCS, INDEX, Disk, check, records, recover, export


def check_vm(path, img, f):
    check(path.stat().st_size < 1 << 20, "large VM configuration")
    root = ET.parse(path)
    media = root.findall(".//{*}HardDisk")
    drives = root.findall(".//{*}AttachedDevice")
    check(len(media) == len(drives) == 1, "expected one drive")
    check(
        media[0].get("location") == img.name and media[0].get("format") == "VDI",
        "disk name does not match .vbox",
    )
    f.seek(392)
    disk_id = uuid.UUID(bytes_le=f.read(16))
    check(
        uuid.UUID(media[0].get("uuid", ""))
        == disk_id
        == uuid.UUID(drives[0].find("{*}Image").get("uuid", "")),
        "VDI UUID mismatch",
    )
    controller = root.find(".//{*}StorageController")
    check(
        controller.get("type") == "PIIX4" and drives[0].get("port") == drives[0].get("device") == "0",
        "not IDE primary master",
    )
    print("VirtualBox IDE 0:0, matching VDI", disk_id)


def profile(path):
    # A release check, independent of the looser --vm linkage check on used VMs.
    check(path.stat().st_size < 65536, "unexpected size for clean VM profile")
    tree = ET.parse(path)

    def one(name, /, **props):
        nodes = tree.findall(".//{*}" + name)
        check(
            len(nodes) == 1 and all(nodes[0].get(k) == v for k, v in props.items()),
            "unexpected profile: " + name,
        )
        return nodes[0]

    vm = one("Machine", OSType="Other_64", snapshotFolder="Snapshots")
    one("CPU", count="1")
    one("Memory", RAMSize="2048")
    one("LongMode", enabled="true")
    one("ExtraDataItem", name="CustomVideoMode1", value="1280x800x32")
    one("Display", controller="VBoxVGA", VRAMSize="64", accelerate3D="false")
    one("BIOS")
    one("IOAPIC", enabled="true")
    one("RTC", localOrUTC="UTC")
    one("Adapter", type="82540EM", slot="0", cable="true", enabled="true")
    one("NAT", **{"localhost-reachable": "false"})
    one(
        "AudioAdapter",
        controller="AC97",
        driver="Default",
        enabled="true",
        enabledIn="false",
        enabledOut="true",
    )
    one("Clipboard", mode="Disabled")
    one("Port", hostMode="Disconnected")
    one("StorageController", type="PIIX4")
    one("AttachedDevice", type="HardDisk", port="0", device="0")
    for name in [
        "SharedFolder",
        "USBController",
        "DeviceFilter",
        "DragAndDrop",
        "Snapshot",
        "Firmware",
        "Forwarding",
        "ExecutionEngine",
    ]:
        check(tree.find(".//{*}" + name) is None, "unapproved release profile feature: " + name)
    check(
        "stateFile" not in vm.attrib
        and not any(
            "/home/" in v or "/tmp/" in v or ":/" + "/" in v or chr(92) in v
            for n in tree.iter()
            for v in n.attrib.values()
        ),
        "unexpected host reference",
    )
    print(
        "Profile: BIOS, 1 CPU, 2048 MiB, VBoxVGA, PIIX4, 82540EM NAT, AC97 Default; offline XML check only."
    )


def fingerprint(disk, base):
    # The logical sectors are stable across raw-to-VDI conversion, writes to
    # either document bank, and updates to host-side UUIDs or the block map.
    digest = hashlib.sha256()
    for start in range(0, base, 2048):
        digest.update(disk.at(start, min(base - start, 2048)))
    return digest.hexdigest()


def inspect(img, clean=False, destination=None, vm=None, system=None):
    with img.open("rb") as f:
        disk = Disk(f)
        if vm:
            check(disk.blocks is not None, "expected VDI")
            check_vm(vm, img, f)
        at, sectors = disk.at, disk.sectors
        mbr = at(0)
        check(mbr[510:] == b"\x55\xaa", "boot signature")
        check(
            mbr[446] == 0x80 and struct.unpack_from("<II", mbr, 454) == (INDEX, sectors - INDEX),
            "partition 1",
        )
        check(any(at(8, 4)), "empty kernel")
        tag, count, base = struct.unpack_from("<8sII", at(INDEX))
        check(
            tag in (b"ASTERFS2", b"ASTERFS3")
            and 0 < count <= 6016
            and INDEX + count < base
            and base + (DATA_SECTORS if tag == b"ASTERFS3" else 2 * BANK) <= sectors,
            "Prism header",
        )
        print(f"{img.name}: {sectors // 2048} MiB, {count} system entries, {tag.decode()} data at {base}")
        if clean or system is not None:
            actual = fingerprint(disk, base)
            print("Fixed region SHA256:", actual)
            if system is not None:
                check(system.stat().st_size < 256, "invalid system digest file")
                check(
                    system.read_text(encoding="ascii").strip().lower() == actual,
                    "boot, kernel or system volume does not match the reference",
                )
        lookup = {}
        last = INDEX + 1 + count
        for path, pos, size, mode, stamp, crc in records(at(INDEX + 1, count)):
            check(path not in lookup, "duplicate entry")
            if size:
                check(
                    pos % 8 == 0 and pos >= last and pos + (size + 511) // 512 <= base,
                    "overlap or unaligned extent",
                )
                last = pos + (size + 511) // 512
            else:
                check(pos == 0, "bad empty extent")
            lookup[path] = (pos, size)

        def entry(name):
            check(name.encode() in lookup, "missing " + name)
            return lookup[name.encode()]

        def read(name, limit=1 << 20):
            pos, size = entry(name)
            check(size <= limit, "oversized " + name)
            return at(pos, (size + 511) // 512)[:size]

        for name in (
            "/system/aster",
            "/lib64/ld-linux-x86-64.so.2",
            "/system/gst/libgstastersink.so",
            "/lib/x86_64-linux-gnu/libwebkit2gtk-4.1.so.0",
            "/lib/x86_64-linux-gnu/libjavascriptcoregtk-4.1.so.0",
            "/usr/lib/x86_64-linux-gnu/webkit2gtk-4.1/WebKitWebProcess",
            "/usr/lib/x86_64-linux-gnu/webkit2gtk-4.1/WebKitNetworkProcess",
        ):
            pos, size = entry(name)
            e = at(pos)
            check(
                size > 512 and e[:6] == b"\x7fELF\x02\x01" and e[18:20] == b"\x3e\0",
                name + " needs 64-bit x86 ELF",
            )
        for html in ["start", "media", "board"]:
            check(b"<!doctype html>" in read("/system/" + html + ".html").lower(), "HTML missing")
        check(at(entry("/system/media/Orbit.mp4")[0])[4:8] == b"ftyp", "no movie")
        if clean:
            check(not any(p.startswith(DOCS) for p in lookup), "document in system tree")
            check(entry("/system/ThirdParty.txt")[1] > 10000, "third-party notices missing")
            if tag == b"ASTERFS3":
                check(b"/system/pinyin.tsv" not in lookup, "unexpected legacy input table in a current image")
                check(read("/system/Release") == b"0.12.0-dev.1\n", "wrong system version")
                for label, digest in (
                    ("MiSans-Medium.ttf", "b03e98374e971594b0b7a9706d0704241f76e1b88556cdda79c5039ef8a638d1"),
                    ("MiSans-Semibold.ttf", "77c23f31ae124867778344970155a0c8d34a89897dedaab81aeee82ff00a4ce6"),
                    ("MiSans-License.pdf", "4a93a27cd2bd81b3b5ecfd0a853144a876fa26938a93a68443c67d74172fcb86"),
                ):
                    check(hashlib.sha256(read("/system/fonts/" + label, 9 << 20)).hexdigest() == digest, label)
                check(b"<family>MiSans</family>" in read("/etc/fonts/fonts.conf"), "MiSans fallback missing")
                for asset, digest in (
                    ("darkreader.js", "6bc5cb7bc3dd4014902a73898cfad95e07474755d64abbfe9e7bac02c2f59937"),
                    ("DarkReader-LICENSE.txt", "f0a5f835174494f8981b2cbb1a34054d4f887a5c865318650d6a17afe1c7850e"),
                    ("source/COPYING", "3972dc9744f6499f0f9b2dbf76696f2ae7ad8af9b23dde66d6af86c9dfb36986"),
                    ("ContentRuleList-network", "6083d2e35eb3e2f485b83758f1f196a230ba478310d75d5aa84a5009d395ada7"),
                    ("hiding.map", "b0b01efbcfe4e7c5d8143d5a5ec0223e93a8fd5bcbc58222c490df756ba619b1"),
                    ("reading/manifest.ini", "44367fd55d5d4eebbc5d0e61af14bc2f65de9dd8e1f7e87a15b732e0cd8360f3"),
                    ("reading/article.css", "bf809b41e23659eda3b8e30a26cb1956101f1380e3b65b0c43e3aab583f2ebb5"),
                ):
                    check(hashlib.sha256(read("/system/browse/" + asset, 24 << 20)).hexdigest() == digest, asset)
                for item in ("content_rules.py", "compile_rules.c", "2_optimized.txt.xz", "224.txt.xz"):
                    check(entry("/system/browse/source/" + item)[1] > 1000, item)
                for name, length, sha in (
                    ("Inlet-1x.bgrx", 4096000, "58940c2d5a78900f34c3c0bbfd754ece9f62121fdfdd8612c27f11bbbf129876"),
                    ("Inlet-2x.bgrx", 16384000, "b5cecafc87c362efc314808315f6690860dac90d07f0bb40289709a3f145f683"),
                ):
                    rgb = read("/system/media/" + name, length)
                    check(len(rgb) == length and hashlib.sha256(rgb).hexdigest() == sha, name)
                for wallpaper in (
                    "Inlet-1x",
                    "Inlet-2x",
                    "Inlet",
                    "Sirocco",
                    "Cobalt",
                    "Pearl",
                    "Moss",
                    "Tide",
                    "Bits",
                    "Map",
                    "Pop",
                    "Orbit",
                ):
                    for sub in ("media", "previews"):
                        if sub == "previews" and wallpaper.startswith("Inlet-"):
                            continue
                        pos, size = entry("/system/" + sub + "/" + wallpaper + ".png")
                        scale = 3 if wallpaper == "Inlet" else 2 if wallpaper in (
                            "Inlet-2x", "Sirocco", "Cobalt", "Pearl", "Moss"
                        ) else 1
                        dims = (240, 150) if sub == "previews" else (1280 * scale, 800 * scale)
                        check(struct.unpack_from(">II", at(pos, 1), 16) == dims, "bad resolution: " + wallpaper)
                        check(
                            size > 16 and at(pos, 1)[:8] == bytes.fromhex("89504e470d0a1a0a"),
                            "missing artwork",
                        )
            ca = read("/etc/ssl/certs/ca-certificates.crt")
            ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
            ctx.load_verify_locations(cadata=ca.decode("ascii"))
            print("Mozilla CA certificates:", ctx.cert_store_stats()["x509_ca"])
            check(b"PRIVATE KEY" not in ca and ctx.cert_store_stats()["x509_ca"] > 80, "bad CA bundle")
        snap, bad = recover(disk, base, clean)
        if destination:
            export(snap, destination)
        print("PrismFS checks passed." if not bad else "Recovered with a damaged bank. Back up the disk.")
        return 2 if bad else 0


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("image", type=Path)
    ap.add_argument("--vm", type=Path, help="also verify the original .vbox media reference")
    ap.add_argument(
        "--profile",
        action="store_true",
        help="also validate a pristine 0.12.0-dev.1 VirtualBox profile (requires --vm)",
    )
    ap.add_argument("--system", type=Path, metavar="ID_FILE", help="compare the fixed sector SHA256")
    mode = ap.add_mutually_exclusive_group()
    mode.add_argument("--clean", action="store_true")
    mode.add_argument("--export", type=Path, metavar="NEW_DIR")
    args = ap.parse_args()
    try:
        if args.profile:
            if not args.vm:
                ap.error("--profile needs --vm")
            profile(args.vm)
        sys.exit(inspect(args.image, args.clean, args.export, args.vm, args.system))
    except (ValueError, OSError, AttributeError, struct.error, ET.ParseError) as error:
        sys.exit("Verification failed: " + str(error))
