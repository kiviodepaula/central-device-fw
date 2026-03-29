#pragma once

#include "domain_models.hpp"
#include "device_registry.hpp"

namespace amaranthus {

/**
 * @brief Snapshot of a queue entry - safe value semantics instead of pointer
 * FIXED (Issue #3): Returns by value to prevent use-after-free
 */
struct QueueEntrySnapshot {
    bool valid;  // True if a valid entry exists, false if queue empty/all invalid
    char device_id[16];
    char user_id[32];
    int32_t requested_current_ma;
    uint32_t requested_timestamp;
    
    QueueEntrySnapshot() : valid(false) {
        device_id[0] = '\0';
        user_id[0] = '\0';
        requested_current_ma = 0;
        requested_timestamp = 0;
    }
};

class QueueManager {
private:
    SystemState& state;
    DeviceRegistry& registry;

    /**
     * @brief Internally shifts the static array left to maintain dense pack and strict FIFO ordering
     * @param from_index The element index to overwrite with trailing shifted elements
     */
    void shift_left(uint32_t from_index);

public:
    QueueManager(SystemState& system_state, DeviceRegistry& device_registry);

    /**
     * @brief Places a new charging request strictly at the back of the queue array.
     * @return true if accepted, false if the queue maximum capacity is saturated.
     */
    bool enqueue(uint32_t entry_id, const char* device_id, const char* user_id, int32_t requested_ma, uint32_t timestamp);

    /**
     * @brief Returns a snapshot of the first chronological valid request.
     * Automatically inspects the linked device. If the device has gone OFFLINE, UNAVAILABLE, 
     * or triggered a FAULT, the item is silently purged from the queue, and the 
     * iteration continues to the next viable candidate.
     * FIXED (Issue #3): Returns by value (snapshot) instead of pointer to prevent use-after-free
     * @return QueueEntrySnapshot with valid=true if entry found, valid=false if queue empty/all invalid.
     */
    QueueEntrySnapshot peek_next_valid();

    /**
     * @brief Discards the very first temporal element in the queue.
     * Executed by the Event Loop once the peeked request has been securely ALLOCATED.
     */
    void pop_head();

    /**
     * @brief Deletes a specific user request at any position in the queue.
     * Critical for App-driven "Cancel Request" interactions.
     */
    bool remove_by_id(uint32_t entry_id);
};

} // namespace amaranthus
