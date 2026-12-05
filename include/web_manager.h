#ifndef WEB_MANAGER_H
#define WEB_MANAGER_H

#include <Arduino.h>

namespace WebManager {
    // Initialize the WebServer and HTTP endpoints
    void init();

    // Call this inside the main Arduino loop to handle client requests
    void update();

    // System power state
    bool isOn();
    void setOn(bool on);

    // Push the current visualizer configuration/status to the C3 remote control
    void pushStatusToRemote();
}

#endif // WEB_MANAGER_H
