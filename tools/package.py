#!/usr/bin/env python3
"""Build the 0.12.0-dev.1 VM, exchange tools or optional upstream depot from a clean Source
checkout. Not an uploader. VM mode is blocked on uncleared builds. It checks the
exact unbooted 0.12.0-dev.1 pair. Never recursively package a VM directory.
Transfer mode uses Pillow to generate a known, non-private test project.
"""

from pathlib import Path
from ship_state import require_machine_clearance
import hashlib
import io
import tarfile
import argparse
import csv
import json
import lzma
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import time
import zipfile
from check_exchange import STAMP, SAMPLE, sample
from prism import check
from materialize import IMAGE, CONFIG
from transfer import filehash
from verify import profile, inspect
from provenance import inventory

R = Path(__file__).resolve().parents[1]
NAME = "Aster-0.12.0-dev.1-"
BASE_TIME = 1797033600
DOCS = (
    "START.txt DEV12.md IMAGE.sha256 SYSTEM.id PRISM.md BUILD.md BASE08.id TRANSFER.md GUIDE.md "
    "DELIVERY.md BUILDS.tsv MEASUREMENTS.tsv POINTER.tsv DISPLAY.md FRONTEND.tsv PAINT.tsv EXPOSURE.tsv "
    "SIGNAL.tsv READINGS.tsv PROJECTION.tsv "
    "COST.tsv KEYS.tsv POLL.tsv PASSAGES.tsv ICONS.tsv CLOCK.tsv MIDNIGHT.tsv SHADOW.tsv WINDOWS.tsv "
    "INTERRUPTED.tsv RESPONSE.tsv PLAYBACK.tsv NAVIGATION.tsv GLYPHS.tsv WEB.tsv RESULTS.md SITES.md FOLD.md VBOX.md CHANGES.md COMPAT.md BASELINE.md"
)
HELPERS = "verify.py prism.py catalog.py"


def copy(src, dst):
    check(
        src.is_file() and not src.is_symlink() and not dst.exists(),
        "missing/invalid source or duplicate: " + str(src),
    )
    dst.parent.mkdir(parents=True, exist_ok=True)
    with src.open("rb") as i, dst.open("xb") as o:
        shutil.copyfileobj(i, o, 1 << 20)


def common(root):
    for folder, items in [("tools", HELPERS), ("docs", DOCS)]:
        for item in items.split():
            copy(R / folder / item, root / folder / item)


def sums(root, name, exclude=()):
    rows = []
    for p in sorted(root.rglob("*")):
        rel = p.relative_to(root).as_posix()
        if p.is_file() and rel not in exclude:
            rows.append(f"{filehash(p)}  {rel}\n")
    (root / name).write_text("".join(rows), encoding="utf-8", newline="\n")


def check_pair(folder):
    ids = (R / "docs/IMAGE.sha256").read_text("ascii").splitlines()
    check(len(ids) == 2, "need exactly two reference digests")
    for n, r in zip(("Aster.vdi", "Aster.vbox"), ids):
        p = folder / n
        check(
            not p.is_symlink() and p.is_file() and r == filehash(p) + "  " + n,
            "wrong reference " + n,
        )


def vm(folder, tmp, out):
    require_machine_clearance(IMAGE, CONFIG)
    check_pair(folder)
    root = tmp / "Aster-0.12.0-dev.1"
    common(root)
    for n in ("Aster.vdi", "Aster.vbox"):
        copy(folder / n, root / n)
    check_pair(root)
    for src, name in [
        ("docs/START.txt", "START.txt"),
        ("docs/CONTENTS.tsv", "CONTENTS.tsv"),
        ("docs/SYSTEM.id", "SYSTEM.id"),
        ("docs/IMAGE.sha256", "SHA256SUMS"),
    ]:
        copy(R / src, root / name)
    for n in (
        "lwIP-COPYING.txt",
        "packages.tsv",
        "embedded.tsv",
        "files.tsv",
        "archive.tsv",
        "indexes.tsv",
        "README.md",
    ):
        copy(R / "third-party" / n, root / "third-party" / n)
    notice = root / "ThirdParty.txt"
    notice.write_bytes(lzma.decompress((R / "third-party/NOTICES.txt.xz").read_bytes())
                       + (R / "third-party/IN-IMAGE.txt").read_bytes())
    with (root / "CONTENTS.tsv").open(encoding="utf8") as f:
        catalog = {r["path"]: r["sha256"] for r in csv.DictReader(f, delimiter="\t")}
    check(filehash(notice) == catalog["/system/ThirdParty.txt"], "wrong distribution notices")
    profile(root / "Aster.vbox")
    check(
        inspect(root / "Aster.vdi", True, None, root / "Aster.vbox", root / "SYSTEM.id") == 0,
        "not clean",
    )
    inventory(root / "Aster.vdi")
    sums(root, "Extras.sha256", ("Aster.vdi", "Aster.vbox"))
    for p in [root, *root.rglob("*")]:
        p.chmod(0o755 if p.is_dir() else 0o644)
        os.utime(p, (BASE_TIME, BASE_TIME))
    exe = shutil.which("7zz") or shutil.which("7z")
    check(exe, "install 7-Zip on the packaging host")
    subprocess.run(
        [
            exe,
            "a",
            "-t7z",
            "-mx=7",
            "-md=32m",
            "-ms=on",
            "-mmt=2",
            "-mtm=off",
            "-mtc=off",
            "-mta=off",
            out,
            root.name,
        ],
        cwd=tmp,
        check=True,
    )
    subprocess.run([exe, "t", out], cwd=tmp, check=True)
    check_pair(folder)


