#include "unity.h"
#include "phase_allocation_engine.hpp"

using namespace amaranthus;

void setUp(void) {
    // This runs before EACH test
}

void tearDown(void) {
    // This runs after EACH test
}

void test_AllocationEngine_Should_RejectIfExactlySaturated(void) {
    PhaseState phases;
    phases.limit_A = 32.0f; phases.current_A = 16.0f;
    phases.limit_B = 32.0f; phases.current_B = 16.0f;
    phases.limit_C = 32.0f; phases.current_C = 32.0f; // Phase C entirely dead

    // Requesting exactly 16A on an AB configuration should mathematically SUCCEED natively.
    PhasePair p1 = PhaseAllocationEngine::evaluate_best_pair(phases, 16.0f);
    TEST_ASSERT_EQUAL(PhasePair::AB, p1);

    // Requesting 16.1A MUST explicitly FAIL because bounds max precisely at 32.0 (16.0 + 16.1 = 32.1 > 32.0)
    PhasePair p2 = PhaseAllocationEngine::evaluate_best_pair(phases, 16.1f);
    TEST_ASSERT_EQUAL(PhasePair::NONE, p2); 
}

void test_AllocationEngine_Should_MinimizePhaseVariance_ByMathematicalDesign(void) {
    PhaseState phases;
    phases.limit_A = 32.0f; phases.current_A = 20.0f; // High load
    phases.limit_B = 32.0f; phases.current_B = 5.0f;  // Low Load
    phases.limit_C = 32.0f; phases.current_C = 0.0f;  // Naked
    
    // Mathematically, if A is at 20A, the matrix SHOULD rigorously reject placing more Amps 
    // onto A and explicitly push the 15A request exactly to `BC` which is (5, 0).
    PhasePair optimal = PhaseAllocationEngine::evaluate_best_pair(phases, 15.0f);
    
    TEST_ASSERT_EQUAL(PhasePair::BC, optimal);
}

void test_AllocationEngine_Should_ImplementDeterministicTieBreakHierarchies(void) {
    PhaseState perfectly_balanced_grid;
    perfectly_balanced_grid.limit_A = 32.0f; perfectly_balanced_grid.current_A = 0.0f;
    perfectly_balanced_grid.limit_B = 32.0f; perfectly_balanced_grid.current_B = 0.0f;
    perfectly_balanced_grid.limit_C = 32.0f; perfectly_balanced_grid.current_C = 0.0f;

    // All pairs have identical 0.0 variance impact.
    // The deterministic TieBreaker Rule dictates: AB > BC > AC
    PhasePair tiebreaker = PhaseAllocationEngine::evaluate_best_pair(perfectly_balanced_grid, 10.0f);
    TEST_ASSERT_EQUAL(PhasePair::AB, tiebreaker);
}

int main(int argc, char **argv) {
    UNITY_BEGIN();
    RUN_TEST(test_AllocationEngine_Should_RejectIfExactlySaturated);
    RUN_TEST(test_AllocationEngine_Should_MinimizePhaseVariance_ByMathematicalDesign);
    RUN_TEST(test_AllocationEngine_Should_ImplementDeterministicTieBreakHierarchies);
    return UNITY_END();
}
