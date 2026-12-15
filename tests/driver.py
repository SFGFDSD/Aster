"""Aster acceptance driver. Real PS/2 events and QEMU screen dumps only.
There is no memory monitor, in-guest test server or debug file write path.
"""

from pathlib import Path
import hashlib
import socket
import time
import json
import subprocess
import re
import shutil
from PIL import Image


def require(ok, desc):
    if not ok:
        raise AssertionError(desc)


def sha(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


class Screen:
    def __init__(self, folder, serial="serial.log", x=640, y=400, pace=1):
        self.dir = Path(folder).resolve()
        self.log = self.dir / serial
        self.x, self.y = x, y
        self.pace = pace
        self.t0 = time.monotonic()
        self.mouse_down = 0
        self.s = socket.socket(socket.AF_UNIX)
        self.s.settimeout(16)
        self.s.connect(str(self.dir / "mon"))
        self.reply()

    def seconds(self):
        return round(time.monotonic() - self.t0, 3)

    def message(self, text):
        with (self.dir / "actions.log").open("a") as f:
            print(f"{self.seconds():9.3f}", text, file=f)

    def reply(self):
        buf = b""
        while b"(qemu)" not in buf:
            part = self.s.recv(65536)
            require(part, "monitor closed")
            buf += part
        return buf

    def send(self, cmd):
        self.s.sendall((cmd + "\n").encode("ascii"))
        return self.reply()

    def wait(self, t):
        time.sleep(t * self.pace)

    def text(self):
        return self.log.read_text(errors="replace") if self.log.exists() else ""

    def mark(self):
        return len(self.text())

    def until(self, pattern, after=0, limit=30):
        end = self.seconds() + limit * self.pace
        while self.seconds() < end:
            s = self.text()[after:]
            r = re.search(pattern, s, re.M)
            if r:
                return r
            if re.search(r"!! ASTER|exception |PANIC", s):
                break
            time.sleep(0.12)
        raise TimeoutError(f"no {pattern}\n" + self.text()[-1000:])

    def shot(self, name):
        require(re.fullmatch(r"[A-Za-z0-9_-]+", name), "bad screenshot name")
        self.send("screendump frame.ppm")
        frame = self.dir / "frame.ppm"
        with Image.open(frame) as im:
            require(im.size == (1280, 800), "need 1280x800")
            im.save(self.dir / (name + ".png"))
        frame.unlink()
        self.message("frame " + name)

    def move(self, a, b):
        self.message(f"pointer {a},{b} button={self.mouse_down}")
        while (a, b) != (self.x, self.y):
            dx, dy = (max(-89, min(i, 89)) for i in [a - self.x, b - self.y])
            self.send(f"mouse_move {dx} {dy}")
            self.x += dx
            self.y += dy
            self.wait(0.026)
        self.wait(0.22)

    def button(self, n):
        self.message("button " + str(n))
        self.send("mouse_button " + str(n))
        self.mouse_down = n
        self.wait(0.23 if n else 0.42)

    def click(self, x=None, y=None, button=1):
        if x is not None:
            self.move(x, y)
        self.button(button)
        self.button(0)

    def wheel(self, dy):
        self.message("wheel " + str(dy))
        self.send("mouse_move 0 0 " + str(dy))
        self.wait(0.3)

    def drag(self, x0, y0, x1, y1, shot=None, cancel=False):
        self.move(x0, y0)
        self.button(1)
        self.move(x1, y1)
        if shot:
            self.shot(shot)
        if cancel:
            self.keys("esc")
        self.button(0)

    def keys(self, *args):
        for k in args:
            self.message("key " + k)
            self.send("sendkey " + k + " 65")
            self.wait(0.28)

    def type(self, word):
        for i in word:
            k = {
                " ": "spc",
                "/": "slash",
                ":": "shift-semicolon",
                ".": "dot",
                "_": "shift-minus",
                "-": "minus",
                "@": "shift-2",
                ",": "comma",
                "<": "shift-comma",
                ">": "shift-dot",
                "!": "shift-1",
                "=": "equal",
                "?": "shift-slash",
                "\n": "ret",
            }.get(i, "shift-" + i.lower() if i.isupper() else i)
            require(re.fullmatch("[a-z0-9-]+", k), "US keyboard required")
            self.send("sendkey " + k + " 50")
            self.wait(0.126)
        self.message("typed " + str(len(word)) + " test characters")

    def power(self, top=False):
        self.click(42, 27 if top else 772)
        self.click(476, 564 if top else 709)
        self.wait(0.5)
        self.shot("power")
        self.keys("ret")

    def close(self):
        self.s.close()


class VM:
    """Only new dirs, always copy. Emergency termination is a test failure."""

    def __init__(
        self,
        source,
        dest,
        net=False,
        audio=False,
        ram=1152,
        pace=1,
        cpu="Nehalem,+rdrand",
        wall="utc",
        restart=False,
        second_host=False,
        netfd=None,
    ):
        self.restart = restart
        self.second_host = second_host
        self.netfd = netfd
        self.dest, self.source = Path(dest).resolve(), Path(source).resolve()
        self.ram, self.net, self.audio = ram, net, audio
        self.cpu, self.pace, self.wall = cpu, pace, wall

    def __enter__(self):
        dest = self.dest
        dest.mkdir(mode=0o700, exist_ok=False)
        self.digest = sha(self.source)
        shutil.copyfile(self.source, dest / "test.vdi")
        ram = str(self.ram) + "M"
        args = [
            "qemu-system-x86_64",
            "-object",
            "memory-backend-ram,id=ram,size=" + ram + ",reserve=off,prealloc=off",
            "-machine",
            "pc,accel=tcg,memory-backend=ram",
            "-m",
            ram,
            "-smp",
            "1",
            "-cpu",
            self.cpu,
            "-vga",
            "std",
            "-display",
            "none",
            "-boot",
            "c",
            "-no-reboot",
            "-rtc",
            "base=" + self.wall,
            "-drive",
            "file=test.vdi,if=ide,index=0,format=vdi",
            "-monitor",
            "unix:mon,server=on,wait=off",
            "-serial",
            "file:serial.log",
            "-audiodev",
            "wav,id=snd,path=orbit.wav" if self.audio else "none,id=snd",
            "-device",
            "AC97,audiodev=snd",
        ]
        if self.restart:
            args.remove("-no-reboot")
        net = "user,id=nat"
        if self.netfd is not None:
            require(self.net and not self.second_host, "choose exactly one network")
            net = "socket,id=nat,fd=" + str(self.netfd)
        if self.second_host:
            # Only map the second synthetic address back to this local
            # HTTP fixture. No external DNS, listening port or proxy.
            require(self.net and shutil.which("socat"),"install socat for two test origins")
            net += ",guestfwd=tcp:10.0.2.8:8765-cmd:socat STDIO TCP4:127.0.0.1:8765"
        args += (
            ["-netdev", net, "-device", "e1000,netdev=nat,mac=52:54:00:12:34:56"]
            if self.net
            else ["-nic", "none"]
        )
        qemu = subprocess.check_output([args[0], "-version"], text=True).splitlines()[0]
        (dest / "test.json").write_text(
            json.dumps(dict(input=self.digest, argv=args, qemu=qemu, pace=self.pace), indent=2)
        )
        print("BOOT", dest.name, self.digest, qemu, flush=True)
        start = time.monotonic()
        with (dest / "emulator.log").open("wb") as f:
            self.vm = subprocess.Popen(
                args, cwd=dest, stdout=f, stderr=f,
                pass_fds=() if self.netfd is None else (self.netfd,),
            )
        try:
            while not (dest / "mon").exists() and time.monotonic() - start < 15:
                require(self.vm.poll() is None, "QEMU did not start")
                time.sleep(0.08)
            self.ui = Screen(dest, pace=self.pace)
            self.ui.until(r"desktop ready (?:1280x800|1163x727|1066x666)", limit=90)
            self.ui.wait(0.9)
            print("Desktop +0.9 padding, host seconds", round(time.monotonic() - start, 3), flush=True)
            self.ui.keys("f9")
            self.ui.shot("desktop")
            return self.ui
        except BaseException:
            self.cleanup()
            raise

    def cleanup(self):
        if self.vm.poll() is None:
            self.vm.terminate()
            try:
                self.vm.wait(5)
            except subprocess.TimeoutExpired:
                self.vm.kill()
                self.vm.wait(5)
        if hasattr(self, "ui"):
            self.ui.close()

    def __exit__(self, typ, value, trace):
        try:
            if typ is None:
                require(self.vm.wait(36 * self.pace) == 0, "QEMU exit")
                s = self.ui.text()
                require("[Aster] S5 request, forced=0" in s, "no normal S5 request")
                require(
                    not re.search("!! ASTER|exception |WebProcess terminated|PANIC", s), "guest error"
                )
                require(self.digest == sha(self.source), "original changed")
                print("PASS S5, read-only input, child processes checked", flush=True)
        finally:
            self.cleanup()


def cycles(u, x, y, count=20):
    """Open the same visible, lightweight test app repeatedly. F9 already on."""
    marks = []
    for i in range(count):
        start = u.seconds()
        m = u.mark()
        u.click(x, y)
        u.until(r"\[WebKit .*finished .*app=\d+", m)
        u.until(r"\[storage\] app=\d+ restore acknowledged", m)
        ready = u.seconds()
        m = u.mark()
        if i == 0 or i == count - 1:
            u.shot("cycle-" + str(i + 1))
        u.keys("alt-f4")
        u.until("exit .*WebKitNetworkProcess status 0", m)
        u.until("exit .*WebKitWebProcess status 0", m)
        r = u.until(
            r"\[sample\] .*? (\d+) MiB free, .*?processes (\d+) tasks (\d+) fds (\d+)", u.mark()
        )
        row = dict(
            cycle=i + 1,
            open_s=round(ready - start, 3),
            free=int(r[1]),
            processes=int(r[2]),
            tasks=int(r[3]),
            fds=int(r[4]),
        )
        print(row, flush=True)
        marks.append(row)
        (u.dir / "cycles.json").write_text(json.dumps(marks, indent=2))
    require(len(marks) == count, "partial loop")
    return marks
