#!/usr/bin/env python3
"""Read-only verification of a finished Aster export and optional import/return comparison.
Also rematerialize the included harmless lamp sample in a NEW directory with UTC times.
No VM, execution of returned data, extraction of guest filenames or external packages.
"""

from pathlib import Path
import argparse, hashlib, json, os, re, stat, struct, sys, unicodedata, zipfile, zlib
from transfer import check, clean_name, filehash

ROOT = Path(__file__).resolve().parents[1]
STAMP = 1709222399
SAMPLE = [
    "灯廊",
    "灯廊/图 片",
    "灯廊/空目录",
    *[
        "灯廊/" + p
        for p in (
            "index.html",
            "main.js",
            "second.html",
            "style.css",
            "worker.js",
            "字节.bin",
            "清单.txt",
            "空白.txt",
            "图 片/1.jpg",
            "图 片/2.jpg",
            "图 片/10.jpg",
        )
    ],
]


def regular(p, n):
    st = p.lstat()
    check(stat.S_ISREG(st.st_mode) and st.st_size <= n, "Unexpected file/size: " + repr(p.name))
    return p


def read_json(path):
    data = json.loads(regular(path, 16 << 20).read_text(encoding="utf8"))
    check(isinstance(data, dict), "object expected")
    return data


def name(s):
    check(isinstance(s, str) and 0 < len(s.encode("utf8")) < 480, "invalid path")
    for part in s.split("/"):
        clean_name(part)
    return s


def verify(folder):
    check(folder.is_dir() and not folder.is_symlink(), "expected an export folder")
    regular(folder / "OK", 1024)
    choices = [x for x in ("Outbox.zip", "Personal.zip") if (folder / x).exists()]
    check(len(choices) == 1, "need exactly one Outbox.zip or Personal.zip")
    archive = choices[0]
    info = regular(folder / "SHA256SUMS", 2048).read_text(encoding="utf8")
    sums = {}
    for line in info.splitlines():
        h, x = line.split("  ", 1)
        check(
            x in (archive, "manifest.json") and x not in sums and re.fullmatch("[a-f0-9]{64}", h),
            "unexpected checksum row",
        )
        sums[x] = h
    check(len(sums) == 2, "missing checksum")
    for x, h in sums.items():
        check(
            filehash(regular(folder / x, (520 if x == archive else 16) << 20)) == h,
            "checksum mismatch: " + x,
        )
    m = read_json(folder / "manifest.json")
    check(m.get("format") == "aster-transfer-2" and m.get("operation") == "export", "wrong format")
    # Current exports report integrity for the source, not the old migration
    # flag. Validate the status before reading any payload or printing success.
    check(
        m.get("source_intact") is True
        and type(m.get("recovered")) is bool
        and type(m.get("generation")) is int
        and 0 <= m["generation"] < 2**32,
        "invalid export status",
    )
    for key in ("system_sha256", "input_sha256"):
        check(
            isinstance(m.get(key), str) and re.fullmatch(r"[a-f0-9]{64}", m[key]),
            "invalid digest: " + key,
        )
    data = m["entries"]
    check(isinstance(data, list) and 0 < len(data) <= 4096, "entry count")
    prefix = "Outbox/" if archive == "Outbox.zip" else ""
    out = {}
    ids = set()
    names = set()
    total = 0
    with zipfile.ZipFile(folder / archive) as z:
        check(len(z.infolist()) == len(data), "unexpected member count")
        for r, zi in zip(data, z.infolist()):
            nm = name(r["member"])
            check(name(r["path"]) == prefix + nm, "manifest path mismatch")
            key = unicodedata.normalize("NFC", nm).casefold()
            check(key not in names, "name collision")
            names.add(key)
            oid = r["id"]
            check(type(oid) == int and oid > 0 and oid not in ids, "invalid or duplicate ID")
            ids.add(oid)
            directory = r["type"] == "dir"
            check(
                (directory or r["type"] == "file")
                and zi.filename == zi.orig_filename == nm + ("/" if directory else "")
                and zi.is_dir() == directory,
                "member name/type",
            )
            check(
                zi.compress_type in (0, 8)
                and zi.flag_bits & 1 == 0
                and stat.S_IFMT(zi.external_attr >> 16)
                == (stat.S_IFDIR if directory else stat.S_IFREG),
                "member attributes",
            )
            size = r["bytes"]
            ts = r["mtime_utc"]
            check(
                type(size) == int
                and size == zi.file_size
                and size >= 0
                and type(ts) == int
                and ts >= 0,
                "invalid size/time",
            )
            total += size
            check(total <= 512 << 20, "output exceeds volume")
            check(
                zi.extra == (struct.pack("<HHBI", 0x5455, 5, 1, ts) if ts <= 0xFFFFFFFF else b""),
                "missing or changed extended time",
            )
            with z.open(zi) as stream:
                sha = hashlib.file_digest(stream, "sha256").hexdigest()
            check(
                (directory and size == 0 and r["sha256"] is None)
                or (not directory and sha == r["sha256"]),
                "content hash",
            )
            out[nm] = r
    for p in out:
        if "/" in p:
            check(out[p.rsplit("/", 1)[0]]["type"] == "dir", "absent parent")
    print(
        "OK:",
        archive,
        "entries",
        len(out),
        "bytes",
        total,
        "generation",
        m["generation"],
        "recovered",
        m["recovered"],
        "source_intact",
        m["source_intact"],
    )
    print("File digests, CRC, ZIP metadata and manifest agree; no data extracted. Not a signature.")
    return out


