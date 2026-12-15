#!/usr/bin/env python3
"""Opt-in anonymous YouTube test. Offline runner never invokes this.

Disposable empty VDI, no shared folders, no forwarded ports, no clipboard,
no login, no certificate overrides. Linux passt receives only DHCP, ARP,
restricted DNS questions and TCP/443 to public addresses from those answers.
Not a domain firewall: public IPs can be shared. All TLS terminates in the
unchanged guest WebKit. Aggregate port counts are not HTTP request evidence.
Do not redistribute private test frames, audio or the resulting data disk.
"""

import argparse
import collections
import contextlib
import ipaddress
import json
import re
import shutil
import socket
import struct
import subprocess
import threading
from pathlib import Path
from driver import VM, require
from network import states
from transfer import inspect

PAGE = "https://www.youtube.com/watch?v=aqz-KE-bpKQ"
SUFFIX = (
    "youtube.com",
    "ytimg.com",
    "googlevideo.com",
    "gstatic.com",
    "yt3.ggpht.com",
    "youtubei.googleapis.com",
    "fonts.googleapis.com",
    "jnn-pa.googleapis.com",
    "youtube.googleapis.com",
    "googleusercontent.com",
)
DNS = socket.inet_aton("10.0.2.3")
GUEST = socket.inet_aton("10.0.2.15")


def name_end(msg, pos, pointer=True):
    start = pos
    while pos < len(msg) and pos - start < 255:
        sz = msg[pos]
        if not sz:
            return pos + 1
        if pointer and sz >= 192 and pos + 1 < len(msg):
            return pos + 2
        if sz > 63:
            break
        pos += 1 + sz
    raise ValueError("bad DNS name")


def question(msg):
    if len(msg) < 17 or msg[4:6] != b"\x00\x01":
        return None
    end = name_end(msg, 12, False)
    if msg[end : end + 4] not in (b"\x00\x01\x00\x01", b"\x00\x1c\x00\x01"):
        return None
    pos, labels = 12, []
    while pos < end - 1:
        size = msg[pos]
        labels.append(msg[pos + 1 : pos + 1 + size].decode("ascii").lower())
        pos += 1 + size
    q = ".".join(labels)
    if not re.fullmatch("[a-z0-9.-]+", q):
        return None
    for suffix in SUFFIX:
        if q == suffix or q.endswith("." + suffix):
            return end + 4, suffix
    return None


class Guard:
    def __init__(self):
        self.valid = {}
        self.pending = {}
        self.stats = collections.Counter()
        self.failed = False
        self.done = False

    def allow(self, f):
        if len(f) < 42:
            return False
        if f[12:14] == b"\x08\x06":
            return True  # ARP is local to passt.
        if f[12:15] != b"\x08\x00\x45" or int.from_bytes(f[20:22]) & 0x3FFF:
            return False
        src, dst, sport, dport = struct.unpack_from("!4s4sHH", f, 26)
        if f[23] == 17:
            if (sport, dport) == (68, 67) and dst in (b"\xff" * 4, socket.inet_aton("10.0.2.2")):
                return True
            if src == GUEST and dst == DNS and dport == 53:
                msg = f[42:]
                if len(msg) > 512 or len(msg) < 17 or msg[2] & 0xF8:
                    return False
                q = question(msg)
                if q and len(self.pending) < 512:
                    end, suffix = q
                    self.pending[sport, msg[:2], msg[12:end]] = suffix
                    self.stats["question:" + suffix] += 1
                    return True
        if f[23] == 6 and src == GUEST and dport == 443 and dst in self.valid:
            if len(f) >= 54 and f[47] & 2:
                self.stats["tcp_syn_address:" + self.valid[dst]] += 1
            return True
        return False

    def incoming(self, f):
        if len(f) < 59 or f[12:15] != b"\x08\x00\x45" or f[23] != 17:
            return
        if f[26:36] != DNS + GUEST + b"\x00\x35":
            return
        msg = f[42:]
        q = question(msg)
        if not q or not msg[2] & 0x80 or msg[3] & 15:
            return
        pos, _ = q
        port = int.from_bytes(f[36:38])
        owner = self.pending.pop((port, msg[:2], msg[12:pos]), None)
        if not owner:
            return
        for _ in range(min(64, int.from_bytes(msg[6:8]))):
            pos = name_end(msg, pos)
            typ, cls, _, n = struct.unpack_from("!HHIH", msg, pos)
            pos += 10
            if (typ, cls, n) == (1, 1, 4) and len(self.valid) < 512:
                a = msg[pos : pos + 4]
                ip = ipaddress.IPv4Address(a)
                if ip.is_global and not ip.is_multicast and not ip.is_reserved:
                    self.valid[a] = owner
                    self.stats["public_answer:" + owner] += 1
            pos += n

    def relay(self, src, dest, outbound):
        buf = bytearray()
        try:
            while data := src.recv(65536):
                buf.extend(data)
                while len(buf) >= 4:
                    n = int.from_bytes(buf[:4])
                    if not 1 <= n <= 65536:
                        raise OSError("invalid stream frame")
                    if len(buf) < 4 + n:
                        break
                    f = bytes(buf[4 : 4 + n])
                    del buf[: 4 + n]
                    if outbound:
                        try:
                            ok = self.allow(f)
                        except (ValueError, struct.error):
                            ok = False
                        if not ok:
                            self.stats["denied_packets"] += 1
                            continue
                    else:
                        try:
                            self.incoming(f)
                        except (ValueError, struct.error):
                            pass
                    dest.sendall(struct.pack("!I", n) + f)
        except OSError:
            self.failed |= not self.done
        finally:
            with contextlib.suppress(OSError):
                dest.shutdown(socket.SHUT_RDWR)


