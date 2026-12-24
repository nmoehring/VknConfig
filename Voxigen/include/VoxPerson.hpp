/**
 * @file VoxPerson.hpp
 * @brief Someone on two legs, who has to keep from falling over.
 *
 * What they feel: which way is up, as the ear does; how fast they tip and move; how hard and where
 * each foot is pressed; and how high the ground is where each foot might go, a very little sight.
 *
 * As with VoxWalker, there are layers. Habit is a rhythm and a few rules of thumb: rest on one leg
 * and change legs now and then; to walk, lean and let yourself fall, and put a foot where it will
 * catch you. Reflex is a tiny network, one for a leg and the same for both, that corrects habit.
 * The numbers in the habits were learned together with the network.
 */
#pragma once

#include "VoxRig.hpp"

namespace voxigen
{
    struct BalanceNetwork : SmallNetwork<27, 14, 6>
    {
        static constexpr int HABITS = 16;
        std::array<float, HABITS> habits{}; ///< How far each is from its first guess
        static const BalanceNetwork &learned();
    };

    class Person
    {
    public:
        enum PartName
        {
            Trunk, LeftThigh, LeftShin, LeftFoot, RightThigh, RightShin, RightFoot, LeftArm, RightArm, Head, PARTS
        };
        enum Look : uint32_t
        {
            Manager,
            Trucker,
            Student,
            Cowboy,
            Looks
        };
        static constexpr double GRAVITY = 140, FRAME = 1.0 / 60, PACE = 17; ///< PACE is the speed when told to go at 1

        /// The voxels of a part, in a tree 16 a side, facing +x
        static VoxDag growPart(int part, Look look);

        explicit Person(std::function<double(double x, double z)> ground, Look look = Manager, const BalanceNetwork &network = BalanceNetwork::learned());
        void place(double x, double z, double way);
        /// Both from -1 to 1
        void order(double forward, double turn) { m_forward = forward, m_turn = turn; }
        /// Which way to face the head, next to the way the trunk faces
        void look(double side) { m_look = side; }
        void push(Vec3 speed, double above = 0) { m_rig.push(Trunk, speed, above); }
        void step();

        Rig::Pose pose(int part) const { return {m_rig.parts[part].at, m_rig.parts[part].turn}; }
        Vec3 center(int part) const { return m_rig.parts[part].center; }
        const Rig &rig() const { return m_rig; }
        void unbalance(double heavier, Vec3 shift) { m_rig.unbalance(Trunk, heavier, shift); }
        double upright() const { return turned(m_rig.parts[Trunk].turn, {0, 1, 0}).y; }
        double height() const;
        double way() const;
        bool fallen() const { return upright() < 0.45 || height() < 11; }
        /// The part of all their weight that is on a foot, 0 left and 1 right
        double weightOn(int leg) const { return m_press[leg]; }
        /// The leg they would like to rest on: -1 left, 1 right
        double favourite() const { return m_favourite; }
        bool stepping() const { return m_stepping; }
        double effort() const { return m_effort; }
        bool reflexes{true};

    private:
        void decide();
        Rig m_rig;
        BalanceNetwork m_network;
        double m_forward{0}, m_turn{0}, m_going{0}, m_turning{0}, m_look{0}, m_looking{0};
        double m_facing{0}, m_beat{0}, m_favourite{1}, m_shift{0}, m_rested{0}, m_stay{4}, m_effort{0}, m_arms{0};
        bool m_stepping{false};
        std::array<double, 2> m_press{}, m_along{}, m_across{}; // Weight on each foot, and where on it
        std::array<double, 2> m_planted{};                      // The way each foot pointed when it was put down
        std::array<double, 2> m_from{}, m_fromOut{};            // Where a leg began its swing
    };
}
