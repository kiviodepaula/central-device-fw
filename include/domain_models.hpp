#pragma once

#include <cstdint>
#include <cstring>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

namespace amaranthus {

// ==========================================
// Enumerations
// ==========================================

enum class DeviceState : uint8_t {
    STANDBY = 0,
    CHARGING,
    FAULT,
    UNAVAILABLE,
    OFFLINE
};

enum class SessionState : uint8_t {
    REQUESTED = 0,
    ALLOCATED,
    STARTING,
    CHARGING,
    STOPPING,
    FINISHED,
    FAILED
};

enum class PhasePair : uint8_t {
    NONE = 0,
    AB,
    BC,
    AC
};

enum class SystemMode : uint8_t {
    BOOTING = 0,
    OPERATIONAL,
    MAINTENANCE
};

// ==========================================
// 1. Device Model
// ==========================================
struct Device {
    char device_id[16];
    char ip_address[16];
    uint32_t last_seen_timestamp; // System ticks or epoch
    DeviceState state;
    PhasePair current_pair;
    uint32_t firmware_version;
    bool has_fault;
    bool sync_pending; // Transient: indicates we are waiting for this device to reply after boot

    // Default constructor zero-initializes the struct for safe memory layout
    Device() {
        std::memset(this, 0, sizeof(Device));
        state = DeviceState::OFFLINE;
        current_pair = PhasePair::NONE;
        sync_pending = false;
    }
};

// ==========================================
// 2. Session Model
// ==========================================
struct Session {
    uint32_t session_id;
    char device_id[16];
    char user_id[32];
    SessionState state;
    PhasePair allocated_pair;
    int32_t allocated_current_ma; // milliAmps
    uint32_t start_timestamp;
    uint32_t end_timestamp;

    Session() {
        std::memset(this, 0, sizeof(Session));
        state = SessionState::REQUESTED;
        allocated_pair = PhasePair::NONE;
    }
};

// ==========================================
// 3. QueueEntry Model
// ==========================================
struct QueueEntry {
    uint32_t entry_id;
    char device_id[16];
    char user_id[32];
    uint32_t requested_timestamp;
    int32_t requested_current_ma; // milliAmps

    QueueEntry() {
        std::memset(this, 0, sizeof(QueueEntry));
    }
};

// ==========================================
// 4. PhaseState Model (IA, IB, IC)
// ==========================================
struct PhaseState {
    int32_t limit_A_ma;
    int32_t limit_B_ma;
    int32_t limit_C_ma;
    
    int32_t current_A_ma;
    int32_t current_B_ma;
    int32_t current_C_ma;

    PhaseState() {
        std::memset(this, 0, sizeof(PhaseState));
    }

    // Pure logic constraint check
    bool can_allocate(PhasePair pair, int32_t required_ma) const {
        switch (pair) {
            case PhasePair::AB: 
                return (current_A_ma + required_ma <= limit_A_ma) && (current_B_ma + required_ma <= limit_B_ma);
            case PhasePair::BC: 
                return (current_B_ma + required_ma <= limit_B_ma) && (current_C_ma + required_ma <= limit_C_ma);
            case PhasePair::AC: 
                return (current_A_ma + required_ma <= limit_A_ma) && (current_C_ma + required_ma <= limit_C_ma);
            default:
                return false;
        }
    }
};

// ==========================================
// 5. SystemState Model
// ==========================================
struct SystemState {
    // Fixed bounds to eliminate heap fragmentation and guarantee determinism.
    // Extremely crucial for embedded C++ and serialization (POD).
    static constexpr uint32_t MAX_DEVICES = 64;   
    static constexpr uint32_t MAX_SESSIONS = 64;
    static constexpr uint32_t MAX_QUEUE = 64;

    SystemMode mode;
    uint32_t boot_timestamp;
    PhaseState phases;
    
    Device devices[MAX_DEVICES];
    uint32_t device_count;

    Session active_sessions[MAX_SESSIONS];
    uint32_t session_count;

    QueueEntry fifo_queue[MAX_QUEUE];
    uint32_t queue_count;

    // Thread synchronization: Protects all read/write operations to prevent race conditions
    // Uses recursive mutex to allow same task to acquire multiple times (prevents deadlock)
    // Must be initialized via xSemaphoreCreateRecursiveMutex() in app_main() before component creation
    SemaphoreHandle_t state_mutex;

    SystemState() {
        std::memset(this, 0, sizeof(SystemState));
        mode = SystemMode::BOOTING;
        state_mutex = nullptr;  // Will be initialized in app_main()
    }
};

} // namespace amaranthus
