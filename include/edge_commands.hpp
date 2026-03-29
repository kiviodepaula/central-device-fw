#pragma once

#include <cstdint>
#include "domain_models.hpp"

namespace amaranthus {

enum class EdgeCommandType : uint8_t {
    START_CHARGING = 0,
    STOP_CHARGING,
    GET_STATUS
};

struct EdgeCommand {
    EdgeCommandType type;
    char target_ip[16];
    char device_id[16];
    uint32_t session_id;
    PhasePair pair;
    int32_t ma;
    uint8_t retry_count;

    EdgeCommand() : type(EdgeCommandType::START_CHARGING), session_id(0), pair(PhasePair::NONE), ma(0), retry_count(0) {
        target_ip[0] = '\0';
        device_id[0] = '\0';
    }
};

} // namespace amaranthus
