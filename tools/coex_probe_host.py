#!/usr/bin/env python3
"""coex_probe_host — measure ESP-NOW and NimBLE coexistence on the badge.

The badge's own firmware runs the coexistence probe (`components/coex_probe`):
it waits for a BLE connection, samples the heap at four stages, then keeps
ESP-NOW traffic running for a minute. This host-side tool is the other half:
it plays the BLE central so the baseline and the experiment share one link,
and it reads the badge's serial log to recover the samples.

Why a central is needed at all: the probe's baseline is "NimBLE connected,
Wi-Fi not started yet". Measuring that with no connection would compare a
linked stack against an unlinked one and overstate the Wi-Fi cost. Holding
one link across the whole run makes the delta attributable to Wi-Fi alone.

The `--no-central` mode covers the other variant of the experiment, where the
firmware is built with BLE switched off entirely ("close BLE during the
game"). That badge never advertises, so there is nothing to connect to: the
tool resets it, watches the serial log until the probe finishes, and reports
the badge's own result. Without that mode the tool would sit on a badge that
can never be found, and the measurement would look like a missing badge.

The device-link protocol handling is not duplicated here: the frame helpers,
the collector, and the serial reader come from `tools/ble_link_probe.py`, so
both probes speak the same wire protocol by construction.

Requires bleak and pyserial:
    pip install bleak pyserial

Examples:
    python tools/coex_probe_host.py --port COM3 --hold 150
    python tools/coex_probe_host.py --port COM3 --no-serial
    python tools/coex_probe_host.py --port COM3 --no-central --hold 100

Exit code 0 when the badge kept the link and reported a verdict, 1 when the
link dropped or the badge was never found, 2 when a dependency is missing.
"""

from __future__ import annotations

import argparse
import asyncio
import json
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from ble_link_probe import (  # noqa: E402
    RX_CHAR_UUID,
    TX_CHAR_UUID,
    BadgeLog,
    FrameCollector,
    SerialReader,
    build_hello,
    build_pong,
)

STAGE_ORDER = ("ble_only", "wifi_up", "now_up", "traffic")


def log_lines(log: BadgeLog) -> list[str]:
    """Return the badge log as whole lines.

    The serial reader appends whatever each read returned, so one line can be
    split across two chunks. Splitting each chunk on its own truncates such a
    line and drops its trailing fields; joining first keeps the lines whole.
    """
    return "".join(log.snapshot()).splitlines()


def parse_sample(line: str) -> dict | None:
    """Parse one `sample stage=... free_heap=...` line, or return None."""
    if "coex_probe: sample stage=" not in line:
        return None
    fields: dict[str, str] = {}
    for token in line.split():
        if "=" not in token:
            continue
        key, _, value = token.partition("=")
        fields[key] = value
    stage = fields.get("stage")
    if stage is None:
        return None
    parsed: dict = {"stage": stage}
    for key in ("free_heap", "min_free_heap", "tx_ok", "tx_fail", "rx"):
        if key in fields:
            try:
                parsed[key] = int(fields[key])
            except ValueError:
                pass
    if "ble" in fields:
        try:
            parsed["ble"] = int(fields["ble"])
        except ValueError:
            pass
    return parsed


def stage_deltas(samples: list[dict]) -> dict[str, int]:
    """Return the heap consumed between consecutive stages.

    The baseline stage is where the delta is measured from, so a missing
    baseline yields no deltas rather than a fabricated zero.
    """
    by_stage = {s.get("stage"): s for s in samples if "free_heap" in s}
    deltas: dict[str, int] = {}
    baseline = by_stage.get("ble_only")
    if baseline is None:
        return deltas
    previous = baseline["free_heap"]
    for stage in STAGE_ORDER[1:]:
        sample = by_stage.get(stage)
        if sample is None:
            continue
        deltas[stage] = previous - sample["free_heap"]
        previous = sample["free_heap"]
    return deltas


def collect_samples(log: BadgeLog) -> list[dict]:
    """Return the coexistence samples the badge logged, in log order."""
    found: list[dict] = []
    for line in log_lines(log):
        parsed = parse_sample(line)
        if parsed is not None:
            found.append(parsed)
    return found


def badge_verdict(log: BadgeLog) -> str | None:
    """Return the badge's own verdict, if it logged one."""
    for line in log_lines(log):
        if "coex_probe: verdict=" in line:
            return line.split("verdict=", 1)[1].strip().split()[0]
    return None


def probe_result(log: BadgeLog) -> str | None:
    """Return the badge's machine-readable result line, if it logged one.

    The badge prints `probe_result=unmeasurable stage=... reason=...` when the
    probe could not even start the Wi-Fi stack, and `probe_result=measured
    verdict=...` when it completed. Either way the run produced an answer, so
    the tool reports it rather than treating it as a missing verdict.
    """
    for line in log_lines(log):
        if "coex_probe: probe_result=" in line:
            return line.split("probe_result=", 1)[1].strip()
    return None


