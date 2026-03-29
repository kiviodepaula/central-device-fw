#include "queue_manager.hpp"
#include "sync_utils.hpp"
#include <cstring>

namespace amaranthus {

QueueManager::QueueManager(SystemState& system_state, DeviceRegistry& device_registry)
    : state(system_state), registry(device_registry) {}

void QueueManager::shift_left(uint32_t from_index) {
    // Assumes caller already holds state_mutex (called from within critical section)
    if (from_index >= state.queue_count) return;
    
    // Chronologically slide older requests forward O(N) over static array
    for (uint32_t i = from_index; i < state.queue_count - 1; ++i) {
        state.fifo_queue[i] = state.fifo_queue[i + 1];
    }
    
    state.queue_count--;
    
    // Explicitly zero-out the trailing element to maintain strict system determinism (no floating memory)
    std::memset(&state.fifo_queue[state.queue_count], 0, sizeof(QueueEntry));
}

bool QueueManager::enqueue(uint32_t entry_id, const char* device_id, const char* user_id, int32_t requested_ma, uint32_t timestamp) {
    StateGuard guard(state.state_mutex);
    if (!guard.is_held()) return false;  // Failed to acquire mutex
    
    if (state.queue_count >= SystemState::MAX_QUEUE) {
        return false; // Queue saturated, must deny request logically
    }
    if (device_id == nullptr || user_id == nullptr) {
        return false;
    }

    QueueEntry& new_entry = state.fifo_queue[state.queue_count];
    
    new_entry.entry_id = entry_id;
    
    std::strncpy(new_entry.device_id, device_id, sizeof(new_entry.device_id) - 1);
    new_entry.device_id[sizeof(new_entry.device_id) - 1] = '\0';
    
    std::strncpy(new_entry.user_id, user_id, sizeof(new_entry.user_id) - 1);
    new_entry.user_id[sizeof(new_entry.user_id) - 1] = '\0';
    
    new_entry.requested_current_ma = requested_ma;
    new_entry.requested_timestamp = timestamp;

    state.queue_count++;
    return true;
}

QueueEntrySnapshot QueueManager::peek_next_valid() {
    StateGuard guard(state.state_mutex);
    if (!guard.is_held()) {
        QueueEntrySnapshot invalid;
        return invalid;  // Return invalid snapshot if mutex not acquired
    }
    
    // Sequentially evaluate the physical head until a valid one sustains reality, or the queue exhausts.
    uint32_t max_iterations = state.queue_count;  // Prevent infinite loop
    while (state.queue_count > 0 && max_iterations-- > 0) {
        QueueEntry& head = state.fifo_queue[0];
        
        Device* dev = registry.find_device(head.device_id);  // Safe: recursive mutex allows nested acquisition
        bool is_valid = true;

        if (dev == nullptr) {
            is_valid = false;
        } else if (dev->state == DeviceState::OFFLINE || 
                   dev->state == DeviceState::UNAVAILABLE || 
                   dev->state == DeviceState::FAULT ||
                   dev->has_fault) {
            // Edge Case: The device has failed electrically or disconnected from Wi-Fi.
            is_valid = false;
        }
        
        if (is_valid) {
            // FIXED (Issue #3): Return by value snapshot instead of pointer
            // This snapshot is safe to use after mutex is released
            QueueEntrySnapshot snapshot;
            snapshot.valid = true;
            std::strncpy(snapshot.device_id, head.device_id, sizeof(snapshot.device_id) - 1);
            snapshot.device_id[sizeof(snapshot.device_id) - 1] = '\0';
            std::strncpy(snapshot.user_id, head.user_id, sizeof(snapshot.user_id) - 1);
            snapshot.user_id[sizeof(snapshot.user_id) - 1] = '\0';
            snapshot.requested_current_ma = head.requested_current_ma;
            snapshot.requested_timestamp = head.requested_timestamp;
            return snapshot;
        } else {
            // Invalid entry! Discard the phantom request and re-loop the new topological head
            shift_left(0);  // Called within critical section, OK to call directly
        }
    }
    
    QueueEntrySnapshot invalid;  // valid=false
    return invalid;
}

void QueueManager::pop_head() {
    StateGuard guard(state.state_mutex);
    if (!guard.is_held()) return;  // Failed to acquire mutex
    
    if (state.queue_count > 0) {
        shift_left(0);
    }
}

bool QueueManager::remove_by_id(uint32_t entry_id) {
    StateGuard guard(state.state_mutex);
    if (!guard.is_held()) return false;  // Failed to acquire mutex
    
    for (uint32_t i = 0; i < state.queue_count; ++i) {
        if (state.fifo_queue[i].entry_id == entry_id) {
            shift_left(i);
            return true;
        }
    }
    return false;
}

} // namespace amaranthus
