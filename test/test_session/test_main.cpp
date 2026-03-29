#include "unity.h"
#include "central_session_manager.hpp"

using namespace amaranthus;

SystemState* st;
CentralSessionManager* sm;

void setUp(void) {
    st = new SystemState();
    sm = new CentralSessionManager(*st, 60000);
    
    // Deploy bare-bones structural grid model
    st->phases.limit_A = 32.0f;
    st->phases.limit_B = 32.0f;
    st->phases.limit_C = 32.0f;
}

void tearDown(void) {
    delete sm;
    delete st;
}

void test_SessionManager_Should_SeizeCapacitiesInstantlyAndRecoverThemOnDeath(void) {
    Session* sess = sm->create_session("NODE_A", "USER_BOB", 16.0f);
    
    TEST_ASSERT_EQUAL_FLOAT(0.0f, st->phases.current_A);

    // Simulating Allocation Trigger
    sm->allocate_session(sess->session_id, PhasePair::AB);
    
    // Bounds verified held in transit
    TEST_ASSERT_EQUAL_FLOAT(16.0f, st->phases.current_A);
    TEST_ASSERT_EQUAL_FLOAT(16.0f, st->phases.current_B);
    TEST_ASSERT_EQUAL(SessionState::ALLOCATED, sess->state);

    // Hardware physically shuts down remotely
    sm->confirm_finished(sess->session_id, 9999);
    
    // Potentials successfully retreated cleanly!
    TEST_ASSERT_EQUAL_FLOAT(0.0f, st->phases.current_A); 
}

void test_SessionManager_Should_ViolentlyEvictHungTimeouts_AvoidingSplitBrain(void) {
    Session* s = sm->create_session("NODE_A", "BOB", 16.0f);
    sm->allocate_session(s->session_id, PhasePair::BC);
    sm->mark_starting(s->session_id, 1000); // Ticking 

    // Advance 60,000ms strictly forward over boundary
    sm->check_timeouts(1000 + 60000 + 1); 

    // Timebomb asserts array collapses dynamically down to Zero safely
    TEST_ASSERT_EQUAL(0, st->session_count);
    
    // Capacities drained backwards securely.
    TEST_ASSERT_EQUAL_FLOAT(0.0f, st->phases.current_B); 
    TEST_ASSERT_EQUAL_FLOAT(0.0f, st->phases.current_C); 
}

int main(int argc, char **argv) {
    UNITY_BEGIN();
    RUN_TEST(test_SessionManager_Should_SeizeCapacitiesInstantlyAndRecoverThemOnDeath);
    RUN_TEST(test_SessionManager_Should_ViolentlyEvictHungTimeouts_AvoidingSplitBrain);
    return UNITY_END();
}
