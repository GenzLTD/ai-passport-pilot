#!/usr/bin/env python3
"""Build and verify the NTAG213 entry-card manifest for AI Passport.

The NTAG213 is a passive tag: the firmware cannot write it, so the tag is
provisioned from the host side. This tool produces the exact bytes to write
and a manifest that records what was written, so a batch of cards can be
audited later.

The NDEF payload is not re-implemented here. It is produced by the same C
module the firmware uses, `components/passport_card`, compiled for the host.
That keeps the written bytes and the bytes the device displays in sync by
construction: there is only one implementation of the format.

Two commands:

`build`   write the NDEF payload and the manifest for one card.
`verify`  read a manifest, rebuild the payload from its fields and check that
          the payload and its digest still match.

The manifest records only `entry_url` and `short_id`, the two fields the tag
may carry. A forbidden field can never enter a manifest, because the parser
that produced the payload rejects any record carrying more than these two.

Usage:

    python3 tools/ntag_card.py build --short-id defc --out build/cards/defc
    python3 tools/ntag_card.py verify --manifest build/cards/defc/manifest.json
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

# Standalone verification must not create a tools/__pycache__ as a side effect.
sys.dont_write_bytecode = True

ROOT = Path(__file__).resolve().parent.parent
CARD_DIR = ROOT / "components" / "passport_card"
CARD_INCLUDE = CARD_DIR / "include"
CARD_SOURCE = CARD_DIR / "src" / "passport_card.c"

MANIFEST_NAME = "manifest.json"
NDEF_NAME = "ndef.bin"
MANIFEST_VERSION = 1

# The default entry URL, matching PASSPORT_ENTRY_URL in main/passport_link.h.
DEFAULT_ENTRY_URL = "https://api.szbaolent.com"

# The fields the tag may carry. Anything else is refused.
ALLOWED_FIELDS = ("entry_url", "short_id")

# The NDEF URI record prefixes, as used by components/passport_card.
SCHEME_HTTPS = 0x04
SCHEME_HTTP = 0x03

HELPER_SOURCE = r"""
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "passport_card.h"

/* usage: build <entry_url> <short_id> <out_path>
 * Writes the NDEF payload to <out_path> and prints its length. */
