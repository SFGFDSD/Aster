#!/usr/bin/env python3
"""Exercise a *copy* of a clean VDI with QEMU TCG. No Internet or host shares.
Run on Debian: python3 tests/desktop.py Aster.vdi /path/to/NEW_DIR [--media]
The original is opened read-only. Do not use this with private or untrusted images.
"""
from pathlib import Path
from tempfile import TemporaryDirectory
from contextlib import contextmanager
import argparse
import hashlib
import os
import re
import select
import shutil
import socket
import struct
import subprocess
import sys
import time
import wave

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'tools'))
from prism import DOCS, INDEX, SECTOR, Disk, check, recover
from verify import inspect


class Guest:
    def __init__(self, work, results, tag, media):
        cmd = ['qemu-system-x86_64']
        if os.getenv('H'):
            cmd += ['-L', os.getenv('H')+'/usr/share/qemu', '-L', os.getenv('H')+'/usr/share/seabios']
        ram = '768' if media else '384'
        cmd += ['-object', f'memory-backend-ram,id=ram,size={ram}M,reserve=off,prealloc=off',
                '-machine', 'pc,accel=tcg,memory-backend=ram', '-cpu', 'Nehalem,+rdrand', '-smp', '1',
                '-m', ram, '-vga', 'std', '-display', 'none', '-nic', 'none',
                '-drive', 'file=test.vdi,if=ide,index=0,format=vdi', '-monitor', 'unix:mon,server=on,wait=off',
                '-serial', 'stdio', '-rtc', 'base=utc', '-no-reboot', '-boot', 'c']
        if media:
            cmd += ['-audiodev', 'wav,id=snd,path=orbit.wav', '-device', 'AC97,audiodev=snd']
        self.path = work
        self.results = results
        self.log = (results/(tag+'.log')).open('xb')
        self.mon = socket.socket(socket.AF_UNIX)
        self.mon.settimeout(10)
        self.ready = False
        self.proc = subprocess.Popen(cmd, cwd=work, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                     stdin=subprocess.DEVNULL, bufsize=0)

    def wait(self, pattern, seconds=60):
        deadline = time.monotonic()+seconds
        fd = self.proc.stdout.fileno()
        transcript = b''
        while True:
            remaining = deadline-time.monotonic()
            check(remaining > 0 and select.select([fd], [], [], remaining)[0], f'timeout: {pattern!r}')
            text = os.read(fd, 16384)
            check(text, 'unexpected QEMU exit')
            self.log.write(text)
            self.log.flush()
            transcript += text
            check(not re.search(rb'!! ASTER|exception |WebProcess terminated', transcript), 'guest exception')
            if re.search(pattern, transcript):
                return transcript

    def prompt(self):
        answer = bytearray()
        while b'(qemu)' not in answer:
            data = self.mon.recv(4096)
            check(data, 'monitor closed')
            answer.extend(data)

    def command(self, value):
        self.mon.sendall((value+'\n').encode('ascii'))
        self.prompt()

    def keys(self, *keys):
        for key in keys:
            self.command('sendkey '+key+' 60')
            time.sleep(.17)  # allow make and break before the next simulated key

    def save(self, name, text, generation):
        self.keys('f3')
        time.sleep(.45)
        self.keys(*name, 'tab', *text, 'ctrl-s')
        self.wait(f'Prism commit {generation},'.encode())

    def shot(self, name):
        from PIL import Image
        self.command('screendump screen.ppm')
        with Image.open(self.path/'screen.ppm') as im:
            check(im.size == (1280, 800), 'wrong display mode')
            im.save(self.results/(name+'.png'))

    def shutdown(self):
        try:
            if self.proc.poll() is None and self.ready:
                self.mon.sendall(b'quit\n')
            if self.proc.poll() is None and not self.ready:
                self.proc.terminate()
            self.log.write(self.proc.communicate(timeout=10)[0])
        finally:
            self.mon.close()
            if self.proc.poll() is None:
                self.proc.kill()
                self.proc.wait()
            self.log.close()


