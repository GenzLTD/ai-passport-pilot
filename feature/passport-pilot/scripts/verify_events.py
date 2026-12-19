#!/usr/bin/env python3
"""Validate pilot event JSONL files against docs/event-schema.md.

Usage:
  python3 feature/passport-pilot/scripts/verify_events.py [path ...]
If no path is given, validates docs/assets/events-*.jsonl under this branch.
"""
from __future__ import annotations

import glob
import json
import os
import sys
from pathlib import Path

SCRIPT_DIR = Path(__file__).resolve().parent
DOCS_DIR = SCRIPT_DIR.parent / "docs"

ALLOWED_TYPES = {
    "passport.identity.synced",
    "passport.badge.flashed",
    "passport.play.installed",
    "passport.nfc.tapped",
    "passport.identity.exchanged",
    "passport.gesture.detected",
}
ACTOR_TYPES = {"user", "device", "system"}
SUBJECT_TYPES = {"identity", "badge", "nfc_tag", "play", "gesture"}
PRIVACY_KEYS = {
    "resume", "resume_text", "avatar_raw", "avatar_image", "phone",
    "mobile", "id_card", "talent_profile", "email", "salary",
}
REQUIRED = {"event_id", "event_type", "occurred_at", "actor", "subject", "payload", "trust"}


def scan_privacy(value, path="payload"):
    hits = []
    if isinstance(value, dict):
        for k, v in value.items():
            key = k.lower()
            if any(bad in key for bad in PRIVACY_KEYS):
                hits.append(f"{path}.{k}")
            hits.extend(scan_privacy(v, f"{path}.{k}"))
    elif isinstance(value, list):
        for i, v in enumerate(value):
            hits.extend(scan_privacy(v, f"{path}[{i}]"))
    elif isinstance(value, str) and len(value) > 64:
        hits.append(f"{path} (string too long: {len(value)})")
    return hits


def validate_file(path: Path) -> tuple[int, int]:
    ok = bad = 0
    with path.open(encoding="utf-8") as fh:
        for lineno, line in enumerate(fh, 1):
            line = line.strip()
            if not line:
                continue
            errors = []
            try:
                event = json.loads(line)
            except json.JSONDecodeError as exc:
                print(f"FAIL {path}:{lineno} invalid JSON: {exc}")
                bad += 1
                continue

            missing = REQUIRED - event.keys()
            if missing:
                errors.append("missing " + ",".join(sorted(missing)))

            et = event.get("event_type")
            if et not in ALLOWED_TYPES:
                errors.append(f"unknown event_type {et!r}")

            actor = event.get("actor") or {}
            subject = event.get("subject") or {}
            trust = event.get("trust") or {}

            if actor.get("type") not in ACTOR_TYPES:
                errors.append(f"bad actor.type {actor.get('type')!r}")
            if subject.get("type") not in SUBJECT_TYPES:
                errors.append(f"bad subject.type {subject.get('type')!r}")
            if trust.get("anchored") is not False or trust.get("anchor_ref") is not None:
                errors.append("pilot events must have trust.anchored=false and anchor_ref=null")

            errors.extend(scan_privacy(event.get("payload", {})))

            if et == "passport.identity.exchanged" and event.get("payload", {}).get("consent") is not True:
                errors.append("identity exchange requires consent=true")

            if errors:
                print(f"FAIL {path}:{lineno} " + "; ".join(errors))
                bad += 1
            else:
                ok += 1
    return ok, bad


def main() -> int:
    args = sys.argv[1:]
    paths = [Path(p) for p in args] if args else [Path(p) for p in glob.glob(str(DOCS_DIR / "assets" / "events-*.jsonl"))]
    if not paths:
        print("No event log files found. Nothing to validate.")
        return 0
    total_ok = total_bad = 0
    for path in paths:
        if not path.exists():
            print(f"FAIL {path} not found")
            total_bad += 1
            continue
        ok, bad = validate_file(path)
        total_ok += ok
        total_bad += bad
        print(f"{path}: {ok} ok, {bad} bad")
    print(f"TOTAL: {total_ok} ok, {total_bad} bad")
    return 1 if total_bad else 0


if __name__ == "__main__":
    raise SystemExit(main())
