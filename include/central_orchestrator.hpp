#pragma once

#include "domain_models.hpp"
#include "device_registry.hpp"
#include "queue_manager.hpp"
#include "central_session_manager.hpp"
#include "phase_allocation_engine.hpp"

namespace amaranthus {

/**
 * @brief Instructs the outer networking shell on what physical command to shoot into the Wi-Fi ether.
 */
enum class OrchestratorActionType {
    NONE = 0,           // No action required
    SEND_START_CMD,     // Instruct networking to issue POST /start_charging to Edge
    SEND_STOP_CMD,      // Instruct networking to issue POST /stop_charging to Edge
    REJECT_REQUEST,     // Request invalidated (Device broken, unknown, etc.)
    QUEUED_REQUEST      // Request accepted logically but bounded by physics, dumped in FIFO
};

struct OrchestratorResult {
    OrchestratorActionType action;
    char target_device_id[16];
    char target_ip[16];
    PhasePair allocated_pair; 
    uint32_t session_id;
};

class CentralOrchestrator {
private:
    SystemState& state;
    DeviceRegistry& registry;
    QueueManager& queue;
    CentralSessionManager& sessions;

    /**
     * @brief Universal internal pipe to lock capabilities on a specific User/Device grouping.
     */
    OrchestratorResult attempt_allocation(const char* device_id, const char* user_id, int32_t required_ma, uint32_t current_time_ms);

    /**
     * @brief Cross-references Session states with Device states to detect reboots or lost events.
     */
    void reconcile_states(uint32_t current_time_ms);

public:
    CentralOrchestrator(SystemState& st, DeviceRegistry& reg, QueueManager& qm, CentralSessionManager& sm);

    /**
     * @brief Forces a logical synchronization between Central and all known Edge devices.
     * Used exclusively on system boot to reconcile NVS state with physical hardware reality.
     */
    void startup_reconciliation(QueueHandle_t command_queue);

    // ===================================
    // App Request Interactions
    // ===================================
    OrchestratorResult handle_start_request(const char* device_id, const char* user_id, int32_t required_ma, uint32_t current_time_ms);
    OrchestratorResult handle_stop_request(const char* device_id, uint32_t current_time_ms);

    // ===================================
    // Edge Hardware Event Processing
    // ===================================
    /**
     * @brief Processes physical Edge states. Now returns a cascading OrchestratorResult 
     * in the event a 'CHARGE_STOPPED' frees resources and we must allocate the queued request automatically.
     */
    OrchestratorResult process_device_event(const char* device_id, const char* event_type, uint32_t session_id, uint32_t current_time_ms);

    // ===================================
    // Background Loops
    // ===================================
    /**
     * @brief Inspects the FIFO head against current math. Strictly prevents starvation.
     */
    OrchestratorResult process_queue(uint32_t current_time_ms);
    
    /**
     * @brief Checks system vitality. Checks timeouts. If limits randomly free up due to panic aborts, Cascade tests the Queue.
     */
    OrchestratorResult tick(uint32_t current_time_ms);
};

} // namespace amaranthus
