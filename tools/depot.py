#!/usr/bin/env python3
"""Check the 0.9 reference source depot, or optionally collect it into a NEW
folder. No archive extraction, build, uploads or execution of downloaded files.
'check' is offline. 'fetch' downloads ~621 MB and requires explicit consent.
'signed' ALSO verifies the historical Debian InRelease -> Sources -> files
chain with a local distribution keyring and sqv. It does not certify individual
uploader signatures, licensing, the binary build or the two non-indexed inputs.
"""

from pathlib import Path
from urllib.parse import urlsplit
import argparse, concurrent.futures, hashlib, lzma, re, shutil, subprocess, sys, tempfile, urllib.request
from provenance import PINNED, T, read, inventory, digest, audit
from prism import check

KEYRING = Path("/usr/share/keyrings/debian-archive-keyring.pgp")
LOCK = "e1ba5ac7f0696360f5b515ce1b908d8635d23eb122311c6cc786cf1d5b9c8561"
INDEXLOCK = "c537d7f5631bbdc3efd2683fe7396334f1e61782a6e694b3800c8f5ff087f3f3"


def load(name, expected):
    p = T / name
    check(digest(p) == expected, "reference list has changed: " + name)
    out = {}
    for row in read(p):
        k = row["file"]
        url = urlsplit(row["url"])
        check(
            re.fullmatch("[a-zA-Z0-9][a-zA-Z0-9_.+~-]*", k)
            and k not in out
            and 0 < int(row["bytes"]) < 110_000_000,
            "bad release record",
        )
        check(
            url.scheme == "https"
            and url.netloc in ("deb.debian.org", "www.unicode.org")
            and not url.query
            and not url.fragment
            and ".." not in url.path,
            "unexpected upstream address",
        )
        out[k] = row
    return out


def lock():
    rows = load("archive.tsv", LOCK)
    check(
        len(rows) == 369 and sum(int(r["bytes"]) for r in rows.values()) == 620527251, "wrong extent"
    )
    return rows


def parts(root, rows):
    check(root.is_dir() and not root.is_symlink(), "use an ordinary directory")
    for name, row in rows.items():
        file = root / name
        check(
            file.stat().st_size == int(row["bytes"]) and digest(file) == row["sha256"],
            "unexpected release part: " + name,
        )
    print(
        "PASS length + SHA-256:",
        len(rows),
        "files,",
        sum(int(r["bytes"]) for r in rows.values()),
        "bytes",
    )


def signed(index, rows, keyring):
    parts(index, load("indexes.tsv", INDEXLOCK))
    verified = set()
    for suite, repo in [("trixie", "debian"), ("trixie-security", "debian-security")]:
        rel = index / (suite + ".InRelease")
        src = index / (suite + ".Sources.xz")
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "Release"
            subprocess.run(
                [
                    "sqv",
                    "--keyring",
                    keyring.resolve(strict=True),
                    "--cleartext",
                    "--output",
                    path,
                    rel.resolve(strict=True),
                ],
                check=True,
                timeout=45,
            )
            manifest = path.read_text(encoding="utf8")
        check("Codename: " + suite + "\n" in manifest, "unexpected suite")
        print(suite, re.search("^Date: .+$", manifest, re.M)[0])
        check(
            re.search(
                r"^ " + digest(src) + r" +" + str(src.stat().st_size) + r" main/source/Sources\.xz$",
                manifest,
                re.M,
            ),
            "source index digest",
        )
        # Only entries from those signed historical indexes are accepted.
        with lzma.open(src, "rt", encoding="utf8", errors="replace") as f:
            record = []
            for line in f:
                if line != "\n":
                    record.append(line)
                    continue
                text = "".join(record)
                record = []
                if not text:
                    continue
                folder = re.search(r"^Directory: (\S+)$", text, re.M)[1]
                listing = re.search(r"^Checksums-Sha256:\n((?: [^\n]+\n)+)", text, re.M)[1]
                for row in listing.strip().splitlines():
                    h, n, name = row.split()
                    if name not in rows or name in PINNED:
                        continue
                    r = rows[name]
                    if r["url"] != f"https://deb.debian.org/{repo}/{folder}/{name}":
                        continue
                    check((h, n) == (r["sha256"], r["bytes"]), "different indexed bytes " + name)
                    if name.endswith(".dsc"):
                        check(
                            "Package: " + r["source"] + "\n" in text
                            and "\nVersion: " + r["version"] + "\n" in text,
                            "index version " + name,
                        )
                    verified.add(name)
    check(verified == set(rows) - set(PINNED), "some parts are not in signed indexes")
    print(
        "PASS Debian signed InRelease -> Sources ->",
        len(verified),
        "parts. Historical snapshot, NOT a current update feed.",
    )
    print(
        "Not covered by Debian signature: upstream softpipe source and Unihan.zip; checked against project SHA-256."
    )


class NoRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, *args):
        return None


def fetch(dest, rows):
    dest.mkdir(mode=0o700)

    def get(row):
        name = row["file"]
        n = int(row["bytes"])
        opener = urllib.request.build_opener(NoRedirect)
        try:
            with (
                opener.open(row["url"], timeout=60) as response,
                (dest / (name + ".partial")).open("xb") as f,
            ):
                h = hashlib.sha256()
                left = n
                while left:
                    buf = response.read(min(left, 1 << 20))
                    check(buf, "short file: " + name)
                    h.update(buf)
                    f.write(buf)
                    left -= len(buf)
                check(not response.read(1) and h.hexdigest() == row["sha256"], "wrong bytes: " + name)
            (dest / (name + ".partial")).rename(dest / name)
            return True
        except (OSError, ValueError) as e:
            print("NOT VERIFIED:", name, str(e), file=sys.stderr)
            return False

    with concurrent.futures.ThreadPoolExecutor(max_workers=3) as pool:
        results = list(pool.map(get, rows.values()))
    check(
        all(results),
        "some exact sources could not be retrieved; see the locked list and use a trusted archive instead",
    )


def verify(folder, index=None, keyring=KEYRING):
    spec = inventory(None)
    rows = lock()
    check(
        {(r["source"], r["version"]) for r in rows.values()} == set(spec),
        "lock does not match packages",
    )
    audit(folder, spec)
    parts(folder, rows)
    if index:
        signed(index, rows, keyring)
    print("This is not a license review. lwIP source is in the Source package.")


def main():
    p = argparse.ArgumentParser(description=__doc__)
    s = p.add_subparsers(dest="mode", required=True)
    for k in ("check", "signed", "fetch"):
        a = s.add_parser(k)
        a.add_argument("folder", type=Path)
        if k == "signed":
            a.add_argument("indexes", type=Path)
            a.add_argument("--keyring", type=Path, default=KEYRING)
        if k == "fetch":
            a.add_argument("--download", action="store_true", required=True)
    a = p.parse_args()
    if a.mode == "fetch":
        fetch(a.folder, lock())
    if a.mode == "signed":
        check(shutil.which("sqv"), "install sqv on the independent verification host")
        verify(a.folder, a.indexes, a.keyring)
    else:
        verify(a.folder)


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, KeyError, subprocess.SubprocessError, lzma.LZMAError) as e:
        sys.exit("Stopped: " + str(e))
