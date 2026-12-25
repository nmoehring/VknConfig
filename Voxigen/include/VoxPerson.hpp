/**
 * @file VoxPerson.hpp
 * @brief Someone on two legs, who has to keep from falling over.
 *
 * The body is fifteen pieces of small voxels, made from a real one (see VoxPeople.hpp), each with
 * its own share of the weight. They hang on one another, so a leg that swings forward tugs on the
 * hips, and the chest leans to pull the rest along.
 *
 * What they feel: which way is up, as the ear does; how fast they tip and move; how hard and where
 * each foot is pressed; and how high the ground is where each foot might go, a very little sight.
 *
 * Walking is falling, and being caught. They lean until their weight is ahead of their feet. A foot
 * goes where it will catch them. When their weight has rolled over that foot, the one behind lifts,
 * and swings through, by its own weight as much as by muscle. No clock says when to step.
 *
 * As with VoxWalker, there are layers. Habit is these rules of thumb. Reflex is a tiny network, one
 * for a leg and the same for both, that corrects habit. The numbers in the habits were learned
 * together with the network.
 */
#pragma once

#include "VoxRig.hpp"

namespace voxigen
{
    struct BalanceNetwork : SmallNetwork<30, 16, 8>
    {
        static constexpr int HABITS = 24;
        std::array<float, HABITS> habits{}; ///< How far each is from its first guess
        static const BalanceNetwork &learned();
    };

    class Person
    {
    public:
        enum PartName
        {
            Pelvis, Chest, Head, LeftThigh, LeftShin, LeftFoot, LeftToes, RightThigh, RightShin, RightFoot, RightToes, LeftArm, LeftHand, RightArm, RightHand, PARTS
        };
        enum Look : uint32_t
        {
            Manager,
            Trucker,
            Student,
            Cowboy,
            Looks
        };
        static constexpr int LEG = 4;      ///< From a part of the left leg to the same of the right
        static constexpr int CORNERS = 6;  ///< Of each foot: heel, ball and tip, on either side
        static constexpr double GRAVITY = 140, FRAME = 1.0 / 60, PACE = 20; ///< PACE is the speed when told to go at 1

        /// The voxels of a part, in a tree 64 a side, facing +x, and how large they are
        static VoxDag growPart(int part, Look look);
        static const double SCALE;

        explicit Person(std::function<double(double x, double z)> ground, Look look = Manager, const BalanceNetwork &network = BalanceNetwork::learned());
        void place(double x, double z, double way);
        /// Both from -1 to 1
        void order(double forward, double turn) { m_forward = forward, m_turn = turn; }
        /// Which way to face the head, next to the way the chest faces
        void look(double side) { m_look = side; }
        void push(Vec3 speed, double above = 0) { m_rig.push(Chest, speed, above); }
        void step();

        Rig::Pose pose(int part) const { return {m_rig.parts[part].at, m_rig.parts[part].turn}; }
        Vec3 center(int part) const { return m_rig.parts[part].center; }
        const Rig &rig() const { return m_rig; }
        void unbalance(double heavier, Vec3 shift) { m_rig.unbalance(Chest, heavier, shift); }
        double upright() const { return turned(m_rig.parts[Chest].turn, {0, 1, 0}).y; }
        double height() const; ///< Of the hips
        double tall() const { return m_leg + m_ankle; } ///< What that is when they stand
        double way() const;
        bool fallen() const { return upright() < 0.4 || height() < 0.62 * tall(); }
        /// The part of all their weight that is on a foot, 0 left and 1 right
        double weightOn(int leg) const { return m_press[leg]; }
        /// The leg they would like to rest on: -1 left, 1 right
        double favourite() const { return m_favourite; }
        bool stepping() const { return m_swings >= 0 || m_since < 0.3; }
        double effort() const { return m_effort; }
        bool reflexes{true};

    private:
        void decide();
        void lift(int leg);
        Rig m_rig;
        BalanceNetwork m_network;
        double m_leg{12}, m_ankle{1}, m_wide{1.6}; // Hip to ankle, ankle to sole, and half between the hips
        std::array<double, 15> m_stiff{};
        double m_forward{0}, m_turn{0}, m_going{0}, m_turning{0}, m_look{0}, m_looking{0};
        double m_facing{0}, m_favourite{1}, m_shift{0}, m_rested{0}, m_stay{4}, m_effort{0}, m_arms{0};
        int m_swings{-1};                                       // The leg in the air, or none
        double m_sets{0};                                       // How long they have been getting ready to set off
        double m_swing{0}, m_since{1};                          // How far its swing is, and how long since it came down
        std::array<double, 2> m_press{}, m_along{}, m_across{}; // Weight on each foot, and where on it
        std::array<double, 2> m_planted{};                      // The way each foot pointed when it was put down
        std::array<double, 2> m_from{}, m_fromOut{};            // Where a leg began its swing
    };
}
