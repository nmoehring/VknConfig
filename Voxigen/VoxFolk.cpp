#include "include/VoxFolk.hpp"

#include <algorithm>
#include <cmath>

namespace voxigen
{
    static double wrapped(double a) { return a - std::round(a / (2 * 3.14159265358979)) * 2 * 3.14159265358979; }

    std::shared_ptr<const Folk::Gait> Folk::Gait::of(const Motion &motion, Look look)
    {
        auto knows = Knowledge::read(motion);
        if (!knows || motion.free || !motion.loops || motion.go < 25) return nullptr;
        static std::array<std::unique_ptr<Puppet>, Looks> puppets; // These take a while
        auto &puppet = puppets[look];
        if (!puppet) puppet = std::make_unique<Puppet>(Puppet::person(look));
        Follower body{*puppet, motion, {}, SCALE};
        if (!body.stands() || body.legs() != 2) return nullptr;
        // Standing at ease, as in recipes/motions/breathe.txt, but for the head, which looks where they want to
        static const Motion still = Motion::read("motion Still\nseconds 3.4\nloop\nmove side 0 1 0\nbone hips lean 0 1 0\nbone chest swing -1 2 0\nbone chest turn 0 2 40\nbone head turn 0\nbone thigh.l swing 2\nbone shin.l swing -4\nbone thigh.r swing 2\nbone shin.r swing -4\nbone upperarm.l swing -2 2 0\nbone upperarm.l lean -6\nbone forearm.l swing 12 3 30\nbone upperarm.r swing -2 2 0\nbone upperarm.r lean 6\nbone forearm.r swing 12 3 30\n");
        body.rests(Follower{*puppet, still, {}, SCALE});
        return std::make_shared<const Gait>(Gait{std::move(body), std::move(*knows)});
    }

    void Folk::walks(const std::shared_ptr<const Gait> &gait)
    {
        if (m_on) this->off();
        m_gait = gait;
        m_body = gait ? std::make_unique<Follower>(gait->body) : nullptr;
        if (m_body && !this->down()) this->on();
    }

    void Folk::place(double x, double z, double way)
    {
        m_on = false, Person::place(x, z, way);
        if (m_body) this->on();
    }

    void Folk::lighten(double up)
    {
        for (Rig::Part &p : this->rig().parts) p.speed.y += up;
    }

    void Folk::on()
    {
        Rig &to = m_body->body();
        to.ground = m_rig.ground, to.solid = m_rig.solid, to.grain = m_rig.grain, to.walled = m_rig.walled, to.others = m_rig.others;
        m_heads = m_placed = this->way();
        m_body->wants(0, 0);
        m_body->take(m_rig.parts, m_placed, 0, {m_press[0], m_press[1]});
        m_base = m_body->base();
        m_on = true, m_up_ = 0;
    }
    void Folk::off()
    {
        m_rig.walled = m_body->body().walled, m_rig.others = m_body->body().others;
        this->stand(this->way()), m_on = false, m_up_ = 0;
        for (auto *corners : {&m_rig.feet, &m_rig.rest})
            for (Rig::Corner &c : *corners) c.press = c.pressed = 0, c.holds = false;
    }

    // Whoever is up has one set of nerves for all they do there. Landing, and getting up again, are still those of a Person.
    void Folk::choose()
    {
        if (!m_body) return;
        if (m_on)
        {
            if (this->upright() < 0.62 || m_body->fallen()) this->off(), m_down = 0;
            return;
        }
        m_up_ = !this->down() && this->upright() > 0.95 && !m_rig.parts.empty() && length(m_rig.speed()) < 5 ? m_up_ + FRAME : 0;
        if (m_up_ > 0.25) this->on();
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
                // To turn on the spot takes small steps
                p->m_body->wants(std::max(p->m_forward / 0.6, std::abs(p->m_turning) * 0.9), 2.0 * p->m_turning);
                p->m_body->begin(p->m_gait->knows);
                rigs.push_back(&p->m_body->body()), lying.push_back(p->m_body->lies());
                continue;
            }
            if (p->rises && !p->down() && p->fallen()) p->m_down = 0;
            p->down() ? p->rise() : p->decide();
            rigs.push_back(&p->m_rig), lying.push_back(p->Person::lies());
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
