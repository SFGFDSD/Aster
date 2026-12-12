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

from prism import BANK, DOCS, INDEX, Disk, check, records, recover, export


def check_vm(path, img, f):
    check(path.stat().st_size < 1 << 20, 'large VM configuration')
    root = ET.parse(path)
    media = root.findall('.//{*}HardDisk')
    drives = root.findall('.//{*}AttachedDevice')
    check(len(media) == len(drives) == 1, 'expected one drive')
    check(media[0].get('location') == img.name and media[0].get('format') == 'VDI',
          'disk name does not match .vbox')
    f.seek(392)
    disk_id = uuid.UUID(bytes_le=f.read(16))
    check(uuid.UUID(media[0].get('uuid', '')) == disk_id ==
          uuid.UUID(drives[0].find('{*}Image').get('uuid', '')), 'VDI UUID mismatch')
    controller = root.find('.//{*}StorageController')
    check(controller.get('type') == 'PIIX4' and drives[0].get('port') == drives[0].get('device') == '0',
          'not IDE primary master')
    print('VirtualBox IDE 0:0, matching VDI', disk_id)


def fingerprint(disk, base):
    # The logical sectors are stable across raw-to-VDI conversion, writes to
    # either document bank, and updates to host-side UUIDs or the block map.
    digest = hashlib.sha256()
    for start in range(0, base, 2048):
        digest.update(disk.at(start, min(base-start, 2048)))
    return digest.hexdigest()


def inspect(img, clean=False, destination=None, vm=None, system=None):
    with img.open('rb') as f:
        disk = Disk(f)
        if vm:
            check(disk.blocks is not None, 'expected VDI')
            check_vm(vm, img, f)
        at, sectors = disk.at, disk.sectors
        mbr = at(0)
        check(mbr[510:] == b'\x55\xaa', 'boot signature')
        check(mbr[446] == 0x80 and struct.unpack_from('<II', mbr, 454) == (INDEX, sectors-INDEX),
              'partition 1')
        check(any(at(8, 4)), 'empty kernel')
        tag, count, base = struct.unpack_from('<8sII', at(INDEX))
        check(tag == b'ASTERFS2' and 0 < count <= 6016 and INDEX+count < base
              and base+2*BANK <= sectors, 'Prism header')
        print(f'{img.name}: {sectors//2048} MiB, {count} system entries, banks at {base} and {base+BANK}')
        if clean or system is not None:
            actual = fingerprint(disk, base)
            print('Fixed region SHA256:', actual)
            if system is not None:
                check(system.stat().st_size < 256, 'invalid system digest file')
                check(system.read_text(encoding='ascii').strip().lower() == actual,
                      'boot, kernel or system volume does not match the reference')
        lookup = {}
        last = INDEX + 1 + count
        for path, pos, size, mode, stamp, crc in records(at(INDEX+1, count)):
            check(path not in lookup, 'duplicate entry')
            if size:
                check(pos % 8 == 0 and pos >= last and pos+(size+511)//512 <= base,
                      'overlap or unaligned extent')
                last = pos + (size+511)//512
            else:
                check(pos == 0, 'bad empty extent')
            lookup[path] = (pos, size)

        def entry(name):
            check(name.encode() in lookup, 'missing '+name)
            return lookup[name.encode()]

        def read(name, limit=1 << 20):
            pos, size = entry(name)
            check(size <= limit, 'oversized '+name)
            return at(pos, (size+511)//512)[:size]

        for name in ('/system/aster', '/lib64/ld-linux-x86-64.so.2', '/system/gst/libgstastersink.so',
                     '/lib/x86_64-linux-gnu/libwebkit2gtk-4.1.so.0',
                     '/lib/x86_64-linux-gnu/libjavascriptcoregtk-4.1.so.0',
                     '/usr/lib/x86_64-linux-gnu/webkit2gtk-4.1/WebKitWebProcess',
                     '/usr/lib/x86_64-linux-gnu/webkit2gtk-4.1/WebKitNetworkProcess'):
            pos, size = entry(name)
            e = at(pos)
            check(size > 512 and e[:6] == b'\x7fELF\x02\x01' and e[18:20] == b'\x3e\0',
                  name+' needs 64-bit x86 ELF')
        for html in ['start', 'media', 'board']:
            check(b'<!doctype html>' in read('/system/'+html+'.html').lower(), 'HTML missing')
        check(at(entry('/system/media/Orbit.mp4')[0])[4:8] == b'ftyp', 'no movie')
        if clean:
            check(not any(p.startswith(DOCS) for p in lookup), 'document in system tree')
            check(entry('/system/ThirdParty.txt')[1] > 10000, 'third-party notices missing')
            ca = read('/etc/ssl/certs/ca-certificates.crt')
            ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
            ctx.load_verify_locations(cadata=ca.decode('ascii'))
            print('Mozilla CA certificates:', ctx.cert_store_stats()['x509_ca'])
            check(b'PRIVATE KEY' not in ca and ctx.cert_store_stats()['x509_ca'] > 80, 'bad CA bundle')
        snap, bad = recover(disk, base, clean)
        if destination:
            export(snap, destination)
        print('PrismFS checks passed.' if not bad else 'Recovered with a damaged bank. Back up the disk.')
        return 2 if bad else 0


if __name__ == '__main__':
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('image', type=Path)
    ap.add_argument('--vm', type=Path, help='also verify the original .vbox media reference')
    ap.add_argument('--system', type=Path, metavar='ID_FILE', help='compare the fixed sector SHA256')
    mode = ap.add_mutually_exclusive_group()
    mode.add_argument('--clean', action='store_true')
    mode.add_argument('--export', type=Path, metavar='NEW_DIR')
    args = ap.parse_args()
    try:
        sys.exit(inspect(args.image, args.clean, args.export, args.vm, args.system))
    except (ValueError, OSError, AttributeError, struct.error, ET.ParseError) as error:
        sys.exit('Verification failed: '+str(error))