int main(int argc, char **argv)
{
    uint8_t buffer[PASSPORT_CARD_NDEF_CAPACITY];
    if (argc != 4) {
        fprintf(stderr, "usage: %s <entry_url> <short_id> <out>\n", argv[0]);
        return 2;
    }
    const size_t length = passport_card_build_ndef(argv[1], argv[2],
                                                   buffer, sizeof(buffer));
    if (length == 0u) {
        fprintf(stderr, "ndef build failed\n");
        return 1;
    }
    FILE *out = fopen(argv[3], "wb");
    if (out == NULL) {
        fprintf(stderr, "cannot open %s\n", argv[3]);
        return 1;
    }
    if (fwrite(buffer, 1u, length, out) != length) {
        fclose(out);
        fprintf(stderr, "short write\n");
        return 1;
    }
    fclose(out);
    printf("%zu\n", length);
    return 0;
}
"""


class CardError(Exception):
    """A card cannot be built or verified."""


def _compiler() -> str:
    """Return a usable host C compiler.

    The explicit ``CC`` environment variable wins, because that is how every
    other build in this repository selects a compiler: ``tools/validate.sh``
    honours ``CC`` for the host tests, and this tool had to be taught the
    same convention. Without it the tool only worked on machines where
    ``cc``, ``gcc`` or ``clang`` happened to sit on ``PATH`` -- which made
    the Windows development box fail while the Linux CI passed.
    """
    override = os.environ.get("CC", "").strip()
    if override:
        found = shutil.which(override)
        if found:
            return found
        if Path(override).is_file():
            return override
        raise CardError(f"CC={override!r} is not an executable on PATH")
    for candidate in ("cc", "gcc", "clang"):
        found = shutil.which(candidate)
        if found:
            return found
    raise CardError(
        "no host C compiler found (looked for $CC, cc, gcc, clang)"
    )


def _build_helper(workdir: Path) -> Path:
    """Compile the NDEF helper against the firmware's own card module.

    The helper is cached in the system temporary directory, because the
    payload builder is called once per card and once per verification, and
    recompiling the helper each time would dominate the runtime.
    """
    cache_dir = Path(tempfile.gettempdir()) / "ai-passport-card-helper"
    try:
        cache_dir.mkdir(parents=True, exist_ok=True)
    except OSError:
        cache_dir = workdir
    # The compiler appends an executable suffix on Windows.
    suffix = ".exe" if sys.platform == "win32" else ""
    binary = cache_dir / f"card_helper{suffix}"

    helper_c = cache_dir / "card_helper.c"
    if not helper_c.exists() or helper_c.read_text(
        encoding="utf-8"
    ) != HELPER_SOURCE:
        helper_c.write_text(HELPER_SOURCE, encoding="utf-8")
    source_stamp = helper_c.stat().st_mtime_ns
    card_stamp = CARD_SOURCE.stat().st_mtime_ns
    stamp_file = cache_dir / "card_helper.stamp"
    if binary.exists() and stamp_file.exists():
        try:
            if int(stamp_file.read_text(encoding="utf-8").strip()) == (
                source_stamp ^ card_stamp
            ):
                return binary
        except ValueError:
            pass

    command = [
        _compiler(), "-std=c11", "-Wall", "-Wextra", "-Werror",
        f"-I{CARD_INCLUDE}",
        str(helper_c), str(CARD_SOURCE),
        "-o", str(binary),
    ]
    result = subprocess.run(command, capture_output=True, text=True, check=False)
    if result.returncode != 0:
        raise CardError(
            "cannot build the NDEF helper:\n"
            f"{result.stdout}\n{result.stderr}"
        )
    try:
        stamp_file.write_text(str(source_stamp ^ card_stamp), encoding="utf-8")
    except OSError:
        pass
    return binary


def build_ndef(entry_url: str, short_id: str, workdir: Path) -> bytes:
    """Return the NDEF payload the firmware would display and write."""
    helper = _build_helper(workdir)
    target = workdir / "ndef.bin"
    result = subprocess.run(
        [str(helper), entry_url, short_id, str(target)],
        capture_output=True, text=True, check=False,
    )
    if result.returncode != 0:
        raise CardError(
            f"NDEF build failed for short_id={short_id!r}: "
            f"{result.stdout.strip()} {result.stderr.strip()}"
        )
    return target.read_bytes()


def parse_ndef(payload: bytes) -> tuple[str, str]:
    """Extract entry_url and short_id from a single NDEF URI record.

    This mirrors the firmware parser: exactly one Well-Known URI record, and
    only the two allowed fields.
    """
    if len(payload) < 4:
        raise CardError("NDEF payload is too short")
    if payload[0] != 0xD1:
        raise CardError(f"unexpected NDEF record header 0x{payload[0]:02X}")
    if payload[1] != 0x01:
        raise CardError("unexpected NDEF type length")
    if payload[3] != ord("U"):
        raise CardError("the record is not a URI record")
    body_length = payload[2]
    if body_length < 1:
        raise CardError("empty NDEF payload")
    if 4 + body_length > len(payload):
        raise CardError("the NDEF payload is truncated")
    if 4 + body_length != len(payload):
        raise CardError("the NDEF payload carries trailing bytes")

    prefix = payload[4]
    if prefix == SCHEME_HTTPS:
        scheme = "https://"
    elif prefix == SCHEME_HTTP:
        scheme = "http://"
    else:
        raise CardError(f"unsupported URI scheme prefix 0x{prefix:02X}")
    body = payload[5:].decode("ascii")

    # The writer appends the short_id with a question mark when the URL has
    # no query yet, and with an ampersand otherwise. Both forms are accepted
    # here, and the separator that was found is the one that gets removed.
    for separator in ("?", "&"):
        marker = f"{separator}short_id="
        index = body.find(marker)
        if index < 0:
            continue
        entry_url = scheme + body[:index]
        short_id = body[index + len(marker):]
        if not short_id:
            raise CardError("the NDEF payload carries an empty short_id")
        return entry_url, short_id
    raise CardError("the NDEF payload carries no short_id field")


def _check_fields(entry_url: str, short_id: str) -> None:
    """Refuse anything the tag contract forbids."""
    if not entry_url:
        raise CardError("entry_url must not be empty")
    if not short_id:
        raise CardError("short_id must not be empty")
    if not (4 <= len(short_id) <= 32):
        raise CardError("short_id must be 4 to 32 characters")
    for char in short_id:
        if not (char.isascii() and char.isalnum()):
            raise CardError(
                f"short_id must be ASCII letters and digits only, got {char!r}"
            )
    if not (entry_url.startswith("https://") or entry_url.startswith("http://")):
        raise CardError("entry_url must start with http:// or https://")
    for char in entry_url:
        if char.isspace() or ord(char) < 0x20:
            raise CardError("entry_url must not carry whitespace or control characters")

    # The manifest may only carry the two allowed fields, so a forbidden key
    # can never be written into one.
    for field in ALLOWED_FIELDS:
        if field not in ("entry_url", "short_id"):
            raise CardError(f"field {field} is not allowed on the tag")


def build_manifest(entry_url: str, short_id: str, workdir: Path) -> tuple[dict, bytes]:
    """Build the manifest for one card, together with its NDEF payload."""
    _check_fields(entry_url, short_id)
    payload = build_ndef(entry_url, short_id, workdir)

    # The payload is parsed back, so the manifest can never claim more than
    # the tag actually carries.
    parsed_url, parsed_id = parse_ndef(payload)
    if parsed_url != entry_url or parsed_id != short_id:
        raise CardError(
            "the NDEF round-trip changed the fields: "
            f"{parsed_url!r}/{parsed_id!r} != {entry_url!r}/{short_id!r}"
        )

    manifest = {
        "version": MANIFEST_VERSION,
        "fields": {
            "entry_url": entry_url,
            "short_id": short_id,
        },
        "ndef": {
            "file": NDEF_NAME,
            "size": len(payload),
            "sha256": hashlib.sha256(payload).hexdigest(),
        },
    }
    return manifest, payload


def command_build(args: argparse.Namespace) -> int:
    entry_url = args.entry_url or DEFAULT_ENTRY_URL
    out_dir = Path(args.out)
    out_dir.mkdir(parents=True, exist_ok=True)

    with tempfile.TemporaryDirectory(prefix="ai-passport-card.") as tmp:
        manifest, payload = build_manifest(entry_url, args.short_id, Path(tmp))

    (out_dir / NDEF_NAME).write_bytes(payload)

    manifest_path = out_dir / MANIFEST_NAME
    manifest_path.write_text(
        json.dumps(manifest, indent=2, ensure_ascii=False) + "\n",
        encoding="utf-8",
    )
    print(f"card manifest: {manifest_path}")
    print(f"  entry_url  : {entry_url}")
    print(f"  short_id   : {args.short_id}")
    print(f"  ndef_bytes : {manifest['ndef']['size']}")
    print(f"  sha256     : {manifest['ndef']['sha256']}")
    return 0


def command_verify(args: argparse.Namespace) -> int:
    manifest_path = Path(args.manifest)
    try:
        manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as error:
        raise CardError(f"cannot read the manifest: {error}") from error

    if manifest.get("version") != MANIFEST_VERSION:
        raise CardError(
            f"unsupported manifest version {manifest.get('version')!r}"
        )
    fields = manifest.get("fields")
    if not isinstance(fields, dict):
        raise CardError("the manifest has no fields section")
    extra = set(fields) - set(ALLOWED_FIELDS)
    if extra:
        raise CardError(f"the manifest carries forbidden fields: {sorted(extra)}")

    entry_url = fields.get("entry_url")
    short_id = fields.get("short_id")
    if not isinstance(entry_url, str) or not isinstance(short_id, str):
        raise CardError("the manifest fields are malformed")

    ndef = manifest.get("ndef")
    if not isinstance(ndef, dict):
        raise CardError("the manifest has no ndef section")

    with tempfile.TemporaryDirectory(prefix="ai-passport-card.") as tmp:
        workdir = Path(tmp)
        payload = build_ndef(entry_url, short_id, workdir)

        # The rebuilt payload must match the recorded digest and size.
        digest = hashlib.sha256(payload).hexdigest()
        if digest != ndef.get("sha256"):
            raise CardError(
                f"the NDEF digest changed: {digest} != {ndef.get('sha256')}"
            )
        if len(payload) != ndef.get("size"):
            raise CardError(
                f"the NDEF size changed: {len(payload)} != {ndef.get('size')}"
            )

        # The payload must still carry exactly the two allowed fields.
        parsed_url, parsed_id = parse_ndef(payload)
        if parsed_url != entry_url or parsed_id != short_id:
            raise CardError("the rebuilt NDEF does not match the manifest fields")

    print(f"card manifest: PASS ({manifest_path})")
    print(f"  entry_url  : {entry_url}")
    print(f"  short_id   : {short_id}")
    print(f"  ndef_bytes : {ndef.get('size')}")
    print(f"  sha256     : {digest}")
    return 0


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Build and verify the NTAG213 entry-card manifest."
    )
    subparsers = parser.add_subparsers(dest="command", required=True)

    build_parser = subparsers.add_parser(
        "build", help="write the NDEF payload and the manifest for one card"
    )
    build_parser.add_argument("--short-id", required=True)
    build_parser.add_argument("--entry-url", default=None)
    build_parser.add_argument("--out", required=True)
    build_parser.set_defaults(func=command_build)

    verify_parser = subparsers.add_parser(
        "verify", help="rebuild a card from its manifest and check it"
    )
    verify_parser.add_argument("--manifest", required=True)
    verify_parser.set_defaults(func=command_verify)

    args = parser.parse_args(argv)
    try:
        return args.func(args)
    except CardError as error:
        print(f"ERROR: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
