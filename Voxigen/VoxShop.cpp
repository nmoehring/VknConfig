#include "include/VoxShop.hpp"

#include <cstdlib>
#include <vector>

#include "include/VoxMaterial.hpp"

namespace voxigen
{
    namespace
    {
        // Noise that keeps following the majority around it until it has settled into blots
        std::vector<bool> blots(uint32_t seed, int percent)
        {
            constexpr int N = 128;
            std::vector<bool> now(N * N), next(N * N);
            for (int i = 0; i < N * N; ++i)
            {
                seed = seed * 1664525 + 1013904223;
                now[i] = static_cast<int>((seed >> 16) % 100) < percent;
            }
            for (int step = 0; step < 4; ++step)
            {
                for (int y = 0; y < N; ++y)
                    for (int x = 0; x < N; ++x)
                    {
                        int sum = 0;
                        for (int j = -1; j <= 1; ++j)
                            for (int i = -1; i <= 1; ++i)
                                sum += now[((y + j) & 127) * N + ((x + i) & 127)];
                        next[y * N + x] = sum >= 5;
                    }
                now.swap(next);
            }
            return now;
        }
        bool in(int v, int from, int to) { return v >= from && v < to; }
    }

    VoxDag Shop::grow(uint32_t seed)
    {
        const std::vector<bool> grease = blots(seed + 11, 43), worn = blots(seed + 77, 45), lit = blots(seed + 5, 50);
        const auto at = [](const std::vector<bool> &map, int a, int b) { return static_cast<bool>(map[(b & 127) * 128 + (a & 127)]); };
        VoxDag tree{7};
        tree.build([&](uint32_t ux, uint32_t uy, uint32_t uz) -> Material
        {
            const int x = static_cast<int>(ux), z = static_cast<int>(uz), y = static_cast<int>(uy) - FLOOR; // y from the floor
            const bool outside = x >= 103;

            if (y < 0)
            {
                if (y < -2)
                    return Stone;
                if (!outside)
                {
                    if (x < 54) // Kitchen tiles
                        return at(grease, x, z) ? static_cast<Material>(Chocolate) : (x % 8 == 0 || z % 8 == 0) ? static_cast<Material>(Stone) : static_cast<Material>(Plate);
                    const bool dark = ((x / 8) + (z / 8)) % 2;
                    if (at(worn, x, z))
                        return dark ? MiddleLight : Icing;
                    return dark ? static_cast<Material>(SeedCube) : static_cast<Material>(Cream);
                }
                if (x < 109)
                    return (x + z) % 9 == 0 ? static_cast<Material>(Stone) : static_cast<Material>(Plate);
                return y == -1 && x == 115 && z % 16 < 8 ? static_cast<Material>(TopLight) : y == -1 && x < 122 ? static_cast<Material>(Ink) : static_cast<Material>(Stone);
            }

            // --- the street
            if (outside)
            {
                if (x >= 122) // Houses over the road, with some of their lights on
                {
                    const int house = z / 26, tall = 34 + house * 37 % 29;
                    if (y >= tall)
                        return 0;
                    const Material wall = std::array<Material, 5>{BottomDark, CrystalFirst + 4, MiddleDark, CrystalFirst + 5, BottomDark}[static_cast<size_t>(house)];
                    if (z % 26 == 0)
                        return 0;
                    if (x == 122 && y > 3 && y % 9 > 2 && z % 26 > 2 && z % 26 < 24 && (z % 26) % 7 > 2)
                        return at(lit, z / 7 * 5, y / 9 * 7) ? static_cast<Material>(TopLight) : static_cast<Material>(Glass);
                    return wall;
                }
                // A car that has been parked there a while
                const int cz = z - 30, cx = x - 108;
                if (in(cz, 0, 34) && in(cx, 0, 11))
                {
                    const bool wheel = (in(cz, 4, 10) || in(cz, 24, 30)) && (cx < 2 || cx > 8);
                    if (y < 4 && wheel)
                        return Ink;
                    if (in(y, 2, 8))
                        return (cz == 0 || cz == 33) && in(y, 4, 6) ? static_cast<Material>(TopLight) : static_cast<Material>(CrystalFirst + 2);
                    if (in(y, 8, 13) && in(cz, 8, 27) && in(cx, 1, 10))
                        return y < 12 && cz % 9 != 8 ? static_cast<Material>(Glass) : static_cast<Material>(CrystalFirst + 2);
                }
                if (in(x, 104, 106) && in(z, 100, 102) && y < 40) // A street lamp
                    return Ink;
                if (in(x, 103, 108) && in(z, 98, 104) && in(y, 40, 43))
                    return TopLight;
                return 0;
            }

            // --- walls
            const bool side = z < 2 || z > 125, front = x > 100;
            if ((side && x > 11) || front)
            {
                if (y > 56)
                    return 0;
                if (front)
                {
                    if (in(z, 16, 90) && in(y, 12, 44)) // The window, with one bar down the middle
                        return in(z, 52, 54) ? static_cast<Material>(Wood) : 0u;
                    if (in(z, 96, 114) && y < 40) // The door
                        return in(z, 98, 112) && in(y, 4, 38) && y != 18 ? 0u : static_cast<Material>(MiddleDark);
                    if ((in(z, 14, 92) && in(y, 10, 46)))
                        return Wood;
                }
                const int along = front ? z : x;
                if (y < 14)
                    return y == 13 ? static_cast<Material>(Wood) : along % 6 == 0 || y % 6 == 0 ? static_cast<Material>(Cream) : static_cast<Material>(BottomLight);
                if (x < 46 && at(grease, along, y)) // Years of frying
                    return TopDark;
                return in(y, 48, 51) ? static_cast<Material>(SeedCube) : static_cast<Material>(Paper);
            }

            // --- the kitchen: fryer, grill and board stand along your side
            if (in(x, GRILL_X, GRILL_X + 12))
            {
                if (in(z, GRILL_Z, GRILL_Z + 38)) // The grill
                {
                    if (y < 13)
                        return x == GRILL_X && in(y, 8, 11) && z % 9 == 4 ? static_cast<Material>(SeedCube) : static_cast<Material>(Steel);
                    if (y == 13 || y == 14)
                        return y == 14 && at(grease, x * 2, z * 2) ? static_cast<Material>(Chocolate) : static_cast<Material>(Ink);
                    return y == 15 && (x == GRILL_X + 11 || z == GRILL_Z || z == GRILL_Z + 37) ? static_cast<Material>(Steel) : 0u;
                }
                if (in(z, 20, 44)) // The fryer, two baskets of chips in gold oil
                {
                    const int b = (z - 20) % 12;
                    if (y < 12 || (y < 15 && (b < 1 || b > 10 || x == GRILL_X || x == GRILL_X + 11)))
                        return Steel;
                    if (y == 12)
                        return TopDark;
                    if (y < 15 && in(b, 3, 9) && in(x, GRILL_X + 2, GRILL_X + 9))
                        return (x * 7 + z * 3 + y) % 5 < 3 ? static_cast<Material>(TopLight) : 0u;
                    return 0;
                }
                if (in(z, 86, 110)) // The board: buns, tomato, lettuce, a knife
                {
                    if (y < 13)
                        return Steel;
                    if (y < 15)
                        return Wood;
                    const int u = x - (GRILL_X + 6), v = z - 91;
                    if (in(v, -4, 4) && y < 19)
                        return u * u + v * v < (y == 18 ? 6 : 13) ? static_cast<Material>(y == 18 && (x + z) % 3 == 0 ? Cream : TopDark) : 0u;
                    const int w = z - 100;
                    if (in(w, -3, 3) && u * u + w * w < 8 && y < 18)
                        return SeedCube;
                    if (in(z, 104, 109) && in(u, -4, 4) && y < 17 + (x + z) % 2)
                        return Matcha;
                    return 0;
                }
            }

            // --- the counter, the till, and stools
            if (in(x, 47, 54) && in(z, 8, 119))
            {
                if (y < 13)
                    return x == 53 ? static_cast<Material>(z % 10 < 5 ? SeedCube : Cream) : static_cast<Material>(Wood);
                if (y < 15)
                    return Plate;
                if (in(z, 88, 97) && in(x, 48, 53) && y < 21)
                    return y > 17 && x == 48 && z > 88 && z < 96 ? static_cast<Material>(Matcha) : static_cast<Material>(Ink);
                for (int s : {24, 26, 60, 62}) // Ketchup and mustard
                    if (in(z, s, s + 1) && x == 51 && y < 18)
                        return s % 4 == 0 ? SeedCube : TopLight;
                return 0;
            }
            if (in(x, 58, 64) && z > 14 && z < 84)
            {
                const int u = 2 * x - 121, v = 2 * ((z - 14) % 14) - 13;
                if (y < 9 && u * u + v * v < 5)
                    return Steel;
                if (in(y, 9, 11) && u * u + v * v < 34)
                    return SeedCube;
            }

            // --- two tables by the walls, with benches
            for (int s : {0, 1})
            {
                const int d = s ? 125 - z : z - 2; // From the wall
                if (d < 22 && in(x, 72, 98))
                {
                    const int u = x - 72;
                    if ((u < 7 || u >= 19) && y < 8)
                        return SeedCube;
                    if ((u < 2 || u >= 24) && y < 19)
                        return MiddleDark;
                    if (in(u, 9, 17) && y == 12)
                        return Cream;
                    if (in(u, 12, 14) && in(d, 10, 12) && y < 12)
                        return Steel;
                }
            }
            return 0;
        });
        return tree;
    }
}
