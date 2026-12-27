#!/usr/bin/env python3
"""ble_link_probe — measure what the badge does when BLE centrals compete.

The badge firmware keeps a single GATT connection handle and a single link
session, so raising `CONFIG_BT_NIMBLE_MAX_CONNECTIONS` does not by itself
buy a second connection. This probe measures the observed behaviour instead
of assuming it, and separates two very different situations:

* `--mode contention`: a second central connects while the first one is still
  alive. The question is whether the first one is dropped by the controller
  (the link layer refuses the newcomer) or by the firmware (the badge decides
  to release the incumbent).
* `--mode handover`: the first central disconnects, then the second one
  connects. This is the release-then-acquire order the three-layer role
  contract requires, so it is the mode that has to succeed.

The badge's own serial log is captured in parallel and classified, because
the disconnect reason on the wire does not say who asked for it.

Requires bleak and (for the serial log) pyserial:
    pip install bleak pyserial

Examples:
    python tools/ble_link_probe.py --mode handover --rounds 6
    python tools/ble_link_probe.py --mode contention --port COM3
    python tools/ble_link_probe.py --mode contention --no-serial

Exit code 0 if the selected mode succeeded, 1 if it failed, 2 if a
dependency is missing.
"""

from __future__ import annotations

import argparse
import asyncio
import json
import sys
import threading
import time

# D-class protocol constants; must match components/device_link/include/device_link_uuids.h
SERVICE_UUID = "f037f70b-31a1-4734-864f-bf17913f39bc"
RX_CHAR_UUID = "0c289b39-d3e3-46e2-99e0-a8f1f5a0d555"
TX_CHAR_UUID = "02536e6f-96a2-4efb-91ae-d133d27a084e"

LINK_PROTO_VERSION = 1
CHUNK = 20
TERMINATOR = 0x0A
MAX_FRAME_BYTES = 1024

# BLE_HS_ERR_HCI_BASE is 0x200 in NimBLE, so a disconnect reason of 534 is
# HCI reason 0x16 ("connection terminated by local host") and 531 is HCI
# reason 0x13 ("remote user terminated connection").
HCI_ERR_BASE = 0x200
HCI_REASON_LOCAL_HOST = 0x16
HCI_REASON_REMOTE_USER = 0x13


def build_hello(client_tag: str) -> bytes:
    frame = {
        "v": LINK_PROTO_VERSION,
        "t": "hello",
        "m": "00000001",
        "d": {"proto": [LINK_PROTO_VERSION], "client": client_tag},
    }
    return (json.dumps(frame, separators=(",", ":")) + "\n").encode("utf-8")


def hci_reason_of(disconnect_reason: int) -> int:
    """Map a NimBLE disconnect reason back to the raw HCI reason code."""
    if disconnect_reason < HCI_ERR_BASE:
        return disconnect_reason
    return disconnect_reason - HCI_ERR_BASE


def describe_disconnect(reason: int) -> str:
    """Name the party that asked for a disconnect, as far as the code allows."""
    hci = hci_reason_of(reason)
    if hci == HCI_REASON_LOCAL_HOST:
        return "local-host (the badge asked for it)"
    if hci == HCI_REASON_REMOTE_USER:
        return "remote-user (the central asked for it)"
    return "unknown"


class FrameCollector:
    """Reassemble newline-terminated frames from a notification stream.

    The badge sends `ping` frames as a keepalive and drops the link when
    three of them go unanswered, so the collector also tracks the pings that
    need a `pong` back.
    """

    def __init__(self) -> None:
        self.buf = bytearray()
        self.frames: list[str] = []
        self.ping_ids: list[str] = []

    def on_notify(self, _char, data: bytearray) -> None:
        self.buf.extend(data)
        while TERMINATOR in self.buf:
            idx = self.buf.index(TERMINATOR)
            frame = bytes(self.buf[:idx]).decode("utf-8", "replace")
            if frame:
                self.frames.append(frame)
                self._track_ping(frame)
            del self.buf[: idx + 1]

    def _track_ping(self, frame: str) -> None:
        try:
            parsed = json.loads(frame)
        except ValueError:
            return
        if parsed.get("t") != "ping":
            return
        message_id = parsed.get("m")
        if isinstance(message_id, str):
            self.ping_ids.append(message_id)

    def has_hello_ack(self) -> bool:
        return any('"t":"hello_ack"' in f for f in self.frames)


def build_pong(reply_to: str) -> bytes:
    frame = {
        "v": LINK_PROTO_VERSION,
        "t": "pong",
        "m": reply_to,
        "d": {},
    }
    return (json.dumps(frame, separators=(",", ":")) + "\n").encode("utf-8")


