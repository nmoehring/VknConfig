#include "include/VoxGrowth.hpp"

namespace voxigen
{
    VoxDag growCrystal(uint32_t levels, GrowthRule rule)
    {
        VoxDag world{levels};
        const uint32_t size = world.size();
        const uint32_t steps = size / 2; // One cell of growth per step reaches the edge
        const uint32_t stride = size + 2; // A border of empty cells saves bounds checks
        std::vector<uint8_t> layers(static_cast<size_t>(stride) * stride * steps, 0);
        auto cell = [&](uint32_t step, uint32_t x, uint32_t z) -> uint8_t &
        { return layers[(static_cast<size_t>(step) * stride + z + 1) * stride + x + 1]; };

        cell(0, size / 2, size / 2) = 1;
        for (uint32_t step = 1; step < steps; ++step)
            for (uint32_t z = 0; z < size; ++z)
                for (uint32_t x = 0; x < size; ++x)
                {
                    const uint8_t *here = &cell(step - 1, x, z);
                    uint32_t neighbours = here[-1] + here[1] +
                                          here[-static_cast<int64_t>(stride)] + here[stride];
                    cell(step, x, z) = ((*here ? rule.survive : rule.birth) >> neighbours) & 1u;
                }

        world.build([&](uint32_t x, uint32_t y, uint32_t z) -> Material
                    {
                        if (y >= steps)
                            return 0;
                        uint32_t step = steps - 1 - y; // The seed is the topmost layer
                        return cell(step, x, z) ? 1 + step * 7 / steps : 0; });
        return world;
    }
}