@contextmanager
def machine(work, results, tag, expected=None, media=False):
    vm = Guest(work, results, tag, media)
    try:
        serial = vm.wait(rb'\[Aster\] desktop ready 1280x800')
        if expected:
            check(f'Prism restored generation {expected},'.encode() in serial, 'wrong cold boot')
        if tag in ('payload', 'header'):
            check(b'Prism rejected bank 0' in serial, 'bad generation was not rejected')
        vm.mon.connect(str(work/'mon'))
        vm.prompt()
        vm.ready = True
        print(tag, 'desktop ready;', 'generation '+str(expected) if expected else 'clean')
        yield vm
    finally:
        vm.shutdown()


def test(work, source, results, media):
    copy = work/'test.vdi'
    shutil.copyfile(source, copy)
    check(inspect(copy, clean=True) == 0, 'clean VDI required')
    with copy.open('rb') as f:
        disk = Disk(f)
        check(disk.blocks is not None, 'want a standalone VDI')
        base = struct.unpack_from('<I', disk.at(INDEX), 12)[0]
    with machine(work, results, 'write', media=media) as vm:
        vm.save('one', 'first', 1)
        vm.save('two', 'second', 2)
        if media:
            vm.keys('f9', 'f4')
            vm.wait(rb'"w":480,"h":270,[^\n]*"ready":4', 120)
            vm.command('mouse_button 1')  # mouse starts over the play button
            time.sleep(.18)
            vm.command('mouse_button 0')
            vm.wait(rb'\[AC97\] frames=[0-9]+ nonzero=[1-9]')
            vm.wait(rb'"time":[1-9][0-9]*\.[0-9]+,[^\n]*"paused":false')
            vm.shot('orbit')
            vm.wait(rb'"time":16,"duration":16,"paused":true,[^\n]*"error":0', 100)
            vm.shot('ended')
    if media:
        shutil.copyfile(work/'orbit.wav', results/'orbit.wav')
        with wave.open(str(results/'orbit.wav'), 'rb') as stream:
            check(stream.getnchannels() == 2 and stream.getsampwidth() == 2, 'need stereo S16LE')
            check(any(stream.readframes(stream.getnframes())), 'silent WAV')
        print('Offline Orbit: first play ended at 16 s and a non-silent stereo stream reached QEMU.')
    with copy.open('rb') as f:
        disk = Disk(f)
        latest, bad = recover(disk, base)
        check(not bad and latest is not None and latest.generation == 2 and latest.bank == 0,
              'expected two successive generations')
        check(latest.files == {DOCS+b'one.txt': b'first', DOCS+b'two.txt': b'second'}, 'wrong file contents')
        sector = struct.unpack_from('<I', disk.at(base+2), 480)[0]
        def absolute(lba, delta):
            index, rem = divmod(lba*SECTOR+delta, disk.unit)
            check(disk.blocks[index] < 0xfffffffe, 'wanted an allocated sector')
            return disk.offset + disk.blocks[index]*disk.unit + rem
        faults = [('payload', absolute(sector, 2)), ('header', absolute(base, 24))]
    with machine(work, results, 'cold', 2) as vm:
        vm.keys('f2')
        time.sleep(1.5)
        vm.shot('cold')
    for name, offset in faults:
        with copy.open('r+b') as f:
            f.seek(offset)
            original = f.read(1)
            f.seek(offset)
            f.write(bytes([original[0] ^ 1]))
        with copy.open('rb') as f:
            older, bad = recover(Disk(f), base)
            check(bad == [0] and older.files == {DOCS+b'one.txt': b'first'}, 'host recovery failed')
        with machine(work, results, name, 1) as vm:
            vm.keys('f2')
            time.sleep(1.5)
            vm.shot(name)
        with copy.open('r+b') as f:
            f.seek(offset)
            f.write(original)
    print('PASS: two document saves, normal cold boot, payload error and header error.')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('image', type=Path)
    parser.add_argument('results', type=Path)
    parser.add_argument('--media', action='store_true')
    args = parser.parse_args()
    args.results.mkdir(mode=0o700)
    with args.image.open('rb') as f:
        before = hashlib.file_digest(f, 'sha256').hexdigest()
    print('Original VDI SHA256:', before)
    with TemporaryDirectory(prefix='aster-vdi-') as directory:
        test(Path(directory), args.image, args.results, args.media)
    with args.image.open('rb') as f:
        check(before == hashlib.file_digest(f, 'sha256').hexdigest(), 'source changed')
    print('Original hash unchanged.')