def exchange(tmp, out):
    sys.path.insert(0, str(R / "tests"))
    from sample import create

    root = tmp / "Transfer"
    common(root)
    for n in ["transfer.py", "vm.py", "check_exchange.py"]:
        copy(R / "tools" / n, root / "tools" / n)
    copy(R / "third-party/README.md", root / "third-party/README.md")
    (root / "TRANSFER.md").write_text(
        "# Aster 0.12.0-dev.1 离线文件交换\n\n"
        "打开 [完整手册](docs/TRANSFER.md)。只处理已关机、独立、可回退的本版磁盘副本。"
        "导入会创建新机，不会写回原盘；不支持旧机偏好和资料迁移。\n",
        encoding="utf-8",
        newline="\n",
    )
    (root / "START.txt").write_text(
        "Aster 0.12.0-dev.1   /   离线交换工具\n\n请先打开 docs/TRANSFER.md。Python 3.11+，无须挂载设备。\n使用完整关机后的独立克隆，只在自己的隔离目录运行；输出目录必须不存在。\n不要使用快照基盘，也不要上传自己的导出文件或测试盘。\n\n灯廊是安全演练用的合成网页，入口是 sample/灯廊/index.html。\n要精确复现其 UTC 修改时间：python3 tools/check_exchange.py sample NewSample\n新样例在 NewSample/灯廊。请勿用该命令修改其他资料。\n\nPair.html 是网页多选复测页，和 sample/灯廊/图 片 一起导入收件箱。\nWindow.html（窗沿）用于看视口和测试文字。另附独立的 IndexedDB.html（回声笺），用于验证本地数据库冷启动。\n上手与按键见 docs/START.txt、docs/GUIDE.md。\n只支持新装机与同一固定区的离线恢复；不是升级或导入旧机的工具。\n",
        encoding="utf-8",
    )
    copy(R / "examples/IndexedDB.html", root / "IndexedDB.html")
    copy(R / "examples/Pair.html", root / "Pair.html")
    copy(R / "examples/Window.html", root / "Window.html")
    create(root / "sample")
    items = {n: filehash(root / "sample" / n) for n in SAMPLE[3:]}
    (root / "sample.json").write_text(
        json.dumps(items, ensure_ascii=False, indent=2) + "\n", encoding="utf-8"
    )
    sample(root, tmp / "sample-check")
    sums(root, "SHA256SUMS")
    with zipfile.ZipFile(out, "x", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for p in [root, *sorted(root.rglob("*"))]:
            directory = p.is_dir()
            n = p.relative_to(tmp).as_posix() + ("/" if directory else "")
            t = STAMP if n.startswith("Transfer/sample/") else BASE_TIME
            h = zipfile.ZipInfo(n, time.gmtime(t + 8 * 3600)[:6])
            h.create_system = 3
            h.external_attr = ((0o40755 if directory else 0o100644) << 16) | (16 if directory else 0)
            h.extra = struct.pack("<HHBI", 0x5455, 5, 1, t)
            z.writestr(
                h,
                b"" if directory else p.read_bytes(),
                compress_type=zipfile.ZIP_STORED if directory else zipfile.ZIP_DEFLATED,
                compresslevel=9,
            )
    with zipfile.ZipFile(out) as z:
        check(z.testzip() is None, "bad exchange package")


def source_archive(inputs, indexes, tmp, out):
    from depot import INDEXLOCK, load, lock, verify

    depot = tmp / "Upstream"
    archives = depot / "sources"
    signatures = depot / "indexes"
    for name in lock():
        copy(inputs / name, archives / name)
    for name in load("indexes.tsv", INDEXLOCK):
        copy(indexes / name, signatures / name)
    for name in (
        "archive.tsv",
        "indexes.tsv",
        "files.tsv",
        "packages.tsv",
        "embedded.tsv",
        "lwIP-COPYING.txt",
        "lwip_2.2.1+dfsg1.orig.tar.xz",
        "NOTICES.txt.xz",
    ):
        copy(R / "third-party" / name, depot / name)
    verify(archives, signatures)
    (depot / "README.txt").write_text(
        "Aster 0.12.0-dev.1 / 原始依赖源档（不是开机包）\n\n仅供本次开发预览的核验与重建。对应 109 组完整 Debian 源包及其修改、\nMesa softpipe 用的 22.3.6 上游归档和另列的 lwIP。\n不执行解压物。构建请用同批 Source.zip 中的工具与隔离环境。\n\n在配套 Source 目录运行（请替换实际路径）：\n  python3 tools/depot.py check /path/to/Upstream/sources\n  python3 tools/depot.py signed /path/to/Upstream/sources /path/to/Upstream/indexes\n第二条还需要可信的 Debian 密钥环和 sqv。核对的是历史快照，不作更新源。\n在本目录可执行 sha256sum -c SHA256SUMS 复查拷贝。\n\n组件映射、替换库与许可说明分别见 files.tsv、packages.tsv、配套 Source\n的 third-party/README.md、docs/BUILD.md。原包另含各自条款。索引校验\n不能证明独立重编一致、权利审查或第三方授权已经完结。请勿公开发布。\n",
        encoding="utf-8",
        newline="\n",
    )
    sums(depot, "SHA256SUMS")
    for p in [depot, *depot.rglob("*")]:
        p.chmod(0o755 if p.is_dir() else 0o644)
        os.utime(p, (BASE_TIME, BASE_TIME))
    exe = shutil.which("7zz") or shutil.which("7z")
    check(exe, "install 7-Zip on the packaging host")
    subprocess.run(
        [
            exe,
            "a",
            "-t7z",
            "-mx=0",
            "-mmt=1",
            "-mtm=off",
            "-mtc=off",
            "-mta=off",
            out,
            "Upstream",
        ],
        cwd=tmp,
        check=True,
    )
    subprocess.run([exe, "t", out], cwd=tmp, check=True)


def distribution_sources(inputs, out):
    """Only the individually locked sources and their companion files.
    No working disks, repository history or expired package indexes.
    """
    from depot import lock, verify

    verify(inputs)
    rows = lock()
    files = {"sources/" + n: inputs / n for n in rows}
    extra = (
        "archive.tsv",
        "packages.tsv",
        "embedded.tsv",
        "files.tsv",
        "lwIP-COPYING.txt",
        "lwip_2.2.1+dfsg1.orig.tar.xz",
        "NOTICES.txt.xz",
        "SOURCES.txt",
    )
    for n in extra:
        files["README.txt" if n == "SOURCES.txt" else n] = R / "third-party" / n
    sums = {}
    for n, p in files.items():
        check(p.is_file() and not p.is_symlink(), "not a regular file: " + n)
        sums[n] = rows[p.name]["sha256"] if n.startswith("sources/") else filehash(p)
    manifest = "".join(f"{sums[n]}  {n}\n" for n in sorted(sums)).encode()
    sums["SHA256SUMS"] = hashlib.sha256(manifest).hexdigest()
    with tarfile.open(out, "x:", format=tarfile.PAX_FORMAT) as t:
        for n in sorted(sums):
            i = tarfile.TarInfo("Upstream/" + n)
            i.mtime = BASE_TIME
            i.mode = 0o644
            if n == "SHA256SUMS":
                i.size = len(manifest)
                t.addfile(i, io.BytesIO(manifest))
            else:
                i.size = files[n].stat().st_size
                with files[n].open("rb") as src:
                    t.addfile(i, src)
    with tarfile.open(out, "r:") as t:
        check(t.getnames() == ["Upstream/" + n for n in sorted(sums)], "wrong source members")
        for i in t:
            n = i.name.removeprefix("Upstream/")
            check(i.isfile(), "not a file: " + n)
            with t.extractfile(i) as src:
                check(hashlib.file_digest(src, "sha256").hexdigest() == sums[n], "changed: " + n)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    sub = p.add_subparsers(dest="mode", required=True)
    a = sub.add_parser("vm")
    a.add_argument("clean", type=Path)
    a.add_argument("output_dir", type=Path)
    sub.add_parser("transfer").add_argument("output_dir", type=Path)
    c = sub.add_parser("sources")
    c.add_argument("inputs", type=Path)
    c.add_argument("output_dir", type=Path)
    b = sub.add_parser("depot")
    b.add_argument("inputs", type=Path)
    b.add_argument("indexes", type=Path)
    b.add_argument("output_dir", type=Path)
    a = p.parse_args()
    if a.mode == "vm":
        require_machine_clearance(IMAGE, CONFIG)
    d = a.output_dir.resolve(strict=True)
    check(d.is_dir(), "choose an existing output directory")
    n = (
        NAME
        + {
            "vm": "VirtualBox.7z",
            "depot": "ThirdPartySources.7z",
            "sources": "ThirdPartySources.tar",
            "transfer": "Transfer.zip",
        }[a.mode]
    )
    out = d / n
    check(not out.exists() and not out.is_symlink(), "refusing existing output")
    with tempfile.TemporaryDirectory(prefix="aster-kit-", dir=d) as w:
        tmp = Path(w)
        partial = tmp / n
        if a.mode == "vm":
            vm(a.clean, tmp, partial)
        elif a.mode == "sources":
            distribution_sources(a.inputs, partial)
        elif a.mode == "depot":
            source_archive(a.inputs, a.indexes, tmp, partial)
        else:
            exchange(tmp, partial)
        # Same-filesystem publication. No incomplete or overwritten archives.
        os.link(partial, out)
    print(filehash(out), " ", out.name)


if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError, subprocess.CalledProcessError, zipfile.BadZipFile, tarfile.TarError) as err:
        sys.exit("Stopped: " + str(err))
