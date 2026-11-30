#pragma once

#include "QtPyM5Button.h"

namespace qtpy_m5 {

class Board {
public:
    struct Config {};

    Config config() const {
        return {};
    }

    void begin(const Config&) {
        BtnA.begin();
    }

    void update() {
        BtnA.update();
    }

    Button BtnA;
};

inline Board& instance() {
    static Board board;
    return board;
}

}  // namespace qtpy_m5

static qtpy_m5::Board& M5 = qtpy_m5::instance();