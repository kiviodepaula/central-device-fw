#pragma once

#include "esp_http_server.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

namespace amaranthus {

class HttpServer {
private:
    httpd_handle_t server = nullptr;
    QueueHandle_t event_queue = nullptr;

    static esp_err_t register_handler(httpd_req_t *req);
    static esp_err_t heartbeat_handler(httpd_req_t *req);
    static esp_err_t event_handler(httpd_req_t *req);
    static esp_err_t start_handler(httpd_req_t *req);
    static esp_err_t stop_handler(httpd_req_t *req);

public:
    HttpServer(QueueHandle_t xEventQueue, QueueHandle_t xPriorityQueue);
    bool start();
    void stop();
};

} // namespace amaranthus
