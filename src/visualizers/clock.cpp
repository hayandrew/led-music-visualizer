#include "visualizers.h"
#include "led_manager.h"
#include "project_config.h"
#include <FastLED.h>
#include <time.h>

// 6x7 bold square bitmap font (6 columns wide x 7 rows tall).
// Row 0 is the top of the digit, row 6 is the bottom.
// Bit 5 (0x20) is the leftmost column, bit 0 (0x01) is the rightmost column.
static const uint8_t FONT_6X7[11][7] = {
    { 0x3F, 0x33, 0x33, 0x33, 0x33, 0x33, 0x3F }, // 0
    { 0x0C, 0x1C, 0x0C, 0x0C, 0x0C, 0x0C, 0x3F }, // 1
    { 0x3F, 0x03, 0x03, 0x3F, 0x30, 0x30, 0x3F }, // 2
    { 0x3F, 0x03, 0x03, 0x3F, 0x03, 0x03, 0x3F }, // 3
    { 0x33, 0x33, 0x33, 0x3F, 0x03, 0x03, 0x03 }, // 4
    { 0x3F, 0x30, 0x30, 0x3F, 0x03, 0x03, 0x3F }, // 5
    { 0x3F, 0x30, 0x30, 0x3F, 0x33, 0x33, 0x3F }, // 6
    { 0x3F, 0x03, 0x03, 0x03, 0x03, 0x03, 0x03 }, // 7
    { 0x3F, 0x33, 0x33, 0x3F, 0x33, 0x33, 0x3F }, // 8
    { 0x3F, 0x33, 0x33, 0x3F, 0x03, 0x03, 0x3F }, // 9
    { 0x00, 0x00, 0x00, 0x1E, 0x00, 0x00, 0x00 }  // 10: '-' (NTP syncing placeholder)
};

static constexpr uint8_t GLYPH_DASH = 10;
static constexpr int DIGIT_WIDTH = 6;
static constexpr int DIGIT_HEIGHT = 7;

// Layout on 15x17 matrix (y = 0 is bottom, y = 16 is top):
//   Hours (top):    y = 9..15, x = 1..6 and x = 8..13
//   Center gap:     y = 8 (and x = 7 between digits)
//   Minutes (bot):  y = 1..7,  x = 1..6 and x = 8..13
//   Outer border:   1 LED margin on all four sides
static constexpr int LEFT_DIGIT_X  = 1;
static constexpr int RIGHT_DIGIT_X = 8;
static constexpr int HOUR_TOP_Y    = 15;
static constexpr int MINUTE_TOP_Y  = 7;

// Minimalist static palette: crisp white hours, softer cool-blue minutes
static const CRGB HOUR_COLOR(255, 250, 240);
static const CRGB MINUTE_COLOR(80, 160, 225);

static void drawDigit6x7(uint8_t glyphIdx, int startX, int topY, const CRGB& color) {
    if (glyphIdx > GLYPH_DASH) return;

    for (int row = 0; row < DIGIT_HEIGHT; row++) {
        uint8_t rowBits = FONT_6X7[glyphIdx][row];
        int py = topY - row;
        if (py < 0 || py >= MATRIX_HEIGHT) continue;

        for (int col = 0; col < DIGIT_WIDTH; col++) {
            if (rowBits & (1 << (DIGIT_WIDTH - 1 - col))) {
                int px = startX + col;
                if (px >= 0 && px < MATRIX_WIDTH) {
                    leds[getLEDIndex(px, py)] = color;
                }
            }
        }
    }
}

void drawClock() {
    FastLED.clear();

    bool fullColor = LEDManager::isActiveFullColor();
    uint8_t customHue = LEDManager::getActiveHue();
    CRGB hourColor = fullColor ? HOUR_COLOR : CRGB(CHSV(customHue, 220, 255));
    CRGB minuteColor = fullColor ? MINUTE_COLOR : CRGB(CHSV(customHue, 255, 130));

    time_t now = 0;
    time(&now);

    // Check if NTP time has been synced (epoch > Nov 2023)
    if (now < 1700000000) {
        // Gently breathing dashes while waiting for NTP sync
        float phase = (float)millis() / 600.0f;
        uint8_t bri = (uint8_t)(70 + 80 * ((sinf(phase) + 1.0f) * 0.5f));
        CRGB syncColor = fullColor
                             ? CRGB(bri / 2, (uint8_t)(bri * 0.8f), bri)
                             : CRGB(CHSV(customHue, 220, bri));
        drawDigit6x7(GLYPH_DASH, LEFT_DIGIT_X, HOUR_TOP_Y, syncColor);
        drawDigit6x7(GLYPH_DASH, RIGHT_DIGIT_X, HOUR_TOP_Y, syncColor);
        drawDigit6x7(GLYPH_DASH, LEFT_DIGIT_X, MINUTE_TOP_Y, syncColor);
        drawDigit6x7(GLYPH_DASH, RIGHT_DIGIT_X, MINUTE_TOP_Y, syncColor);
        return;
    }

    struct tm timeinfo;
    localtime_r(&now, &timeinfo);

    // 12-hour (01..12) or 24-hour (00..23) format with leading zero to keep the 2x2 square balanced
    int displayHour = timeinfo.tm_hour;
    if (!LEDManager::isClock24Hour()) {
        displayHour = displayHour % 12;
        if (displayHour == 0) {
            displayHour = 12;
        }
    }
    int minute = timeinfo.tm_min;

    uint8_t hTens = displayHour / 10;
    uint8_t hOnes = displayHour % 10;
    uint8_t mTens = minute / 10;
    uint8_t mOnes = minute % 10;

    // Top row: Hours
    drawDigit6x7(hTens, LEFT_DIGIT_X, HOUR_TOP_Y, hourColor);
    drawDigit6x7(hOnes, RIGHT_DIGIT_X, HOUR_TOP_Y, hourColor);

    // Bottom row: Minutes
    drawDigit6x7(mTens, LEFT_DIGIT_X, MINUTE_TOP_Y, minuteColor);
    drawDigit6x7(mOnes, RIGHT_DIGIT_X, MINUTE_TOP_Y, minuteColor);
}
