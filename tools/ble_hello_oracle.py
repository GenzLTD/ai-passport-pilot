#!/usr/bin/env python3
"""ble_hello_oracle — PC-side device-link v1 handshake oracle (bleak).

Runs a tiny BLE central on the host to talk to an AI Passport endpoint
(ai-passport or M5StickS3) WITHOUT a phone: scan -> connect -> discover
service/RX/TX -> subscribe TX -> send `hello` -> wait for `hello_ack`.

Handy for reproducing device-link firmware checks in CI/dev machines.

Requires bleak (CoreBluetooth on macOS, BlueZ on Linux, WinRT on Windows):
    pip install bleak

Example:
    python tools/ble_hello_oracle.py                 # matches "Passport-"
    python tools/ble_hello_oracle.py --name Passport-defc
    python tools/ble_hello_oracle.py --timeout 12

Exit code: 0 if a valid hello_ack is received, 1 otherwise.
"""

from __future__ import annotations

import argparse
import asyncio
import json
import sys

# D-class protocol constants; must match components/device_link/include/device_link_uuids.h
SERVICE_UUID = "f037f70b-31a1-4734-864f-bf17913f39bc"
RX_CHAR_UUID = "0c289b39-d3e3-46e2-99e0-a8f1f5a0d555"
TX_CHAR_UUID = "02536e6f-96a2-4efb-91ae-d133d27a084e"

LINK_PROTO_VERSION = 1
MAX_FRAME_BYTES = 1024
# RX characteristic is capped at a single 20-byte write on the firmware side.
CHUNK = 20
TERMINATOR = 0x0A


def build_hello(client_tag: str) -> bytes:
    frame = {
        "v": LINK_PROTO_VERSION,
        "t": "hello",
        "m": "00000001",
        "d": {"proto": [LINK_PROTO_VERSION], "client": client_tag},
    }
    return (json.dumps(frame, separators=(",", ":")) + "\n").encode("utf-8")


class FrameCollector:
    def __init__(self) -> None:
        self.buf = bytearray()
        self.frames: list[str] = []

    def on_notify(self, _char, data: bytearray) -> None:
        self.buf.extend(data)
        while TERMINATOR in self.buf:
            idx = self.buf.index(TERMINATOR)
            if idx < MAX_FRAME_BYTES:
                frame = bytes(self.buf[:idx]).decode("utf-8", "replace")
                if frame:
                    self.frames.append(frame)
                    print("rx:", frame)
            del self.buf[: idx + 1]


async def run(args: argparse.Namespace) -> int:
    try:
        from bleak import BleakClient, BleakScanner
    except ImportError:
        print("bleak not installed: pip install bleak", file=sys.stderr)
        return 2

    def match(device, adv) -> bool:
        name = device.name or (adv.local_name if adv else "") or ""
        return name.startswith(args.name)

    print(f"scanning {args.timeout:.0f}s for devices named {args.name!r} ...")
    device = await BleakScanner.find_device_by_filter(match, timeout=args.timeout)
    if device is None:
        print("not found", file=sys.stderr)
        return 1
    print(f"found: {device.name} [{device.address}]")

    collector = FrameCollector()
    async with BleakClient(device, timeout=args.timeout) as client:
        print("connected")

        have_rx = have_tx = False
        for service in client.services:
            if service.uuid.lower() != SERVICE_UUID:
                continue
            for char in service.characteristics:
                uuid = char.uuid.lower()
                if uuid == RX_CHAR_UUID:
                    have_rx = True
                elif uuid == TX_CHAR_UUID:
                    have_tx = True
        if not (have_rx and have_tx):
            print("device-link-v1 RX/TX not found", file=sys.stderr)
            return 1

        await client.start_notify(TX_CHAR_UUID, collector.on_notify)
        hello = build_hello(args.client)
        for off in range(0, len(hello), CHUNK):
            await client.write_gatt_char(RX_CHAR_UUID, hello[off : off + CHUNK], response=True)
            await asyncio.sleep(0.03)
        print("hello sent, waiting for hello_ack ...")
        await asyncio.sleep(args.wait)
        await client.stop_notify(TX_CHAR_UUID)

    ack = next((f for f in collector.frames if '"t":"hello_ack"' in f), None)
    if ack is None:
        print("FAIL: no hello_ack received", file=sys.stderr)
        return 1
    try:
        short_id = json.loads(ack)["d"]["short_id"]
    except (ValueError, KeyError, TypeError):
        short_id = "?"
    print(f"PASS: hello_ack short_id={short_id}")
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(description="device-link v1 BLE handshake oracle")
    parser.add_argument("--name", default="Passport-", help="advertised name prefix (default: Passport-)")
    parser.add_argument("--client", default="ble_oracle/0.1", help="client tag in hello payload")
    parser.add_argument("--timeout", type=float, default=8.0, help="scan/connect timeout seconds")
    parser.add_argument("--wait", type=float, default=3.0, help="seconds to wait for hello_ack")
    return asyncio.run(run(parser.parse_args()))


if __name__ == "__main__":
    raise SystemExit(main())
