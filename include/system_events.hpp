#pragma once

#include <cstdint>
#include "domain_models.hpp"

namespace amaranthus {

enum class SystemEventType : uint8_t {
    START_REQUEST = 0,
    STOP_REQUEST,
    DEVICE_REGISTER,
    DEVICE_HEARTBEAT,
    DEVICE_EVENT,
    TIMEOUT_EVENT
};

struct SystemEvent {
    SystemEventType type;
    uint32_t timestamp;

    union {
        // START_REQUEST
        struct {
            char device_id[16];
            char user_id[32];
            int32_t requested_ma;
        } start;

        // STOP_REQUEST
        struct {
            char device_id[16];
        } stop;

        // DEVICE_REGISTER
        struct {
            char device_id[16];
            char ip_address[16];
            uint32_t fw_version;
        } reg;

        // DEVICE_HEARTBEAT
        struct {
            char device_id[16];
            DeviceState state;
            PhasePair pair;
            bool has_fault;
        } heartbeat;

        // DEVICE_EVENT
        struct {
            char device_id[16];
            char event_type[32];
            uint32_t session_id;
        } device_event;
    } payload;
};

} // namespace amaranthus
