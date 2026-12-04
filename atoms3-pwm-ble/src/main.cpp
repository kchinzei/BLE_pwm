/*
 * The MIT License (MIT)
 * Copyright (c) Kiyo Chinzei (kchinzei@gmail.com)
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 *
 * AtomS3 Lite + Atomic PWM Base — BLE-controlled PWM (0-100%)
 * ------------------------------------------------------------
 * Hardware:
 *   - M5Stack AtomS3 Lite (ESP32-S3)
 *   - M5Stack Atomic PWM Base, connected to the bottom GPIO header.
 *     The base's PWM SIGNAL line is wired to G5 (per M5Stack's own
 *     Atomic PWM Base Arduino example).
 *
 * Behavior:
 *   - Starts a BLE (NimBLE) peripheral named "AtomS3-PWM".
 *   - Exposes one GATT characteristic (read / write / notify) that holds
 *     the current duty cycle as a percentage, 0-100.
 *   - Any central (phone app, another ESP32, etc.) can connect and write
 *     to that characteristic to change the PWM duty cycle in real time.
 *   - The onboard RGB status LED shows connection state:
 *       solid blue   -> advertising, waiting for a BLE connection
 *       green        -> connected, LED brightness follows PWM %
 *
 * Writing the characteristic:
 *   The characteristic accepts either form, so it works out of the box
 *   with generic BLE test apps (e.g. nRF Connect, LightBlue):
 *     - A single raw byte 0-100   (binary write, fastest / smallest)
 *     - An ASCII string "0".."100" (text write, human readable)
 *   Values are clamped to [0, 100].
 */


#ifdef USE_QTPY_M5
#include "QtPyM5.h"
#else
#include <M5Unified.h>
#endif
#include <NimBLEDevice.h>
#include <Adafruit_NeoPixel.h>

// ---------------------------------------------------------------------
// Atomic PWM Base wiring / PWM configuration
// ---------------------------------------------------------------------
#ifdef USE_QTPY_M5
static constexpr uint8_t PWM_PIN = TX;  // QT Py ESP32 Pico: GPIO32
#else
static constexpr uint8_t PWM_PIN = 5;   // AtomS3 Lite: G5 = Atomic PWM Base SIGNAL pin (G5)
#endif
static constexpr uint32_t PWM_FREQ_HZ    = 10000;   // 10 kHz, matches M5Stack reference example
static constexpr uint8_t  PWM_RESOLUTION = 10;      // 10-bit -> duty range 0-1023
static constexpr uint32_t PWM_DUTY_MAX   = (1u << PWM_RESOLUTION) - 1;
// Arduino-ESP32 core 2.x LEDC API is channel-based (0-15), unlike core 3.x
// which attaches directly to a pin. Any free channel works here.
static constexpr uint8_t  PWM_CHANNEL    = 0;
 
// ---------------------------------------------------------------------
// Onboard status RGB LED (AtomS3 Lite: single WS2812C-2020 on G35)
//
// NOTE: This is the AtomS3-Lite's *built-in* status LED, separate from
// the Atomic PWM Base. If your particular unit's LED doesn't respond,
// double check the pin against the M5Stack schematic for your revision
// (some tooling references G38 for this same LED) and adjust below.
// ---------------------------------------------------------------------
#ifdef USE_QTPY_M5
static constexpr uint8_t LED_PIN = PIN_NEOPIXEL;  // QT Py ESP32 Pico: GPIO5
#else
static constexpr uint8_t LED_PIN = 35;            // AtomS3 Lite: GPIO35
#endif
static constexpr uint8_t LED_COUNT = 1;
Adafruit_NeoPixel statusLed(LED_COUNT, LED_PIN, NEO_GRB + NEO_KHZ800);
 
// ---------------------------------------------------------------------
// BLE identifiers
// ---------------------------------------------------------------------
static const char* DEVICE_NAME    = "Beacon"; // "HMRI-KCHIN-PWM";
static const char* SERVICE_UUID   = "4fafc201-1fb5-459e-8fcc-c5c9c331914b";
static const char* PWM_CHAR_UUID  = "beb5483e-36e1-4688-b7f5-ea07361b26a8";
 
NimBLEServer*         pServer        = nullptr;
NimBLECharacteristic* pPwmChar       = nullptr;
 
