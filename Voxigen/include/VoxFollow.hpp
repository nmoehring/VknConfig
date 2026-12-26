/**
 * @file VoxFollow.hpp
 * @brief Learning to do a motion with a body that has weight, and can fall.
 *
 * The pieces of a puppet hang on one another by joints with muscles. The muscles pull towards the motion,
 * which is not enough: a motion says nothing about balance. So there is a very small network, one for a leg
 * and the same for all of them, that feels how the body tips and moves and where its weight is, and bends
 * the legs and the back a little differently. It learns that by trying. Nobody says how.
 */
#pragma once

#include <optional>
#include <random>

#include "VoxMotion.hpp"

namespace voxigen
{
    struct FollowNetwork : SmallNetwork<26, 12, 8>
    {
        static constexpr int HABITS = 20, ALL = SIZE + HABITS;
        std::array<float, HABITS> habits{}; ///< How far each rule of thumb is from its first guess
        /// All the numbers in a row, and back. As letters, one byte for each.
        std::vector<float> numbers() const;
        static FollowNetwork from(const std::vector<float> &numbers);
        std::string write() const;
        static const FollowNetwork &learned(); ///< What everyone starts from
        static std::optional<FollowNetwork> read(const std::string &letters);
    };

    class Follower
    {
    public:
        static constexpr double FRAME = 1.0 / 60, GRAVITY = 140, TALL = 13; ///< Every body is as large as this while it learns: its hips are at 13
        Follower(const Puppet &puppet, const Motion &motion, std::function<double(double x, double z)> ground = {});

        /// At some moment of the motion, moving as it does then
        void place(double x, double z, double way, double moment);
        void steer(double way) { m_way = way; }
        void step(const FollowNetwork &network);
        void push(Vec3 speed);
        void gravity(double much) { m_rig.gravity = GRAVITY * much; } ///< 1 is as it is here
        /// The ground is like this from now on. A little of it around 0, 0 is level, to start from.
        void ground(Motion::Practice::Ground kind, double much, uint32_t seed);
        const Motion::Practice &practice() const { return m_practice; }
        double help{0}; ///< A hand that holds it upright, from 0 to 1

        bool fallen() const { return m_fallen; }
        /// How well it is doing it now, from 0 to 1
        double well() const;
        /// How far its bones are from where they should point, in degrees
        double off() const;
        double way() const;
        Vec3 at() const;
        bool stands() const { return !m_legs.empty(); } ///< On anything that could balance it
        double scale() const { return m_scale; } ///< Of a voxel
        double fast() const { return m_go; }
        /// As the puppet's own pieces would be, in the middle of their box, so that it can be drawn there
        std::vector<Rig::Pose> drawn(double half, double low) const;
        Puppet::Floor floor() const; ///< The ground around it, as drawn() turns it, in squares
        int pieces() const { return static_cast<int>(m_partOf.size()); }
        /// Of a piece of the puppet, and where it balances, from the corner of its tree
        Rig::Pose pose(int piece) const;
        Vec3 center(int piece) const { return m_rig.parts[static_cast<size_t>(m_partOf[static_cast<size_t>(piece)])].center; }
        const Rig &rig() const { return m_rig; }

    private:
        struct Leg
        {
            int thigh, shin{-1}, foot{-1}, toes{-1}; // Parts
            double side{1}, front{0};
            std::vector<int> corners; // Of m_rig.feet
            double press{0};
        };
        struct Moment // Of the motion, as it should be
        {
            std::vector<Quat> turns; // Of each part, as seen by someone who faces along x
            std::vector<Vec3> at;
            Vec3 middle, up; // Of the weight, and of the chest
            double hips{0};
            std::vector<Vec3> feet; // From the middle of the weight
            std::vector<char> down;
        };
        const Moment &moment(double t) const;
        Rig m_rig;
        std::vector<int> m_partOf, m_pieceOf;
        std::vector<Leg> m_legs;
        std::vector<Moment> m_moments;
        std::vector<double> m_matters, m_stiff;
        Quat m_facing;
        double m_scale, m_seconds, m_go, m_time{0}, m_way{0}, m_effort{0};
        bool m_loops, m_free, m_fallen{false};
        Motion::Practice m_practice;
        int m_chest{0};
    };

    /// Tries, and keeps what works. Every try can be made anywhere, as long as the scores come back.
    class Teacher
    {
    public:
        explicit Teacher(std::vector<float> from = {}, int pairs = PAIRS);
        static constexpr int PAIRS = 16; ///< Tries in a round, two and two: one a step to one side, one as far to the other
        static constexpr int LONG = 540; ///< The longest try, in sixtieths of a second
        /// The numbers of one try of this round
        std::vector<float> attempt(int which) const;
        /// How a try goes, from 0 to 1. Rounds differ, but all tries in one meet the same.
        static double live(Follower &body, const std::vector<float> &numbers, uint32_t round, double level, double *lasted = nullptr);
        /// The scores of all tries in this round, and how much of the time they stayed up. Goes on to the next round.
        void learn(const std::vector<float> &scores, double lasted);
        /// Is as far as another teacher is, to make tries for it
        void become(std::vector<float> numbers, uint32_t round, double level) { m_mean = std::move(numbers), m_mean.resize(FollowNetwork::ALL), m_round = round, m_level = level; }
        const std::vector<float> &numbers() const { return m_mean; }
        uint32_t round() const { return m_round; }
        double level() const { return m_level; } ///< How hard it is now: from 0, held upright, by 1, alone, to 2, shoved about

    private:
        std::vector<float> m_mean, m_fast, m_wild;
        std::vector<float> noise(int pair) const;
        int m_pairs;
        bool m_new; // It starts from nothing
        uint32_t m_round{0};
        double m_level{0};
    };
}
