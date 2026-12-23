#include "include/VoxSculpt.hpp"

#include <algorithm>
#include <array>
#include <random>
#include <set>

#include "include/VoxGrowth.hpp"

namespace voxigen
{
    void startBlock(VoxDag &tree, StartBlock block, Material material)
    {
        const int size = static_cast<int>(tree.size()), quarter = size / 4;
        tree.remake([&](uint32_t vx, uint32_t vy, uint32_t vz) -> Material
                    {
                        const int x = static_cast<int>(vx), y = static_cast<int>(vy), z = static_cast<int>(vz);
                        const float dx = x + 0.5f - size / 2, dy = y + 0.5f - size / 2, dz = z + 0.5f - size / 2;
                        const bool within = x >= quarter && x < size - quarter && z >= quarter && z < size - quarter;
                        bool full{false};
                        switch (block)
                        {
                        case StartBlock::Cell: full = x == size / 2 && y == 0 && z == size / 2; break;
                        case StartBlock::Cube: full = within && y < size / 2; break;
                        case StartBlock::Slab: full = y < std::max(1, size / 8); break;
                        case StartBlock::Ball: full = dx * dx + dy * dy + dz * dz < size * size * 0.2f; break;
                        case StartBlock::Column: full = dx * dx + dz * dz < size * size * 0.045f && y < size - size / 8; break;
                        case StartBlock::Whole: full = true; break;
                        }
                        return full ? material : 0; });
    }

    size_t chisel(VoxDag &tree, int x, int y, int z, uint32_t face, const Chisel &chisel, uint32_t seed)
    {
        using Cell = std::array<int, 3>;
        static constexpr int sides[6][3]{{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
        const int s = static_cast<int>(chisel.size), across = static_cast<int>(tree.size()) / s;
        const bool adding = chisel.how == VoxDag::Edit::Add;
        auto inside = [&](const Cell &c)
        { return c[0] >= 0 && c[1] >= 0 && c[2] >= 0 && c[0] < across && c[1] < across && c[2] < across; };
        const VoxDag &now = tree;
        auto full = [&](const Cell &c)
        { return inside(c) && !now.isEmpty(c[0] * s, c[1] * s, c[2] * s, s); };

        Cell first{x, y, z};
        if (adding) // On the outside of the face
            for (int k = 0; k < 3; ++k)
                first[k] += sides[face][k];
        for (int &k : first)
            k = k < 0 ? -1 : k / s;
        if (!inside(first))
            return 0;

        // Choose all the blocks before touching any, so that what was there decides where they go.
        std::mt19937 random{seed};
        std::set<Cell> chosen{first}, near;
        auto surface = [&](const Cell &c)
        {
            for (const auto &side : sides)
            {
                const Cell next{c[0] + side[0], c[1] + side[1], c[2] + side[2]};
                if (adding ? full(next) || next[1] < 0 : !full(next) && next[1] >= 0)
                    return true;
            }
            return false;
        };
        auto spread = [&](const Cell &c)
        {
            for (const auto &side : sides)
            {
                const Cell next{c[0] + side[0], c[1] + side[1], c[2] + side[2]};
                if (inside(next) && full(next) != adding && !chosen.count(next))
                    near.insert(next);
            }
        };
        spread(first);
        while (chosen.size() < chisel.count && !near.empty())
        {
            // Mostly along the surface, and now and then further out or deeper in
            std::vector<Cell> along;
            for (const Cell &c : near)
                if (surface(c))
                    along.push_back(c);
            const std::vector<Cell> all(near.begin(), near.end());
            const bool deep = along.empty() || (chisel.how != VoxDag::Edit::Paint && random() % 5 == 0);
            const std::vector<Cell> &from = deep ? all : along;
            const Cell next = from[random() % from.size()];
            near.erase(next);
            chosen.insert(next);
            spread(next);
        }

        for (const Cell &c : chosen)
        {
            tree.edit(c[0] * s, c[1] * s, c[2] * s, s, chisel.how, chisel.material);
            if (chisel.mirror)
                tree.edit((across - 1 - c[0]) * s, c[1] * s, c[2] * s, s, chisel.how, chisel.material);
        }
        return chosen.size();
    }

    size_t morph(VoxDag &tree, Morph how, uint32_t seed)
    {
        if (how == Morph::Crystal)
            return growOnce(tree);
        const std::vector<Material> grid = tree.grid();
        const int n = static_cast<int>(tree.size());
        auto at = [&](int x, int y, int z) -> Material
        { return x < 0 || y < 0 || z < 0 || x >= n || y >= n || z >= n ? 0 : grid[(static_cast<size_t>(z) * n + y) * n + x]; };
        size_t changed{0};
        tree.remake([&](uint32_t vx, uint32_t vy, uint32_t vz) -> Material
                    {
                        const int x = static_cast<int>(vx), y = static_cast<int>(vy), z = static_cast<int>(vz);
                        const Material here = at(x, y, z);
                        const Material sides[6]{at(x - 1, y, z), at(x + 1, y, z), y ? at(x, y - 1, z) : here, at(x, y + 1, z), at(x, y, z - 1), at(x, y, z + 1)};
                        const Material parent = *std::max_element(sides, sides + 6);
                        const bool bare = std::find(sides, sides + 6, 0u) != sides + 6;
                        Material next = here;
                        if (how == Morph::Swell)
                            next = here ? here : parent;
                        else if (how == Morph::Thin)
                            next = bare ? 0 : here;
                        else if (how == Morph::Crumble)
                        {
                            uint32_t h = (vx * 0x9E3779B1u ^ vy * 0x85EBCA77u ^ vz * 0xC2B2AE3Du) + seed * 0x27D4EB2Fu;
                            h = (h ^ h >> 15) * 0x2C1B3C6Du;
                            h ^= h >> 13;
                            next = here && bare && h % 3 == 0 ? 0 : here;
                        }
                        else
                        {
                            int full{0};
                            Material some{here};
                            for (int k = -1; k <= 1; ++k)
                                for (int j = -1; j <= 1; ++j)
                                    for (int i = -1; i <= 1; ++i)
                                    {
                                        const Material m = at(x + i, std::max(0, y + j), z + k); // The floor carries on below
                                        full += m != 0;
                                        some = some ? some : m;
                                    }
                            next = full >= 14 ? some : 0;
                        }
                        changed += !next != !here;
                        return next; });
        return changed;
    }
}
