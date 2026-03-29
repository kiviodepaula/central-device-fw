#include "phase_allocation_engine.hpp"
#include <cstdint>

namespace amaranthus {

PhasePair PhaseAllocationEngine::evaluate_best_pair(const PhaseState& phases, int32_t required_ma) {
    if (required_ma <= 0) {
        return PhasePair::NONE;
    }

    int32_t limit_a = phases.limit_A_ma;
    int32_t limit_b = phases.limit_B_ma;
    int32_t limit_c = phases.limit_C_ma;

    int32_t cur_a = phases.current_A_ma;
    int32_t cur_b = phases.current_B_ma;
    int32_t cur_c = phases.current_C_ma;

    int32_t req = required_ma;

    // 2. Enforce Hard Limits
    bool can_ab = (cur_a + req <= limit_a) && (cur_b + req <= limit_b);
    bool can_bc = (cur_b + req <= limit_b) && (cur_c + req <= limit_c);
    bool can_ac = (cur_a + req <= limit_a) && (cur_c + req <= limit_c);

    // Early exit if the grid is entirely saturated for this draw bracket
    if (!can_ab && !can_bc && !can_ac) {
        return PhasePair::NONE;
    }

    // 3. Minimize Variance
    const int64_t MAX_SCORE = 0x7FFFFFFFFFFFFFFF; // INT64_MAX placeholder
    int64_t score_ab = MAX_SCORE;
    int64_t score_bc = MAX_SCORE;
    int64_t score_ac = MAX_SCORE;

    if (can_ab) {
        int64_t a = (int64_t)cur_a + req;
        int64_t b = (int64_t)cur_b + req;
        int64_t c = (int64_t)cur_c;
        score_ab = (a * a) + (b * b) + (c * c);
    }

    if (can_bc) {
        int64_t a = (int64_t)cur_a;
        int64_t b = (int64_t)cur_b + req;
        int64_t c = (int64_t)cur_c + req;
        score_bc = (a * a) + (b * b) + (c * c);
    }

    if (can_ac) {
        int64_t a = (int64_t)cur_a + req;
        int64_t b = (int64_t)cur_b;
        int64_t c = (int64_t)cur_c + req;
        score_ac = (a * a) + (b * b) + (c * c);
    }

    // 4. Deterministic Resolution Network
    // If scores are mathematically tied, first-comer strict equality comparison '<' preserves it.
    // Order: AB > BC > AC ensures perfect operational determinism across equivalent grid bounds.
    
    int64_t min_score = MAX_SCORE;
    PhasePair best_pair = PhasePair::NONE;

    if (can_ab && score_ab < min_score) {
        min_score = score_ab;
        best_pair = PhasePair::AB;
    }
    
    if (can_bc && score_bc < min_score) {
        min_score = score_bc;
        best_pair = PhasePair::BC;
    }
    
    if (can_ac && score_ac < min_score) {
        min_score = score_ac;
        best_pair = PhasePair::AC;
    }

    return best_pair;
}

} // namespace amaranthus
