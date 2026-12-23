/**
 * @file VoxSculpt.hpp
 * @brief Shaping voxel trees by hand: choose a block, then add to it, shave it down, or morph it.
 *
 * Everything here leaves old nodes alone, so root() before and restore() after undo it.
 */
#pragma once

#include "VoxMaterial.hpp"

namespace voxigen
{
    enum class StartBlock : uint32_t
    {
        Cell, ///< One voxel in the middle of the floor
        Cube, ///< Half as wide as the world
        Slab,
        Ball,
        Column,
        Whole ///< The world, full
    };
    void startBlock(VoxDag &tree, StartBlock block, Material material);

    struct Chisel
    {
        VoxDag::Edit how{VoxDag::Edit::Add};
        uint32_t size{1};  ///< Of each block: 1, 2, 4, 8 or 16
        uint32_t count{1}; ///< How many blocks one touch adds or takes, spreading from where it lands
        Material material{SeedCube};
        bool mirror{false}; ///< Do the same on the other side
    };
    /// Works on the surface at a voxel and one of its faces, as trace() gives them. To add on bare
    /// floor, give the voxel under it: y is -1 and the face is 2. Returns how many blocks it did.
    size_t chisel(VoxDag &tree, int x, int y, int z, uint32_t face, const Chisel &chisel, uint32_t seed);

    /// Each is one step of a cellular automaton, so using it again takes it further.
    enum class Morph : uint32_t
    {
        Swell,   ///< Fills in next to anything full
        Thin,    ///< Removes everything on the surface, except where it stands on the floor
        Round,   ///< Each voxel does what most of the 27 around it do
        Crumble, ///< Removes about a third of the surface
        Crystal  ///< growOnce(), for the same reason
    };
    /// Returns how many voxels changed between full and empty.
    size_t morph(VoxDag &tree, Morph how, uint32_t seed);
}
