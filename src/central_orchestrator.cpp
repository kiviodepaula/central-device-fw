#include "central_orchestrator.hpp"
#include <cstring>

namespace amaranthus {

CentralOrchestrator::CentralOrchestrator(SystemState& st, DeviceRegistry& reg, QueueManager& qm, CentralSessionManager& sm)
    : state(st), registry(reg), queue(qm), sessions(sm) {}

void CentralOrchestrator::startup_reconciliation(QueueHandle_t command_queue) {
    // FIXED (Issue #5): Protect with mutex to prevent buffer overflow
    amaranthus::StateGuard guard(state.state_mutex);
    if (!guard.is_held()) {
        ESP_LOGE(TAG, "Failed to acquire mutex for startup reconciliation!");
        return;
    }
    
    state.mode = SystemMode::BOOTING;
    
    // Mark all existing devices as SYNC_PENDING (safe - mutex held)
    for (uint32_t i = 0; i < state.device_count; ++i) {
        Device& dev = state.devices[i];
        dev.sync_pending = true;
        
        // Push a "Status Query" command to the Http Client
        EdgeCommand cmd;
        cmd.type = EdgeCommandType::GET_STATUS;
        std::strncpy(cmd.target_ip, dev.ip_address, sizeof(cmd.target_ip)-1);
        cmd.target_ip[sizeof(cmd.target_ip)-1] = '\0';
        std::strncpy(cmd.device_id, dev.device_id, sizeof(cmd.device_id)-1);
        cmd.device_id[sizeof(cmd.device_id)-1] = '\0';
        
        if (xQueueSend(command_queue, &cmd, 0) != pdTRUE) {
            ESP_LOGW(TAG, "Command queue full during reconciliation, dropping GET_STATUS for %s", cmd.device_id);
        }
    }

    if (state.device_count == 0) {
        state.mode = SystemMode::OPERATIONAL;
    }
    
    ESP_LOGI(TAG, "Startup reconciliation: marked %lu devices for sync", state.device_count);
    // Guard released automatically here
}

OrchestratorResult CentralOrchestrator::attempt_allocation(const char* device_id, const char* user_id, int32_t required_ma, uint32_t current_time_ms) {
    OrchestratorResult res = { OrchestratorActionType::REJECT_REQUEST, "", "", PhasePair::NONE, 0 };
    
    // Safety Lock: Reject all new allocations during BOOTING
    if (state.mode == SystemMode::BOOTING) {
        return res;
    }

    // FIXED (Issue #3): Keep mutex held during entire allocation to prevent TOCTOU vulnerability
    amaranthus::StateGuard guard(state.state_mutex);
    if (!guard.is_held()) return res;
    
    // Find device within critical section (safe - mutex held)
    Device* dev = nullptr;
    for (uint32_t i = 0; i < state.device_count; ++i) {
        if (std::strncmp(state.devices[i].device_id, device_id, sizeof(state.devices[i].device_id)) == 0) {
            dev = &state.devices[i];
            break;
        }
    }
    
    if (!dev || dev->state == DeviceState::OFFLINE || dev->state == DeviceState::UNAVAILABLE || dev->has_fault) {
        return res;  // Mutex still held
    }

    // Check for existing session (within critical section)
    Session* existing = nullptr;
    for (uint32_t i = 0; i < state.session_count; ++i) {
        if (std::strncmp(state.active_sessions[i].device_id, device_id, sizeof(state.active_sessions[i].device_id)) == 0) {
            existing = &state.active_sessions[i];
            break;
        }
    }
    if (existing != nullptr) return res;  // Mutex still held

    // Evaluate best pair (reads phase state - safe within critical section)
    PhasePair best_pair = PhaseAllocationEngine::evaluate_best_pair(state.phases, required_ma);
    
    if (best_pair != PhasePair::NONE) {
        // Create session (will acquire its own nested mutex - safe with recursive mutex)
        // Note: This releases and re-acquires the outer mutex internally
        Session* new_session = sessions.create_session(device_id, user_id, required_ma);
        if (new_session) {
            // Re-validate device after nested mutex operations
            dev = nullptr;
            for (uint32_t i = 0; i < state.device_count; ++i) {
                if (std::strncmp(state.devices[i].device_id, device_id, sizeof(state.devices[i].device_id)) == 0) {
                    dev = &state.devices[i];
                    break;
                }
            }
            
            if (dev && dev->state != DeviceState::OFFLINE && dev->state != DeviceState::UNAVAILABLE && !dev->has_fault) {
                sessions.allocate_session(new_session->session_id, best_pair);
                sessions.mark_starting(new_session->session_id, current_time_ms);
                
                // Safe to use dev->ip_address (still under recursive mutex)
                res.action = OrchestratorActionType::SEND_START_CMD;
                std::strncpy(res.target_device_id, dev->device_id, sizeof(res.target_device_id)-1);
                res.target_device_id[sizeof(res.target_device_id)-1] = '\0';
                std::strncpy(res.target_ip, dev->ip_address, sizeof(res.target_ip)-1);
                res.target_ip[sizeof(res.target_ip)-1] = '\0';
                res.allocated_pair = best_pair;
                res.session_id = new_session->session_id;
                return res;
            }
        }
    }
    // Guard released automatically here
    return res;
}

OrchestratorResult CentralOrchestrator::handle_start_request(const char* device_id, const char* user_id, int32_t required_ma, uint32_t current_time_ms) {
    OrchestratorResult res = attempt_allocation(device_id, user_id, required_ma, current_time_ms);
    
    if (res.action == OrchestratorActionType::REJECT_REQUEST) {
        // Even if we reject for BOOTING, we don't queue yet to avoid grid complexity during sync.
        if (state.mode == SystemMode::BOOTING) return res;

        if (sessions.find_active_session_by_device(device_id) != nullptr) {
            return res; // Prevent duplicate queuing if device is already active
        }

        Device* dev = registry.find_device(device_id);
        if (dev && dev->state != DeviceState::OFFLINE && dev->state != DeviceState::UNAVAILABLE && !dev->has_fault) {
            uint32_t entry_id = current_time_ms;
            if (queue.enqueue(entry_id, device_id, user_id, required_ma, current_time_ms)) {
                res.action = OrchestratorActionType::QUEUED_REQUEST;
            }
        }
    }
    return res;
}

OrchestratorResult CentralOrchestrator::handle_stop_request(const char* device_id, uint32_t current_time_ms) {
    OrchestratorResult res = { OrchestratorActionType::REJECT_REQUEST, "", "", PhasePair::NONE, 0 };
    Session* s = sessions.find_active_session_by_device(device_id);
    if (!s) return res;

    Device* dev = registry.find_device(device_id);
    sessions.mark_stopping(s->session_id);
    
    res.action = OrchestratorActionType::SEND_STOP_CMD;
    std::strncpy(res.target_device_id, device_id, sizeof(res.target_device_id)-1);
    if (dev) std::strncpy(res.target_ip, dev->ip_address, sizeof(res.target_ip)-1);
    res.session_id = s->session_id;
    return res;
}

OrchestratorResult CentralOrchestrator::process_device_event(const char* device_id, const char* event_type, uint32_t session_id, uint32_t current_time_ms) {
    OrchestratorResult res = { OrchestratorActionType::NONE, "", "", PhasePair::NONE, 0 };
    
    // Clear sync_pending for this device upon ANY valid communication
    Device* d = registry.find_device(device_id);
    if (d) d->sync_pending = false;

    Session* s = sessions.find_session(session_id);
    
    // If session is already gone, this event is likely a duplicate or late arrival.
    if (!s) return res;

    if (std::strcmp(event_type, "CHARGE_STARTED") == 0) {
        if (sessions.confirm_charging(session_id)) {
            Device* dev = registry.find_device(device_id);
            if (dev) {
                dev->state = DeviceState::CHARGING;
                dev->current_pair = s->allocated_pair;
            }
        }
    } 
    else if (std::strcmp(event_type, "CHARGE_STOPPED") == 0) {
        sessions.confirm_finished(session_id, current_time_ms);
        Device* dev = registry.find_device(device_id);
        if (dev) {
            dev->state = DeviceState::STANDBY;
            dev->current_pair = PhasePair::NONE;
        }
        return process_queue(current_time_ms);
    }
    else if (std::strcmp(event_type, "FAULT") == 0 || std::strcmp(event_type, "CHARGE_NOT_STARTED") == 0) {
        sessions.fail_session(session_id, current_time_ms);
        Device* dev = registry.find_device(device_id);
        if (dev) {
            dev->has_fault = true;
            dev->state = DeviceState::FAULT; 
            dev->current_pair = PhasePair::NONE;
        }
        return process_queue(current_time_ms);
    }
    return res;
}

void CentralOrchestrator::reconcile_states(uint32_t current_time_ms) {
    // 1. Handle BOOTING timeout
    if (state.mode == SystemMode::BOOTING) {
        bool any_pending = false;
        for (uint32_t i = 0; i < state.device_count; ++i) {
            if (state.devices[i].sync_pending) {
                any_pending = true;
                break;
            }
        }
        
        // Timeout after 30 seconds of booting
        uint32_t boot_delta = current_time_ms - state.boot_timestamp;
        if (!any_pending || boot_delta > 30000) {
            state.mode = SystemMode::OPERATIONAL;
            // Any device still sync_pending is effectively OFFLINE for now
            for (uint32_t i = 0; i < state.device_count; ++i) {
                if (state.devices[i].sync_pending) {
                    state.devices[i].sync_pending = false;
                    state.devices[i].state = DeviceState::OFFLINE;
                }
            }
        }
    }

    // 2. Standard State Reconciliation
    for (int32_t i = (int32_t)state.session_count - 1; i >= 0; --i) {
        Session& s = state.active_sessions[i];
        Device* dev = registry.find_device(s.device_id);
        
        if (!dev || dev->state == DeviceState::OFFLINE) {
            sessions.fail_session(s.session_id, current_time_ms);
            continue;
        }

        if (s.state == SessionState::CHARGING && dev->state == DeviceState::STANDBY) {
            sessions.confirm_finished(s.session_id, current_time_ms);
        }
    }
}

OrchestratorResult CentralOrchestrator::process_queue(uint32_t current_time_ms) {
    OrchestratorResult res = { OrchestratorActionType::NONE, "", "", PhasePair::NONE, 0 };
    
    // Safety: Don't process queue during booting
    if (state.mode == SystemMode::BOOTING) return res;

    // FIXED (Issue #3): peek_next_valid now returns snapshot (safe value semantics)
    QueueEntrySnapshot head = queue.peek_next_valid();
    if (!head.valid) return res;  // Check valid flag instead of nullptr

    res = attempt_allocation(head.device_id, head.user_id, head.requested_current_ma, current_time_ms);
    
    if (res.action == OrchestratorActionType::SEND_START_CMD) {
        queue.pop_head();
    } else {
        res.action = OrchestratorActionType::NONE;
    }

    return res;
}

OrchestratorResult CentralOrchestrator::tick(uint32_t current_time_ms) {
    registry.check_offline_devices(current_time_ms);
    
    uint32_t initial_count = state.session_count;
    sessions.check_timeouts(current_time_ms);
    reconcile_states(current_time_ms);
    uint32_t final_count = state.session_count;

    if (initial_count != final_count) {
        return process_queue(current_time_ms);
    }
    
    return { OrchestratorActionType::NONE, "", "", PhasePair::NONE, 0 };
}

} // namespace amaranthus
