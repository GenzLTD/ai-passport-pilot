#!/usr/bin/env python3
"""Tests for tools/ble_link_probe.py.

The probe answers a question that is easy to get wrong by reasoning alone:
when a second BLE central shows up, is the incumbent dropped by the
controller or by the badge's own firmware? These tests lock down the parts
that decide the answer:

* the reason-code mapping, so "the badge asked for it" is only claimed when
  the HCI reason actually says so;
* the frame reassembly, so a handshake split across notification chunks is
  still recognised;
* the badge log classifier, so a firmware-initiated release is told apart
  from a remote-initiated one;
* the hello frame, so the probe speaks the same protocol the firmware
  expects.
"""

from __future__ import annotations

import importlib.util
import json
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
TOOL = ROOT / "tools" / "ble_link_probe.py"


def _load_tool():
    spec = importlib.util.spec_from_file_location("ble_link_probe", TOOL)
    module = importlib.util.module_from_spec(spec)
    sys.modules["ble_link_probe"] = module
    spec.loader.exec_module(module)
    return module


probe = _load_tool()


class HelloFrameTest(unittest.TestCase):
    def test_frame_is_terminated_and_declares_protocol_one(self):
        payload = probe.build_hello("probe/1")
        self.assertTrue(payload.endswith(b"\n"))
        frame = json.loads(payload.decode("utf-8"))
        self.assertEqual(frame["t"], "hello")
        self.assertEqual(frame["v"], 1)
        self.assertEqual(frame["d"]["proto"], [1])

    def test_client_tag_round_trips(self):
        frame = json.loads(probe.build_hello("probe/7").decode("utf-8"))
        self.assertEqual(frame["d"]["client"], "probe/7")


class DisconnectReasonTest(unittest.TestCase):
    def test_hci_reason_is_recovered_from_the_nimble_base(self):
        # NimBLE reports BLE_HS_ERR_HCI_BASE + hci_reason.
        self.assertEqual(probe.hci_reason_of(0x200 + 0x16), 0x16)
        self.assertEqual(probe.hci_reason_of(0x200 + 0x13), 0x13)

    def test_a_reason_below_the_base_is_passed_through(self):
        self.assertEqual(probe.hci_reason_of(0x3E), 0x3E)

    def test_local_host_reason_is_named_as_the_badge(self):
        self.assertIn("local-host", probe.describe_disconnect(0x200 + 0x16))

    def test_remote_user_reason_is_named_as_the_central(self):
        self.assertIn("remote-user", probe.describe_disconnect(0x200 + 0x13))

    def test_unknown_reason_is_not_guessed(self):
        self.assertEqual(probe.describe_disconnect(0x200 + 0x08), "unknown")


class FrameCollectorTest(unittest.TestCase):
    def test_a_frame_split_across_chunks_is_reassembled(self):
        collector = probe.FrameCollector()
        collector.on_notify(None, bytearray(b'{"t":"hel'))
        collector.on_notify(None, bytearray(b'lo"}'))
        collector.on_notify(None, bytearray(b"\n"))
        self.assertEqual(collector.frames, ['{"t":"hello"}'])

    def test_several_frames_in_one_chunk_are_split(self):
        collector = probe.FrameCollector()
        collector.on_notify(None, bytearray(b'{"t":"a"}\n{"t":"b"}\n'))
        self.assertEqual(collector.frames, ['{"t":"a"}', '{"t":"b"}'])

    def test_a_partial_tail_is_kept_for_the_next_chunk(self):
        collector = probe.FrameCollector()
        collector.on_notify(None, bytearray(b'{"t":"a"}\n{"t":"b'))
        self.assertEqual(collector.frames, ['{"t":"a"}'])
        collector.on_notify(None, bytearray(b'"}'))
        self.assertEqual(collector.frames, ['{"t":"a"}'])

    def test_hello_ack_is_detected(self):
        collector = probe.FrameCollector()
        collector.on_notify(None, bytearray(b'{"t":"hello_ack","d":{"short_id":"defc"}}\n'))
        self.assertTrue(collector.has_hello_ack())

    def test_a_hello_without_an_ack_is_not_an_ack(self):
        collector = probe.FrameCollector()
        collector.on_notify(None, bytearray(b'{"t":"hello"}\n'))
        self.assertFalse(collector.has_hello_ack())


