#!/usr/bin/env python3
"""Run PrismFS at ring 3 on the supplied kernel, no guest OS or runtime needed.
Usage: python3 tests/prism.py $WORK/kernel.bin
All disk writes are confined to a private temporary directory.
"""
from contextlib import redirect_stdout, redirect_stderr
from pathlib import Path
from tempfile import TemporaryDirectory
import hashlib
import io
import os
import shutil
import struct
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from prism import Disk, INDEX, DOCS, SECTOR, check, recover, fnv, read_bank


def boot(work, phase, want):
    cmd = ['qemu-system-x86_64']
    if os.getenv('H'):
        cmd += ['-L', os.getenv('H') + '/usr/share/qemu', '-L', os.getenv('H') + '/usr/share/seabios']
    cmd += ['-machine', 'pc,accel=tcg', '-cpu', 'Nehalem', '-smp', '1', '-m', '320',
            '-vga', 'std', '-nic', 'none', '-drive', 'file=aster.raw,if=ide,index=0,format=raw',
            '-display', 'none', '-serial', 'stdio', '-monitor', 'none', '-no-reboot', '-boot', 'c']
    print('\n---', phase, '---', flush=True)
    try:
        out = subprocess.run(cmd, cwd=work, timeout=100, stdout=subprocess.PIPE,
                             stderr=subprocess.STDOUT, text=True, check=True).stdout
    except (subprocess.TimeoutExpired, subprocess.CalledProcessError) as exc:
        print(exc.stdout)
        raise
    print(out.strip(), flush=True)
    check('[prism-test] PASS ' + want in out and 'FAIL' not in out, f'failed: {phase}')


def run(work, kernel):
    guest = work/'root/system/aster'
    guest.parent.mkdir(parents=True)
    shutil.copyfile(kernel, work/'kernel.bin')
    print('Kernel SHA256:', hashlib.sha256((work/'kernel.bin').read_bytes()).hexdigest())
    subprocess.run(['gcc', '-Os', '-Wall', '-nostdlib', '-ffreestanding', '-fno-stack-protector',
                    '-static', '-o', guest, ROOT/'tests/prism_guest.c'], check=True)
    subprocess.run([sys.executable, ROOT/'tools/disk.py', work], check=True)
    img = work/'aster.raw'
    boot(work, 'limits and atomic replace', 'limits')
    boot(work, 'cold boot', 'read B')
    with img.open('rb') as f:
        disk = Disk(f)
        base = struct.unpack_from('<I', disk.at(INDEX), 12)[0]
        first = read_bank(disk, base + 32768, 1)
        second = read_bank(disk, base, 0)
        check(len(first.files) == len(second.files) == 96 and first.generation == 1 and
              second.generation == 2, 'wrong number of entries or generation')
        check(first.files[DOCS + b'state'] == b'A' and second.files[DOCS + b'state'] == b'B', 'state')
        check(len(first.files[DOCS + b'data']) == (32768 - 97)//8*4096 - 4096 and
              len(second.files[DOCS + b'data']) == 4097, 'extent sizes')
        print('Host validated headers, both 96-entry tables and each payload, including the last page.')
        header = disk.at(base)
        table = bytearray(disk.at(base + 1, 96))
        extent = next(pos for j in range(96) for path, pos in
                      [struct.unpack_from('<480sI', table, SECTOR*j)] if path.rstrip(b'\0') == DOCS+b'data')
    def write(pos, data):
        with img.open('r+b') as f:
            f.seek(pos)
            f.write(data)
    def expect(snap, recovered):
        with img.open('rb') as f, redirect_stdout(io.StringIO()), redirect_stderr(io.StringIO()) as warnings:
            best, bad = recover(Disk(f), base)
        check(best is not None and best.generation == snap and bad == recovered, 'host recovery failed')
        print(warnings.getvalue().strip(), 'Host selected generation', best.generation)
    for phase, offset in [('payload, last byte', extent*SECTOR+4096),
                          ('directory entry', (base+1)*SECTOR+37),
                          ('header guard', base*SECTOR+24)]:
        with img.open('rb') as f:
            f.seek(offset)
            value = f.read(1)
        print('\nFlip one bit:', phase)
        write(offset, bytes([value[0] ^ 1]))
        expect(1, [0])
        boot(work, phase, 'read A')
        write(offset, value)
    print('\nSimulate an interrupted publish: zero header')
    write(base*SECTOR, bytes(SECTOR))
    expect(1, [])
    boot(work, 'interrupted publication', 'read A')
    # Earlier previews used a directory hash only; a legacy payload has no guard.
    for i in range(96):
        struct.pack_into('<I', table, i*SECTOR+500, 0)
    legacy = bytearray(header)
    struct.pack_into('<4I', legacy, 12, 0, 2, fnv(table), 0)
    write((base+1)*SECTOR, table)
    write(base*SECTOR, legacy)
    expect(2, [])
    boot(work, 'read legacy v0 bank', 'read B')
    print('\nPASS: all runs on a temporary system tree. No distribution disk touched.')


if __name__ == '__main__':
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    with TemporaryDirectory(prefix='prism-regression-') as tmp:
        run(Path(tmp), Path(sys.argv[1]))