class BadgeLog:
    """Classify the badge's serial log into the events that matter here."""

    def __init__(self) -> None:
        self.lines: list[str] = []
        self._lock = threading.Lock()

    def append(self, text: str) -> None:
        with self._lock:
            self.lines.append(text)

    def snapshot(self) -> list[str]:
        with self._lock:
            return list(self.lines)

    def events(self) -> list[tuple[str, str]]:
        """Return (event, detail) pairs in log order."""
        found: list[tuple[str, str]] = []
        for line in self.snapshot():
            for line_text in line.splitlines():
                if "session requested disconnect" in line_text:
                    found.append(("session-requested-disconnect", line_text.strip()))
                elif "terminate connection" in line_text:
                    found.append(("terminate-connection", line_text.strip()))
                elif "disconnected reason=" in line_text:
                    reason = _extract_int(line_text, "disconnected reason=")
                    detail = line_text.strip()
                    if reason is not None:
                        detail = f"{detail} [{describe_disconnect(reason)}]"
                    found.append(("disconnected", detail))
                elif "connected, mtu=" in line_text:
                    found.append(("connected", line_text.strip()))
                elif "advertising as" in line_text:
                    found.append(("advertising", line_text.strip()))
                elif "stop advertising" in line_text:
                    found.append(("advertising-stopped", line_text.strip()))
        return found

    def firmware_requested_disconnect(self) -> bool:
        """True when the badge itself asked to drop the connection."""
        return any(e == "session-requested-disconnect" for e, _ in self.events())


def _extract_int(text: str, marker: str) -> int | None:
    tail = text.split(marker, 1)[1].strip()
    digits = ""
    for char in tail:
        if char.isdigit():
            digits += char
        else:
            break
    return int(digits) if digits else None


class SerialReader:
    """Read the badge's serial log in the background."""

    def __init__(self, port: str, baud: int = 115200) -> None:
        self.port = port
        self.baud = baud
        self.log = BadgeLog()
        self._stop = threading.Event()
        self._thread: threading.Thread | None = None
        self.error: str | None = None

    def start(self) -> None:
        self._thread = threading.Thread(target=self._run, daemon=True)
        self._thread.start()

    def _run(self) -> None:
        try:
            import serial
        except ImportError:
            self.error = "pyserial not installed: pip install pyserial"
            return
        try:
            handle = serial.Serial(self.port, self.baud, timeout=0.3)
        except Exception as exc:  # noqa: BLE001 - report any open failure
            self.error = f"{type(exc).__name__}: {exc}"
            return
        try:
            # Pulse DTR/RTS so the badge replays its boot log.
            handle.dtr = False
            handle.rts = True
            time.sleep(0.15)
            handle.rts = False
        except Exception:
            pass
        while not self._stop.is_set():
            try:
                data = handle.read(1024)
            except Exception:
                break
            if data:
                self.log.append(data.decode("utf-8", "replace"))
        try:
            handle.close()
        except Exception:
            pass

    def stop(self) -> None:
        self._stop.set()
        if self._thread is not None:
            self._thread.join(timeout=1.0)


async def _write_frame(client, payload: bytes) -> None:
    for offset in range(0, len(payload), CHUNK):
        await client.write_gatt_char(
            RX_CHAR_UUID, payload[offset : offset + CHUNK], response=True
        )
        await asyncio.sleep(0.03)


async def _central(addr, tag: str, hold_s: float, report: list, answer_pings: bool = True) -> bool:
    """Run one GATT central: connect, subscribe, say hello, wait for the ack.

    While the link is held open the central answers the badge's keepalive
    pings. A central that stays silent is dropped by the badge after three
    missed pings, which is a different failure from the one this probe
    measures, so the pongs have to be sent for a hold to be meaningful.
    """
    try:
        from bleak import BleakClient
    except ImportError:
        raise SystemExit("bleak not installed: pip install bleak")

    collector = FrameCollector()
    try:
        async with BleakClient(addr, timeout=20) as client:
            report.append(("connected", tag, time.monotonic()))
            await client.start_notify(TX_CHAR_UUID, collector.on_notify)
            await _write_frame(client, build_hello(tag))
            deadline = time.monotonic() + 6
            while time.monotonic() < deadline and not collector.has_hello_ack():
                await asyncio.sleep(0.15)
            acked = collector.has_hello_ack()
            report.append(("hello_ack" if acked else "no_ack", tag, time.monotonic()))
            if hold_s:
                until = time.monotonic() + hold_s
                answered = 0
                while time.monotonic() < until:
                    await asyncio.sleep(0.2)
                    if not answer_pings:
                        continue
                    while answered < len(collector.ping_ids):
                        await _write_frame(client, build_pong(collector.ping_ids[answered]))
                        answered += 1
            return acked
    except Exception as exc:  # noqa: BLE001 - a failed attempt is a result
        report.append(("error:%s" % type(exc).__name__, tag, time.monotonic()))
        return False


