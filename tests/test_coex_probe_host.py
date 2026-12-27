#!/usr/bin/env python3
"""Host tests for the coexistence probe host tool's parsing logic.

The tool turns the badge's serial log into a measurement, so the parsing has
to be exact: a misread stage name or a missing baseline would turn a real
measurement into a fabricated one. These tests pin that behaviour.

Run with:
    python tests/test_coex_probe_host.py
"""

from __future__ import annotations

import contextlib
import io
import os
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "tools"))

from coex_probe_host import (  # noqa: E402
    BadgeLog,
    FrameCollector,
    STAGE_ORDER,
    badge_verdict,
    build_hello,
    build_pong,
    collect_samples,
    link_events,
    main,
    parse_sample,
    probe_result,
    ready_marker,
    run_passed,
    stage_deltas,
    traffic_lines,
)

SAMPLE_LINE = (
    "I (1234) coex_probe: sample stage=ble_only free_heap=140000 "
    "min_free_heap=130000 ble=1 tx_ok=0 tx_fail=0 rx=0"
)


class HelloFrameTest(unittest.TestCase):
    def test_frame_is_newline_terminated(self):
        frame = build_hello("coex-host")
        self.assertTrue(frame.endswith(b"\n"))
        self.assertEqual(frame.count(b"\n"), 1)

    def test_frame_carries_protocol_version_and_tag(self):
        import json

        parsed = json.loads(build_hello("coex-host"))
        self.assertEqual(parsed["v"], 1)
        self.assertEqual(parsed["t"], "hello")
        self.assertEqual(parsed["d"]["client"], "coex-host")

    def test_pong_replies_to_the_ping_id(self):
        import json

        parsed = json.loads(build_pong("0000002a"))
        self.assertEqual(parsed["t"], "pong")
        self.assertEqual(parsed["m"], "0000002a")


class CollectorTest(unittest.TestCase):
    def test_reassembles_a_frame_split_across_chunks(self):
        collector = FrameCollector()
        collector.on_notify(None, bytearray(b'{"t":"ping",'))
        collector.on_notify(None, bytearray(b'"m":"00000001"}\n'))
        self.assertEqual(len(collector.frames), 1)
        self.assertEqual(collector.ping_ids, ["00000001"])

    def test_handles_several_frames_in_one_chunk(self):
        collector = FrameCollector()
        collector.on_notify(None, bytearray(b'{"t":"a"}\n{"t":"b"}\n'))
        self.assertEqual(len(collector.frames), 2)

    def test_keeps_a_partial_tail_for_the_next_chunk(self):
        collector = FrameCollector()
        collector.on_notify(None, bytearray(b'{"t":"a"}\n{"t":"par'))
        self.assertEqual(len(collector.frames), 1)
        collector.on_notify(None, bytearray(b'tial"}\n'))
        self.assertEqual(len(collector.frames), 2)

    def test_recognises_the_hello_ack(self):
        collector = FrameCollector()
        collector.on_notify(None, bytearray(b'{"v":1,"t":"hello_ack"}\n'))
        self.assertTrue(collector.has_hello_ack())

    def test_pong_is_not_tracked_as_a_ping(self):
        collector = FrameCollector()
        collector.on_notify(None, bytearray(b'{"v":1,"t":"pong","m":"1"}\n'))
        self.assertEqual(collector.ping_ids, [])

    def test_malformed_frame_does_not_raise(self):
        collector = FrameCollector()
        collector.on_notify(None, bytearray(b"not json\n"))
        self.assertEqual(collector.ping_ids, [])