// Shared state, written from the BLE callback (NimBLE host task) and
// read from loop(). Marked volatile since it crosses task boundaries;
// values are single bytes so this is safe without an extra mutex.
volatile uint8_t currentPercent = 25;
volatile bool    valueDirty     = true;   // triggers first PWM/LED update
volatile bool    bleConnected   = false;
 
// ---------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------
 
// Clamp any incoming integer into the valid 0-100 duty range.
static uint8_t clampPercent(long value) {
    if (value < 0)   return 0;
    if (value > 100) return 100;
    return static_cast<uint8_t>(value);
}
 
// Apply the current percentage to the LEDC/PWM peripheral.
static void applyPwm(uint8_t percent) {
    uint32_t duty = (static_cast<uint32_t>(percent) * PWM_DUTY_MAX) / 100;
    ledcWrite(PWM_CHANNEL, duty);
}

// Status LED timing parameters (ms).
static constexpr uint32_t LED_BLINK_ON_MS  = 200;
static constexpr uint32_t LED_BLINK_OFF_MS = 200;
static constexpr uint32_t LED_CYCLE_MS     = 2000;
static constexpr uint8_t  LED_BRIGHTNESS   = 50;

// Update the status LED without blocking.
static void updateStatusLed(uint8_t percent) {
    static uint32_t cycleStart = 0;
    static uint8_t prevBlinkCount = 255;
    static uint32_t prevColor = UINT32_MAX;

    const uint32_t now = millis();

    // Select color according to BLE connection state.
    const uint32_t baseColor = bleConnected
        ? statusLed.Color(0, 255, 0)    // Green: connected
        : statusLed.Color(255, 190, 0); // Yellow: disconnected

    // Determine blink count (4 means continuous lighting).
    const uint8_t blinkCount = (percent >= 75)
        ? 4 : (percent / 25) + 1;

    // Restart the cycle when the blink pattern changes.
    if (blinkCount != prevBlinkCount) {
        cycleStart = now;
        prevBlinkCount = blinkCount;
    }

    const uint32_t blinkPeriod =
        LED_BLINK_ON_MS + LED_BLINK_OFF_MS;

    uint32_t elapsed = now - cycleStart;

    // Advance to the current cycle.
    if (elapsed >= LED_CYCLE_MS) {
        cycleStart +=
            (elapsed / LED_CYCLE_MS) * LED_CYCLE_MS;
        elapsed = now - cycleStart;
    }

    // Determine whether the LED should be on.
    const bool ledOn =
        (blinkCount == 4) ||
        (elapsed < blinkCount * blinkPeriod &&
         elapsed % blinkPeriod < LED_BLINK_ON_MS);

    const uint32_t color = ledOn ? baseColor : 0;

    // Update the physical LED only when necessary.
    if (color != prevColor) {
        statusLed.setBrightness(LED_BRIGHTNESS);
        statusLed.setPixelColor(0, color);
        statusLed.show();
        prevColor = color;
    }
}

// Update the status LED: color = connection state, brightness = duty %.
static void updateStatusLed_color(uint8_t percent) {
    // Scale brightness so 0% is dim (not fully off, so state is still visible)
    // and 100% is full brightness.
    uint8_t level = 10 + static_cast<uint8_t>((percent * (255 - 10)) / 100);
 
    uint32_t color;
    if (!bleConnected) {
        color = statusLed.Color(255, 190, 0);   // yellow: advertising
    } else {
        uint8_t green = 255 - (percent * 255) / 100;
        uint8_t blue  =        (percent * 255) / 100;
        color = statusLed.Color(0, green, blue);
    }
    statusLed.setBrightness(level);
    statusLed.setPixelColor(0, color);
    statusLed.show();
}
 
// Push the current value back out over BLE (read value + notify).
static void publishCharacteristicValue(uint8_t percent) {
    if (pPwmChar == nullptr) return;
    pPwmChar->setValue(&percent, 1);
    if (bleConnected) {
        pPwmChar->notify();
    }
}

// ---------------------------------------------------------------------
// ESP Mac addr shifter
// ---------------------------------------------------------------------

#include <esp_bt.h> // Required for mac address access

static void shift_bt_mac_addr(uint8_t delta) {
  // OPTIONAL: Shift the base MAC address slightly to trick the phone's cache
  uint8_t mac[6];
  esp_read_mac(mac, ESP_MAC_BT);
  mac[5] = mac[5] + delta; // Increment the last byte
  esp_base_mac_addr_set(mac);
}

// ---------------------------------------------------------------------
// BLE server / characteristic callbacks
// ---------------------------------------------------------------------
 
