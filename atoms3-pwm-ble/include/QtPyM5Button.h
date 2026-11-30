#pragma once

#include <Arduino.h>

namespace qtpy_m5 {

class Button {
public:
    void begin() {
        pinMode(kPin, INPUT_PULLUP);
        lastReading_ = stableState_ = digitalRead(kPin);
        changedAt_ = millis();
        pressed_ = false;
    }

    void update() {
        pressed_ = false;

        const int reading = digitalRead(kPin);
        const unsigned long now = millis();

        if (reading != lastReading_) {
            lastReading_ = reading;
            changedAt_ = now;
        }

        if (reading != stableState_ && now - changedAt_ >= kDebounceMs) {
            stableState_ = reading;
            pressed_ = (stableState_ == LOW);
        }
    }

    bool wasPressed() const {
        return pressed_;
    }

private:
    static constexpr int kPin = 0;  // QT Py ESP32 PicoのBOOTボタン
    static constexpr unsigned long kDebounceMs = 20;

    int lastReading_ = HIGH;
    int stableState_ = HIGH;
    unsigned long changedAt_ = 0;
    bool pressed_ = false;
};

}  // namespace qtpy_m5