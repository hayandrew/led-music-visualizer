#ifndef DRAWING_MANAGER_H
#define DRAWING_MANAGER_H

#include <Arduino.h>
#include "project_config.h"

static constexpr uint8_t NUM_DRAWING_SLOTS = 5;
static constexpr size_t DRAWING_BYTES = NUM_LEDS * 3; // 255 * 3 = 765 bytes (row-major top-to-bottom RGB)

namespace DrawingManager {
    // Load saved slots and active drawing state from NVS
    void init();

    // Render the active live drawing canvas onto the FastLED matrix
    void draw();

    // Live canvas manipulation (index p = row * MATRIX_WIDTH + col, row 0 = top, col 0 = left)
    void setPixel(uint16_t index, uint8_t r, uint8_t g, uint8_t b);
    void clearCanvas();

    // Access live canvas buffer (DRAWING_BYTES bytes)
    const uint8_t* getLiveCanvas();

    // Slot operations (0 .. NUM_DRAWING_SLOTS - 1)
    uint8_t getActiveSlot();
    bool isSlotSaved(uint8_t slot);
    bool isSlotNonEmpty(uint8_t slot);
    const uint8_t* getSlotData(uint8_t slot);
    bool saveToSlot(uint8_t slot);
    bool loadSlot(uint8_t slot, bool saveActivePref = true);
}

#endif // DRAWING_MANAGER_H