@contextlib.contextmanager
def egress(path):
    # Pass the public resolver explicitly. A passt build with -D may otherwise
    # leave the host side of --dns-forward unset on some hosts.
    resolver = next(ipaddress.IPv4Address(t.split()[1]) for t in Path('/etc/resolv.conf').read_text().splitlines()
                    if t.startswith('nameserver ') and ':' not in t)
    require(resolver.is_global and not resolver.is_reserved, 'needs public upstream DNS')
    cmd = shutil.which("passt")
    require(cmd, "need passt (not pasta)")
    with contextlib.ExitStack() as st:
        a, b, c, d = (st.enter_context(x) for x in (*socket.socketpair(), *socket.socketpair()))
        f = st.enter_context((path / "link.log").open("xb"))
        proc = subprocess.Popen(
            [
                cmd,
                "-4",
                "-f",
                "-F",
                str(d.fileno()),
                "-m",
                "1500",
                "-a",
                "10.0.2.15",
                "-n",
                "255.255.255.0",
                "-g",
                "10.0.2.2",
                "--dns-host",
                str(resolver),
                "--dns-forward",
                "10.0.2.3",
                "-D",
                "10.0.2.3",
                "--no-map-gw",
                "-t",
                "none",
                "-u",
                "none",
            ],
            stdout=f,
            stderr=f,
            pass_fds=(d.fileno(),),
        )
        d.close()
        guard = Guard()
        threads = [
            threading.Thread(target=guard.relay, args=args, daemon=True)
            for args in ((b, c, True), (c, b, False))
        ]
        try:
            for t in threads:
                t.start()
            yield a.fileno(), guard
        finally:
            guard.done = True
            a.close()
            for t in threads:
                t.join(2)
            if proc.poll() is None:
                proc.terminate()
            proc.wait(timeout=5)
            (path / "egress.json").write_text(
                json.dumps(dict(counters=guard.stats, relay_error=guard.failed), indent=2)
            )


def trial(image, out, filters=False, play=False):
    tree = inspect(image, empty_ok=True)[2]
    require(not tree.files and not tree.generation, "refusing used disk")
    out.mkdir(mode=0o700)
    slot = out / "work"
    with egress(out) as (fd, guard):
        with VM(image, slot, ram=1580, net=True, netfd=fd, audio=True) as u:
            u.until("IPv4 10.0.2.15 DNS 10.0.2.3", limit=25)
            require("ua=0 scheme=0 dynamic=0 filter=0 text=0" in u.text(), "not clean baseline")
            if filters:
                from reader import setting

                setting(u, (980, 473))
                u.until("dynamic=0 filter=2 text=0", limit=8)
            u.keys("f1")
            u.wait(1.1)
            u.keys("ctrl-l")
            u.type(PAGE)
            start = u.seconds()
            u.keys("ret")
            event = None
            for checkpoint in (9, 24, 48, 80, 112, 145):
                while u.seconds() - start < checkpoint:
                    log = u.text()
                    frames = states(log)
                    if "WebProcess terminated" in log or "[WebKit] load error" in log:
                        event = "load problem"
                        break
                    if frames and any(v["frames"] > 0 and v["time"] > 0.5 for _, v in frames):
                        event = "reported playback"
                        break
                    if (
                        play
                        and frames
                        and "finished www.youtube.com" in log
                        and frames[-1][1]["paused"]
                        and 620 < (frames[-1][1]["duration"] or 0) < 655
                        and frames[-1][1]["w"]
                        and not frames[-1][1]["error"]
                    ):
                        event = "keyboard play"
                        u.keys("k")
                        break
                    u.wait(1)
                u.shot("load-" + str(checkpoint))
                print(
                    "host s",
                    round(u.seconds() - start, 1),
                    "media rows",
                    len(frames),
                    event,
                    dict(guard.stats),
                    flush=True,
                )
                if event or ("finished www.youtube.com" in log and checkpoint >= 80 and not frames):
                    break
            if event in ("reported playback", "keyboard play"):
                for j in range(12):
                    u.wait(5)
                    u.shot("playing-" + str(j))
            u.keys("alt-f4")
            u.wait(3.3)
            u.power()
    rows = states((slot / "serial.log").read_text(errors="replace"))
    advanced = [v for _, v in rows if v.get("w") and v.get("time") and not v["paused"] and v["frames"]]
    result = dict(
        filter=filters,
        observed=event,
        media_rows=len(rows),
        playing_rows=len(advanced),
        frames=max([v["frames"] for v in advanced] + [0]),
        dropped=max([v["dropped"] for v in advanced] + [0]),
    )
    print("Observation, NOT a playback verdict:", result)
    (out / "obs.json").write_text(json.dumps(result, indent=2))


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("image", type=Path)
    p.add_argument("out", type=Path)
    p.add_argument("--online", action="store_true", required=True)
    p.add_argument("--filters", action="store_true")
    p.add_argument(
        "--play", action="store_true", help="only pressing K on matching, paused video with metadata"
    )
    a = p.parse_args()
    trial(a.image, a.out, a.filters, a.play)