class ServerCallbacks : public NimBLEServerCallbacks {
    void onConnect(NimBLEServer* server, NimBLEConnInfo& connInfo) override {
        bleConnected = true;
        valueDirty   = true;
        Serial.println("[BLE] Central connected");
    }
 
    void onDisconnect(NimBLEServer* server, NimBLEConnInfo& connInfo, int reason) override {
        bleConnected = false;
        valueDirty   = true;
        Serial.println("[BLE] Central disconnected, resuming advertising");
        NimBLEDevice::startAdvertising();
    }
};
 
class PwmCharCallbacks : public NimBLECharacteristicCallbacks {
    void onWrite(NimBLECharacteristic* characteristic, NimBLEConnInfo& connInfo) override {
        std::string raw = characteristic->getValue();
        if (raw.empty()) return;
 
        long parsed;
        if (raw.size() == 1) {
            // Single-byte binary write: value IS the percentage (0-100).
            parsed = static_cast<uint8_t>(raw[0]);
        } else {
            // Multi-byte write: treat as an ASCII decimal string, e.g. "75".
            parsed = strtol(raw.c_str(), nullptr, 10);
        }
 
        currentPercent = clampPercent(parsed);
        valueDirty      = true;
 
        Serial.printf("[BLE] PWM set to %u%%\n", currentPercent);
    }
};
 
// ---------------------------------------------------------------------
// Setup / loop
// ---------------------------------------------------------------------
 
void setupPwm() {
    ledcSetup(PWM_CHANNEL, PWM_FREQ_HZ, PWM_RESOLUTION);
    ledcAttachPin(PWM_PIN, PWM_CHANNEL);
    applyPwm(0);
}

void setupBle() {
    shift_bt_mac_addr(1);
    NimBLEDevice::init(DEVICE_NAME);
 
    pServer = NimBLEDevice::createServer();
    pServer->setCallbacks(new ServerCallbacks());
 
    NimBLEService* pService = pServer->createService(SERVICE_UUID);
    pServer->advertiseOnDisconnect(true);

    pPwmChar = pService->createCharacteristic(
        PWM_CHAR_UUID,
        NIMBLE_PROPERTY::READ |
        NIMBLE_PROPERTY::WRITE |
        NIMBLE_PROPERTY::NOTIFY
    );
    pPwmChar->setCallbacks(new PwmCharCallbacks());
 
    uint8_t initial = 0;
    pPwmChar->setValue(&initial, 1);
 
    // NimBLE-Arduino 2.x: services are registered when the server starts,
    // rather than by calling NimBLEService::start() per-service (deprecated).
    pServer->start();
 
    NimBLEAdvertising* pAdvertising = NimBLEDevice::getAdvertising();
    pAdvertising->addServiceUUID(SERVICE_UUID);
    pAdvertising->setName(DEVICE_NAME);
    // Helps some phones/tablets connect faster.
    pAdvertising->enableScanResponse(true);
    pAdvertising->start();
 
    Serial.printf("[BLE] Advertising as \"%s\"\n", DEVICE_NAME);
    Serial.printf("[BLE] Service UUID:        %s\n", SERVICE_UUID);
    Serial.printf("[BLE] PWM characteristic:  %s\n", PWM_CHAR_UUID);
}
 
void setup() {
    auto cfg = M5.config();
    M5.begin(cfg);
 
    Serial.begin(115200);
    delay(200);
    Serial.println("\n=== AtomS3 Lite + Atomic PWM Base (BLE control) ===");
 
    statusLed.begin();
    statusLed.setBrightness(255);
    statusLed.show();
 
    setupPwm();
    setupBle();
 
    updateStatusLed(currentPercent);
}
 
void loop() {
    M5.update();
 
    // Optional local override: pressing the built-in button steps the
    // duty cycle through 0/25/50/75/100%, useful for a bench test with
    // no BLE central connected. Remove this block if not wanted.
    if (M5.BtnA.wasPressed()) {
        currentPercent *= 2;
        if (currentPercent == 0) currentPercent = 25;
        if (currentPercent > 100) currentPercent = 0;
        valueDirty = true;
        Serial.printf("[BTN] PWM set to %u%%\n", currentPercent);
    }
 
    if (valueDirty) {
        applyPwm(currentPercent);
        publishCharacteristicValue(currentPercent);
        valueDirty = false;
    }

    updateStatusLed(currentPercent);
 
    delay(20);
}