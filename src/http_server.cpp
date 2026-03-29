#include "http_server.hpp"
#include "system_events.hpp"
#include "esp_log.h"
#include "cJSON.h"
#include <cstring>

static const char *TAG = "HTTP_SERVER";

namespace amaranthus {

HttpServer::HttpServer(QueueHandle_t xEventQueue, QueueHandle_t xPriorityQueue) 
    : event_queue(xEventQueue), priority_event_queue(xPriorityQueue) {}

bool HttpServer::start() {
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.lru_purge_enable = true;
    config.max_uri_handlers = 10;

    ESP_LOGI(TAG, "Starting server on port: '%d'", config.server_port);
    if (httpd_start(&server, &config) == ESP_OK) {
        httpd_uri_t register_uri = { .uri = "/register", .method = HTTP_POST, .handler = register_handler, .user_ctx = this };
        httpd_uri_t heartbeat_uri = { .uri = "/heartbeat", .method = HTTP_POST, .handler = heartbeat_handler, .user_ctx = this };
        httpd_uri_t event_uri = { .uri = "/event", .method = HTTP_POST, .handler = event_handler, .user_ctx = this };
        httpd_uri_t start_uri = { .uri = "/start", .method = HTTP_POST, .handler = start_handler, .user_ctx = this };
        httpd_uri_t stop_uri = { .uri = "/stop", .method = HTTP_POST, .handler = stop_handler, .user_ctx = this };

        httpd_register_uri_handler(server, &register_uri);
        httpd_register_uri_handler(server, &heartbeat_uri);
        httpd_register_uri_handler(server, &event_uri);
        httpd_register_uri_handler(server, &start_uri);
        httpd_register_uri_handler(server, &stop_uri);
        return true;
    }
    return false;
}

void HttpServer::stop() {
    if (server) {
        httpd_stop(server);
        server = nullptr;
    }
}

// Helper to read POST body
static char* get_post_body(httpd_req_t *req) {
    char *buf = (char*)malloc(req->content_len + 1);
    if (!buf) return nullptr;
    int ret = httpd_req_recv(req, buf, req->content_len);
    if (ret <= 0) {
        free(buf);
        return nullptr;
    }
    buf[ret] = '\0';
    return buf;
}

esp_err_t HttpServer::register_handler(httpd_req_t *req) {
    HttpServer *self = (HttpServer*)req->user_ctx;
    char *body = get_post_body(req);
    if (!body) return ESP_FAIL;

    cJSON *root = cJSON_Parse(body);
    free(body);
    if (!root) return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid JSON");

    cJSON *id = cJSON_GetObjectItem(root, "device_id");
    cJSON *ip = cJSON_GetObjectItem(root, "ip");
    cJSON *fw = cJSON_GetObjectItem(root, "fw_version");

    if (cJSON_IsString(id) && cJSON_IsString(ip) && cJSON_IsNumber(fw)) {
        SystemEvent evt;
        evt.type = SystemEventType::DEVICE_REGISTER;
        evt.timestamp = xTaskGetTickCount();
        strncpy(evt.payload.reg.device_id, id->valuestring, 15);
        evt.payload.reg.device_id[15] = '\0';
        strncpy(evt.payload.reg.ip_address, ip->valuestring, 15);
        evt.payload.reg.ip_address[15] = '\0';
        evt.payload.reg.fw_version = fw->valueint;
        
        // FIXED: Check queue send return value (Issue #8, #14, #15)
        if (xQueueSend(self->event_queue, &evt, pdMS_TO_TICKS(100)) == pdTRUE) {
            ESP_LOGI(TAG, "Device registered: %s", id->valuestring);
            httpd_resp_send_err(req, HTTPD_200_OK, "Registered");
        } else {
            ESP_LOGW(TAG, "Event queue full, rejecting register from %s", id->valuestring);
            httpd_resp_send_err(req, HTTPD_503_SERVICE_UNAVAILABLE, "Server busy");
        }
    } else {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Missing fields");
    }
    cJSON_Delete(root);
    return ESP_OK;
}

esp_err_t HttpServer::heartbeat_handler(httpd_req_t *req) {
    HttpServer *self = (HttpServer*)req->user_ctx;
    char *body = get_post_body(req);
    if (!body) return ESP_FAIL;

    cJSON *root = cJSON_Parse(body);
    free(body);
    if (!root) return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid JSON");

    cJSON *id = cJSON_GetObjectItem(root, "device_id");
    cJSON *st = cJSON_GetObjectItem(root, "state");
    cJSON *pr = cJSON_GetObjectItem(root, "pair");
    cJSON *ft = cJSON_GetObjectItem(root, "fault");

    if (cJSON_IsString(id) && cJSON_IsNumber(st) && cJSON_IsNumber(pr) && cJSON_IsBool(ft)) {
        SystemEvent evt;
        evt.type = SystemEventType::DEVICE_HEARTBEAT;
        evt.timestamp = xTaskGetTickCount();
        strncpy(evt.payload.heartbeat.device_id, id->valuestring, 15);
        evt.payload.heartbeat.device_id[15] = '\0';
        evt.payload.heartbeat.state = (DeviceState)st->valueint;
        evt.payload.heartbeat.pair = (PhasePair)pr->valueint;
        evt.payload.heartbeat.has_fault = cJSON_IsTrue(ft);
        
        // FIXED: Check queue send return value (Issue #8, #14, #15)
        if (xQueueSend(self->event_queue, &evt, pdMS_TO_TICKS(100)) == pdTRUE) {
            httpd_resp_send_err(req, HTTPD_200_OK, "Accepted");
        } else {
            ESP_LOGW(TAG, "Event queue full, rejecting heartbeat from %s", id->valuestring);
            httpd_resp_send_err(req, HTTPD_503_SERVICE_UNAVAILABLE, "Server busy");
        }
    } else {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Missing fields");
    }
    cJSON_Delete(root);
    return ESP_OK;
}

esp_err_t HttpServer::event_handler(httpd_req_t *req) {
    HttpServer *self = (HttpServer*)req->user_ctx;
    char *body = get_post_body(req);
    if (!body) return ESP_FAIL;

    cJSON *root = cJSON_Parse(body);
    free(body);
    if (!root) return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid JSON");

    cJSON *id = cJSON_GetObjectItem(root, "device_id");
    cJSON *ty = cJSON_GetObjectItem(root, "event_type");
    cJSON *sid = cJSON_GetObjectItem(root, "session_id");

    if (cJSON_IsString(id) && cJSON_IsString(ty) && cJSON_IsNumber(sid)) {
        SystemEvent evt;
        evt.type = SystemEventType::DEVICE_EVENT;
        evt.timestamp = xTaskGetTickCount();
        strncpy(evt.payload.device_event.device_id, id->valuestring, 15);
        evt.payload.device_event.device_id[15] = '\0';
        strncpy(evt.payload.device_event.event_type, ty->valuestring, 31);
        evt.payload.device_event.event_type[31] = '\0';
        evt.payload.device_event.session_id = sid->valueint;

        QueueHandle_t target = (strcmp(evt.payload.device_event.event_type, "FAULT") == 0) ? self->priority_event_queue : self->event_queue;
        
        // FIXED: Check queue send return value (Issue #8, #14, #15)
        if (xQueueSend(target, &evt, pdMS_TO_TICKS(100)) == pdTRUE) {
            httpd_resp_send_err(req, HTTPD_200_OK, "Accepted");
        } else {
            ESP_LOGW(TAG, "Event queue full, rejecting event from %s", id->valuestring);
            httpd_resp_send_err(req, HTTPD_503_SERVICE_UNAVAILABLE, "Server busy");
        }
    } else {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Missing fields");
    }
    cJSON_Delete(root);
    return ESP_OK;
}

esp_err_t HttpServer::start_handler(httpd_req_t *req) {
    HttpServer *self = (HttpServer*)req->user_ctx;
    char *body = get_post_body(req);
    if (!body) return ESP_FAIL;

    cJSON *root = cJSON_Parse(body);
    free(body);
    if (!root) return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid JSON");

    cJSON *did = cJSON_GetObjectItem(root, "device_id");
    cJSON *uid = cJSON_GetObjectItem(root, "user_id");
    cJSON *amp = cJSON_GetObjectItem(root, "requested_amps");

    if (cJSON_IsString(did) && cJSON_IsString(uid) && cJSON_IsNumber(amp)) {
        SystemEvent evt;
        evt.type = SystemEventType::START_REQUEST;
        evt.timestamp = xTaskGetTickCount();
        strncpy(evt.payload.start.device_id, did->valuestring, 15);
        evt.payload.start.device_id[15] = '\0';
        strncpy(evt.payload.start.user_id, uid->valuestring, 31);
        evt.payload.start.user_id[31] = '\0';
        evt.payload.start.requested_ma = (int32_t)(amp->valuedouble * 1000.0);
        
        // FIXED: Check queue send return value (Issue #8, #14, #15)
        if (xQueueSend(self->event_queue, &evt, pdMS_TO_TICKS(100)) == pdTRUE) {
            httpd_resp_send_err(req, HTTPD_200_OK, "Accepted");
        } else {
            ESP_LOGW(TAG, "Event queue full, rejecting start request from %s", did->valuestring);
            httpd_resp_send_err(req, HTTPD_503_SERVICE_UNAVAILABLE, "Server busy");
        }
    } else {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Missing fields");
    }
    cJSON_Delete(root);
    return ESP_OK;
}

esp_err_t HttpServer::stop_handler(httpd_req_t *req) {
    HttpServer *self = (HttpServer*)req->user_ctx;
    char *body = get_post_body(req);
    if (!body) return ESP_FAIL;

    cJSON *root = cJSON_Parse(body);
    free(body);
    if (!root) return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid JSON");

    cJSON *did = cJSON_GetObjectItem(root, "device_id");

    if (cJSON_IsString(did)) {
        SystemEvent evt;
        evt.type = SystemEventType::STOP_REQUEST;
        evt.timestamp = xTaskGetTickCount();
        strncpy(evt.payload.stop.device_id, did->valuestring, 15);
        evt.payload.stop.device_id[15] = '\0';

        // FIXED: Check queue send return value (Issue #8, #14, #15)
        if (xQueueSend(self->priority_event_queue, &evt, pdMS_TO_TICKS(100)) == pdTRUE) {
            httpd_resp_send_err(req, HTTPD_200_OK, "Accepted");
        } else {
            ESP_LOGW(TAG, "Event queue full, rejecting stop request from %s", did->valuestring);
            httpd_resp_send_err(req, HTTPD_503_SERVICE_UNAVAILABLE, "Server busy");
        }
    } else {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Missing fields");
    }
    cJSON_Delete(root);
    return ESP_OK;
}

} // namespace amaranthus