def compare(returned, path):
    m = read_json(path)
    check(
        m.get("format") == "aster-transfer-2" and m.get("operation") == "import",
        "provide an import manifest",
    )
    before = {}
    for r in m["entries"]:
        k = name(r["path"])
        if k.startswith("Inbox/"):
            check(k[6:] not in before, "duplicate source name")
            before[k[6:]] = r
    check(before, "no Inbox entries")
    count = 0
    new_ids = 0
    for n in sorted(returned.keys() | before.keys()):
        a, b = before.get(n), returned.get(n)
        changes = []
        if not a:
            changes.append("added")
        elif not b:
            changes.append("missing")
        else:
            new_ids += int(a["id"] != b["id"])
            for k in ("type", "bytes", "sha256", "mtime_utc"):
                if a[k] != b[k]:
                    changes.append(k + ": " + str(a[k]) + " -> " + str(b[k]))
        if changes:
            print(json.dumps(n, ensure_ascii=False), "; ".join(changes))
            count += 1
    print(
        "Review:",
        count,
        "different paths (IDs excluded).",
        new_ids,
        "changed IDs among matched paths. Copies get new IDs.",
    )
    return count


def sample(src, dest):
    # Write only hardcoded sample names, never names supplied by a guest manifest.
    approved = read_json(src / "sample.json")
    check(set(approved) == set(SAMPLE[3:]), "not the reference sample list")
    for n in SAMPLE[:3]:
        p = src / "sample" / n
        if p.exists():
            check(stat.S_ISDIR(p.lstat().st_mode), "expected a sample directory")
    items = {}
    for n in SAMPLE[3:]:
        buf = regular(src / "sample" / n, 1 << 20).read_bytes()
        check(hashlib.sha256(buf).hexdigest() == approved[n], "modified sample: " + n)
        items[n] = buf
    dest.mkdir(mode=0o700)
    for n in SAMPLE[:3]:
        (dest / n).mkdir(mode=0o700)
    for n, v in items.items():
        with (dest / n).open("xb") as f:
            f.write(v)
        check(filehash(dest / n) == approved[n], "copy failed")
    for n in reversed(SAMPLE):
        p = dest / n
        os.utime(p, (STAMP, STAMP))
        check(p.stat().st_mtime_ns == STAMP * 10**9, "timestamp not represented by this host")
    print("OK: 14 items including empty directory and UTC seconds:", dest / "灯廊")


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    sub = cli.add_subparsers(dest="verb", required=True)
    a = sub.add_parser("verify", help="verify a closed export without extracting any names")
    a.add_argument("export_dir", type=Path)
    a.add_argument(
        "--compare",
        type=Path,
        help="also report differences versus all Inbox children in the given import manifest.json",
    )
    a = sub.add_parser(
        "sample", help="from Transfer.zip: copy the included sample, reapplying UTC times"
    )
    a.add_argument("new_dir", type=Path)
    args = cli.parse_args()
    if args.verb == "sample":
        sample(ROOT, args.new_dir)
        return
    out = verify(args.export_dir)
    if args.compare and compare(out, args.compare):
        sys.exit(3)


if __name__ == "__main__":
    try:
        main()
    except (
        OSError,
        ValueError,
        KeyError,
        TypeError,
        RuntimeError,
        zipfile.BadZipFile,
        EOFError,
        zlib.error,
        struct.error,
    ) as e:
        sys.exit("Stopped: " + str(e))
