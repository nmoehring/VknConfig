#include <gtest/gtest.h>

#include <algorithm>
#include <random>
#include <vector>

#include "../Voxigen/include/VoxDag.hpp"
#include "../Voxigen/include/VoxGrowth.hpp"

using namespace voxigen;

TEST(VoxDagTest, StartsEmpty)
{
    VoxDag world{4};
    EXPECT_EQ(world.size(), 16u);
    EXPECT_EQ(world.get(3, 4, 5), 0u);
    EXPECT_EQ(world.reachableNodes(), 0u);
}

TEST(VoxDagTest, MatchesADenseGridThroughRandomEdits)
{
    VoxDag world{4};
    std::vector<Material> dense(16 * 16 * 16, 0);
    std::mt19937 random{1234};
    for (int i = 0; i < 20000; ++i)
    {
        uint32_t x = random() % 16, y = random() % 16, z = random() % 16;
        Material material = random() % 4;
        world.set(x, y, z, material);
        dense[(z * 16 + y) * 16 + x] = material;
        if (i % 5000 == 4999)
            world.compact();
    }
    for (uint32_t z = 0; z < 16; ++z)
        for (uint32_t y = 0; y < 16; ++y)
            for (uint32_t x = 0; x < 16; ++x)
                ASSERT_EQ(world.get(x, y, z), dense[(z * 16 + y) * 16 + x]);
}

TEST(VoxDagTest, SolidWorldNeedsNoNodes)
{
    VoxDag world{6};
    world.build([](uint32_t, uint32_t, uint32_t)
                { return 5u; });
    EXPECT_EQ(world.reachableNodes(), 0u);
    EXPECT_EQ(world.get(63, 0, 12), 5u);
}

TEST(VoxDagTest, RepeatedBlocksAreStoredOnce)
{
    VoxDag world{6};
    world.build([](uint32_t x, uint32_t y, uint32_t z)
                { return (x + y + z) % 2; });
    EXPECT_EQ(world.reachableNodes(), 6u); // One node per level
}

TEST(VoxDagTest, UndoingAnEditRestoresTheSameRoot)
{
    VoxDag world = growCrystal(5);
    Ref before = world.root();
    Material old = world.get(9, 3, 7);
    world.set(9, 3, 7, 6);
    EXPECT_NE(world.root(), before);
    world.set(9, 3, 7, old);
    EXPECT_EQ(world.root(), before);
}

TEST(VoxDagTest, OutOfBoundsThrows)
{
    VoxDag world{3};
    EXPECT_THROW(world.get(8, 0, 0), std::out_of_range);
    EXPECT_THROW(world.set(0, 8, 0, 1), std::out_of_range);
}

TEST(VoxDagTest, CoarseReadsUseTheMostCommonMaterial)
{
    VoxDag world{3};
    world.build([](uint32_t x, uint32_t, uint32_t)
                { return x < 6 ? 2u : 3u; });
    EXPECT_EQ(world.getCoarse(7, 0, 0, 0), 2u);
    EXPECT_EQ(world.getCoarse(7, 0, 0, 3), 3u);
}

TEST(VoxDagTest, FlattenedNodesPointOnlyToLaterOrSharedNodes)
{
    std::vector<uint32_t> words = growCrystal(6).flatten();
    ASSERT_EQ(words.size() % 8, 0u);
    EXPECT_EQ(words[0], 1u); // The root comes first
    for (uint32_t word : words)
        if (isNode(word))
            EXPECT_LT(word, words.size() / 8);
}

TEST(VoxDagTest, CrystalCompressesWell)
{
    VoxDag world = growCrystal(6);
    RecordProperty("nodes", static_cast<int>(world.reachableNodes()));
    std::cout << "64^3 crystal: " << world.reachableNodes() << " nodes, " << world.bytes()
              << " bytes, against 262144 bytes at one byte per voxel\n";
    EXPECT_LT(world.bytes(), 262144u / 4);
}

TEST(VoxGrowthTest, RuleNumbersMatchTheirDefinitions)
{
    // Rule 90 is "left xor right", so from one cell it draws Pascal's triangle modulo 2.
    std::vector<uint8_t> start(33, 0);
    start[16] = 1;
    auto rows = runRule(90, start, 9);
    EXPECT_EQ(std::count(rows[7].begin(), rows[7].end(), 1), 8);
    EXPECT_EQ(std::count(rows[8].begin(), rows[8].end(), 1), 2);
    // Rule 170 copies the cell on the right, so the pattern moves left.
    EXPECT_EQ(runRule(170, start, 4)[3][13], 1);
    // Rule 30 grows 1, 3, 3, 6, 4 full cells.
    rows = runRule(30, start, 5);
    std::vector<long> counts;
    for (const auto &row : rows)
        counts.push_back(std::count(row.begin(), row.end(), 1));
    EXPECT_EQ(counts, (std::vector<long>{1, 3, 3, 6, 4}));
}

TEST(VoxGrowthTest, CrystalCodes)
{
    GrowthRule rule = GrowthRule::fromCode(686);
    EXPECT_EQ(rule.birth, GrowthRule{}.birth);
    EXPECT_EQ(rule.survive, GrowthRule{}.survive);
    rule = GrowthRule::fromCode(942); // Fills with one or all four neighbours
    EXPECT_EQ(rule.birth, 0b10010u);
    EXPECT_EQ(rule.survive, 0b11111u);
}

TEST(VoxGrowthTest, EatingTheCakeRemovesQuartersButNotThePlate)
{
    size_t before = SIZE_MAX;
    for (uint32_t eaten = 0; eaten <= 4; ++eaten)
    {
        VoxDag cake = growCake(6, {30, 90, 170, eaten, 0});
        size_t food = 0, plate = 0;
        for (uint32_t z = 0; z < 64; ++z)
            for (uint32_t y = 0; y < 64; ++y)
                for (uint32_t x = 0; x < 64; ++x)
                {
                    Material material = cake.get(x, y, z);
                    food += material && material != Plate;
                    plate += material == Plate;
                }
        EXPECT_LT(food, before);
        EXPECT_GT(plate, 0u);
        before = food;
    }
    EXPECT_EQ(before, 0u);
}

TEST(VoxGrowthTest, RulesDoNotWrapRoundTheEdge)
{
    // On an endless row, Rule 90 has 2^(ones in the step number) full cells. By step 96
    // the pattern is wider than the world, so count only what should still be inside it.
    VoxDag world = growRule(7, 90);
    int full = 0;
    for (uint32_t x = 0; x < 128; ++x)
        full += world.get(x, 1, 96) != 0;
    EXPECT_EQ(full, 2); // At -32 and +32. Those at -96 and +96 are out of view.
}
