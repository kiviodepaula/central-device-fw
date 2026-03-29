#include "unity.h"
#include "queue_manager.hpp"
#include "device_registry.hpp"

using namespace amaranthus;

SystemState* st;
DeviceRegistry* reg;
QueueManager* qm;

void setUp(void) {
    st = new SystemState();
    reg = new DeviceRegistry(*st);
    qm = new QueueManager(*st, *reg);
}

void tearDown(void) {
    delete qm; delete reg; delete st;
}

void test_QueueManager_Should_UpholdStrictFIFOOrdering(void) {
    reg->register_device("DEV1", "192.168.1.1", 100, 1);
    reg->register_device("DEV2", "192.168.1.2", 100, 1);
    
    qm->enqueue(1, "DEV1", "USER1", 16.0f, 100);
    qm->enqueue(2, "DEV2", "USER2", 16.0f, 120);
    
    QueueEntry* head_1 = qm->peek_next_valid();
    TEST_ASSERT_NOT_NULL(head_1);
    TEST_ASSERT_EQUAL_STRING("DEV1", head_1->device_id);
    
    qm->pop_head(); // Formally dispatch logical slot 1
    
    QueueEntry* head_2 = qm->peek_next_valid();
    TEST_ASSERT_NOT_NULL(head_2);
    TEST_ASSERT_EQUAL_STRING("DEV2", head_2->device_id); // Strict structural array slide confirmed
}

void test_QueueManager_Should_InstantlySkipGhostDevices_WhileSlidingMemory(void) {
    reg->register_device("DEV1", "192.168.1.1", 100, 1);
    reg->register_device("DEV2", "192.168.1.2", 100, 1);
    reg->register_device("DEV3", "192.168.1.3", 100, 1);
    
    qm->enqueue(1, "DEV1", "U1", 16.0f, 100);
    qm->enqueue(2, "DEV2", "U2", 16.0f, 110);
    qm->enqueue(3, "DEV3", "U3", 16.0f, 120);

    // Malicious Fault introduced sequentially out-of-band!
    reg->process_heartbeat("DEV2", 130, DeviceState::FAULT, PhasePair::NONE, true);

    QueueEntry* h1 = qm->peek_next_valid();
    qm->pop_head(); // Destroy DEV1 tracking normally

    // TEST: The next physical pointer natively is DEV2, but DEV2 is completely FAULTED.
    // Peek_next_valid() MUST purge it autonomously scaling to DEV3 inherently preventing queue logic starvation.
    QueueEntry* h2 = qm->peek_next_valid();
    TEST_ASSERT_NOT_NULL(h2);
    TEST_ASSERT_EQUAL_STRING("DEV3", h2->device_id); 
    TEST_ASSERT_EQUAL(1, st->queue_count); // Ensure DEV2 was garbage collected successfully shrinking the array down to 1
}

int main(int argc, char **argv) {
    UNITY_BEGIN();
    RUN_TEST(test_QueueManager_Should_UpholdStrictFIFOOrdering);
    RUN_TEST(test_QueueManager_Should_InstantlySkipGhostDevices_WhileSlidingMemory);
    return UNITY_END();
}