class KeepaliveTest(unittest.TestCase):
    def test_a_ping_is_recorded_with_its_message_id(self):
        collector = probe.FrameCollector()
        collector.on_notify(None, bytearray(b'{"t":"ping","m":"00000002","d":{}}\n'))
        self.assertEqual(collector.ping_ids, ["00000002"])

    def test_several_pings_are_recorded_in_order(self):
        collector = probe.FrameCollector()
        collector.on_notify(None, bytearray(b'{"t":"ping","m":"00000002"}\n'))
        collector.on_notify(None, bytearray(b'{"t":"ping","m":"00000003"}\n'))
        self.assertEqual(collector.ping_ids, ["00000002", "00000003"])

    def test_a_pong_is_not_recorded_as_a_ping(self):
        collector = probe.FrameCollector()
        collector.on_notify(None, bytearray(b'{"t":"pong","m":"00000002"}\n'))
        self.assertEqual(collector.ping_ids, [])

    def test_a_malformed_frame_does_not_raise(self):
        collector = probe.FrameCollector()
        collector.on_notify(None, bytearray(b"not json\n"))
        self.assertEqual(collector.ping_ids, [])

    def test_the_pong_replies_to_the_ping_message_id(self):
        frame = json.loads(probe.build_pong("00000002").decode("utf-8"))
        self.assertEqual(frame["t"], "pong")
        self.assertEqual(frame["m"], "00000002")
        self.assertEqual(frame["v"], 1)


class BadgeLogTest(unittest.TestCase):
    def _log(self, text):
        log = probe.BadgeLog()
        log.append(text)
        return log

    def test_a_firmware_release_is_recognised(self):
        log = self._log(
            "W (1234) passport_link: session requested disconnect\n"
            "I (1234) NimBLE: terminate connection; conn_handle=1 hci_reason=19\n"
            "W (1234) passport_link: disconnected reason=534\n"
        )
        kinds = [event for event, _ in log.events()]
        self.assertIn("session-requested-disconnect", kinds)
        self.assertIn("terminate-connection", kinds)
        self.assertIn("disconnected", kinds)
        self.assertTrue(log.firmware_requested_disconnect())

    def test_the_disconnect_reason_names_the_local_host(self):
        log = self._log("passport_link: disconnected reason=534\n")
        detail = next(detail for event, detail in log.events() if event == "disconnected")
        self.assertIn("local-host", detail)

    def test_a_remote_release_is_not_attributed_to_the_badge(self):
        log = self._log("passport_link: disconnected reason=531\n")
        self.assertFalse(log.firmware_requested_disconnect())
        detail = next(detail for event, detail in log.events() if event == "disconnected")
        self.assertIn("remote-user", detail)

    def test_an_empty_log_has_no_events(self):
        self.assertEqual(self._log("").events(), [])

    def test_events_keep_log_order(self):
        log = self._log(
            "passport_link: connected, mtu=23\n"
            "passport_link: session requested disconnect\n"
            "passport_link: disconnected reason=534\n"
        )
        kinds = [event for event, _ in log.events()]
        self.assertEqual(kinds.index("connected"), 0)
        self.assertLess(kinds.index("session-requested-disconnect"), kinds.index("disconnected"))

    def test_starting_and_stopping_the_advertisement_are_separate_events(self):
        log = self._log(
            "NimBLE: GAP procedure initiated: stop advertising.\n"
            "passport_link: advertising as Passport-DEFC with service f037f70b\n"
        )
        kinds = [event for event, _ in log.events()]
        self.assertEqual(kinds, ["advertising-stopped", "advertising"])


if __name__ == "__main__":
    unittest.main()
