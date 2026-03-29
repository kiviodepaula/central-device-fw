#pragma once

#include "domain_models.hpp"

namespace amaranthus {

class CentralSessionManager {
private:
    SystemState& state;
    uint32_t startup_timeout_ms;

    /**
     * @brief Modifies the global physical aggregate Phase map inside SystemState.
     * Prevents limits from diving below 0 structurally.
     */
    void apply_phase_load(PhasePair pair, int32_t ma, bool add);

    /**
     * @brief Generates an internal sequential token ID for mapping edge callbacks.
     */
    uint32_t generate_session_id();

    /**
     * @brief Gracefully scrubs the session array backwards freeing logical space for new users.
     */
    void remove_session(uint32_t index);

public:
    CentralSessionManager(SystemState& system_state, uint32_t startup_timeout = 60000);

    /**
     * @brief Re-sums all active session loads to ensure PhaseState is mathematically consistent with reality.
     * Essential after NVS recovery or power-on-reset.
     */
    void recalculate_total_load();

    // ===================================
    // Instantiation & Lookup
    // ===================================
    Session* create_session(const char* device_id, const char* user_id, int32_t required_ma);
    Session* find_session(uint32_t session_id);
    Session* find_active_session_by_device(const char* device_id);

    // ===================================
    // Lifecycle Progressions
    // ===================================
    
    /**
     * @brief Moves to ALLOCATED and locks the specific phase boundaries inside SystemState mathematically.
     */
    bool allocate_session(uint32_t session_id, PhasePair pair);

    /**
     * @brief Moves to STARTING. The command is flying through the Wifi air. The clock begins ticking.
     */
    bool mark_starting(uint32_t session_id, uint32_t current_time_ms);

    /**
     * @brief Edge physical hardware replies "I am charging!". State hardens into CHARGING.
     */
    bool confirm_charging(uint32_t session_id);

    /**
     * @brief App/Central decrees STOP. State shifts to STOPPING, but phases are technically held 
     * until the contactor physically dies.
     */
    bool mark_stopping(uint32_t session_id);

    /**
     * @brief Contactor goes dark. Phases are fully released mathematically to the open grid pool. Session is destroyed.
     */
    bool confirm_finished(uint32_t session_id, uint32_t end_time_ms);

    /**
     * @brief Forcible abort. Any seized capacities are released aggressively back. Session is erased.
     */
    bool fail_session(uint32_t session_id, uint32_t end_time_ms);

    // ===================================
    // Watchdog
    // ===================================
    /**
     * @brief Iterates sessions hunting for STARTING routines that have exceeded their 60s window.
     */
    void check_timeouts(uint32_t current_time_ms);
};

} // namespace amaranthus
