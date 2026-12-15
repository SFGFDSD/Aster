#!/usr/bin/env python3
"""Current stop-ship regression. No VM, real input file or network required."""

import csv
import subprocess
import sys
import tempfile
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from materialize import CONFIG, IMAGE  # noqa: E402
from ship_state import require_machine_clearance  # noqa: E402


def test_all():
    with (ROOT / "docs/BUILDS.tsv").open(encoding="utf-8") as f:
        builds = list(csv.DictReader(f, delimiter="\t"))
    if not any((r["vdi_sha256"], r["vbox_sha256"]) == (IMAGE, CONFIG) for r in builds):
        raise AssertionError("unidentified reference")
    for row in builds:
        try:
            require_machine_clearance(row["vdi_sha256"], row["vbox_sha256"])
        except ValueError as exc:
            if "STOP-SHIP" not in str(exc):
                raise
        else:
            raise AssertionError(row["name"] + " was cleared despite the stop")
    with tempfile.TemporaryDirectory() as temp:
        paths = [
            ("package.py", "vm", "unused", "."),
            ("pack_delta.py", "old", "new", "archive"),
            ("portable.py", "old", "kit", "delta", "thumbnail", "output"),
        ]
        for script, *args in paths:
            result = subprocess.run(
                [sys.executable, "-B", ROOT / "tools" / script, *args],
                cwd=temp,
                capture_output=True,
                timeout=10,
            )
            if not result.returncode or b"STOP-SHIP" not in result.stderr or list(Path(temp).iterdir()):
                raise AssertionError(script + ": export did not stop before I/O")
    print(
        "PASS: blocked",
        len(builds),
        "reference pairs and",
        len(paths),
        "machine exports before input/output",
    )


if __name__ == "__main__":
    test_all()
