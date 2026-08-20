#ifndef WEB_MANAGER_H
#define WEB_MANAGER_H

#include <Arduino.h>

namespace WebManager {
    // Initialize the WebServer, endpoints, and WiFi AP/STA status
    void init();

    // Call this inside the main Arduino loop to handle client requests
    void update();

    // -- diyHue Compatibility Interfaces --
    bool isOn();
    void setOn(bool on);
    bool isDiyHueOn();
    void getRgbColor(uint8_t& r, uint8_t& g, uint8_t& b);
    uint8_t getBrightness();
    bool hasNewCommand();
    void clearNewCommand();

    // Push the current visualizer configuration/status to the C3 remote control
    void pushStatusToRemote();

    // Pull current state from diyHue bridge to sync settings
    void syncStateWithDiyHue();
}

#endif // WEB_MANAGER_H
