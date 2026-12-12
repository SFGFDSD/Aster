#!/usr/bin/env python3
from pathlib import Path
import subprocess, sys, tempfile, time

R = Path(__file__).resolve().parents[1]


def cases(exe, expected):
    with tempfile.TemporaryDirectory() as name:
        p = Path(name)
        (p / "root/system").mkdir(parents=True)
        (p / "kernel.bin").write_bytes(Path(sys.argv[1]).read_bytes())
        subprocess.run(
            [
                "gcc",
                "-Wall",
                "-Os",
                "-nostdlib",
                "-ffreestanding",
                "-fno-stack-protector",
                "-static",
                R / "tests" / exe,
                "-o",
                p / "root/system/aster",
            ],
            check=True,
        )
        subprocess.run([sys.executable, R / "tools/disk.py", p], check=True)
        for success in expected:
            now = time.monotonic()
            q = subprocess.run(
                [
                    "qemu-system-x86_64",
                    "-machine",
                    "pc,accel=tcg",
                    "-cpu",
                    "Nehalem",
                    "-m",
                    "384",
                    "-smp",
                    "1",
                    "-vga",
                    "std",
                    "-nic",
                    "none",
                    "-drive",
                    "file=aster.raw,format=raw,if=ide,index=0",
                    "-display",
                    "none",
                    "-serial",
                    "stdio",
                    "-no-reboot",
                    "-monitor",
                    "none",
                ],
                cwd=p,
                stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT,
                timeout=360,
            )
            log = q.stdout.decode(errors="replace")
            print(log)
            assert q.returncode == 0 and success in log and "FAIL" not in log
            print("host seconds", round(time.monotonic() - now, 3), flush=True)


if __name__ == "__main__":
    cases("small_guest.c", ["PASS wrote 1000", "PASS cold 1000"])
    cases("pressure_guest.c", ["PASS published full root", "PASS cold 4096 entries"])
