#pragma once

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

namespace amaranthus {

/**
 * @brief RAII-style mutex guard for FreeRTOS semaphores (recursive)
 * Automatically releases the mutex when going out of scope.
 * Supports recursive acquisition (same task can acquire multiple times).
 */
class StateGuard {
private:
    SemaphoreHandle_t mutex;
    bool acquired;

public:
    /**
     * @brief Acquires the recursive mutex with infinite timeout
     * @param m The semaphore handle (recursive mutex) to acquire
     */
    StateGuard(SemaphoreHandle_t m) : mutex(m), acquired(false) {
        if (mutex != nullptr && xSemaphoreTakeRecursive(mutex, portMAX_DELAY) == pdTRUE) {
            acquired = true;
        }
    }

    /**
     * @brief Releases the mutex if it was acquired
     */
    ~StateGuard() {
        if (acquired && mutex != nullptr) {
            xSemaphoreGiveRecursive(mutex);
        }
    }

    /**
     * @brief Check if mutex was successfully acquired
     * @return true if mutex is held, false otherwise
     */
    bool is_held() const {
        return acquired;
    }

    // Prevent copy/move
    StateGuard(const StateGuard&) = delete;
    StateGuard& operator=(const StateGuard&) = delete;
    StateGuard(StateGuard&&) = delete;
    StateGuard& operator=(StateGuard&&) = delete;
};

} // namespace amaranthus
