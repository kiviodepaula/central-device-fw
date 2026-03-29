#include "central_session_manager.hpp"
#include "sync_utils.hpp"
#include <cstring>
#include <atomic>

namespace amaranthus {

CentralSessionManager::CentralSessionManager(SystemState& system_state, uint32_t startup_timeout)
    : state(system_state), startup_timeout_ms(startup_timeout) {}

void CentralSessionManager::recalculate_total_load() {
    StateGuard guard(state.state_mutex);
    if (!guard.is_held()) return;  // Failed to acquire mutex
    
    state.phases.current_A_ma = 0;
    state.phases.current_B_ma = 0;
    state.phases.current_C_ma = 0;

    for (uint32_t i = 0; i < state.session_count; ++i) {
        Session& s = state.active_sessions[i];
        if (s.state == SessionState::ALLOCATED || s.state == SessionState::STARTING || 
            s.state == SessionState::CHARGING || s.state == SessionState::STOPPING) {
            apply_phase_load(s.allocated_pair, s.allocated_current_ma, true);
        }
    }
}

void CentralSessionManager::apply_phase_load(PhasePair pair, int32_t ma, bool add) {
    // Assumes caller already holds state_mutex (called from within critical section)
    int32_t modifier = add ? ma : -ma;
    
    // Calculate proposed values
    int32_t new_A = state.phases.current_A_ma;
    int32_t new_B = state.phases.current_B_ma;
    int32_t new_C = state.phases.current_C_ma;
    
    if (pair == PhasePair::AB || pair == PhasePair::AC) new_A += modifier;
    if (pair == PhasePair::AB || pair == PhasePair::BC) new_B += modifier;
    if (pair == PhasePair::AC || pair == PhasePair::BC) new_C += modifier;

    // FIXED (Issue #9): REJECT negative loads instead of clamping
    // This catches logical errors and prevents silent state corruption
    if (new_A < 0 || new_B < 0 || new_C < 0) {
        ESP_LOGE(TAG, "FATAL: Phase load underflow detected! "
                      "A:%ld→%ld, B:%ld→%ld, C:%ld→%ld "
                      "(pair=%d, modifier=%ld, add=%d)",
                 state.phases.current_A_ma, new_A,
                 state.phases.current_B_ma, new_B,
                 state.phases.current_C_ma, new_C,
                 (int)pair, (int32_t)modifier, add ? 1 : 0);
        // DO NOT apply changes - reject the operation entirely
        // This indicates a logical bug in the orchestrator (double-remove, etc)
        return;  // Operation rejected
    }

    // Apply only after validation passes
    state.phases.current_A_ma = new_A;
    state.phases.current_B_ma = new_B;
    state.phases.current_C_ma = new_C;
    
    ESP_LOGD(TAG, "Phase load updated (add=%d): A=%ld, B=%ld, C=%ld",
             add ? 1 : 0, state.phases.current_A_ma, state.phases.current_B_ma, state.phases.current_C_ma);
}

uint32_t CentralSessionManager::generate_session_id() {
    // FIXED: Use atomic to prevent concurrent ID collisions (thread-safe)
    // This counter can be incremented from multiple threads without race condition
    static std::atomic<uint32_t> next_id(1);
    return next_id++;  // Atomic post-increment: returns old value, increments safely
}

void CentralSessionManager::remove_session(uint32_t index) {
    // Assumes caller already holds state_mutex (called from within critical section)
    if (index >= state.session_count) return;
    for (uint32_t i = index; i < state.session_count - 1; ++i) {
        state.active_sessions[i] = state.active_sessions[i+1];
    }
    state.session_count--;
    std::memset(&state.active_sessions[state.session_count], 0, sizeof(Session)); // Nuke history cleanly
}

Session* CentralSessionManager::create_session(const char* device_id, const char* user_id, int32_t required_ma) {
    StateGuard guard(state.state_mutex);
    if (!guard.is_held()) return nullptr;  // Failed to acquire mutex
    
    if (state.session_count >= SystemState::MAX_SESSIONS) return nullptr;
    if (!device_id || !user_id) return nullptr;

    Session& s = state.active_sessions[state.session_count];
    s.session_id = generate_session_id();
    
    std::strncpy(s.device_id, device_id, sizeof(s.device_id) - 1);
    s.device_id[sizeof(s.device_id) - 1] = '\0';
    
    std::strncpy(s.user_id, user_id, sizeof(s.user_id) - 1);
    s.user_id[sizeof(s.user_id) - 1] = '\0';
    
    s.allocated_current_ma = required_ma;
    s.state = SessionState::REQUESTED;
    s.allocated_pair = PhasePair::NONE;
    
    state.session_count++;
    return &state.active_sessions[state.session_count - 1]; // Return live pointer
}

Session* CentralSessionManager::find_session(uint32_t session_id) {
    StateGuard guard(state.state_mutex);
    if (!guard.is_held()) return nullptr;  // Failed to acquire mutex
    
    for (uint32_t i = 0; i < state.session_count; ++i) {
        if (state.active_sessions[i].session_id == session_id) return &state.active_sessions[i];
    }
    return nullptr;
}

Session* CentralSessionManager::find_active_session_by_device(const char* device_id) {
    StateGuard guard(state.state_mutex);
    if (!guard.is_held()) return nullptr;  // Failed to acquire mutex
    
    if (!device_id) return nullptr;
    for (uint32_t i = 0; i < state.session_count; ++i) {
        if (std::strncmp(state.active_sessions[i].device_id, device_id, sizeof(state.active_sessions[i].device_id)) == 0) {
            return &state.active_sessions[i];
        }
    }
    return nullptr;
}


bool CentralSessionManager::allocate_session(uint32_t session_id, PhasePair pair) {
    StateGuard guard(state.state_mutex);
    if (!guard.is_held()) return false;  // Failed to acquire mutex
    
    Session* s = nullptr;
    for (uint32_t i = 0; i < state.session_count; ++i) {
        if (state.active_sessions[i].session_id == session_id) {
            s = &state.active_sessions[i];
            break;
        }
    }
    
    if (!s || s->state != SessionState::REQUESTED) return false;
    
    s->allocated_pair = pair;
    s->state = SessionState::ALLOCATED;
    
    // Critical: The mathematical phase limitations are seized right here! 
    apply_phase_load(pair, s->allocated_current_ma, true);
    return true;
}

bool CentralSessionManager::mark_starting(uint32_t session_id, uint32_t current_time_ms) {
    StateGuard guard(state.state_mutex);
    if (!guard.is_held()) return false;  // Failed to acquire mutex
    
    Session* s = nullptr;
    for (uint32_t i = 0; i < state.session_count; ++i) {
        if (state.active_sessions[i].session_id == session_id) {
            s = &state.active_sessions[i];
            break;
        }
    }
    
    if (!s || s->state != SessionState::ALLOCATED) return false;
    
    s->state = SessionState::STARTING;
    s->start_timestamp = current_time_ms; // Lock in the timeout tracker
    return true;
}

bool CentralSessionManager::confirm_charging(uint32_t session_id) {
    StateGuard guard(state.state_mutex);
    if (!guard.is_held()) return false;  // Failed to acquire mutex
    
    Session* s = nullptr;
    for (uint32_t i = 0; i < state.session_count; ++i) {
        if (state.active_sessions[i].session_id == session_id) {
            s = &state.active_sessions[i];
            break;
        }
    }
    
    // Allow progression from ALLOCATED or STARTING depending on HTTP transport latency
    if (!s || (s->state != SessionState::STARTING && s->state != SessionState::ALLOCATED)) return false;
    
    s->state = SessionState::CHARGING;
    return true;
}

bool CentralSessionManager::mark_stopping(uint32_t session_id) {
    StateGuard guard(state.state_mutex);
    if (!guard.is_held()) return false;  // Failed to acquire mutex
    
    Session* s = nullptr;
    for (uint32_t i = 0; i < state.session_count; ++i) {
        if (state.active_sessions[i].session_id == session_id) {
            s = &state.active_sessions[i];
            break;
        }
    }
    
    if (!s || (s->state != SessionState::CHARGING && s->state != SessionState::STARTING)) return false;
    
    s->state = SessionState::STOPPING; // Phase limit is intentionally NOT released yet.
    return true;
}

bool CentralSessionManager::confirm_finished(uint32_t session_id, uint32_t end_time_ms) {
    StateGuard guard(state.state_mutex);
    if (!guard.is_held()) return false;  // Failed to acquire mutex
    
    for (uint32_t i = 0; i < state.session_count; ++i) {
        Session& s = state.active_sessions[i];
        if (s.session_id == session_id) {
            // Deduct potentials.
            if (s.state == SessionState::ALLOCATED || s.state == SessionState::STARTING || 
                s.state == SessionState::CHARGING || s.state == SessionState::STOPPING) {
                apply_phase_load(s.allocated_pair, s.allocated_current_ma, false);
            }
            
            // At this point in an OS flow, you would memcpy output payload to `History NVS` or logs.
            remove_session(i);
            return true;
        }
    }
    return false;
}

bool CentralSessionManager::fail_session(uint32_t session_id, uint32_t end_time_ms) {
    StateGuard guard(state.state_mutex);
    if (!guard.is_held()) return false;  // Failed to acquire mutex
    
    for (uint32_t i = 0; i < state.session_count; ++i) {
        Session& s = state.active_sessions[i];
        if (s.session_id == session_id) {
            // Strictly recover grid capabilities if they were ever logically reserved.
            if (s.state == SessionState::ALLOCATED || s.state == SessionState::STARTING || 
                s.state == SessionState::CHARGING || s.state == SessionState::STOPPING) {
                apply_phase_load(s.allocated_pair, s.allocated_current_ma, false);
            }
            remove_session(i);
            return true;
        }
    }
    return false;
}

void CentralSessionManager::check_timeouts(uint32_t current_time_ms) {
    StateGuard guard(state.state_mutex);
    if (!guard.is_held()) return;  // Failed to acquire mutex
    
    // We must traverse array strictly backward since fail_session will dynamically truncate elements out of sequence.
    for (int32_t i = state.session_count - 1; i >= 0; --i) {
        Session& s = state.active_sessions[i];
        if (s.state == SessionState::STARTING) {
            uint32_t delta = current_time_ms - s.start_timestamp;
            if (delta > startup_timeout_ms) {
                // The edge contactor failed to ignite and affirm reality. Abort instantly.
                // Note: fail_session internally modifies session_count, traversing backwards is safe.
                if (s.session_id != 0) {  // Ensure s is still valid before calling fail_session
                    fail_session(s.session_id, current_time_ms);
                }
            }
        }
    }
}

} // namespace amaranthus
