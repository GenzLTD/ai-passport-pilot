#!/usr/bin/env python3
"""Tests for tools/ntag_card.py.

The tool produces the bytes that go on an NTAG213 and a manifest that
records what was written. These tests cover the properties the jobfair
entry-card contract depends on:

* the payload the tool writes is byte-identical to the one the firmware
  builds, so the written card and the displayed card agree;
* the payload carries only entry_url and short_id;
* a manifest with a forbidden field, a wrong digest or a wrong size is
  rejected;
* a malformed payload is rejected rather than silently accepted.
"""

from __future__ import annotations

import importlib.util
import json
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
TOOL = ROOT / "tools" / "ntag_card.py"


def _load_tool():
    spec = importlib.util.spec_from_file_location("ntag_card", TOOL)
    module = importlib.util.module_from_spec(spec)
    sys.modules["ntag_card"] = module
    spec.loader.exec_module(module)
    return module


nc = _load_tool()


class NdefFormatTest(unittest.TestCase):
    """The payload format, checked against the firmware's own module."""

    def test_payload_matches_the_firmware(self):
        with tempfile.TemporaryDirectory() as tmp:
            workdir = Path(tmp)
            payload = nc.build_ndef("https://api.szbaolent.com", "defc", workdir)
            # The firmware prints the same bytes; see the C module
            # components/passport_card/src/passport_card.c.
            self.assertEqual(
                payload.hex(),
                "d1012055046170692e737a62616f6c656e742e636f6d3f"
                "73686f72745f69643d64656663",
            )

    def test_parse_round_trip(self):
        with tempfile.TemporaryDirectory() as tmp:
            workdir = Path(tmp)
            for url, short_id in (
                ("https://api.szbaolent.com", "defc"),
                ("http://example.test", "ABCD1234"),
                ("https://example.test/path", "a1b2"),
            ):
                payload = nc.build_ndef(url, short_id, workdir)
                parsed_url, parsed_id = nc.parse_ndef(payload)
                self.assertEqual(parsed_url, url)
                self.assertEqual(parsed_id, short_id)

    def test_parse_rejects_a_broken_payload(self):
        cases = [
            b"",
            b"\xD1",
            # A record that is not a URI record.
            bytes.fromhex("D1012004") + b"x" * 32,
            # An unsupported scheme prefix.
            bytes.fromhex("D1012005") + b"x" * 32,
            # A truncated payload.
            bytes.fromhex("D101205504617069"),
            # Trailing bytes after the record.
            bytes.fromhex("D1012055046170692E737A62616F6C656E742E636F6D")
            + b"?short_id=defc" + b"XX",
        ]
        for payload in cases:
            with self.assertRaises(nc.CardError):
                nc.parse_ndef(payload)

    def test_parse_rejects_a_missing_short_id(self):
        payload = bytes.fromhex("D1012004550461692E737A62616F6C656E742E636F6D")
        with self.assertRaises(nc.CardError):
            nc.parse_ndef(payload)


class FieldGuardTest(unittest.TestCase):
    """Only the two allowed fields may reach the tag."""

    def test_allowed_fields_pass(self):
        nc._check_fields("https://api.szbaolent.com", "defc")

    def test_forbidden_inputs_are_refused(self):
        cases = [
            ("", "defc"),
            ("https://api.szbaolent.com", ""),
            ("https://api.szbaolent.com", "ab"),
            ("https://api.szbaolent.com", "a" * 33),
            ("https://api.szbaolent.com", "de fc"),
            ("https://api.szbaolent.com", "de-fc"),
            ("ftp://api.szbaolent.com", "defc"),
            ("api.szbaolent.com", "defc"),
            ("https://api.szbaolent.com/x y", "defc"),
        ]
        for url, short_id in cases:
            with self.assertRaises(nc.CardError):
                nc._check_fields(url, short_id)


class ManifestTest(unittest.TestCase):
    """The manifest records what was written, and verify checks it."""

    def _build(self, short_id="defc", url="https://api.szbaolent.com"):
        with tempfile.TemporaryDirectory() as tmp:
            return nc.build_manifest(url, short_id, Path(tmp))

    def test_manifest_shape(self):
        manifest, payload = self._build()
        self.assertEqual(manifest["version"], nc.MANIFEST_VERSION)
        self.assertEqual(
            sorted(manifest["fields"]), ["entry_url", "short_id"]
        )
        self.assertEqual(manifest["ndef"]["size"], len(payload))
        self.assertEqual(len(manifest["ndef"]["sha256"]), 64)

    def test_build_and_verify(self):
        with tempfile.TemporaryDirectory() as tmp:
            workdir = Path(tmp)
            out_dir = workdir / "card"
            manifest, payload = nc.build_manifest(
                "https://api.szbaolent.com", "defc", workdir
            )
            (out_dir).mkdir()
            (out_dir / nc.NDEF_NAME).write_bytes(payload)
            manifest_path = out_dir / nc.MANIFEST_NAME
            manifest_path.write_text(json.dumps(manifest), encoding="utf-8")

            import argparse

            args = argparse.Namespace(manifest=str(manifest_path))
            self.assertEqual(nc.command_verify(args), 0)

    def test_verify_rejects_a_forbidden_field(self):
        with tempfile.TemporaryDirectory() as tmp:
            workdir = Path(tmp)
            manifest, payload = nc.build_manifest(
                "https://api.szbaolent.com", "defc", workdir
            )
            manifest["fields"]["token"] = "secret"
            manifest_path = workdir / "manifest.json"
            manifest_path.write_text(json.dumps(manifest), encoding="utf-8")

            import argparse

            args = argparse.Namespace(manifest=str(manifest_path))
            with self.assertRaises(nc.CardError):
                nc.command_verify(args)

    def test_verify_rejects_a_wrong_digest(self):
        with tempfile.TemporaryDirectory() as tmp:
            workdir = Path(tmp)
            manifest, payload = nc.build_manifest(
                "https://api.szbaolent.com", "defc", workdir
            )
            manifest["ndef"]["sha256"] = "0" * 64
            manifest_path = workdir / "manifest.json"
            manifest_path.write_text(json.dumps(manifest), encoding="utf-8")

            import argparse

            args = argparse.Namespace(manifest=str(manifest_path))
            with self.assertRaises(nc.CardError):
                nc.command_verify(args)

    def test_verify_rejects_a_wrong_size(self):
        with tempfile.TemporaryDirectory() as tmp:
            workdir = Path(tmp)
            manifest, payload = nc.build_manifest(
                "https://api.szbaolent.com", "defc", workdir
            )
            manifest["ndef"]["size"] = len(payload) + 1
            manifest_path = workdir / "manifest.json"
            manifest_path.write_text(json.dumps(manifest), encoding="utf-8")

            import argparse

            args = argparse.Namespace(manifest=str(manifest_path))
            with self.assertRaises(nc.CardError):
                nc.command_verify(args)

    def test_verify_rejects_an_unknown_version(self):
        with tempfile.TemporaryDirectory() as tmp:
            workdir = Path(tmp)
            manifest, payload = nc.build_manifest(
                "https://api.szbaolent.com", "defc", workdir
            )
            manifest["version"] = 99
            manifest_path = workdir / "manifest.json"
            manifest_path.write_text(json.dumps(manifest), encoding="utf-8")

            import argparse

            args = argparse.Namespace(manifest=str(manifest_path))
            with self.assertRaises(nc.CardError):
                nc.command_verify(args)


if __name__ == "__main__":
    unittest.main(verbosity=2)