def traffic_lines(log: BadgeLog) -> list[str]:
    """Return the per-sample traffic lines."""
    found: list[str] = []
    for line in log_lines(log):
        if "coex_probe: traffic t=" in line:
            found.append(line.strip())
    return found


def link_events(log: BadgeLog) -> list[str]:
    """Return the badge's BLE link events, in log order.

    The firmware logs "session requested disconnect" before the GAP
    disconnect event, because the release is requested first and the
    controller confirms it afterwards.
    """
    events: list[str] = []
    for line in log_lines(log):
        if "connected, mtu=" in line:
            events.append("connected")
        elif "session requested disconnect" in line:
            events.append("firmware-released")
        elif "disconnected reason=" in line:
            events.append("disconnected")
    return events


def ready_marker(no_central: bool) -> str:
    """Return the log line that means "this boot is the one being measured".

    The normal build advertises over BLE, so the advertisement is the earliest
    reliable sign that the reset finished. The BLE-disabled build never
    advertises, so its readiness marker is the probe's own start line.
    """
    return "coex_probe: probe start" if no_central else "advertising as"


def run_passed(acked: bool, dropped: bool, result: str | None, no_central: bool) -> bool:
    """Decide whether the run produced a trustworthy answer.

    "PASS" means the measurement is valid, not that coexistence works.
    "measured" and "unmeasurable" are both answers: the second one says the
    configuration could not even start the Wi-Fi stack, which is exactly the
    kind of finding this tool exists to produce. A run that reports nothing
    has produced no answer and does not pass.
    """
    if result is None:
        return False
    if dropped:
        return False
    if no_central:
        # No link to hold in this mode, so the badge's result line is the only
        # evidence there is.
        return True
    return acked


async def _write_frame(client, payload: bytes) -> None:
    for offset in range(0, len(payload), 20):
        await client.write_gatt_char(
            RX_CHAR_UUID, payload[offset : offset + 20], response=True
        )
        await asyncio.sleep(0.03)


async def _central(addr, hold_s: float, report: list) -> bool:
    """Connect, say hello, then hold the link open answering the badge's pings."""
    try:
        from bleak import BleakClient
    except ImportError:
        raise SystemExit("bleak not installed: pip install bleak")

    collector = FrameCollector()
    try:
        async with BleakClient(addr, timeout=20) as client:
            report.append(("connected", time.monotonic()))
            await client.start_notify(TX_CHAR_UUID, collector.on_notify)
            await _write_frame(client, build_hello("coex-host"))
            deadline = time.monotonic() + 6
            while time.monotonic() < deadline and not collector.has_hello_ack():
                await asyncio.sleep(0.15)
            acked = collector.has_hello_ack()
            report.append(("hello_ack" if acked else "no_ack", time.monotonic()))
            if hold_s:
                until = time.monotonic() + hold_s
                answered = 0
                while time.monotonic() < until:
                    await asyncio.sleep(0.2)
                    while answered < len(collector.ping_ids):
                        await _write_frame(client, build_pong(collector.ping_ids[answered]))
                        answered += 1
            report.append(("released", time.monotonic()))
            return acked
    except (Exception, asyncio.CancelledError) as exc:  # noqa: BLE001 - a failed attempt is a result
        report.append(("error:%s" % type(exc).__name__, time.monotonic()))
        return False


