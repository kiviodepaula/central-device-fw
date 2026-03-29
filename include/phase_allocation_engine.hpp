#pragma once

#include "domain_models.hpp"

namespace amaranthus {

class PhaseAllocationEngine {
public:
    /**
     * @brief Dynamically evaluates the optimal phase pairing to fulfill a charging slot load.
     * 
     * @param phases Current system phase snapshot (IA, IB, IC constants and physical ceilings).
     * @param required_ma Steady current requested by the user session in milliAmps.
     * @return PhasePair (AB, BC, AC) that safely accepts the load while generating the absolute
     *         least phase variance mathematically. Returns PhasePair::NONE if the system is saturated.
     */
    static PhasePair evaluate_best_pair(const PhaseState& phases, int32_t required_ma);
};

} // namespace amaranthus
