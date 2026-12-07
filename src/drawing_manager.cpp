#include "drawing_manager.h"
#include "visualizers.h"
#include <FastLED.h>
#include <Preferences.h>
#include <string.h>

namespace DrawingManager {

static uint8_t liveCanvas[DRAWING_BYTES];
static uint8_t savedSlots[NUM_DRAWING_SLOTS][DRAWING_BYTES];
static bool slotSaved[NUM_DRAWING_SLOTS];
static uint8_t activeSlot = 0;

static void makeSlotKey(uint8_t slot, char* out, size_t outSize) {
    snprintf(out, outSize, "slot_%u", (unsigned)slot);
}

void init() {
    memset(liveCanvas, 0, sizeof(liveCanvas));
    memset(savedSlots, 0, sizeof(savedSlots));
    for (uint8_t i = 0; i < NUM_DRAWING_SLOTS; i++) {
        slotSaved[i] = false;
    }

    Preferences prefs;
    prefs.begin("led-draw", true); // read-only on boot
    activeSlot = prefs.getUChar("active_slot", 0);
    if (activeSlot >= NUM_DRAWING_SLOTS) {
        activeSlot = 0;
    }

    char key[12];
    for (uint8_t i = 0; i < NUM_DRAWING_SLOTS; i++) {
        makeSlotKey(i, key, sizeof(key));
        if (prefs.getBytesLength(key) == DRAWING_BYTES) {
            if (prefs.getBytes(key, savedSlots[i], DRAWING_BYTES) == DRAWING_BYTES) {
                slotSaved[i] = true;
            }
        }
    }
    prefs.end();

    memcpy(liveCanvas, savedSlots[activeSlot], DRAWING_BYTES);
    Serial.printf("[Drawing] Initialized %u slots (active slot: %u)\n",
                  (unsigned)NUM_DRAWING_SLOTS, (unsigned)activeSlot);
}

void draw() {
    for (uint8_t row = 0; row < MATRIX_HEIGHT; row++) {
        uint8_t y = MATRIX_HEIGHT - 1 - row; // row 0 = top of wall panel (y = 16)
        for (uint8_t col = 0; col < MATRIX_WIDTH; col++) {
            uint16_t p = (uint16_t)row * MATRIX_WIDTH + col;
            size_t base = (size_t)p * 3;
            leds[getLEDIndex(col, y)] = CRGB(liveCanvas[base], liveCanvas[base + 1], liveCanvas[base + 2]);
        }
    }
}

void setPixel(uint16_t index, uint8_t r, uint8_t g, uint8_t b) {
    if (index >= NUM_LEDS) return;
    size_t base = (size_t)index * 3;
    liveCanvas[base]     = r;
    liveCanvas[base + 1] = g;
    liveCanvas[base + 2] = b;
}

void clearCanvas() {
    memset(liveCanvas, 0, sizeof(liveCanvas));
}

const uint8_t* getLiveCanvas() {
    return liveCanvas;
}

uint8_t getActiveSlot() {
    return activeSlot;
}

bool isSlotSaved(uint8_t slot) {
    if (slot >= NUM_DRAWING_SLOTS) return false;
    return slotSaved[slot];
}

bool isSlotNonEmpty(uint8_t slot) {
    if (slot >= NUM_DRAWING_SLOTS) return false;
    const uint8_t* data = (slot == activeSlot) ? liveCanvas : savedSlots[slot];
    for (size_t i = 0; i < DRAWING_BYTES; i++) {
        if (data[i] != 0) return true;
    }
    return false;
}

const uint8_t* getSlotData(uint8_t slot) {
    if (slot >= NUM_DRAWING_SLOTS) return liveCanvas;
    return savedSlots[slot];
}

bool saveToSlot(uint8_t slot) {
    if (slot >= NUM_DRAWING_SLOTS) return false;

    if (slotSaved[slot] && activeSlot == slot &&
        memcmp(savedSlots[slot], liveCanvas, DRAWING_BYTES) == 0) {
        return true;
    }

    memcpy(savedSlots[slot], liveCanvas, DRAWING_BYTES);
    slotSaved[slot] = true;
    activeSlot = slot;

    char key[12];
    makeSlotKey(slot, key, sizeof(key));

    Preferences prefs;
    prefs.begin("led-draw", false);
    size_t written = prefs.putBytes(key, savedSlots[slot], DRAWING_BYTES);
    prefs.putUChar("active_slot", activeSlot);
    prefs.end();

    bool ok = (written == DRAWING_BYTES);
    Serial.printf("[Drawing] Saved live canvas to slot %u (%s)\n",
                  (unsigned)slot, ok ? "OK" : "FAIL");
    return ok;
}

bool loadSlot(uint8_t slot, bool saveActivePref) {
    if (slot >= NUM_DRAWING_SLOTS) return false;

    activeSlot = slot;
    memcpy(liveCanvas, savedSlots[slot], DRAWING_BYTES);

    if (saveActivePref) {
        Preferences prefs;
        prefs.begin("led-draw", false);
        prefs.putUChar("active_slot", activeSlot);
        prefs.end();
    }

    Serial.printf("[Drawing] Loaded slot %u (saved=%d)\n",
                  (unsigned)slot, (int)slotSaved[slot]);
    return true;
}

} // namespace DrawingManager