async def _main(args) -> int:
    try:
        from bleak import BleakScanner
    except ImportError:
        print("bleak not installed: pip install bleak", file=sys.stderr)
        return 2

    if args.serial:
        reader = SerialReader(args.port)
        reader.start()
        # The badge log IS the reader's buffer. Point at it, or the summary
        # below reads an empty log and reports "not reported" for everything.
        args.badge_log = reader.log
        await asyncio.sleep(0.6)
        if reader.error:
            print("serial log unavailable (%s); continuing without it" % reader.error)
            args.serial = False
    else:
        args.badge_log = BadgeLog()
        reader = None

    if reader is not None:
        # The serial reader pulses DTR/RTS, which resets the badge. Wait for the
        # post-reset advertisement before scanning: scanning too early can find
        # the badge that is about to disappear, and the probe's baseline sample
        # has to be taken on the same boot as the measurement.
        #
        # The BLE-disabled build never advertises, so there the readiness marker
        # is the probe's own start line instead. Either marker means "this boot
        # is the one being measured".
        marker = ready_marker(args.no_central)
        deadline = time.monotonic() + args.boot_timeout
        while time.monotonic() < deadline:
            if any(marker in line for line in log_lines(reader.log)):
                break
            await asyncio.sleep(0.2)
        else:
            print(
                "badge did not become ready after the reset (%r)" % marker,
                file=sys.stderr,
            )
            reader.stop()
            return 1

    report: list = []
    acked = False
    try:
        if args.no_central:
            # The BLE-disabled build never advertises and has no connectable
            # GATT server, so there is no central to play. The badge runs the
            # probe on its own; the tool's job is to reset it and stay on the
            # log until the probe reports a result.
            if reader is None or not args.serial:
                print(
                    "no-central mode needs the serial log: it is the only channel "
                    "the BLE-disabled badge reports on",
                    file=sys.stderr,
                )
                return 2
            print(
                "no-central mode: the badge runs the probe on its own; "
                "watching the log for up to %ds\n" % args.hold
            )
            deadline = time.monotonic() + args.hold
            while time.monotonic() < deadline:
                if probe_result(reader.log) is not None:
                    break
                await asyncio.sleep(0.5)
            report.append(("watched", time.monotonic()))
        else:
            device = await BleakScanner.find_device_by_name(args.name, timeout=args.timeout)
            if device is None:
                print("badge not found: %r" % args.name, file=sys.stderr)
                return 1
            print("badge: %s %s" % (device.address, args.name))
            print("holding the link for %ds; the badge probes coexistence meanwhile\n" % args.hold)

            for attempt in range(1, args.attempts + 1):
                try:
                    acked = await _central(device.address, args.hold, report)
                except (Exception, asyncio.CancelledError) as exc:  # noqa: BLE001
                    report.append(("error:%s" % type(exc).__name__, time.monotonic()))
                    acked = False
                if acked or attempt == args.attempts:
                    break
                print("  attempt %d did not complete; retrying in %.1fs" % (attempt, args.retry_delay))
                await asyncio.sleep(args.retry_delay)
    finally:
        if reader is not None:
            reader.stop()

    print("=== %s ===" % ("watch timeline" if args.no_central else "link timeline"))
    base = report[0][1] if report else time.monotonic()
    for kind, when in report:
        print("  t+%6.2fs  %s" % (when - base, kind))

    samples: list[dict] = []
    result = probe_result(args.badge_log)
    if args.serial:
        samples = collect_samples(args.badge_log)

        print("\n=== badge coexistence samples ===")
        for sample in samples:
            print("  %s" % json.dumps(sample, sort_keys=True))

        print("\n=== heap consumed per stage (bytes) ===")
        for stage, delta in stage_deltas(samples).items():
            print("  %-10s %d" % (stage, delta))

        print("\n=== traffic samples ===")
        for line in traffic_lines(args.badge_log):
            print("  %s" % line)

        print("\n=== badge link events ===")
        for event in link_events(args.badge_log):
            print("  %s" % event)

        print("\n=== badge probe log lines ===")
        for line in log_lines(args.badge_log):
            if "coex_probe" in line:
                print("  %s" % line.strip())

        verdict = badge_verdict(args.badge_log)
        print("\n=== badge verdict ===")
        print("  %s" % (verdict if verdict else "not reported"))

        print("\n=== badge probe result ===")
        print("  %s" % (result if result else "not reported"))

    dropped = any(event == "disconnected" for event in link_events(args.badge_log))
    ok = run_passed(acked, dropped, result, args.no_central)
    print("\nRESULT: %s" % ("PASS" if ok else "FAIL"))
    if result:
        print("PROBE: %s" % result)
    return 0 if ok else 1


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Measure ESP-NOW/NimBLE coexistence on the AI Passport badge"
    )
    parser.add_argument("--name", default="Passport-DEFC", help="advertised badge name")
    parser.add_argument("--port", default="COM3", help="badge serial port for the log")
    parser.add_argument("--no-serial", action="store_true", help="do not read the serial log")
    parser.add_argument(
        "--no-central",
        action="store_true",
        help="do not connect: for the BLE-disabled build, which never advertises",
    )
    parser.add_argument(
        "--hold",
        type=float,
        default=150.0,
        help="seconds to hold the BLE link; must cover the badge's whole probe run",
    )
    parser.add_argument("--timeout", type=float, default=15.0, help="scan timeout seconds")
    parser.add_argument(
        "--boot-timeout",
        type=float,
        default=30.0,
        help="seconds to wait for the badge to advertise again after the reset",
    )
    parser.add_argument(
        "--attempts",
        type=int,
        default=3,
        help="how many times to try the central link before giving up",
    )
    parser.add_argument(
        "--retry-delay",
        type=float,
        default=2.0,
        help="seconds to wait between connection attempts",
    )
    args = parser.parse_args(argv)
    args.serial = not args.no_serial
    if args.no_central and not args.serial:
        parser.error("--no-central needs the serial log; drop --no-serial")
    return asyncio.run(_main(args))


if __name__ == "__main__":
    raise SystemExit(main())
