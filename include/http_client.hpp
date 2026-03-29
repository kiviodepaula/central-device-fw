#pragma once

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "edge_commands.hpp"

namespace amaranthus {

class HttpClient {
private:
    QueueHandle_t command_queue;
    
    static void client_task(void *pvParameters);
    static bool perform_request(const EdgeCommand& cmd);

public:
    HttpClient(QueueHandle_t xCommandQueue);
    void start(uint16_t stack_size = 4096, UBaseType_t priority = 5);
};

} // namespace amaranthus
