#include "http_client.hpp"
#include "esp_http_client.h"
#include "esp_log.h"
#include "cJSON.h"
#include <cstring>

static const char *TAG = "HTTP_CLIENT";
static const uint8_t MAX_RETRIES = 3;
static const uint32_t RETRY_DELAY_MS = 2000;

namespace amaranthus {

HttpClient::HttpClient(QueueHandle_t xCommandQueue) : command_queue(xCommandQueue) {}

void HttpClient::start(uint16_t stack_size, UBaseType_t priority) {
    xTaskCreate(client_task, "http_client_worker", stack_size, this, priority, nullptr);
}

void HttpClient::client_task(void *pvParameters) {
    HttpClient *self = (HttpClient*)pvParameters;
    EdgeCommand cmd;

    ESP_LOGI(TAG, "Worker task started");

    while (true) {
        if (xQueueReceive(self->command_queue, &cmd, portMAX_DELAY) == pdTRUE) {
            ESP_LOGI(TAG, "Processing command for %s at %s", cmd.device_id, cmd.target_ip);
            
            bool success = perform_request(cmd);
            
            if (!success && cmd.retry_count < MAX_RETRIES) {
                cmd.retry_count++;
                ESP_LOGW(TAG, "Request failed, re-enqueuing (Attempt %d/%d)", cmd.retry_count, MAX_RETRIES);
                vTaskDelay(pdMS_TO_TICKS(RETRY_DELAY_MS));
                xQueueSend(self->command_queue, &cmd, 0);
            } else if (!success) {
                ESP_LOGE(TAG, "Maximum retries reached for %s. Giving up.", cmd.device_id);
            }
        }
    }
}

bool HttpClient::perform_request(const EdgeCommand& cmd) {
    char url[64];
    const char* path = "/status"; // Default
    if (cmd.type == EdgeCommandType::START_CHARGING) path = "/start_charging";
    else if (cmd.type == EdgeCommandType::STOP_CHARGING) path = "/stop_charging";
    else if (cmd.type == EdgeCommandType::GET_STATUS) path = "/status";

    snprintf(url, sizeof(url), "http://%s%s", cmd.target_ip, path);

    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "device_id", cmd.device_id);
    cJSON_AddNumberToObject(root, "session_id", cmd.session_id);
    
    if (cmd.type == EdgeCommandType::START_CHARGING) {
        cJSON_AddNumberToObject(root, "pair", (uint8_t)cmd.pair);
        cJSON_AddNumberToObject(root, "amps", (double)cmd.ma / 1000.0);
    }

    char *post_data = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);

    esp_http_client_config_t config = {};
    config.url = url;
    config.method = HTTP_METHOD_POST;
    config.timeout_ms = 5000; // 5s timeout
    config.disable_auto_redirect = true;

    esp_http_client_handle_t client = esp_http_client_init(&config);
    esp_http_client_set_post_field(client, post_data, strlen(post_data));
    esp_http_client_set_header(client, "Content-Type", "application/json");

    esp_err_t err = esp_http_client_perform(client);
    bool success = false;

    if (err == ESP_OK) {
        int status_code = esp_http_client_get_status_code(client);
        if (status_code >= 200 && status_code < 300) {
            ESP_LOGI(TAG, "Request successful, status=%d", status_code);
            success = true;
        } else {
            ESP_LOGE(TAG, "Request failed with status=%d", status_code);
        }
    } else {
        ESP_LOGE(TAG, "HTTP client perform failed: %s", esp_err_to_name(err));
    }

    free(post_data);
    esp_http_client_cleanup(client);
    return success;
}

} // namespace amaranthus
