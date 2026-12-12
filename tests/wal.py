#!/usr/bin/env python3
"""Run the two-boot synthetic store test on KERNEL (separate guest)."""

from pressure import cases

if __name__ == "__main__":
    cases("wal_guest.c", ["PASS shared volatile index", "PASS cold WAL"])
