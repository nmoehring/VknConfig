/**
 * @file VoxGrowth.hpp
 * @brief Grows voxel structures from a small rule, using a 2D cellular automaton.
 *
 * Each step of the automaton becomes one horizontal layer, so time turns into height.
 */
#pragma once

#include "VoxDag.hpp"

namespace voxigen
{
    struct GrowthRule
    {
        /// Bit n set: an empty cell fills in when exactly n of its four neighbours are full.
        uint32_t birth{1u << 1};
        /// Bit n set: a full cell survives with n full neighbours.
        uint32_t survive{0x1Fu};
    };

    /// Starts from one full cell at the top and grows downwards. Materials 1-7 mark the step.
    VoxDag growCrystal(uint32_t levels, GrowthRule rule = {});
}
