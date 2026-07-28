# AtomS3 Lite BLE PWM Control

Control a PWM output (0–100%) on an **M5Stack AtomS3 Lite + Atomic PWM Base**
over Bluetooth Low Energy, from a Python script on your computer.

```
(project root)
├── atoms3-pwm-ble/     PlatformIO firmware (runs on the AtomS3 Lite)
└── python-client/       Python BLE client (runs on your PC/Mac)
```

The two folders are independent — one is an embedded project flashed onto
the device, the other is a desktop script that talks to it over BLE. This
README covers how they fit together; each folder also has its own more
detailed README.

## How it works

```
 ┌───────────────────┐         BLE          ┌──────────────────────────┐
 │  Python script    │  write 0-100 ──────▶ │   AtomS3 Lite            │
 │  (python-client/) │ ◀── notify (echo) ── │   (atoms3-pwm-ble/)      │
 └───────────────────┘                      │   → drives Atomic PWM    │
                                            │     Base on GPIO G5      │
                                            └──────────────────────────┘
```

- The AtomS3 Lite runs firmware that advertises itself as a BLE peripheral
  named **`AtomS3-PWM`**, with one characteristic that holds a duty-cycle
  percentage (0–100).
- It drives the Atomic PWM Base's `SIGNAL` pinatoms3-pwm-ble (G5) at 10 kHz using the
  ESP32 LEDC peripheral, matching M5Stack's own reference example for
  that base.
- The Python script connects as a BLE central, writes new percentages to
  that characteristic, and receives notifications back so it always
  knows the board's current duty cycle (including changes made locally
  via the board's button).

## Quick start

### 1. Flash the firmware

```bash
cd atoms3-pwm-ble
```

Open this folder in VS Code with the PlatformIO extension installed,
connect the AtomS3 Lite over USB-C, then **Build** and **Upload** from the
PlatformIO toolbar. Full details, wiring notes, and BLE protocol
reference: [`atoms3-pwm-ble/README.md`](atoms3-pwm-ble/README.md).

### 2. Run the Python client

```bash
cd python-client
python3 -m venv venv && source venv/bin/activate   # optional but recommended
pip install -r requirements.txt

python3 ble_pwm_client.py        # interactive: type a value 0-100, or 'q' to quit
python3 ble_pwm_client.py 75     # one-shot: set to 75% and exit
```

Full client options (`--name`, `--address`, notification behavior,
reconnect handling): [`python-client/README.md`](python-client/README.md)
if present, or the docstring at the top of `ble_pwm_client.py`.

## Hardware

| Item | Notes |
|---|---|
| M5Stack AtomS3 Lite | ESP32-S3, no screen, onboard WS2812C status LED |
| M5Stack Atomic PWM Base | Snaps onto the bottom header; `SIGNAL` = G5; needs its own 12–24V DC input to drive a real load, up to 100W |

USB power alone is enough to run the firmware and toggle the PWM signal
for testing, but the Atomic PWM Base needs its DC input connected to
actually source load current.

## BLE protocol (for writing your own client)

If you want to control the board from something other than the provided
Python script (another language, a mobile app, `nRF Connect`, etc.):

| | |
|---|---|
| Device name | `AtomS3-PWM` |
| Service UUID | `4fafc201-1fb5-459e-8fcc-c5c9c331914b` |
| Characteristic UUID | `beb5483e-36e1-4688-b7f5-ea07361b26a8` |
| Properties | Read / Write / Notify |
| Value | Duty cycle 0–100, as either a single raw byte or an ASCII decimal string (e.g. `"75"`) |

Writes outside 0–100 are clamped on the firmware side. Subscribing to
notifications returns the currently applied percentage, including
updates made by the board's own button.

## Repository layout

```
(project root)
├── README.md                      you are here
├── atoms3-pwm-ble/                 PlatformIO firmware project
│   ├── platformio.ini
│   ├── src/main.cpp
│   └── README.md                   firmware details, wiring, BLE protocol
└── python-client/                  Desktop BLE client
    ├── ble_pwm_client.py
    └── requirements.txt
```

# License

The MIT License (MIT) Copyright (c) K. Chinzei (kchinzei@gmail.com) Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the "Software"), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions: The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software. THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.