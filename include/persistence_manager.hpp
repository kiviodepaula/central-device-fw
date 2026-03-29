#pragma once

#include "domain_models.hpp"
#include "esp_err.h"

namespace amaranthus {

class PersistenceManager {
private:
    const char* NVS_NAMESPACE = "amaranthus";
    const char* KEY_DEVICES = "devs";
    const char* KEY_SESSIONS = "sess";
    const char* KEY_QUEUE = "que";
    const char* KEY_PHASES = "phs";
    const char* KEY_METADATA = "meta";

    struct StateMetadata {
        uint32_t device_count;
        uint32_t session_count;
        uint32_t queue_count;
        uint32_t version;
    };

public:
    PersistenceManager();

    /**
     * @brief Initializes the NVS partition.
     */
    esp_err_t init();

    /**
     * @brief Persists the entire SystemState to NVS.
     * Uses blobs for large arrays to minimize key-value overhead.
     */
    esp_err_t save_state(const SystemState& state);

    /**
     * @brief Loads the SystemState from NVS if it exists.
     * @return ESP_OK if loaded, ESP_ERR_NVS_NOT_FOUND if no previous state exists.
     */
    esp_err_t load_state(SystemState& state);

    /**
     * @brief Wipes all persisted data. Use for factory resets.
     */
    esp_err_t clear_all();
};

} // namespace amaranthus
