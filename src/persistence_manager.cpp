#include "persistence_manager.hpp"
#include "nvs_flash.h"
#include "esp_log.h"
#include <cstring>

static const char *TAG = "PERSISTENCE";
static const uint32_t CURRENT_VERSION = 1;

namespace amaranthus {

PersistenceManager::PersistenceManager() {}

esp_err_t PersistenceManager::init() {
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGW(TAG, "NVS partition truncated, erasing...");
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    return err;
}

esp_err_t PersistenceManager::save_state(const SystemState& state) {
    nvs_handle_t handle;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK) return err;

    StateMetadata meta = {
        state.device_count,
        state.session_count,
        state.queue_count,
        CURRENT_VERSION
    };

    // Save metadata
    err = nvs_set_blob(handle, KEY_METADATA, &meta, sizeof(meta));
    if (err != ESP_OK) goto cleanup;

    // Save PhaseState
    err = nvs_set_blob(handle, KEY_PHASES, &state.phases, sizeof(PhaseState));
    if (err != ESP_OK) goto cleanup;

    // Save Devices (only up to device_count to save space/time)
    if (state.device_count > 0) {
        err = nvs_set_blob(handle, KEY_DEVICES, state.devices, state.device_count * sizeof(Device));
        if (err != ESP_OK) goto cleanup;
    }

    // Save Sessions
    if (state.session_count > 0) {
        err = nvs_set_blob(handle, KEY_SESSIONS, state.active_sessions, state.session_count * sizeof(Session));
        if (err != ESP_OK) goto cleanup;
    }

    // Save Queue
    if (state.queue_count > 0) {
        err = nvs_set_blob(handle, KEY_QUEUE, state.fifo_queue, state.queue_count * sizeof(QueueEntry));
        if (err != ESP_OK) goto cleanup;
    }

    err = nvs_commit(handle);
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "System state persisted: %lu devs, %lu sess, %lu queue", 
                 meta.device_count, meta.session_count, meta.queue_count);
    }

cleanup:
    nvs_close(handle);
    return err;
}

void PersistenceManager::snapshot(const SystemState& live_state) {
    std::memcpy(&shadow_state, &live_state, sizeof(SystemState));
}

esp_err_t PersistenceManager::save_snapshot() {
    return save_state(shadow_state);
}

esp_err_t PersistenceManager::load_state(SystemState& state) {
    nvs_handle_t handle;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READONLY, &handle);
    if (err != ESP_OK) return err;

    StateMetadata meta;
    size_t required_size = sizeof(meta);
    err = nvs_get_blob(handle, KEY_METADATA, &meta, &required_size);
    if (err != ESP_OK) goto cleanup;

    if (meta.version != CURRENT_VERSION) {
        ESP_LOGW(TAG, "Version mismatch (Found %lu, Expected %u). Ignoring data.", meta.version, CURRENT_VERSION);
        err = ESP_ERR_NVS_NOT_FOUND;
        goto cleanup;
    }

    // FIXED (Issue #7): Validate bounds to prevent buffer overflow
    if (meta.device_count > SystemState::MAX_DEVICES ||
        meta.session_count > SystemState::MAX_SESSIONS ||
        meta.queue_count > SystemState::MAX_QUEUE) {
        ESP_LOGE(TAG, "FATAL: Loaded state exceeds limits! "
                      "devs=%lu (max %u), sessions=%lu (max %u), queue=%lu (max %u)",
                 meta.device_count, SystemState::MAX_DEVICES,
                 meta.session_count, SystemState::MAX_SESSIONS,
                 meta.queue_count, SystemState::MAX_QUEUE);
        err = ESP_ERR_NVS_INVALID_STATE;
        goto cleanup;
    }

    // Load PhaseState
    required_size = sizeof(PhaseState);
    nvs_get_blob(handle, KEY_PHASES, &state.phases, &required_size);

    // Load Devices (with bounds check)
    if (meta.device_count > 0) {
        required_size = meta.device_count * sizeof(Device);
        err = nvs_get_blob(handle, KEY_DEVICES, state.devices, &required_size);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Failed to load devices from NVS: %s", esp_err_to_name(err));
            goto cleanup;
        }
        
        // Validate loaded devices
        for (uint32_t i = 0; i < meta.device_count; ++i) {
            Device& d = state.devices[i];
            // Check for empty device ID (common sign of corruption)
            if (d.device_id[0] == '\0') {
                ESP_LOGW(TAG, "Device %lu has empty ID, resetting NVS", i);
                err = ESP_ERR_NVS_INVALID_STATE;
                goto cleanup;
            }
        }
        state.device_count = meta.device_count;
    }

    // Load Sessions (with bounds check)
    if (meta.session_count > 0) {
        required_size = meta.session_count * sizeof(Session);
        err = nvs_get_blob(handle, KEY_SESSIONS, state.active_sessions, &required_size);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Failed to load sessions from NVS: %s", esp_err_to_name(err));
            goto cleanup;
        }
        state.session_count = meta.session_count;
    }

    // Load Queue (with bounds check)
    if (meta.queue_count > 0) {
        required_size = meta.queue_count * sizeof(QueueEntry);
        err = nvs_get_blob(handle, KEY_QUEUE, state.fifo_queue, &required_size);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Failed to load queue from NVS: %s", esp_err_to_name(err));
            goto cleanup;
        }
        state.queue_count = meta.queue_count;
    }

    ESP_LOGI(TAG, "System state loaded and validated: %lu devs, %lu sess, %lu queue", 
             state.device_count, state.session_count, state.queue_count);

cleanup:
    nvs_close(handle);
    return err;
}
        state.session_count = meta.session_count;
    }

    // Load Queue
    if (meta.queue_count > 0) {
        required_size = meta.queue_count * sizeof(QueueEntry);
        nvs_get_blob(handle, KEY_QUEUE, state.fifo_queue, &required_size);
        state.queue_count = meta.queue_count;
    }

    ESP_LOGI(TAG, "System state restored: %lu devs, %lu sess, %lu queue", 
             state.device_count, state.session_count, state.queue_count);

cleanup:
    nvs_close(handle);
    return err;
}

esp_err_t PersistenceManager::clear_all() {
    nvs_handle_t handle;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK) return err;
    
    err = nvs_erase_all(handle);
    nvs_commit(handle);
    nvs_close(handle);
    return err;
}

} // namespace amaranthus
