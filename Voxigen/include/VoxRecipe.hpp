/**
 * @file VoxRecipe.hpp
 * @brief Places written down as a short text, and grown from it. The language is described in
 * recipes/LANGUAGE.md.
 *
 * A recipe is only data. It can't do anything but fill a cube of voxels and say who stands where,
 * its numbers are whole numbers, and there are limits on its length and on the work it may ask
 * for. So one from a stranger is safe to grow, and the same text and seed give the same place on
 * every device.
 */
#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "VoxDag.hpp"
#include "VoxGrove.hpp"

namespace voxigen
{
    class Recipe
    {
    public:
        static constexpr size_t LONGEST = 24000;         ///< Characters
        static constexpr size_t MOST_STEPS = 20000;      ///< After every repeat has been written out
        static constexpr uint64_t MOST_WORK = 120000000; ///< Voxels looked at
        static constexpr int64_t MOST_LIFE = 250000000;  ///< Work that everything alive may do together

        struct Person
        {
            int look{0}, x{0}, z{0}, fromX{0}, toX{0}, fromZ{0}, toZ{0};
        };

        /// Reads a recipe. If something is wrong with it, error() says what, and line() where.
        Recipe(std::string_view text, uint32_t seed);

        bool good() const { return m_error.empty(); }
        const std::string &error() const { return m_error; }
        int line() const { return m_line; }

        const std::string &name() const { return m_name; }
        uint32_t size() const { return m_size; } ///< Voxels a side: 16, 32, 64 or 128
        size_t steps() const { return m_steps.size(); }
        const std::vector<Person> &people() const { return m_people; }
        /// Where you are: x, y, z of your eyes, the way you face in degrees, and whether you can walk
        const std::array<int, 5> &view() const { return m_view; }
        const std::optional<std::array<int, 3>> &grill() const { return m_grill; }

        /// Does the steps from the last one done up to this one, so that it can be watched
        void grow(size_t step);
        Material get(uint32_t x, uint32_t y, uint32_t z) const { return m_voxels[(z * m_size + y) * m_size + x]; }
        VoxDag tree() const;
        /// The height of the ground at x, z: the lowest place where someone 30 voxels tall can
        /// stand. -1 where nobody can.
        int floor(int x, int z) const;

        /// Every material's name, in order of its number
        static const std::vector<std::string> &materials();
        static const std::vector<std::string> &looks();

    private:
        struct Op
        {
            uint8_t code;
            int32_t value;
        };
        using Code = std::vector<Op>;
        struct Scope
        {
            std::map<std::string, int32_t> names;
            std::array<int, 3> origin{};
        };
        struct Step // One box, already in its place, or one moment in the life of something
        {
            enum Kind : uint8_t { Paint, Live, Sprout } kind{Paint};
            std::array<int, 3> from, to, origin;
            Code paint, when;
            int which{0}, moment{0};
        };
        struct Life // A cellular automaton in space: the first rule that holds for a voxel decides
        {
            std::array<int, 3> from, to, origin;
            std::vector<std::pair<Code, Code>> rules; // What it becomes, and when
            bool restless{false}; // Whether the rules look at the time
        };
        struct Plant
        {
            int x, y, z;
            Genes genes;
        };
        struct Where // What a formula can feel
        {
            int x{0}, y{0}, z{0}; // From the origin
            std::array<int, 3> origin{};
            int moment{0};
        };
        struct Token
        {
            std::string text;
            char kind; // n number, w word, o operator, e end
            bool starts{false}; // A minus that starts a number: a space before it and none after
        };
        friend class RecipeReader;

        int32_t run(const Code &code, const Where &at) const;
        int voxel(int x, int y, int z) const // Air outside
        {
            const int n = static_cast<int>(m_size);
            return x < 0 || y < 0 || z < 0 || x >= n || y >= n || z >= n || m_voxels.empty() ? 0 : m_voxels[(static_cast<size_t>(z) * n + y) * n + x];
        }
        void live(const Life &life, int moment);

        std::string m_error, m_name{"A place"};
        int m_line{0};
        uint32_t m_size{128};
        std::vector<Step> m_steps;
        std::vector<std::vector<uint8_t>> m_maps;
        std::vector<Life> m_lives;
        std::vector<std::vector<Plant>> m_plants;
        std::vector<Grove> m_groves;
        uint32_t m_seed{0};
        int64_t m_life{MOST_LIFE};
        std::vector<int> m_close;    // Voxels that have something next to them, while an automaton runs
        std::vector<int> m_changed;  // Voxels that changed in the step before
        std::vector<uint8_t> m_seen; // The same, by place
        std::vector<Person> m_people;
        std::array<int, 5> m_view{-1, 0, 0, 0, 1};
        std::optional<std::array<int, 3>> m_grill;
        size_t m_done{0};
        std::vector<uint8_t> m_voxels;
    };
}
