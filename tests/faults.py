#!/usr/bin/env python3
"""Synthetic I/O errors on an independent, wrapped kernel. Requires WORK/obj."""

import sys, subprocess, pathlib, tempfile

P = pathlib.Path
R = P(__file__).resolve().parents[1]
w = P(sys.argv[1]).resolve()
with tempfile.TemporaryDirectory() as tmp:
    d = P(tmp)
    (d / "root/system").mkdir(parents=True)

    def run(*args):
        subprocess.run(args, check=True, cwd=d)

    run(
        "gcc",
        "-Wall",
        "-Os",
        "-mcmodel=kernel",
        "-ffreestanding",
        "-mno-red-zone",
        "-mgeneral-regs-only",
        "-fno-stack-protector",
        "-fno-pie",
        "-I" + str(R / "kernel"),
        "-I" + str(w / "lwip/src/include"),
        "-c",
        R / "tests/powercut.c",
        "-o",
        "test.o",
    )
    run(
        "ld",
        "--wrap=block_io",
        "--wrap=flush_ide",
        "-T",
        R / "kernel/layout.ld",
        "-o",
        "test.elf",
        *sorted((w / "obj").rglob("*.o")),
        "test.o",
    )
    run("objcopy", "-O", "binary", "test.elf", "kernel.bin")
    run(
        "gcc",
        "-DFAULT_GUEST",
        "-Os",
        "-nostdlib",
        "-ffreestanding",
        "-fno-stack-protector",
        "-static",
        R / "tests/prism_guest.c",
        "-o",
        d / "root/system/aster",
    )
    for mode in range(1, 6):
        run(sys.executable, R / "tools/disk.py", d)
        with (d / "aster.raw").open("r+b") as f:
            f.seek(1800 * 512)
            f.write(bytes([mode]))
        for stage, expect in enumerate(["IO rejected", "snapshot-" + ("B" if mode == 5 else "A")]):
            if stage:
                with (d / "aster.raw").open("r+b") as f:
                    f.seek(4096)
                    f.write((w / "kernel.bin").read_bytes())
            cmd = [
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
            ]
            q = subprocess.run(
                cmd, cwd=d, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=55
            )
            log = q.stdout.decode(errors="replace")
            print(log, flush=True)
            assert q.returncode == 0 and "PASS " + expect in log and "FAIL" not in log
        (d / "aster.raw").unlink()
    print("PASS five injected failures, five cold reads on production kernel")