async def _run_keepalive(args, addr) -> int:
    """Hold one link open and see whether the badge keeps it.

    The badge sends a `ping` every 10 s and drops the link once three of
    them go unanswered, so a central that never replies loses the link at
    around 40 s. That is a keepalive failure, not a contention failure, and
    the two have to be measured apart.
    """
    report: list = []
    print("=== A connects and holds %ds (pongs %s) ===" % (
        args.hold, "answered" if not args.silent else "NOT answered"))
    acked = await _central(addr, "A", args.hold, report, answer_pings=not args.silent)
    held = not any(kind.startswith("error") for kind, _, _ in report)
    return _finish(args, report, acked and held)


async def _run_contention(args, addr) -> int:
    """A second central arrives while the first one is still connected."""
    report: list = []
    print("=== A connects alone and holds %ds ===" % args.hold)
    task_a = asyncio.create_task(
        _central(addr, "A", args.hold, report, answer_pings=not args.silent)
    )
    await asyncio.sleep(args.delay)

    print("=== B connects while A is still alive ===")
    await _central(addr, "B", 3, report, answer_pings=not args.silent)

    a_ok = await task_a
    return _finish(args, report, a_ok)


async def _run_handover(args, addr) -> int:
    """Release then acquire, in the order the contract requires."""
    report: list = []
    print("=== handover: %d rounds of A then B, sequential ===" % args.rounds)
    successes = 0
    attempts = 0
    for index in range(1, args.rounds + 1):
        print(" round %d" % index)
        for tag in ("A", "B"):
            attempts += 1
            if await _central(addr, tag, 0, report, answer_pings=not args.silent):
                successes += 1
            else:
                print("  %s failed" % tag)
            await asyncio.sleep(args.gap)
    print("\nhandover handshakes: %d/%d succeeded" % (successes, attempts))
    return _finish(args, report, successes == attempts)


def _finish(args, report: list, ok: bool) -> int:
    print("\n=== event timeline ===")
    base = report[0][2] if report else time.monotonic()
    for kind, tag, when in report:
        print("  t+%5.2fs  %-12s %s" % (when - base, tag, kind))

    if args.serial:
        print("\n=== badge serial log ===")
        for line in args.badge_log.snapshot():
            for piece in line.splitlines():
                print("  ", piece)
        print("\n=== classified badge events ===")
        for event, detail in args.badge_log.events():
            print("  %-28s %s" % (event, detail))
        if args.badge_log.firmware_requested_disconnect():
            print(
                "\n  NOTE: the badge asked for the disconnect itself, so this is a "
                "firmware-side release, not a controller refusal."
            )

    print("\nRESULT: %s" % ("PASS" if ok else "FAIL"))
    return 0 if ok else 1


async def _main(args) -> int:
    try:
        from bleak import BleakScanner
    except ImportError:
        print("bleak not installed: pip install bleak", file=sys.stderr)
        return 2

    if args.serial:
        args.badge_log = BadgeLog()
        reader = SerialReader(args.port)
        reader.start()
        args.badge_log = reader.log
        await asyncio.sleep(0.6)
        if reader.error:
            print("serial log unavailable (%s); continuing without it" % reader.error)
            args.serial = False
    else:
        args.badge_log = BadgeLog()
        reader = None

    try:
        device = await BleakScanner.find_device_by_name(args.name, timeout=args.timeout)
        if device is None:
            print("badge not found: %r" % args.name, file=sys.stderr)
            return 1
        print("badge: %s %s" % (device.address, args.name))
        print("firmware connection limit is whatever the flashed build carries\n")

        if args.mode == "contention":
            code = await _run_contention(args, device.address)
        elif args.mode == "handover":
            code = await _run_handover(args, device.address)
        else:
            code = await _run_keepalive(args, device.address)
    finally:
        if reader is not None:
            reader.stop()
    return code


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="BLE link probe for the AI Passport badge")
    parser.add_argument(
        "--mode",
        choices=("contention", "handover", "keepalive"),
        default="handover",
        help="contention: a second central arrives while the first is alive; "
        "handover: the first leaves before the second arrives; "
        "keepalive: hold one link open and see whether the badge keeps it",
    )
    parser.add_argument("--name", default="Passport-DEFC", help="advertised badge name")
    parser.add_argument("--port", default="COM3", help="badge serial port for the log")
    parser.add_argument("--no-serial", action="store_true", help="do not read the serial log")
    parser.add_argument("--rounds", type=int, default=6, help="handover rounds")
    parser.add_argument("--hold", type=float, default=14.0, help="seconds A stays connected")
    parser.add_argument("--delay", type=float, default=4.0, help="seconds before B connects")
    parser.add_argument("--gap", type=float, default=0.5, help="seconds between centrals")
    parser.add_argument("--timeout", type=float, default=15.0, help="scan timeout seconds")
    parser.add_argument(
        "--silent",
        action="store_true",
        help="do not answer the badge's keepalive pings; the badge then drops the "
        "link after three missed pings, which is a separate failure mode",
    )
    args = parser.parse_args(argv)
    args.serial = not args.no_serial
    return asyncio.run(_main(args))


if __name__ == "__main__":
    raise SystemExit(main())