class SampleParsingTest(unittest.TestCase):
    def test_parses_a_sample_line(self):
        parsed = parse_sample(SAMPLE_LINE)
        self.assertIsNotNone(parsed)
        self.assertEqual(parsed["stage"], "ble_only")
        self.assertEqual(parsed["free_heap"], 140000)
        self.assertEqual(parsed["min_free_heap"], 130000)
        self.assertEqual(parsed["ble"], 1)
        self.assertEqual(parsed["tx_ok"], 0)

    def test_ignores_a_line_that_is_not_a_sample(self):
        self.assertIsNone(parse_sample("I (1) passport_link: connected, mtu=247"))

    def test_ignores_a_line_without_a_stage(self):
        self.assertIsNone(parse_sample("I (1) coex_probe: sample free_heap=100"))

    def test_a_line_split_across_serial_chunks_is_still_parsed(self):
        # The serial reader appends whatever each read returned, so one line can
        # straddle two chunks. Parsing each chunk on its own truncates the line
        # and loses the heap value, which would silently drop the sample.
        log = BadgeLog()
        log.append("I (1) coex_probe: sample stage=ble_only free_heap=14")
        log.append("0000 min_free_heap=130000 ble=1 tx_ok=0 tx_fail=0 rx=0\n")
        samples = collect_samples(log)
        self.assertEqual(len(samples), 1)
        self.assertEqual(samples[0]["free_heap"], 140000)

    def test_a_result_line_split_across_serial_chunks_is_still_read(self):
        log = BadgeLog()
        log.append("E (1) coex_probe: probe_result=unmeasurable stage=wifi_up rea")
        log.append("son=ESP_ERR_NO_MEM free_heap=19896\n")
        self.assertIn("ESP_ERR_NO_MEM", probe_result(log))


class BadgeLogTest(unittest.TestCase):
    def test_collects_samples_in_log_order(self):
        log = BadgeLog()
        log.append(SAMPLE_LINE + "\n")
        log.append(
            "I (1) coex_probe: sample stage=wifi_up free_heap=100000 "
            "min_free_heap=95000 ble=1 tx_ok=0 tx_fail=0 rx=0\n"
        )
        stages = [s["stage"] for s in collect_samples(log)]
        self.assertEqual(stages, ["ble_only", "wifi_up"])

    def test_reads_the_badge_verdict(self):
        log = BadgeLog()
        log.append("I (1) coex_probe: verdict=fits wifi_delta=42000 now_delta=2000\n")
        self.assertEqual(badge_verdict(log), "fits")

    def test_verdict_is_none_when_not_reported(self):
        log = BadgeLog()
        log.append(SAMPLE_LINE + "\n")
        self.assertIsNone(badge_verdict(log))

    def test_reads_an_unmeasurable_probe_result(self):
        # The badge reports "the Wi-Fi stack does not fit" as its own result.
        # That is an answer, not a missing measurement, so the tool must be
        # able to tell the two apart.
        log = BadgeLog()
        log.append(
            "E (1) coex_probe: probe_result=unmeasurable stage=wifi_up "
            "reason=ESP_ERR_NO_MEM free_heap=37156\n"
        )
        self.assertIn("unmeasurable", probe_result(log))
        self.assertIn("ESP_ERR_NO_MEM", probe_result(log))

    def test_reads_a_measured_probe_result(self):
        log = BadgeLog()
        log.append("I (1) coex_probe: probe_result=measured verdict=does_not_fit\n")
        self.assertEqual(probe_result(log), "measured verdict=does_not_fit")

    def test_probe_result_is_none_when_not_reported(self):
        log = BadgeLog()
        log.append(SAMPLE_LINE + "\n")
        self.assertIsNone(probe_result(log))

    def test_collects_link_events(self):
        # The firmware logs "session requested disconnect" before the GAP
        # disconnect event, because the release is requested first and the
        # controller confirms it afterwards.
        log = BadgeLog()
        log.append("I (1) passport_link: connected, mtu=247\n")
        log.append("I (2) passport_link: session requested disconnect\n")
        log.append("I (3) passport_link: disconnected reason=534\n")
        self.assertEqual(link_events(log), ["connected", "firmware-released", "disconnected"])

    def test_collects_traffic_lines(self):
        log = BadgeLog()
        log.append("I (1) coex_probe: traffic t=5000/60000 ms free_heap=98000\n")
        self.assertEqual(len(traffic_lines(log)), 1)


