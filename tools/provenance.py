#!/usr/bin/env python3
"""Match every non-directory in the reference volume to the component list.
--plan creates an offline source acquisition checklist. --audit DIR expects
flat Debian source packages (*.dsc and all referenced parts) in DIR, plus
the original Mesa tarball. No download, extraction or execution.
Authenticating the .dsc signatures and reviewing license terms are separate.
"""

from pathlib import Path
import argparse
import csv
import hashlib
import re
import sys
import lzma
from catalog import catalog
from prism import Disk, check

R = Path(__file__).resolve().parents[1]
T = R / "third-party"
PINNED = {
    "mesa_22.3.6.orig.tar.gz": "737cb8e5d380ce1a0ad01fb8b74db7f27303435c353e753d2302e8cf3927bad2",
}
LW = "lwip_2.2.1+dfsg1.orig.tar.xz"


def digest(path):
    check(path.is_file() and not path.is_symlink(), f"not a regular file: {path}")
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def read(path):
    with path.open(encoding="utf8", newline="") as f:
        return list(csv.DictReader(f, delimiter="\t"))


def inventory(disk):
    expected = (R / "docs/CONTENTS.tsv").read_text(encoding="utf8").splitlines()
    if disk:
        with disk.open("rb") as f:
            check(list(catalog(Disk(f))) == expected, "fixed files differ from reference catalogue")
    files = {r["path"] for r in read(R / "docs/CONTENTS.tsv") if r["type"] == "file"}
    manifest = read(T / "files.tsv")
    table = read(T / "packages.tsv")
    # Additional assets are not Debian source packages. Track them against
    # the same catalogue, without suggesting that apt can supply their source.
    embedded = read(T / "embedded.tsv")
    providers = {r["component"] for r in [*table, *embedded]}
    check(len(providers) == len(table) + len(embedded), "ambiguous component")
    check(all(r["url"].startswith("https://") and r["terms"] for r in embedded), "embedded index")
    check(
        len(files) == len(manifest) and files == {i["guest_path"] for i in manifest},
        "unmapped fixed files",
    )
    seen = set()
    for row in manifest:
        p = row["provider"]
        if p in providers:
            seen.add(p)
            continue
        for name in p.split("+"):
            if name in ["Aster", "Debian-notices"]:
                continue
            check(name in providers, "unknown provider " + name)
            seen.add(name)
    check(seen == providers, "component with no corresponding file")
    check(
        digest(T / LW) == "83729c274c499d3348e9fbbe043a3113f3fa8953e7efddc7c21c7fcbb1f2b7b1",
        "lwIP digest",
    )
    check(
        b"APPLICATION RUNTIME NOTICES" in lzma.decompress((T / "NOTICES.txt.xz").read_bytes()),
        "notices archive",
    )
    sources = {}
    for t in table:
        k = t["source"], t["source_version"]
        check(
            t["source_url"].startswith("https://") and (k not in sources or t["source_url"] == sources[k]),
            "check source index",
        )
        sources[k] = t["source_url"]
    print(
        "PASS",
        len(files),
        "files,",
        len(providers),
        "components,",
        len(sources),
        "Debian/Mesa sources plus embedded assets and bundled lwIP",
    )
    return sources


def plan(path, src):
    with path.open("x", encoding="utf8", newline="") as f:
        w = csv.writer(f, delimiter="\t", lineterminator="\n")
        w.writerow(["source", "version", "acquisition", "index"])
        for (pkg, ver), link in sorted(src.items()):
            how = "apt-get source --download-only " + pkg + "=" + ver
            if pkg == "mesa":
                how = "fetch mesa_22.3.6.orig.tar.gz and verify SHA256"
            w.writerow([pkg, ver, how, link])
    print("Checklist only, not the actual source files:", path)


def dsc(path):
    check(not path.is_symlink() and path.is_file() and path.stat().st_size <= 2**20, "invalid .dsc")
    text = path.read_text(encoding="utf8")

    def one(key):
        rows = re.findall("^" + key + r": ([^\s]+)$", text, re.M)
        check(len(rows) == 1, "missing/duplicate " + key + " in " + path.name)
        return rows[0]

    key = one("Source"), one("Version")
    matches = re.findall(r"^Checksums-Sha256:\s*\n((?:[ \t]+[^\n]+\n?)+)", text, re.M)
    check(len(matches) == 1, "missing or multiple checksums " + path.name)
    parts = {}
    for row in matches[0].splitlines():
        h, n, file = row.split()
        check(
            re.fullmatch("[0-9a-f]{64}", h)
            and n.isdecimal()
            and re.fullmatch("[a-zA-Z0-9][a-zA-Z0-9+._~-]*", file)
            and file not in parts,
            "invalid part",
        )
        parts[file] = (h, int(n))
    check(parts, "empty source list")
    return key, parts


def audit(folder, sources):
    check(folder.is_dir() and not folder.is_symlink(), "need a source depot")
    want = set(sources) - {("mesa", "22.3.6")}
    missing = []
    seen = set()
    for name, expected in PINNED.items():
        p = folder / name
        if not p.exists():
            missing.append(name)
            continue
        check(digest(p) == expected, "wrong hash " + name)
    for p in sorted(folder.glob("*.dsc")):
        k, parts = dsc(p)
        if k not in want:
            continue
        check(k not in seen, "repeated source " + str(k))
        seen.add(k)
        for file, (h, n) in parts.items():
            v = folder / file
            if not v.exists():
                missing.append(file)
                continue
            check(v.stat().st_size == n and digest(v) == h, "mismatched source file: " + file)
    missing.extend(f"{n}={v}" for n, v in sorted(want - seen))
    for part in missing:
        print("MISSING", part)
    check(
        not missing,
        f"{len(missing)} missing source releases/parts. Do not treat as a release-ready depot.",
    )
    print("Files/versions checked. This does NOT verify provenance, signatures or licensing.")


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--disk", type=Path)
    ap.add_argument("--plan", type=Path)
    ap.add_argument("--audit", type=Path)
    a = ap.parse_args()
    src = inventory(a.disk)
    if a.plan:
        plan(a.plan, src)
    if a.audit:
        audit(a.audit, src)


if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError, lzma.LZMAError) as e:
        sys.exit("Stopped: " + str(e))
