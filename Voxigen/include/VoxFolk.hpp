/**
 * @file VoxFolk.hpp
 * @brief Someone who has more than one set of nerves for one body.
 *
 * A Person knows how to stand, shift their weight, land and get up. How to walk well is something a
 * Follower learned from someone real. They are the same fifteen pieces, so one can hand the body to the other
 * between two frames, wherever it is and however it moves: the walk takes over once a step is like one of its
 * own, and gives it back to stand still, and when it gets too shaky for it.
 */
#pragma once

#include "VoxFollow.hpp"
#include "VoxPerson.hpp"

namespace voxigen
{
    class Folk : public Person
    {
    public:
        /// How to walk. It can be shared by all who look the same.
        struct Gait
        {
            Follower body;
            Knowledge knows;
            /// Or nothing, if that motion doesn't go anywhere, or nobody ever learned it
            static std::shared_ptr<const Gait> of(const Motion &motion, Look look);
        };
        using Person::Person;
        void walks(const std::shared_ptr<const Gait> &gait); ///< Like that from now on, or, with nothing, as people did before
        bool walking() const { return m_on; }                ///< With that gait, at the moment
        const Follower *gait() const { return m_body.get(); }
        void place(double x, double z, double way) { m_on = false, m_waits = 0, Person::place(x, z, way); }
        void push(Vec3 speed, double above = 0) { m_on ? m_body->push(speed) : Person::push(speed, above); }
        void lighten(double up);
        /// The one that moves now. In the middle of a walk its parts are in another order.
        const Rig &rig() const { return m_on ? m_body->rig() : Person::rig(); }
        Rig &rig() { return m_on ? m_body->body() : Person::rig(); }
        bool stepping() const { return m_on || Person::stepping(); }
        void step() { step({this}); }
        static void step(const std::vector<Folk *> &people, const std::vector<Rig::Post> &posts = {});
        static constexpr double LIKE = 0.42, PATIENCE = 0.9; ///< How near a step has to be, and how long it is waited for

    private:
        void on(double time);
        void off();
        void choose();
        std::unique_ptr<Follower> m_body;
        std::shared_ptr<const Gait> m_gait;
        bool m_on{false};
        double m_waits{0}, m_heads{0}, m_placed{0}, m_base{0}, m_rests{0}, m_slows{0};
    };
}
