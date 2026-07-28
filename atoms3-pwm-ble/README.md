# AtomS3 Lite + Atomic PWM Base — BLE PWM Control

PlatformIO project for VS Code. Runs on an **M5Stack AtomS3 Lite** stacked
with the **M5Stack Atomic PWM Base**. A BLE peripheral exposes a single
value (0–100) that sets the PWM duty cycle in real time.

## Hardware

| Item | Notes |
|---|---|
| M5Stack AtomS3 Lite | ESP32-S3, no screen, WS2812C status LED |
| M5Stack Atomic PWM Base | Snaps onto the bottom header. `SIGNAL` pin = **G5** |
| DC load (motor, LED strip, heater, etc.) | Powered through the base's 12–24V input, up to 100W |

The PWM signal pin (G5), PWM frequency (10 kHz) and resolution (10-bit)
match M5Stack's own reference example for the Atomic PWM Base, so this
firmware is drop-in compatible with that hardware without any wiring
changes.

> ⚠️ The Atomic PWM Base's DC input (12–24V) is separate from USB. For
> bench testing over USB alone, the PWM signal still toggles correctly,
> but no load current will flow until the base is powered from its DC
> input terminal.

## Project layout

```
atoms3-pwm-ble/
├── platformio.ini           PlatformIO env: board, framework, libraries
├── src/
│   └── main.cpp              BLE server (firmware) + PWM control logic
├── python-client/
│   ├── ble_pwm_client.py     BLE client (bleak) to drive it from a PC
│   └── requirements.txt
└── README.md
```

## Getting started (VS Code + PlatformIO)

1. Install the [PlatformIO IDE extension](https://platformio.org/install/ide?install=vscode) in VS Code.
2. Open this folder (`atoms3-pwm-ble/`) in VS Code — PlatformIO will
   detect `platformio.ini` automatically.
3. Connect the AtomS3 Lite via USB-C.
4. PlatformIO toolbar: **Build** (✓) → **Upload** (→).
   - If upload doesn't start automatically, hold the AtomS3 Lite's reset
     button for ~2s until the LED lights, then release, and retry.
5. Open the **Serial Monitor** (115200 baud) to see connection/PWM logs.

## How the BLE control works

On boot the device advertises as **`AtomS3-PWM`** with:

- Service UUID: `4fafc201-1fb5-459e-8fcc-c5c9c331914b`
- Characteristic UUID: `beb5483e-36e1-4688-b7f5-ea07361b26a8`
  - Properties: **Read / Write / Notify**
  - Value: PWM duty cycle as a percentage, **0–100**

You can write to the characteristic in either format:

- **Raw byte** — write a single byte with value `0`–`100` (e.g. `0x32` = 50%).
- **ASCII text** — write the string `"50"` for 50%. Handy for BLE test
  apps that only offer a text-entry field.

Values outside 0–100 are clamped. Reading the characteristic (or
subscribing to notifications) returns the currently applied percentage.

### Quick test with a phone

Using a generic BLE tool such as **nRF Connect** (Android/iOS) or
**LightBlue** (iOS/macOS):

1. Scan and connect to `AtomS3-PWM`.
2. Open the characteristic under the custom service.
3. Write a value: either send text `"75"`, or switch to byte/hex mode and
   send a single byte (e.g. `4B` hex = 75 decimal).
4. The PWM output on G5 updates immediately; the onboard status LED
   turns green (connected) and brightens with duty cycle.

### Local bench test (no BLE needed)

Press the AtomS3 Lite's button to step the duty cycle through
0% → 25% → 50% → 75% → 100% → 0%… This is handled in `loop()` and can be
deleted if you don't want it.

## Customizing

- **PWM pin / frequency / resolution** — edit `PWM_PIN`, `PWM_FREQ_HZ`,
  `PWM_RESOLUTION` at the top of `src/main.cpp`.
- **BLE name/UUIDs** — edit `DEVICE_NAME`, `SERVICE_UUID`,
  `PWM_CHAR_UUID`. Generate your own UUIDs (e.g. with `uuidgen`) if you
  plan to deploy multiple custom services and want to avoid collisions.
- **Status LED pin** — `LED_PIN` targets the AtomS3 Lite's built-in
  WS2812C LED. Confirm against your unit's schematic if it doesn't light
  up as expected (see note in the source).

## Controlling it from Python

`python-client/ble_pwm_client.py` is a [`bleak`](https://github.com/hbldh/bleak)-based
client, structured after the scan → connect → notify → reconnect-on-drop
pattern from
[`BLE_client_osx.py`](https://github.com/kchinzei/BLE_OnAir_Signboard/blob/main/BLE_client_osx.py)
(kchinzei/BLE_OnAir_Signboard), adapted for a value-setting characteristic
instead of a boolean on/off one. It's cross-platform (bleak supports
macOS/Linux/Windows), unlike the CoreBluetooth-specific original.

```bash
cd python-client
python3 -m venv venv && source venv/bin/activate   # optional but recommended
pip install -r requirements.txt

# Interactive mode: keeps prompting for a new duty value (0-100)
python3 ble_pwm_client.py

# One-shot mode: set once and exit — handy for scripting/cron
python3 ble_pwm_client.py 75

# Skip name scanning if you know the address (faster reconnects)
python3 ble_pwm_client.py --address AA:BB:CC:DD:EE:FF 50
```

Behavior:
- Scans for the `AtomS3-PWM` device by name (`--name` to override, or
  `--address` to connect directly by BLE address).
- Subscribes to notifications, so it prints the board's current duty
  cycle on connect and whenever it changes (including from the board's
  own button).
- Writes are sent as a single raw byte 0-100, matching the firmware's
  fast path (see `PwmCharCallbacks::onWrite` in `src/main.cpp`).
- On disconnect or BLE error it logs the issue and retries the whole
  scan/connect cycle, rather than exiting — same resilience pattern as
  the original signboard client.
- `Ctrl-C` or typing `q` at the prompt exits cleanly.

## Libraries used

- [`M5Unified`](https://github.com/m5stack/M5Unified) — board init / button handling
- [`NimBLE-Arduino`](https://github.com/h2zero/NimBLE-Arduino) — lightweight BLE stack (much lower RAM/flash use than the default `BLEDevice` library, recommended for ESP32-S3)
- [`Adafruit NeoPixel`](https://github.com/adafruit/Adafruit_NeoPixel) — onboard status LED

# License

The MIT License (MIT) Copyright (c) K. Chinzei (kchinzei@gmail.com) Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the "Software"), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions: The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software. THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.