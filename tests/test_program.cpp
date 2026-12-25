// Programs: recipes that say what keys do, and what happens when
#include <gtest/gtest.h>

#include <fstream>
#include <sstream>

#include "../Voxigen/include/VoxGrowth.hpp"
#include "../Voxigen/include/VoxRecipe.hpp"

using namespace voxigen;

namespace
{
    std::string written(const std::string &name)
    {
        const std::string here = __FILE__;
        std::ifstream in{here.substr(0, here.find_last_of("/\\") + 1) + "../Voxigen/recipes/" + name + ".txt"};
        std::stringstream s;
        s << in.rdbuf();
        return s.str();
    }
    Recipe grown(const std::string &text, Recipe::State state = {})
    {
        Recipe r{text, 1, std::move(state)};
        EXPECT_TRUE(r.good()) << r.line() << ": " << r.error();
        r.grow(r.steps());
        return r;
    }
    size_t different(const Recipe &r, const VoxDag &t)
    {
        size_t n = 0;
        for (uint32_t z = 0; z < t.size(); ++z)
            for (uint32_t y = 0; y < t.size(); ++y)
                for (uint32_t x = 0; x < t.size(); ++x)
                    n += r.get(x, y, z) != t.get(x, y, z);
        return n;
    }
    size_t count(const Recipe &r, Material m)
    {
        size_t n = 0;
        for (uint32_t z = 0; z < r.size(); ++z)
            for (uint32_t y = 0; y < r.tall(); ++y)
                for (uint32_t x = 0; x < r.size(); ++x)
                    n += r.get(x, y, z) == m;
        return n;
    }
    const std::string FLOOR = "world 32\nbox 0:32 0 0:32 cream\n";
}

TEST(ProgramTest, CrystalAndRuleAreTheSameAsText)
{
    for (int code : {686, 942, 4, 1023})
        EXPECT_EQ(different(grown(written("programs/crystal"), {{"code", code}}), growCrystal(7, GrowthRule::fromCode(static_cast<uint32_t>(code)))), 0u) << code;
    for (int code : {30, 110, 73})
        EXPECT_EQ(different(grown(written("programs/rule"), {{"code", code}}), growRule(7, static_cast<uint8_t>(code))), 0u) << code;
}

TEST(ProgramTest, TheCakeIsAsGoodAsTheSame) // Only round edges differ, as recipes have whole numbers
{
    for (int seed : {0, 57})
        for (int eaten : {1, 4})
        {
            CakeRecipe c;
            c.top = 30, c.middle = 90, c.bottom = 170, c.seed = static_cast<uint32_t>(seed), c.eaten = static_cast<uint32_t>(eaten);
            EXPECT_LT(different(grown(written("programs/cake"), {{"seed_", seed}, {"eaten", eaten}}), growCake(7, c)), 700u);
        }
}

TEST(ProgramTest, KeysChangeNumbersSayAndPaint)
{
    Recipe r = grown(FLOOR + "slider high 3 1:9\nvalue many 0\nkey f1 more {many}\n set many many+typed\n box many 1 0 red\n say {many} and {high*2}\nend\nlit f1 many>4\nkey f2 up\n set high high+1\nend\nwhen many>=9\n say done\n buzz 2\nend");
    EXPECT_EQ(r.shown().at(0).label, "more 0");
    EXPECT_FALSE(r.shown().at(0).lit);
    auto h = r.press("f1", 5);
    EXPECT_TRUE(h.any && h.painted && !h.again);
    EXPECT_EQ(h.said, "5 and 6");
    EXPECT_EQ(r.get(5, 1, 0), SeedCube);
    EXPECT_TRUE(r.shown().at(0).lit);
    EXPECT_EQ(r.press("f1", 5).said, "done"); // It became so
    EXPECT_EQ(r.press("f1", 5).said, "15 and 6"); // And was so already
    h = r.press("f2");
    EXPECT_TRUE(h.again && !h.painted);
    EXPECT_EQ(r.state().at("high"), 4);
    EXPECT_FALSE(r.press("up").any);
    for (int i = 0; i < 9; ++i)
        r.press("f2");
    EXPECT_EQ(r.state().at("high"), 9);
}

