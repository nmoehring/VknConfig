#include "include/VoxFolk.hpp"

#include <algorithm>
#include <cmath>

namespace voxigen
{
    static double wrapped(double a) { return a - std::round(a / (2 * 3.14159265358979)) * 2 * 3.14159265358979; }

    std::shared_ptr<const Folk::Gait> Folk::Gait::of(const Motion &motion, Look look)
    {
        auto knows = Knowledge::read(motion);
        if (!knows || motion.free || !motion.loops) return nullptr;
        static std::array<std::unique_ptr<Puppet>, Looks> puppets; // These take a while
        auto &puppet = puppets[look];
        if (!puppet) puppet = std::make_unique<Puppet>(Puppet::person(look));
        Follower body{*puppet, motion, {}, SCALE};
        if (!body.stands() || body.legs() != 2 || motion.go < 25) return nullptr;
        return std::make_shared<const Gait>(Gait{std::move(body), std::move(*knows)});
    }

    void Folk::walks(const std::shared_ptr<const Gait> &gait)
    {
        if (m_on) this->off();
        m_gait = gait;
        m_body = gait ? std::make_unique<Follower>(gait->body) : nullptr;
    }

    void Folk::lighten(double up)
    {
        for (Rig::Part &p : this->rig().parts) p.speed.y += up;
    }

    void Folk::on(double time)
    {
        Rig &to = m_body->body();
        to.ground = m_rig.ground, to.solid = m_rig.solid, to.grain = m_rig.grain, to.walled = m_rig.walled, to.others = m_rig.others;
        m_heads = m_placed = this->way();
        m_body->take(m_rig.parts, m_placed, time, {m_press[0], m_press[1]});
        m_base = m_body->base();
        m_on = true, m_waits = 0;
    }
    void Folk::off()
    {
        // Whichever foot is in the air stays there, and they go on from that
        m_rig.walled = m_body->body().walled, m_rig.others = m_body->body().others;
        m_facing = this->way(), m_on = false, m_waits = 0, m_rests = 0.25;
        for (auto *corners : {&m_rig.feet, &m_rig.rest})
            for (Rig::Corner &c : *corners) c.press = c.pressed = 0, c.holds = false;
        for (int i = 0; i < PARTS; ++i) m_rig.joints[static_cast<size_t>(i)].stiff = m_stiff[static_cast<size_t>(i)], m_rig.joints[static_cast<size_t>(i)].strong = m_strong[static_cast<size_t>(i)], m_rig.joints[static_cast<size_t>(i)].drag = m_drag[static_cast<size_t>(i)];
        const Vec3 speed = turned(about({0, 1, 0}, m_facing), m_rig.speed());
        m_going = std::clamp(speed.x / PACE, 0.0, 0.6), m_turning = 0, m_shift = 0, m_rested = 0, m_sets = 0, m_down = -1, m_up = 0;
        m_along = m_across = {};
        for (int l = 0; l < 2; ++l)
        {
            const Vec3 toe = turned(m_rig.parts[static_cast<size_t>(LeftFoot + LEG * l)].turn, {1, 0, 0});
            m_planted[static_cast<size_t>(l)] = std::atan2(toe.z, toe.x);
        }
        m_slows = m_going, m_swings = -1, m_since = 0.1;
        if (const int light = m_press[1] < m_press[0]; m_press[static_cast<size_t>(light)] < 0.1) this->lift(light), m_swing = 0.35;
    }

    void Folk::choose()
    {
        if (!m_gait) return;
        if (!m_on)
        {
            m_rests = this->down() ? 1.5 : std::max(0.0, m_rests - FRAME); // Whoever has just got up finds their feet first
            const double speed = turned(about({0, 1, 0}, this->way()), m_rig.speed()).x, wants = m_body->fast();
            if (this->down() || this->upright() < 0.93 || m_forward < 0.3 || std::abs(m_turn) > 0.25 || m_rests > 0 || speed < 0.35 * wants) { m_waits = 0; return; }
            m_waits += FRAME;
            const auto [time, far] = m_body->nearest(m_rig.parts, this->way());
            if (far < LIKE * (1 + m_waits / PATIENCE)) this->on(time);
            return;
        }
        // It walks as long as it is told to, until both feet are on the ground, and as long as it can
        const double up = this->upright();
        if ((m_forward < 0.22 && ((m_press[0] > 0.2 && m_press[1] > 0.2) || m_forward < 0.07)) || up < 0.7 || m_body->fallen() || m_body->unsteady() > 0.9) this->off();
    }

    void Folk::step(const std::vector<Folk *> &people, const std::vector<Rig::Post> &posts)
    {
        std::vector<Rig *> rigs;
        std::vector<char> lying;
        for (Folk *p : people)
        {
            p->choose();
            if (p->m_on)
            {
                p->m_going = p->m_forward;
                p->m_turning += std::clamp(p->m_turn - p->m_turning, -0.05, 0.05);
                p->m_heads = p->way() + std::clamp(wrapped(p->m_heads + 2.0 * p->m_turning * FRAME - p->way()), -0.5, 0.5);
                p->m_body->steer(p->m_base + wrapped(p->m_heads - p->m_placed));
                p->m_body->begin(p->m_gait->knows);
                rigs.push_back(&p->m_body->body()), lying.push_back(p->m_body->lies());
                continue;
            }
            if (p->rises && !p->down() && p->fallen()) p->m_down = 0;
            if (p->m_slows > 0) p->m_slows -= 0.012, p->m_forward = std::max(p->m_forward, p->m_slows); // Nobody stops at once
            p->down() ? p->rise() : p->decide();
            rigs.push_back(&p->m_rig), lying.push_back(p->lies());
        }
        Rig::step(rigs, lying, posts, FRAME, 14);
        for (Folk *p : people)
        {
            if (p->m_on)
            {
                Rig &from = p->m_body->body();
                const double weight = 14 * from.mass() * GRAVITY;
                from.bumped /= weight, from.bumpedBy = from.bumpedBy * (1 / weight);
                p->m_body->end();
                std::vector<double> press{0, 0};
                p->m_body->give(p->m_rig.parts, press);
                p->m_press = {press[0], press[1]};
                p->m_rig.bumped = from.bumped, p->m_rig.bumpedBy = from.bumpedBy;
                continue;
            }
            p->feel();
        }
    }
}
