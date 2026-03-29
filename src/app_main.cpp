#include "esp_log.h"
#include "nvs_flash.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/event_groups.h"
#include "freertos/semphr.h"

#include "domain_models.hpp"
#include "sync_utils.hpp"
#include "http_server.hpp"
#include "http_client.hpp"
#include "device_registry.hpp"
#include "queue_manager.hpp"
#include "central_session_manager.hpp"
#include "central_orchestrator.hpp"
#include "persistence_manager.hpp"

static const char *TAG = "CENTRAL_APP";

// Global state and components (singleton pattern)
static amaranthus::SystemState g_system_state;
static amaranthus::DeviceRegistry *g_device_registry = nullptr;
static amaranthus::QueueManager *g_queue_manager = nullptr;
static amaranthus::CentralSessionManager *g_session_manager = nullptr;
static amaranthus::CentralOrchestrator *g_orchestrator = nullptr;
static amaranthus::PersistenceManager *g_persistence = nullptr;

// FreeRTOS queues
static QueueHandle_t g_event_queue = nullptr;
static QueueHandle_t g_command_queue = nullptr;

/**
 * @brief Heartbeat and health monitor task
 * Periodically checks device liveness and session timeouts
 */
void heartbeat_monitor_task(void *pvParameters) {
    TickType_t last_check = xTaskGetTickCount();
    const TickType_t check_interval = pdMS_TO_TICKS(5000);  // 5 seconds

    while (1) {
        TickType_t now = xTaskGetTickCount();
        if (now - last_check >= check_interval) {
            uint32_t current_time_ms = now / portTICK_PERIOD_MS;
            
            // Check for offline devices
            if (g_device_registry) {
                g_device_registry->check_offline_devices(current_time_ms);
            }

            // Check for timed-out sessions
            if (g_session_manager) {
                g_session_manager->check_timeouts(current_time_ms);
            }

            // Check queue for cascade processing
            if (g_orchestrator) {
                amaranthus::OrchestratorResult result = g_orchestrator->tick(current_time_ms);
                if (result.action != amaranthus::OrchestratorActionType::NONE) {
                    // Handle any cascading allocations
                    if (g_command_queue) {
                        amaranthus::EdgeCommand cmd;
                        cmd.type = (result.action == amaranthus::OrchestratorActionType::SEND_START_CMD) 
                                   ? amaranthus::EdgeCommandType::START_CHARGING 
                                   : amaranthus::EdgeCommandType::STOP_CHARGING;
                        std::strncpy(cmd.target_ip, result.target_ip, sizeof(cmd.target_ip) - 1);
                        cmd.target_ip[sizeof(cmd.target_ip) - 1] = '\0';
                        std::strncpy(cmd.device_id, result.target_device_id, sizeof(cmd.device_id) - 1);
                        cmd.device_id[sizeof(cmd.device_id) - 1] = '\0';
                        cmd.session_id = result.session_id;
                        cmd.pair = result.allocated_pair;
                        
                        xQueueSend(g_command_queue, &cmd, 0);
                    }
                }
            }

            last_check = now;
            ESP_LOGI(TAG, "Heartbeat check: devices=%d, sessions=%d, queue=%d",
                     g_system_state.device_count, g_system_state.session_count, g_system_state.queue_count);
        }

        vTaskDelay(pdMS_TO_TICKS(100));  // Check frequently for soft real-time behavior
    }
}

/**
 * @brief Queue processor task
 * Evaluates FIFO queue and attempts allocation when resources free
 */
void queue_processor_task(void *pvParameters) {
    while (1) {
        // Wait for BIT_RESOURCES_FREED event or periodic check
        vTaskDelay(pdMS_TO_TICKS(1000));  // Check queue every second

        if (g_orchestrator) {
            uint32_t current_time_ms = xTaskGetTickCount() / portTICK_PERIOD_MS;
            amaranthus::OrchestratorResult result = g_orchestrator->process_queue(current_time_ms);
            
            if (result.action == amaranthus::OrchestratorActionType::SEND_START_CMD && g_command_queue) {
                amaranthus::EdgeCommand cmd;
                cmd.type = amaranthus::EdgeCommandType::START_CHARGING;
                std::strncpy(cmd.target_ip, result.target_ip, sizeof(cmd.target_ip) - 1);
                cmd.target_ip[sizeof(cmd.target_ip) - 1] = '\0';
                std::strncpy(cmd.device_id, result.target_device_id, sizeof(cmd.device_id) - 1);
                cmd.device_id[sizeof(cmd.device_id) - 1] = '\0';
                cmd.session_id = result.session_id;
                cmd.pair = result.allocated_pair;
                cmd.retry_count = 0;
                
                xQueueSend(g_command_queue, &cmd, 0);
                ESP_LOGI(TAG, "Queue cascade: Allocated session %d from queue to device %s",
                         result.session_id, result.target_device_id);
            }
        }
    }
}

