#!/usr/bin/env python3
"""Diagnostic: list every BLE advertiser and flag any advertising our
service UUID, regardless of whether a name is present."""
import asyncio
from bleak import BleakScanner

SERVICE_UUID = "4fafc201-1fb5-459e-8fcc-c5c9c331914b"

async def main():
    print("Scanning 8s...")
    devices = await BleakScanner.discover(timeout=8.0, return_adv=True)
    for address, (device, adv) in devices.items():
        uuids = adv.service_uuids or []
        hit = SERVICE_UUID.lower() in [u.lower() for u in uuids]
        marker = " <-- MATCH" if hit else ""
        print(f"{address}  device.name={device.name!r}  adv.local_name={adv.local_name!r}  "
              f"rssi={adv.rssi}  uuids={uuids}{marker}")

asyncio.run(main())
