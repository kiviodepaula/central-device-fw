#include "device_registry.hpp"
#include "sync_utils.hpp"
#include <cstring>

namespace amaranthus {

DeviceRegistry::DeviceRegistry(SystemState& system_state, uint32_t timeout_ms) 
    : state(system_state), offline_timeout_ms(timeout_ms) {
}

Device* DeviceRegistry::find_device(const char* device_id) {
    if (device_id == nullptr) return nullptr;
    
    StateGuard guard(state.state_mutex);
    if (!guard.is_held()) return nullptr;  // Failed to acquire mutex
    
    for (uint32_t i = 0; i < state.device_count; ++i) {
        // Safe string comparison based on array size
        if (std::strncmp(state.devices[i].device_id, device_id, sizeof(state.devices[i].device_id)) == 0) {
            return &state.devices[i];
        }
    }
    return nullptr;
}

bool DeviceRegistry::register_device(const char* device_id, const char* ip_address, uint32_t current_time_ms, uint32_t fw_version) {
    if (device_id == nullptr || ip_address == nullptr) return false;

    StateGuard guard(state.state_mutex);
    if (!guard.is_held()) return false;  // Failed to acquire mutex

    Device* dev = nullptr;
    
    // Search for existing device within critical section
    for (uint32_t i = 0; i < state.device_count; ++i) {
        if (std::strncmp(state.devices[i].device_id, device_id, sizeof(state.devices[i].device_id)) == 0) {
            dev = &state.devices[i];
            break;
        }
    }
    
    if (dev != nullptr) {
        // Exists, update fields
        std::strncpy(dev->ip_address, ip_address, sizeof(dev->ip_address) - 1);
        // Ensure null-termination
        dev->ip_address[sizeof(dev->ip_address) - 1] = '\0';
        
        dev->last_seen_timestamp = current_time_ms;
        dev->firmware_version = fw_version;
        // If it was offline, bring back to STANDBY. Hard states like CHARGING should be synchronized later via heartbeat.
        if (dev->state == DeviceState::OFFLINE || dev->state == DeviceState::UNAVAILABLE) {
            dev->state = DeviceState::STANDBY;
            dev->current_pair = PhasePair::NONE;
        }
        return true;
    }

    // New device
    if (state.device_count >= SystemState::MAX_DEVICES) {
        return false; // Hardware limits reached
    }

    Device& new_dev = state.devices[state.device_count];
    
    std::strncpy(new_dev.device_id, device_id, sizeof(new_dev.device_id) - 1);
    new_dev.device_id[sizeof(new_dev.device_id) - 1] = '\0';
    
    std::strncpy(new_dev.ip_address, ip_address, sizeof(new_dev.ip_address) - 1);
    new_dev.ip_address[sizeof(new_dev.ip_address) - 1] = '\0';
    
    new_dev.last_seen_timestamp = current_time_ms;
    new_dev.firmware_version = fw_version;
    new_dev.state = DeviceState::STANDBY;
    new_dev.current_pair = PhasePair::NONE;
    new_dev.has_fault = false;

    state.device_count++;
    return true;
}

bool DeviceRegistry::process_heartbeat(const char* device_id, uint32_t current_time_ms, DeviceState new_state, PhasePair pair, bool fault) {
    if (device_id == nullptr) return false;
    
    StateGuard guard(state.state_mutex);
    if (!guard.is_held()) return false;  // Failed to acquire mutex
    
    Device* dev = nullptr;
    
    // Search for device within critical section
    for (uint32_t i = 0; i < state.device_count; ++i) {
        if (std::strncmp(state.devices[i].device_id, device_id, sizeof(state.devices[i].device_id)) == 0) {
            dev = &state.devices[i];
            break;
        }
    }
    
    if (dev == nullptr) return false; // Rejected: unknown device

    dev->last_seen_timestamp = current_time_ms;
    dev->state = new_state;
    dev->current_pair = pair;
    dev->has_fault = fault;

    return true;
}

void DeviceRegistry::check_offline_devices(uint32_t current_time_ms) {
    StateGuard guard(state.state_mutex);
    if (!guard.is_held()) return;  // Failed to acquire mutex
    
    for (uint32_t i = 0; i < state.device_count; ++i) {
        Device& dev = state.devices[i];
        
        if (dev.state != DeviceState::OFFLINE && dev.state != DeviceState::UNAVAILABLE) {
            // Unsigned 32-bit math handles the Time/Tick rollover implicitly
            uint32_t delta = current_time_ms - dev.last_seen_timestamp;
            
            if (delta > offline_timeout_ms) {
                dev.state = DeviceState::OFFLINE;
                // Since edge is physical source of truth, if we lose networking, we wipe its logical PhasePair map.
                // The Reconciliation / Allocation engine picks up this clearance later.
                dev.current_pair = PhasePair::NONE;
            }
        }
    }
}

} // namespace amaranthus
