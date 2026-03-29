#pragma once

#include <cstdint>
#include "domain_models.hpp"

namespace amaranthus {

class DeviceRegistry {
private:
    SystemState& state;
    uint32_t offline_timeout_ms;

public:
    /**
     * @brief Constructs the registry tied to the central deterministic memory block.
     * @param system_state Reference to the globally allocated SystemState.
     * @param timeout_ms Duration in milliseconds before a device is considered OFFLINE (default: 30s).
     */
    DeviceRegistry(SystemState& system_state, uint32_t timeout_ms = 30000);

    /**
     * @brief Locates a device by its unique ID.
     * @return Pointer to the existing Device struct, or nullptr if not found.
     */
    Device* find_device(const char* device_id);

    /**
     * @brief Registers a newly discovered device or updates an existing one on boot.
     * @return true if successfully inserted or updated, false if the registry is full.
     */
    bool register_device(const char* device_id, const char* ip_address, uint32_t current_time_ms, uint32_t fw_version);

    /**
     * @brief Submits a vital status update from a device.
     * @return true if device was known, false if device_id is unrecognized.
     */
    bool process_heartbeat(const char* device_id, uint32_t current_time_ms, DeviceState new_state, PhasePair pair, bool fault);

    /**
     * @brief Iterates the entire registry array checking timestamps, flagging offline machines.
     * This handles generic uint32_t overflow (rollover) automatically given standard C++ math rules.
     */
    void check_offline_devices(uint32_t current_time_ms);
};

} // namespace amaranthus
