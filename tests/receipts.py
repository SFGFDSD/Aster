#!/usr/bin/env python3
"""T07. Only use the synthetic no-edit workspace.py and edited journey.py output
folders. Check return ZIP metadata/CRC and prove fail-closed on damaged copies,
even if the outer checksum was recomputed. Do not use on private disks.
"""

from pathlib import Path
import hashlib, json, subprocess, argparse, sys, shutil, tempfile, zipfile, struct
from driver import sha, require

R = Path(__file__).resolve().parents[1]


def invoke(name, *args, rc=0):
    p = subprocess.run([sys.executable, R / "tools" / name, *args], text=True, capture_output=True)
    text = (p.stdout + p.stderr).strip()
    print("rc", p.returncode, text, flush=True)
    require(p.returncode == rc and "Traceback" not in text, "unexpected status")
    return text


def main(d, edited):
    src = d / "work/test.vdi"
    before = sha(src)
    with tempfile.TemporaryDirectory() as name:
        w = Path(name)
        exp = w / "export"
        invoke("verify.py", "--system", R / "docs/SYSTEM.id", src)
        invoke("transfer.py", "export", src, exp)

        def check(p, *args, rc=0):
            return invoke("check_exchange.py", "verify", p, *args, rc=rc)

        require(
            "0 different paths (IDs excluded). 14 changed IDs"
            in check(exp, "--compare", d / "input/manifest.json"),
            "not the identical sample",
        )
        if edited:
            result = check(edited / "sent", "--compare", edited / "input/manifest.json", rc=3)
            require(
                "2 different paths (IDs excluded). 14 changed IDs" in result
                and "灯廊/index.html" in result,
                "not the expected edit",
            )
        for reason, needle in [
            ("no-ok", "OK"),
            ("corrupt", "checksum mismatch"),
            ("rehashed", "CRC"),
            ("claim", "content hash"),
            ("time", "extended time"),
            ("duplicate", "duplicate ID"),
        ]:
            t = w / reason
            shutil.copytree(exp, t)
            z = t / "Outbox.zip"
            f = t / "manifest.json"
            doc = json.loads(f.read_bytes())
            entries = doc["entries"]
            row = next(x for x in entries if x["member"] == "灯廊/index.html")
            if reason == "no-ok":
                (t / "OK").unlink()
            elif reason in ["corrupt", "rehashed"]:
                with zipfile.ZipFile(z) as arc:
                    pos = arc.getinfo("灯廊/index.html").header_offset
                buf = bytearray(z.read_bytes())
                a, b = struct.unpack_from("<HH", buf, pos + 26)
                buf[pos + 30 + a + b + 3] ^= 1
                z.write_bytes(buf)
            else:
                if reason == "claim":
                    row["sha256"] = hashlib.sha256(b"not the content").hexdigest()
                elif reason == "time":
                    row["mtime_utc"] += 1
                else:
                    entries[-1]["id"] = entries[0]["id"]
                f.write_text(json.dumps(doc), encoding="utf8")
            if reason not in ("no-ok", "corrupt"):
                (t / "SHA256SUMS").write_text(
                    "".join(sha(k) + "  " + k.name + "\n" for k in (f, z)), encoding="utf8"
                )
            err = check(t, rc=1)
            require(
                needle.lower() in err.lower()
                or (reason == "rehashed" and "decompress" in err.lower()),
                "wrong failure reason: " + reason,
            )
    require(before == sha(src), "input changed")
    print("PASS intact return, 6 damaged copies rejected, input unchanged:", before)


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("workspace", type=Path)
    p.add_argument("--edited", type=Path)
    a = p.parse_args()
    main(a.workspace, a.edited)
