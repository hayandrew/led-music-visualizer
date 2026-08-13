#ifndef SERVER_BLE_MANAGER_H
#define SERVER_BLE_MANAGER_H

#include <Arduino.h>

namespace BLEManager {
    // Initialize the BLE Server stack and start advertising
    void init();

    // Push the current local state to the connected BLE remote client via notifications
    void pushStatusToRemote();
}

#endif // SERVER_BLE_MANAGER_H
