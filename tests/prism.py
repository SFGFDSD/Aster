"""Guest-vs-host PrismFS v2: cold boot, 64 MiB COW and independent damage cases."""

import tempfile, struct, shutil, sys, subprocess
from pathlib import Path

root = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as tmp:
    d = Path(tmp)
    (d / "root/system").mkdir(parents=True)
    shutil.copyfile(sys.argv[1], d / "kernel.bin")
    subprocess.run(
        [
            "gcc",
            "-Os",
            "-Wall",
            "-nostdlib",
            "-ffreestanding",
            "-fno-stack-protector",
            "-static",
            root / "tests/prism_guest.c",
            "-o",
            d / "root/system/aster",
        ],
        check=True,
    )
    subprocess.run([sys.executable, root / "tools/disk.py", d], check=True)
    img = d / "aster.raw"

    def boot(want):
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
            cwd=d,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            timeout=160,
        )
        text = q.stdout.decode(errors="replace")
        print(text, flush=True)
        assert q.returncode == 0 and "PASS " + want in text and "FAIL" not in text
        return text

    assert "1 new blocks" in boot("create")
    boot("snapshot-B")
    with img.open("r+b", buffering=0) as f:

        def read(o, n):
            f.seek(o)
            return f.read(n)

        base = struct.unpack("<I", read(2048 * 512 + 12, 4))[0] * 512
        slot = 6152 * 512
        page = struct.unpack("<I", read(base + (8 + 4096) * 512, 4))[0]
        for loc in [base + 36, base + 4096, base + (8 + 4096) * 512, base + 2 * slot + page * 4096]:
            b = read(loc, 1)
            f.seek(loc)
            f.write(bytes([b[0] ^ 1]))
            assert "PASS fallback protected" in boot("snapshot-A")
            f.seek(loc)
            f.write(b)
        for loc in [base, base + slot]:
            f.seek(loc)
            f.write(b"X")
        boot("read-only")
        for loc in [base, base + slot]:
            f.seek(loc)
            f.write(bytes(512))
        boot("read-only")
    print("PASS v2 all fault cases")
