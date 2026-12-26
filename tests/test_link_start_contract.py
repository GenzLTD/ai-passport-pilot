#!/usr/bin/env python3
"""Static contract: the boot path must start the companion link.

The L-A companion link (BLE GATT) is a platform service, not a play feature.
It used to be started by identity_app_start(); when the boot path moved to
verse_app_start() the call was dropped with it, so the companion could no
longer discover the badge and the golden path lost its BLE leg.

This contract fails if the link start is dropped from whichever app the boot
path enters, so the regression cannot come back unnoticed. It is a source
contract, not a hardware test: it says nothing about whether the radio works
on the bench.
"""

from __future__ import annotations

from pathlib import Path
import re
import unittest


ROOT = Path(__file__).resolve().parents[1]


def read(relative_path: str) -> str:
    return (ROOT / relative_path).read_text(encoding="utf-8")


def function_body(source: str, name: str) -> str:
    match = re.search(rf"\b{re.escape(name)}\s*\([^;]*?\)\s*\{{", source)
    if not match:
        raise AssertionError(f"function not found: {name}")
    start = match.end() - 1
    depth = 0
    for index in range(start, len(source)):
        if source[index] == "{":
            depth += 1
        elif source[index] == "}":
            depth -= 1
            if depth == 0:
                return source[start + 1:index]
    raise AssertionError(f"function is unterminated: {name}")


class CompanionLinkStartTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.main = read("main/main.c")
        cls.apps = {
            "verse_app_start": read("main/verse_app.c"),
            "identity_app_start": read("main/identity_app.c"),
            "stance_app_start": read("main/stance_app.c"),
        }

    def _entered_apps(self) -> list[str]:
        body = function_body(self.main, "app_main")
        entered = re.findall(r"\b(\w+_app_start)\s*\(", body)
        self.assertTrue(entered, "app_main enters no app")
        return entered

    def test_boot_path_enters_an_app_that_starts_the_companion_link(self) -> None:
        for name in self._entered_apps():
            self.assertIn(name, self.apps, f"unknown app on the boot path: {name}")
            body = function_body(self.apps[name], name)
            self.assertIn(
                "passport_link_start(",
                body,
                f"{name} is on the boot path but does not start the companion link",
            )

    def test_the_link_start_carries_the_badge_short_id(self) -> None:
        # The link advertises the badge's own short id. Passing anything else
        # would let the companion bind a badge under the wrong identity.
        for name in self._entered_apps():
            body = function_body(self.apps[name], name)
            match = re.search(r"passport_link_start\s*\(\s*([^)]*)\)", body)
            self.assertIsNotNone(match, f"{name} does not start the companion link")
            self.assertIn("short_id", match.group(1))

    def test_the_badge_never_opens_a_cloud_connection(self) -> None:
        # The link is the companion leg only. The badge must not become a
        # network client toward 106, so a cloud client call must not appear
        # next to the link start.
        for name in self._entered_apps():
            body = function_body(self.apps[name], name)
            for forbidden in ("esp_http_client", "mqtt_client", "esp_websocket"):
                self.assertNotIn(forbidden, body)


if __name__ == "__main__":
    unittest.main()
