/**
 * @file VoxMaterial.hpp
 * @brief What a voxel can be made of. There is one list, so a voxel means the same thing in
 * every tree, however it was made and however it is drawn.
 *
 * Saved trees hold these numbers. Add new ones at the end, and never change what one means.
 */
#pragma once

#include <array>

#include "VoxDag.hpp"

namespace voxigen
{
    enum MaterialName : Material
    {
        TopDark = 1,
        TopLight,
        MiddleDark,
        MiddleLight,
        BottomDark,
        BottomLight,
        Cream,
        Icing,
        SeedCube,
        Plate,
        Ink,
        Matcha,
        Chocolate,
        Stone,
        Paper,
        CrystalFirst, ///< Seven in a row, from the oldest growth to the newest
        CrystalLast = CrystalFirst + 6,
        MaterialCount
    };

    /// Red, green and blue as on a screen, 0xRRGGBB
    constexpr std::array<uint32_t, MaterialCount> MATERIAL_COLORS{
        0x000000, 0xf2a93b, 0xffd66b, 0xb8365a, 0xf0647a, 0x176b7c, 0x3fb6b0, 0xfff1ea,
        0xffa9c0, 0xe8394f, 0xcfdcf0, 0x3a1530, 0x8fbf5a, 0x6b4030, 0x9a97a8, 0xe9f0dc,
        0xffe08a, 0xffc05a, 0xf58a5b, 0xe85d75, 0xb8478f, 0x6f4aa8, 0x2f7fa3};
}
