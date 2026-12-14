"""Regenerate C literal text after changing the isolated inventory function."""

import json
from pathlib import Path

base = Path(__file__).resolve().parents[1] / "apps"
(base / "inspect.inc").write_text(
    "".join(json.dumps(line + "\n") + "\n" for line in (base / "inspect.js").read_text().splitlines())
)