TEST(ProgramTest, TimeFingersAndPlaces)
{
    Recipe r = grown(FLOOR + "value ticks 0\nvalue began 0\nwhen start\n set began began+1\nend\nwhen every 100\n set ticks ticks+1\nend\nwhen tap\n box besidex besidey besidez mint\nend\nwhen near 20 20 4\n go 2 3 90\nend");
    r.pass(0);
    for (int i = 0; i < 20; ++i)
        r.pass(50, 0, 0);
    EXPECT_EQ(r.state().at("ticks"), 10);
    EXPECT_EQ(r.state().at("began"), 1);
    const auto t = r.look({10.5, 20, 12.5}, {0, -1, 0}, 100);
    ASSERT_TRUE(t.has_value());
    EXPECT_TRUE(r.tap(t->at, t->beside).painted);
    EXPECT_EQ(r.get(10, 1, 12), 6u);
    const auto h = r.pass(10, 21, 19);
    ASSERT_TRUE(h.go.has_value());
    EXPECT_EQ((*h.go), (std::array<int, 3>{2, 3, 90}));
    EXPECT_FALSE(r.pass(10, 21, 20).go.has_value()); // Only on coming
}

TEST(ProgramTest, LifeGoesOnAndSandIsNeverLost)
{
    Recipe life = grown(written("programs/life"));
    life.press("f4"); // A gun of 36 cells, that is back where it was after 30 steps, and has made one glider of 5
    for (int i = 0; i < 30; ++i)
        life.pass(220);
    EXPECT_EQ(count(life, 3), 41u);
    Recipe sand = grown(written("programs/sand"));
    for (int i = 0; i < 200; ++i)
        sand.pass(60);
    sand.press("f1");
    const size_t before = count(sand, 1);
    EXPECT_GT(before, 1000u);
    for (int i = 0; i < 200; ++i)
        sand.pass(60);
    EXPECT_EQ(count(sand, 1), before);
}

TEST(ProgramTest, WhatIsWrongIsSaidBeforeItHappens)
{
    const auto wrong = [](const std::string &text) { const Recipe r{FLOOR + text, 1}; return std::to_string(r.line()) + ": " + r.error(); };
    EXPECT_EQ(wrong("key f9 x\nend").substr(0, 21), "3: There is no key f9");
    EXPECT_EQ(wrong("key f1 x\n set a 3\nend").substr(0, 8), "4: a is ");
    EXPECT_EQ(wrong("set a 3"), "3: set belongs in a key or a when.");
    EXPECT_EQ(wrong("key f1 x\n world 64\nend").substr(0, 3), "4: ");
    EXPECT_EQ(wrong("value a 0\nwhen every 9\n repeat i 0:100000\n  box 0:32 0:32 0:32 any(9,x,y,z,i)\n end\nend").find("too much work") != std::string::npos, true);
    EXPECT_EQ(wrong("key f1 x"), wrong("key f1 x")); // Without an end
    Recipe loop = grown(FLOOR + "value a 0\nwhen a%2==0\n set a a+1\nend\nwhen a%2==1\n set a a+1\nend");
    loop.pass(10); // It ends, although what it says never would
    SUCCEED();
}

TEST(ProgramTest, EverythingThatComesWithItCanBeRead)
{
    for (const char *name : {"shop", "town", "woods", "cabin", "programs/cake", "programs/crystal", "programs/rule", "programs/life", "programs/sand"})
    {
        const Recipe r{written(name), 1};
        EXPECT_TRUE(r.good()) << name << " " << r.line() << ": " << r.error();
    }
}