class StageDeltaTest(unittest.TestCase):
    def _samples(self, values):
        return [
            {"stage": stage, "free_heap": value}
            for stage, value in zip(STAGE_ORDER, values)
        ]

    def test_delta_is_measured_from_the_baseline(self):
        samples = self._samples([140000, 100000, 99000, 98000])
        deltas = stage_deltas(samples)
        self.assertEqual(deltas["wifi_up"], 40000)
        self.assertEqual(deltas["now_up"], 1000)
        self.assertEqual(deltas["traffic"], 1000)

    def test_missing_baseline_yields_no_deltas(self):
        """No baseline means no attributable delta, not a fabricated zero."""
        samples = [{"stage": "wifi_up", "free_heap": 100000}]
        self.assertEqual(stage_deltas(samples), {})

    def test_missing_middle_stage_is_skipped(self):
        samples = [
            {"stage": "ble_only", "free_heap": 140000},
            {"stage": "traffic", "free_heap": 98000},
        ]
        deltas = stage_deltas(samples)
        self.assertNotIn("wifi_up", deltas)
        self.assertEqual(deltas["traffic"], 42000)

    def test_samples_without_heap_are_ignored(self):
        samples = [{"stage": "ble_only"}, {"stage": "traffic", "free_heap": 1}]
        self.assertEqual(stage_deltas(samples), {})


class ReadinessMarkerTest(unittest.TestCase):
    def test_the_normal_build_waits_for_the_advertisement(self):
        # The advertisement is the earliest sign that the reset finished; the
        # probe only starts once the badge is up.
        self.assertEqual(ready_marker(False), "advertising as")

    def test_the_ble_disabled_build_waits_for_the_probe_to_start(self):
        # That build never advertises, so waiting for the advertisement would
        # time out on a badge that is perfectly healthy.
        self.assertEqual(ready_marker(True), "coex_probe: probe start")


class RunVerdictTest(unittest.TestCase):
    def test_a_reported_result_passes_the_run(self):
        self.assertTrue(run_passed(True, False, "measured verdict=fits", False))

    def test_an_unmeasurable_result_still_passes_the_run(self):
        # "The Wi-Fi stack does not fit" is the answer this tool went looking
        # for. Reporting it is a successful run, not a failed one.
        self.assertTrue(
            run_passed(True, False, "unmeasurable stage=wifi_up reason=ESP_ERR_NO_MEM", False)
        )

    def test_a_run_that_reported_nothing_does_not_pass(self):
        self.assertFalse(run_passed(True, False, None, False))

    def test_a_dropped_link_does_not_pass(self):
        self.assertFalse(run_passed(True, True, "measured verdict=fits", False))

    def test_the_central_mode_needs_the_hello_ack(self):
        self.assertFalse(run_passed(False, False, "measured verdict=fits", False))

    def test_the_no_central_mode_does_not_need_the_hello_ack(self):
        # There is no central in that mode, so the badge's own result line is
        # the only evidence there is.
        self.assertTrue(run_passed(False, False, "measured verdict=fits", True))

    def test_the_no_central_mode_still_needs_a_result(self):
        self.assertFalse(run_passed(False, False, None, True))


class CommandLineTest(unittest.TestCase):
    def test_no_central_needs_the_serial_log(self):
        # Without the serial log the BLE-disabled badge reports nothing at
        # all, so the mode would silently measure nothing.
        stderr = io.StringIO()
        with contextlib.redirect_stderr(stderr):
            with self.assertRaises(SystemExit) as ctx:
                main(["--no-central", "--no-serial"])
        self.assertEqual(ctx.exception.code, 2)
        self.assertIn("--no-central needs the serial log", stderr.getvalue())


if __name__ == "__main__":
    unittest.main(verbosity=2)
