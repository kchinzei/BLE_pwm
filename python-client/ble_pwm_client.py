#!/usr/bin/env python3
"""
The MIT License (MIT)
Copyright (c) Kiyo Chinzei (kchinzei@gmail.com)
Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:
The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.
THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
THE SOFTWARE.

BLE PWM client for the AtomS3 Lite + Atomic PWM Base firmware.

Connects to the "AtomS3-PWM" BLE peripheral and writes a duty-cycle
percentage (0-100) to its PWM characteristic. Structure follows the
scan -> connect -> notify -> reconnect-on-drop pattern used in
BLE_client_osx.py (kchinzei/BLE_OnAir_Signboard), adapted for a
value-setting characteristic instead of a boolean on/off one.

Usage:
    # Interactive mode: keep prompting for a new duty value (0-100)
    python3 ble_pwm_client.py

    # One-shot mode: set once and exit
    python3 ble_pwm_client.py 75

    # Explicit device name / address if you renamed the firmware or
    # want to skip name-based scanning
    python3 ble_pwm_client.py --name AtomS3-PWM
    python3 ble_pwm_client.py --address AA:BB:CC:DD:EE:FF 50

Requires:
    pip install bleak
"""

import argparse
import asyncio
from logging import getLogger, basicConfig, INFO
from typing import Optional

from bleak import BleakScanner, BleakClient
from bleak.backends.characteristic import BleakGATTCharacteristic
from bleak.exc import BleakError

# Must match src/main.cpp on the AtomS3 side.
DEVICE_NAME = "AtomS3-PWM"
SERVICE_UUID = "4fafc201-1fb5-459e-8fcc-c5c9c331914b"
CHARACTERISTIC_UUID = "beb5483e-36e1-4688-b7f5-ea07361b26a8"

SCAN_TIMEOUT = 10.0
OP_TIMEOUT = 10.0
RESCAN_DELAY = 3.0

logger = getLogger(__name__)


def clamp_percent(value: int) -> int:
    return max(0, min(100, value))


def notification_handler(characteristic: BleakGATTCharacteristic, data: bytearray):
    """Fired when the board notifies us of its current duty cycle
    (on connect, and whenever the value changes, e.g. from the
    board's own button)."""
    if not data:
        return
    percent = data[0]
    logger.info("%s: %d%%", characteristic.description, percent)
    print(f"[notify] board reports PWM = {percent}%")


async def print_client_status(client: BleakClient):
    print(f"connected to {client.address}")
    for service in client.services:
        for char in service.characteristics:
            print(f"  [Characteristic] {char.uuid} ({char.properties})")


async def find_device(uuid: str, name: Optional[str], address: Optional[str]):
    if address:
        print(f"Looking for device at address {address} ...")
        return await BleakScanner.find_device_by_address(address, timeout=SCAN_TIMEOUT)

    if name:
        print(f'Scanning for name "{name}" ...')
        return await BleakScanner.find_device_by_name(name, timeout=SCAN_TIMEOUT)

    # Default: match by advertised service UUID rather than name. The
    # current firmware's NimBLE 2.x advertising setup broadcasts the
    # service UUID reliably but not always a name field, so this is the
    # robust default (confirmed working via scan_diag.py).
    print(f"Scanning for a device advertising service {uuid} ...")
    found = await BleakScanner.discover(timeout=SCAN_TIMEOUT, return_adv=True)
    for device, adv in found.values():
        uuids = [u.lower() for u in (adv.service_uuids or [])]
        if uuid.lower() in uuids:
            return device
    return None


async def interactive_loop(client: BleakClient):
    """Prompt for duty values on stdin (0-100) and write them until
    the user quits (Ctrl-C or 'q')."""
    loop = asyncio.get_running_loop()
    print("Connected. Enter a duty cycle 0-100 (or 'q' to quit):")
    while client.is_connected:
        line = await loop.run_in_executor(None, input, "PWM% > ")
        line = line.strip().lower()
        if line in ("q", "quit", "exit"):
            break
        if not line:
            continue
        try:
            percent = clamp_percent(int(line))
        except ValueError:
            print("Please enter an integer 0-100 (or 'q').")
            continue
        await asyncio.wait_for(
            client.write_gatt_char(CHARACTERISTIC_UUID, bytes([percent]), response=True),
            timeout=OP_TIMEOUT,
        )
        print(f"-> wrote {percent}%")


async def one_shot(client: BleakClient, percent: int):
    percent = clamp_percent(percent)
    await asyncio.wait_for(
        client.write_gatt_char(CHARACTERISTIC_UUID, bytes([percent]), response=True),
        timeout=OP_TIMEOUT,
    )
    print(f"-> wrote {percent}%")
    # Give the notify round-trip a moment to print the board's echo.
    await asyncio.sleep(0.3)


async def main():
    parser = argparse.ArgumentParser(description="BLE client for AtomS3 PWM control")
    parser.add_argument(
        "percent",
        nargs="?",
        type=int,
        help="Duty cycle 0-100 to set once, then exit. Omit for interactive mode.",
    )
    parser.add_argument("--name", default=DEVICE_NAME, help="BLE device name to scan for")
    parser.add_argument("--address", default=None, help="Connect by address instead of scanning by name")
    args = parser.parse_args()

    basicConfig(level=INFO, format="%(message)s")

    looping = True
    while looping:
        device = await find_device(SERVICE_UUID, args.name, args.address)
        # device = await find_device(args.name, args.address)
        if device is None:
            print(f"Device not found within {SCAN_TIMEOUT}s, retrying...")
            await asyncio.sleep(RESCAN_DELAY)
            continue

        print(f"Found {device.name} [{device.address}]")

        try:
            async with BleakClient(device, services=[SERVICE_UUID], timeout=OP_TIMEOUT) as client:
                await asyncio.wait_for(
                    client.start_notify(CHARACTERISTIC_UUID, notification_handler),
                    timeout=OP_TIMEOUT,
                )
                # await print_client_status(client)

                if args.percent is not None:
                    await one_shot(client, args.percent)
                    looping = False
                else:
                    await interactive_loop(client)
                    looping = False  # 'q' or EOF ends the whole program

        except (asyncio.TimeoutError, BleakError) as e:
            logger.info("BLE error, will retry: %r", e)
            await asyncio.sleep(RESCAN_DELAY)
        except (KeyboardInterrupt, asyncio.CancelledError):
            logger.info("Stopped. (Interrupted by user.)")
            looping = False
        finally:
            print("disconnected.")


if __name__ == "__main__":
    try:
        asyncio.run(main())
    except KeyboardInterrupt:
        pass