/**
 * @brief Main application entry point
 * Required by ESP-IDF framework
 */
void app_main(void) {
    ESP_LOGI(TAG, "========== Amaranthus Central Firmware Boot ==========");

    // ========================================
    // 1. CREATE FREERTOS SYNCHRONIZATION FIRST
    // ========================================
    ESP_LOGI(TAG, "Creating system mutex...");
    g_system_state.state_mutex = xSemaphoreCreateRecursiveMutex();
    if (g_system_state.state_mutex == nullptr) {
        ESP_LOGE(TAG, "FATAL: Failed to create state mutex!");
        esp_restart();
        return;
    }
    ESP_LOGI(TAG, "✓ System mutex created");

    // ========================================
    // 2. INITIALIZE NVS (NON-VOLATILE STORAGE)
    // ========================================
    ESP_LOGI(TAG, "Initializing NVS...");
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGW(TAG, "NVS partition was truncated, erasing and reinitializing...");
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);
    ESP_LOGI(TAG, "✓ NVS initialized");

    // ========================================
    // 3. ACQUIRE MUTEX FOR INITIALIZATION (CRITICAL)
    // ========================================
    // Hold mutex during entire initialization to prevent HTTP server races
    ESP_LOGI(TAG, "Acquiring system mutex for safe initialization...");
    amaranthus::StateGuard init_guard(g_system_state.state_mutex);
    if (!init_guard.is_held()) {
        ESP_LOGE(TAG, "FATAL: Cannot acquire initialization mutex!");
        esp_restart();
        return;
    }
    ESP_LOGI(TAG, "✓ Initialization mutex acquired");

    // ========================================
    // 4. INITIALIZE PERSISTENCE MANAGER (PROTECTED)
    // ========================================
    ESP_LOGI(TAG, "Initializing persistence layer...");
    g_persistence = new amaranthus::PersistenceManager();
    ret = g_persistence->init();
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "NVS initialization warning: 0x%x (continuing anyway)", ret);
    }
    
    // Load previous state if available (PROTECTED BY MUTEX)
    ESP_LOGI(TAG, "Loading state from NVS (with mutex held)...");
    ret = g_persistence->load_state(g_system_state);
    if (ret == ESP_OK) {
        ESP_LOGI(TAG, "✓ Loaded previous state from NVS");
        ESP_LOGI(TAG, "  Devices: %d, Sessions: %d, Queue entries: %d",
                 g_system_state.device_count, g_system_state.session_count, g_system_state.queue_count);
        
        // Validate loaded state (CRITICAL for safety)
        if (g_system_state.device_count > amaranthus::SystemState::MAX_DEVICES ||
            g_system_state.session_count > amaranthus::SystemState::MAX_SESSIONS ||
            g_system_state.queue_count > amaranthus::SystemState::MAX_QUEUE) {
            ESP_LOGE(TAG, "FATAL: Loaded state exceeds limits! Clearing corrupted NVS.");
            g_persistence->clear_all();
            g_system_state = {};  // Reset to default
            g_system_state.boot_timestamp = xTaskGetTickCount() / portTICK_PERIOD_MS;
            g_system_state.mode = amaranthus::SystemMode::BOOTING;
            g_system_state.phases.limit_A_ma = 32000;
            g_system_state.phases.limit_B_ma = 32000;
            g_system_state.phases.limit_C_ma = 32000;
        }
    } else {
        ESP_LOGI(TAG, "No previous state found (first boot or corrupted), starting fresh");
        g_system_state.boot_timestamp = xTaskGetTickCount() / portTICK_PERIOD_MS;
        g_system_state.mode = amaranthus::SystemMode::BOOTING;
        
        // Initialize default phase limits (32A per phase for typical EV charging)
        g_system_state.phases.limit_A_ma = 32000;  // 32A in milliamps
        g_system_state.phases.limit_B_ma = 32000;
        g_system_state.phases.limit_C_ma = 32000;
    }

    // ========================================
    // 5. CREATE FREERTOS MESSAGE QUEUES
    // ========================================
    ESP_LOGI(TAG, "Creating FreeRTOS queues...");
    g_event_queue = xQueueCreate(32, sizeof(amaranthus::SystemEvent));
    g_command_queue = xQueueCreate(32, sizeof(amaranthus::EdgeCommand));
    
    if (g_event_queue == nullptr || g_command_queue == nullptr) {
        ESP_LOGE(TAG, "FATAL: Failed to create queues!");
        esp_restart();
        return;
    }
    ESP_LOGI(TAG, "✓ Queues created (event, command)");

    // ========================================
    // 6. CREATE CORE COMPONENTS (STILL PROTECTED)
    // ========================================
    ESP_LOGI(TAG, "Creating system components...");
    
    // Registry (manages Edge devices)
    g_device_registry = new amaranthus::DeviceRegistry(g_system_state, 30000);  // 30s offline timeout
    ESP_LOGI(TAG, "  ✓ DeviceRegistry created");
    
    // Queue (FIFO request queue)
    g_queue_manager = new amaranthus::QueueManager(g_system_state, *g_device_registry);
    ESP_LOGI(TAG, "  ✓ QueueManager created");
    
    // Session Manager (lifecycle management)
    g_session_manager = new amaranthus::CentralSessionManager(g_system_state, 60000);  // 60s startup timeout
    
    // Recalculate phase loads after NVS recovery
    g_session_manager->recalculate_total_load();
    ESP_LOGI(TAG, "  ✓ CentralSessionManager created");
    
    // Orchestrator (master decision logic)
    g_orchestrator = new amaranthus::CentralOrchestrator(
        g_system_state, 
        *g_device_registry, 
        *g_queue_manager, 
        *g_session_manager
    );
    ESP_LOGI(TAG, "  ✓ CentralOrchestrator created");

    // ========================================
    // 7. STARTUP RECONCILIATION (STILL PROTECTED)
    // ========================================
    ESP_LOGI(TAG, "Starting system reconciliation...");
    g_orchestrator->startup_reconciliation(g_command_queue);
    ESP_LOGI(TAG, "✓ System reconciliation complete");
    
    // Release initialization mutex before starting HTTP server and background tasks
    ESP_LOGI(TAG, "Releasing initialization mutex...");
    // Guard will be destroyed at end of this scope, releasing mutex

    // ========================================
    // 8. CREATE HTTP SERVICES (AFTER MUTEX RELEASE)
    // ========================================
    ESP_LOGI(TAG, "Initializing HTTP services...");
    amaranthus::HttpServer http_server(g_event_queue, g_command_queue);
    if (!http_server.start()) {
        ESP_LOGE(TAG, "FATAL: Failed to start HTTP server!");
        esp_restart();
        return;
    }
    ESP_LOGI(TAG, "✓ HTTP Server started (listening on port 80)");

    amaranthus::HttpClient http_client(g_command_queue);
    http_client.start(4096, 5);  // 4KB stack, priority 5
    ESP_LOGI(TAG, "✓ HTTP Client task spawned");

    // ========================================
    // 9. CREATE BACKGROUND TASKS
    // ========================================
    ESP_LOGI(TAG, "Spawning background tasks...");
    
    BaseType_t task_created = xTaskCreate(
        heartbeat_monitor_task,
        "heartbeat_monitor",
        4096,  // Stack size
        nullptr,
        4,     // Priority (lower than HTTP server)
        nullptr
    );
    if (task_created != pdPASS) {
        ESP_LOGE(TAG, "Failed to create heartbeat monitor task");
    } else {
        ESP_LOGI(TAG, "  ✓ Heartbeat Monitor task spawned (5s cycle)");
    }

    task_created = xTaskCreate(
        queue_processor_task,
        "queue_processor",
        3072,  // Stack size
        nullptr,
        3,     // Priority (lower than heartbeat)
        nullptr
    );
    if (task_created != pdPASS) {
        ESP_LOGE(TAG, "Failed to create queue processor task");
    } else {
        ESP_LOGI(TAG, "  ✓ Queue Processor task spawned (1s cycle)");
    }

    // ========================================
    // 10. TRANSITION TO OPERATIONAL MODE
    // ========================================
    g_system_state.mode = amaranthus::SystemMode::OPERATIONAL;
    
    // Save initial state
    g_persistence->save_state(g_system_state);
    
    ESP_LOGI(TAG, "========== AMARANTHUS CENTRAL OPERATIONAL ==========");
    ESP_LOGI(TAG, "Firmware ready for charging coordination");
    ESP_LOGI(TAG, "REST API: POST /register, /heartbeat, /event, /start_charging, /stop_charging");
    ESP_LOGI(TAG, "System limits: %d devices, %d sessions, %d queue entries",
             amaranthus::SystemState::MAX_DEVICES,
             amaranthus::SystemState::MAX_SESSIONS,
             amaranthus::SystemState::MAX_QUEUE);
    ESP_LOGI(TAG, "Phase limits: A=%dmA, B=%dmA, C=%dmA",
             g_system_state.phases.limit_A_ma,
             g_system_state.phases.limit_B_ma,
             g_system_state.phases.limit_C_ma);
    
    // Main task is no longer needed, can be deleted to free stack memory
    vTaskDelete(nullptr);
}
