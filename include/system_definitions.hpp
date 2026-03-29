#pragma once

#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"

namespace amaranthus {

// Event Group Bits
static const EventBits_t BIT_RESOURCES_FREED = (1 << 0);
static const EventBits_t BIT_STATE_DIRTY      = (1 << 1);
static const EventBits_t BIT_NETWORK_CONNECTED = (1 << 2);

} // namespace amaranthus
