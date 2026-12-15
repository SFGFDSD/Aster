"""Stop accidental machine exports during the display investigation.

This is a build-side check, not signing, publishing or access control. The
application, lab image build, read-only verification and existing recovery
tools deliberately do not depend on this module. No environment overrides.
"""

from pathlib import Path

# Pairs (exact VDI, exact XML), reviewed separately from a successful build.
# No pair in this development checkpoint is cleared. In particular a clean
# reference, a new UUID, exit code zero and guest S5 are NOT a clearance.
REVIEWED = frozenset()


def require_machine_clearance(vdi, xml):
    if (vdi, xml) not in REVIEWED:
        raise ValueError("STOP-SHIP: machine not cleared; see docs/DISPLAY.md and docs/DELIVERY.md")
    reference = Path(__file__).resolve().parents[1] / "docs/IMAGE.sha256"
    if reference.is_symlink() or reference.read_text(encoding="ascii").splitlines() != [
        vdi + "  Aster.vdi",
        xml + "  Aster.vbox",
    ]:
        raise ValueError("STOP-SHIP: clearance and reference do not match")
