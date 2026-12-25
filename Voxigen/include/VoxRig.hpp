/**
 * @file VoxRig.hpp
 * @brief Rigid parts made of voxels, joined by muscles, standing on the ground. Knows physics, but
 * nothing about what kind of creature it is. See VoxWalker.hpp and VoxPerson.hpp for those.
 *
 * Each part has the weight of what it is made of. A muscle turns a part towards an aim, next to the
 * part above it, and is only so strong. Corners rest on the ground and grip it, and each knows how
 * hard it is pressed.
 */
#pragma once

#include <array>
#include <cmath>
#include <functional>
#include <vector>

#include "VoxDag.hpp"

namespace voxigen
{
    struct Vec3
    {
        double x{0}, y{0}, z{0};
    };
    struct Quat
    {
        double w{1}, x{0}, y{0}, z{0};
    };

    inline Vec3 operator+(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
    inline Vec3 operator-(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
    inline Vec3 operator*(Vec3 a, double k) { return {a.x * k, a.y * k, a.z * k}; }
    inline double dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
    inline Vec3 cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
    inline double length(Vec3 a) { return std::sqrt(dot(a, a)); }
    inline Quat operator*(Quat a, Quat b)
    {
        return {a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z, a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
                a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x, a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w};
    }
    inline Quat back(Quat q) { return {q.w, -q.x, -q.y, -q.z}; }
    inline Vec3 turned(Quat q, Vec3 v)
    {
        const Vec3 u{q.x, q.y, q.z}, t = cross(u, v) * 2;
        return v + t * q.w + cross(u, t);
    }
    inline Quat about(Vec3 axis, double angle)
    {
        const double s = std::sin(angle / 2);
        return {std::cos(angle / 2), axis.x * s, axis.y * s, axis.z * s};
    }

    /// A small neural network: senses, one row of neurons, muscles. Weights run neuron by neuron,
    /// each with its resting level first.
    template <int Senses, int Neurons, int Muscles>
    struct SmallNetwork
    {
        static constexpr int SENSES = Senses, NEURONS = Neurons, MUSCLES = Muscles;
        static constexpr int SIZE = (SENSES + 1) * NEURONS + (NEURONS + 1) * MUSCLES;
        std::array<float, SIZE> weights{};
        std::array<double, MUSCLES> think(const std::array<double, SENSES> &senses) const
        {
            const float *w = weights.data();
            std::array<double, NEURONS> neurons;
            const auto row = [&w](const auto &from)
            {
                double sum = *w++;
                for (double v : from)
                    sum += *w++ * v;
                return std::tanh(sum);
            };
            for (double &n : neurons)
                n = row(senses);
            std::array<double, MUSCLES> out;
            for (double &o : out)
                o = row(neurons);
            return out;
        }
    };

    class Rig
    {
    public:
        struct Part
        {
            Vec3 at, speed, spin, center; ///< center is where it balances, from the corner of its tree
            Quat turn;
            double lighter{0};                       ///< 1 / mass
            std::array<double, 6> inertia{}, ease{}; ///< And its inverse, in the part's own directions
            Vec3 oldAt;
            Quat oldTurn;
        };
        /// Joins each part but the first to one before it
        struct Joint
        {
            int above{0};
            Vec3 on, self; ///< Where it is, from the corner of the tree above and of its own
            double strong{0}, stiff{0}, damp{26};
            Quat aim{};
            double drag{0}; ///< Turning force against each radian a second, so that light parts don't flap
        };
        struct Corner
        {
            int part{0};
            Vec3 at;
            double press{0}; ///< How hard it is pressed to the ground, as an average over a frame
            double pressed{0}; ///< And over the frame before
            Vec3 hold;         ///< The place on the ground it holds on to
            bool holds{false};
        };
        struct Pose
        {
            Vec3 at;
            Quat turn;
        };

        std::vector<Part> parts;
        std::vector<Joint> joints; ///< joints[i] holds parts[i]; joints[0] is not used
        std::vector<Corner> feet;  ///< Always felt for
        std::vector<Corner> rest;  ///< Only felt for when lying
        std::function<double(double x, double z)> ground;
        double gravity{70};

        /// How large the part's voxels are, next to the world's, is the scale. Nothing on it is heavier than heaviest.
        void weigh(int part, const VoxDag &voxels, double scale = 1, double heaviest = 1e9);
        /// Makes a part heavier and moves where it balances
        void unbalance(int part, double heavier, Vec3 shift);
        double mass() const;
        Vec3 center() const; ///< Where all of it balances
        Vec3 speed() const;
        /// Puts parts in place, from the first down, with every joint at its aim
        void assemble(Vec3 at, Quat turn);
        /// Moves time on by one frame. Corners keep hold of the ground where they touched it.
        void step(double frame, int substeps, bool lying);
        void push(int part, Vec3 speed, double above);
        /// How something turned next to a part would be sped up by a push
        static Vec3 easily(const Part &p, Vec3 v);

    private:
        void substep(double dt, bool lying);
        void pushApart(Corner &corner, double dt);
        bool m_odd{false};
    };
}
