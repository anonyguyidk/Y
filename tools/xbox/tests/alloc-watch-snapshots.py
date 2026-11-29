#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Jadyx Project
# SPDX-License-Identifier: GPL-3.0-or-later
"""Source-level regression check for the Windows-only boot diagnostic wiring."""

from pathlib import Path


root = Path(__file__).resolve().parents[3]
source = (root / "src/jadyx/app/uwp_boot.cpp").read_text(encoding="utf-8")

helper = source.split("void RecordHeapLedger(std::string_view prefix) {", 1)[1].split("\n}", 1)[0]
assert "WriteDiag(std::string{prefix} + HeapLedger(top_sizes))" in helper
assert 'LogFilePath("jadyx_alloc_sizes.txt")' in helper
assert "std::ios::trunc" in helper
assert "sizes_file << size" in helper

low_headroom = source.split("if (u64 used{}, limit{}; config.memory_audit && tick % 10 == 0", 1)[1]
low_headroom = low_headroom.split("if (u64 used{}, limit{}; tick % TICKS_PER_SECOND == 0", 1)[0]
assert "if (config.memory_ledger)" in low_headroom
assert 'RecordHeapLedger("low headroom heap ledger: ");' in low_headroom

minute_audit = source.split("if (config.memory_audit && tick % TICKS_PER_MINUTE == 0)", 1)[1]
minute_audit = minute_audit.split("if (tick % (10 * TICKS_PER_MINUTE) == 0)", 1)[0]
assert "if (config.memory_ledger)" in minute_audit
assert 'RecordHeapLedger("heap ledger: ");' in minute_audit

# One definition and the two opt-in call sites; no ungated third heap walk.
assert source.count("RecordHeapLedger(") == 3

docs = (root / "docs/REAL_GAMES.md").read_text(encoding="utf-8")
assert "low headroom heap ledger:" in docs
assert "refreshes that file" in docs

print("PASS: minute and low-headroom ledgers persist the next session's allocation-watch sizes")
