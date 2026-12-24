/**
 * @file VoxShop.hpp
 * @brief A greasy burger shop, seen from its grill: kitchen, counter, tables, window and street.
 *
 * Where things go is decided by hand, because a kitchen has a purpose and automata don't. What
 * time did to it is grown from a seed: grease, worn tiles, and the lights across the street.
 */
#pragma once

#include "VoxDag.hpp"

namespace voxigen
{
    /// 128 voxels a side. x runs from the grill to the street, and the floor's top is at y = FLOOR.
    struct Shop
    {
        static constexpr int FLOOR = 4, GRILL_X = 17, GRILL_Z = 46, GRILL_TOP = FLOOR + 15;
        static VoxDag grow(uint32_t seed);
    };
}
