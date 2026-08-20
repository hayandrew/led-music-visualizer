#include "visualizers.h"
#include "led_manager.h"
#include "web_manager.h"
#include <FastLED.h>

void drawDiyHueColor() {
    if (WebManager::isDiyHueOn()) {
        uint8_t r, g, b;
        WebManager::getRgbColor(r, g, b);
        fill_solid(leds, NUM_LEDS, CRGB(r, g, b));
    } else {
        fill_solid(leds, NUM_LEDS, CRGB::Black);
    }
}
