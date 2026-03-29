#include "unity.h"
#include "central_orchestrator.hpp"

using namespace amaranthus;

SystemState* st;
DeviceRegistry* reg;
QueueManager* qm;
CentralSessionManager* sm;
CentralOrchestrator* orch;

void setUp(void) {
    st = new SystemState();
    st->phases.limit_A = 32.0f;
    st->phases.limit_B = 32.0f;
    st->phases.limit_C = 32.0f;

    reg = new DeviceRegistry(*st);
    qm = new QueueManager(*st, *reg);
    sm = new CentralSessionManager(*st);
    orch = new CentralOrchestrator(*st, *reg, *qm, *sm);
}

void tearDown(void) {
    delete orch; delete sm; delete qm; delete reg; delete st;
}

void test_Orchestrator_Should_DropNetworkIdempotencyDuplicatesPerfectly(void) {
    reg->register_device("SLOT1", "10.0.0.5", 100, 1);
    
    OrchestratorResult res1 = orch->handle_start_request("SLOT1", "ALICE", 16.0f, 150);
    TEST_ASSERT_EQUAL(OrchestratorActionType::SEND_START_CMD, res1.action);

    // Mock an erratic network layer repeating the absolute generic packet
    OrchestratorResult res2 = orch->handle_start_request("SLOT1", "ALICE", 16.0f, 200);
    
    // Mathematically REJECT_REQUEST enforces 1 connection inherently bounding capacities safely
    TEST_ASSERT_EQUAL(OrchestratorActionType::REJECT_REQUEST, res2.action);
    TEST_ASSERT_EQUAL_FLOAT(16.0f, st->phases.current_A); // Array boundaries were safely insulated
}

void test_Orchestrator_Should_CascadeQueueEvaluationsWhenEventsFreeCapacity(void) {
    reg->register_device("SLOT1", "10.0.0.5", 100, 1);
    reg->register_device("SLOT2", "10.0.0.6", 100, 1);
    reg->register_device("SLOT3", "10.0.0.7", 100, 1);

    // Synthetically instantiate an established dying connection to fill Phase B and C natively
    Session* mock_abandoned = sm->create_session("SLOT3", "CHRIS", 32.0f);
    sm->allocate_session(mock_abandoned->session_id, PhasePair::BC);
    sm->mark_starting(mock_abandoned->session_id, 100);
    sm->confirm_charging(mock_abandoned->session_id);

    // Physically max out the boundaries beyond threshold deliberately for Phase A
    st->phases.current_A = 32.0f;

    // Slot 2 must violently drop internally into QUEUED status due to pure mathematically bounds
    OrchestratorResult q_res = orch->handle_start_request("SLOT2", "BOB", 32.0f, 1000);
    TEST_ASSERT_EQUAL(OrchestratorActionType::QUEUED_REQUEST, q_res.action);

    // Mock external edge device physically snapping the connection dark
    OrchestratorResult nested_eval = orch->process_device_event("SLOT3", "CHARGE_STOPPED", mock_abandoned->session_id, 2000);
    
    // Crucial Finding: The Orchestrator inherently hooked its internal queue scanner seamlessly 
    // passing the previously waiting request mathematically up to active command string!
    TEST_ASSERT_EQUAL(OrchestratorActionType::SEND_START_CMD, nested_eval.action);
    TEST_ASSERT_EQUAL_STRING("SLOT2", nested_eval.target_device_id);
}

int main(int argc, char **argv) {
    UNITY_BEGIN();
    RUN_TEST(test_Orchestrator_Should_DropNetworkIdempotencyDuplicatesPerfectly);
    RUN_TEST(test_Orchestrator_Should_CascadeQueueEvaluationsWhenEventsFreeCapacity);
    return UNITY_END();
}
