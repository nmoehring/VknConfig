#include "include/VoxWhole.hpp"
#include "include/VoxShell.hpp"
#include "include/VoxTurns.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace voxigen
{
    using namespace turns;
    size_t Brain::size() const
    {
        size_t n = 0;
        for (size_t l = 1; l < sizes.size(); ++l) n += static_cast<size_t>(sizes[l]) * static_cast<size_t>(sizes[l - 1] + 1);
        return n;
    }
    void Brain::think(const float *senses, float *muscles) const
    {
        std::vector<float> in(static_cast<size_t>(sizes[0])), out;
        for (size_t i = 0; i < in.size(); ++i) in[i] = std::clamp((senses[i] - (mean.empty() ? 0 : mean[i])) / (wide.empty() ? 1 : wide[i]), -5.0f, 5.0f);
        const float *w = weights.data();
        for (size_t l = 1; l < sizes.size(); ++l)
        {
            const auto from = static_cast<size_t>(sizes[l - 1]), to = static_cast<size_t>(sizes[l]);
            out.assign(to, 0);
            const float *own = w + from * to;
            for (size_t o = 0; o < to; ++o)
            {
                float sum = own[o];
                for (size_t i = 0; i < from; ++i) sum += w[o * from + i] * in[i];
                out[o] = l + 1 < sizes.size() ? bends(sum) : sum;
            }
            w = own + to;
            in.swap(out);
        }
        std::copy(in.begin(), in.end(), muscles);
    }

    Whole::Whole(const Puppet &puppet, const Motion &motion, std::function<double(double, double)> ground) : m_as(puppet, motion, std::move(ground))
    {
        Rig &rig = m_as.m_rig;
        m_parts = rig.parts.size();
        m_rest.resize(m_parts), m_size.assign(m_parts, 0);
        const Joints joints = Joints::read(motion.bends, nullptr, puppet.names().size() > 18 ? Joints::finely() : Joints::people());
        const double weight = rig.mass() * Follower::GRAVITY;
        double all = 0;
        for (size_t p = 0; p < m_parts; ++p)
        {
            m_size[p] = std::sqrt(1 / rig.parts[p].lighter), all += m_size[p];
            if (!p) continue;
            const std::string &name = puppet.names()[static_cast<size_t>(m_as.m_pieceOf[p])], plain = name.substr(0, name.find('.'));
            Rig::Joint &j = rig.joints[p];
            // Arms can carry the body, too
            if (plain == "upperarm") j.strong = 3 * weight, j.stiff = 18 * weight, j.drag = 0.3 * weight;
            if (plain == "forearm") j.strong = 2.4 * weight, j.stiff = 14 * weight, j.drag = 0.2 * weight;
            if (plain == "hand") j.strong = 0.6 * weight, j.stiff = 4 * weight, j.drag = 0.05 * weight;
            j.home = m_as.m_facing;
            if (const Reach *r = joints.of(name))
            {
                j.reaches(*r, name.ends_with(".l") ? -1 : 1, PERSON_FIRM);
                m_rest[p] = fromVector(j.rest);
            }
        }
        for (double &s : m_size) s /= all;
        for (size_t p = 0; p < m_parts; ++p)
        {
            const std::string &name = puppet.names()[static_cast<size_t>(m_as.m_pieceOf[p])], plain = name.substr(0, name.find('.'));
            m_limb.push_back(!limb(name) && plain != "foot" && plain != "toes" && plain != "hand" ? 0 : (plain == "upperarm" || plain == "forearm" || plain == "hand" ? 3 : 1) + (name.ends_with(".r") ? 1 : 0));
            m_strong.push_back(rig.joints[p].strong), m_stiff.push_back(rig.joints[p].stiff);
        }
        // Someone who lies lies on their back or their side, and not on the one hand that a recording has below the floor
        if (motion.flies && !m_as.m_loops)
        {
            const Quat home = back(m_as.m_facing);
            std::vector<double> lifts;
            for (const Follower::Moment &m : m_as.m_moments)
            {
                double y = 1e9;
                for (size_t p = 0; p < m_parts; ++p)
                {
                    const std::string &name = puppet.names()[static_cast<size_t>(m_as.m_pieceOf[p])];
                    const double may = !limb(name) || name.starts_with("thigh") ? 0 : 3 * m.low;
                    if (rig.shells[p]) for (const Vec3 &c : rig.shells[p]->points) y = std::min(y, (m.at[p] + turned(m.turns[p], turned(home, c - rig.parts[p].center))).y - rig.shells[p]->round + may);
                }
                lifts.push_back(m.low * -y);
            }
            const int many = static_cast<int>(lifts.size()), wide = 6;
            for (int k = 0; k < many; ++k)
            {
                double y = 0;
                for (int d = -wide; d <= wide; ++d) y += lifts[static_cast<size_t>(std::clamp(k + d, 0, many - 1))] / (2 * wide + 1);
                Follower::Moment &m = m_as.m_moments[static_cast<size_t>(k)];
                for (Vec3 &v : m.at) v.y += y;
                m.middle.y += y, m.hips += y;
            }
        }
        std::vector<char> trunk(m_parts, 1);
        for (size_t p = 0; p < m_parts; ++p) trunk[p] = !limb(puppet.names()[static_cast<size_t>(m_as.m_pieceOf[p])]);
        rig.trusts(trunk);
    }
    void Whole::goesOnFrom(const Whole &other)
    {
        for (size_t p = 0; p < m_parts; ++p)
        {
            const Rig::Part &o = other.rig().parts[p];
            Rig::Part &mine = m_as.m_rig.parts[p];
            mine.at = o.at, mine.turn = o.turn, mine.speed = o.speed, mine.spin = o.spin;
            m_as.m_rig.joints[p].aim = other.rig().joints[p].aim;
        }
        this->strong(other.m_how);
        m_pain = m_effort = 0;
    }
    std::vector<float> Whole::state() const
    {
        std::vector<float> out;
        for (const Rig::Part &p : m_as.m_rig.parts)
            for (double v : {p.at.x, p.at.y, p.at.z, p.turn.x, p.turn.y, p.turn.z, p.turn.w, p.speed.x, p.speed.y, p.speed.z, p.spin.x, p.spin.y, p.spin.z}) out.push_back(static_cast<float>(v));
        for (double v : {m_from.x, m_from.y, m_from.z}) out.push_back(static_cast<float>(v));
        return out;
    }
    std::vector<double> Whole::differs(const std::vector<float> &s) const
    {
        std::vector<double> out;
        const auto put = [&](Vec3 v, double k) { out.push_back(v.x * k), out.push_back(v.y * k), out.push_back(v.z * k); };
        const auto &parts = m_as.m_rig.parts;
        const auto was = [&](size_t p) { const float *v = &s[13 * p]; Rig::Part o = parts[p]; o.at = {v[0], v[1], v[2]}, o.turn = straight({v[6], v[3], v[4], v[5]}), o.speed = {v[7], v[8], v[9]}, o.spin = {v[10], v[11], v[12]}; return o; };
        const Rig::Part h = was(0);
        put(parts[0].at - h.at, 0.3), put(asVector(straight(parts[0].turn * back(h.turn))), 1), put(parts[0].speed - h.speed, 0.05), put(parts[0].spin - h.spin, 0.1);
        for (size_t p = 1; p < m_parts; ++p)
        {
            const auto a = static_cast<size_t>(m_as.m_rig.joints[p].above);
            const Rig::Part mine = was(p), above = was(a);
            const Quat now = straight(back(parts[a].turn) * parts[p].turn), then = straight(back(above.turn) * mine.turn);
            put(asVector(straight(now * back(then))), 1), put(turned(back(parts[a].turn), parts[p].spin - parts[a].spin) - turned(back(above.turn), mine.spin - above.spin), 0.1);
        }
        return out;
    }
    void Whole::place(const std::vector<float> &s, double when)
    {
        this->place(0, 0, 0, 0); // Whatever else there is
        const float *v = s.data();
        for (Rig::Part &p : m_as.m_rig.parts) p.at = {v[0], v[1], v[2]}, p.turn = straight({v[6], v[3], v[4], v[5]}), p.speed = {v[7], v[8], v[9]}, p.spin = {v[10], v[11], v[12]}, v += 13;
        m_from = {v[0], v[1], v[2]}, m_time = when;
    }
    void Whole::strong(const std::array<double, LIMBS> &how)
    {
        m_how = how;
        for (size_t p = 1; p < m_parts; ++p) m_as.m_rig.joints[p].strong = m_strong[p] * how[static_cast<size_t>(m_limb[p])], m_as.m_rig.joints[p].stiff = m_stiff[p] * std::sqrt(how[static_cast<size_t>(m_limb[p])]);
    }
    Vec3 Whole::placed(double t) const
    {
        const Follower::Moment &m = m_as.moment(t);
        return turned(about(Vec3{0, 1, 0}, -(m_way + m_as.yawAt(t) - m_yaw)), Vec3{m.at[0].x, 0, m.at[0].z});
    }
    Whole::Want Whole::wants(size_t part, double t) const
    {
        const Follower::Moment &m = m_as.moment(t);
        const Quat faces = about(Vec3{0, 1, 0}, -(m_way + m_as.yawAt(t) - m_yaw));
        const Vec3 on = m_from + turned(faces, m_as.m_loops || t < m_as.m_seconds ? m.goes * (t - m_time) : Vec3{}); // As long as it isn't far off
        return {straight(faces * m.turns[part]), on + turned(faces, m.at[part]) + Vec3{0, m_as.m_rig.ground(on.x, on.z), 0}};
    }
    Quat Whole::bend(size_t p) const
    {
        const Rig &r = m_as.m_rig;
        return straight(back(m_as.m_facing) * back(r.parts[static_cast<size_t>(r.joints[p].above)].turn) * r.parts[p].turn * m_as.m_facing);
    }
    Quat Whole::bent(size_t p, double t) const
    {
        const Follower::Moment &m = m_as.moment(t);
        return straight(back(m.turns[static_cast<size_t>(m_as.m_rig.joints[p].above)]) * m.turns[p]);
    }
    void Whole::place(double x, double z, double way, double when)
    {
        m_as.place(x, z, way, std::clamp(when / m_as.m_seconds, 0.0, 1.0));
        m_time = when, m_way = way, m_yaw = m_as.yawAt(when), m_pain = m_effort = 0;
        m_from = Vec3{x, 0, z} - this->placed(when);
    }
    void Whole::begins(double when)
    {
        // It turns and moves the motion to where the hips are, so that only what has to change does
        const Rig::Part &hips = m_as.m_rig.parts[0];
        const Quat is = straight(hips.turn * m_as.m_facing), wants_ = m_as.moment(when).turns[0];
        const Quat off = straight(is * back(wants_));
        m_time = when, m_yaw = m_as.yawAt(when);
        m_way = -2 * std::atan2(off.y, off.w); // The part of that which is about up
        m_from = {};
        m_from = Vec3{hips.at.x, 0, hips.at.z} - this->placed(when);
    }
    void Whole::feel(std::vector<float> &out) const
    {
        const Rig &r = m_as.m_rig;
        const Rig::Part &hips = r.parts[0];
        const Quat home = back(straight(hips.turn * m_as.m_facing));
        out.clear();
        const auto put = [&](Vec3 v, double k) { out.push_back(static_cast<float>(v.x * k)), out.push_back(static_cast<float>(v.y * k)), out.push_back(static_cast<float>(v.z * k)); };
        put(turned(home, Vec3{0, 1, 0}), 1), put(turned(home, hips.speed), 0.06), put(turned(home, hips.spin), 0.2);
        out.push_back(static_cast<float>((hips.at.y - r.ground(hips.at.x, hips.at.z)) / Follower::TALL));
        for (double h : m_how) out.push_back(static_cast<float>(h));
        std::vector<double> press(m_parts, 0);
        for (const auto *corners : {&r.feet, &r.rest})
            for (const Rig::Corner &c : *corners) press[static_cast<size_t>(c.part)] += c.press;
        const double weight = r.mass() * Follower::GRAVITY;
        for (size_t p = 0; p < m_parts; ++p)
        {
            const Vec3 at = r.parts[p].at;
            out.push_back(static_cast<float>((at.y - r.ground(at.x, at.z)) / Follower::TALL)), out.push_back(static_cast<float>(std::min(2.0, press[p] / weight)));
        }
        for (size_t p = 1; p < m_parts; ++p)
        {
            const Rig::Part &above = r.parts[static_cast<size_t>(r.joints[p].above)];
            put(asVector(this->bend(p)), 1), put(turned(back(straight(above.turn * m_as.m_facing)), r.parts[p].spin - above.spin), 0.1);
            const Vec3 at = turned(home, r.parts[p].at - hips.at);
            out.push_back(static_cast<float>(at.y / Follower::TALL)), out.push_back(static_cast<float>(r.joints[p].strained));
        }
        for (const double later : {TICK, 0.3})
        {
            const double t = m_waits ? m_time : m_as.m_loops ? m_time + later : std::min(m_time + later, m_as.m_seconds);
            for (size_t p = 1; p < m_parts; ++p) put(asVector(straight(back(this->bend(p)) * this->bent(p, t))), 1);
            const Want w = this->wants(0, t);
            put(asVector(straight(home * w.turn)), 1), put(turned(home, w.at - hips.at), 0.2);
            out.push_back(static_cast<float>(later));
        }
    }
    void Whole::act(const float *muscles)
    {
        const bool waits = m_waits;
        std::vector<float> all(muscles, muscles + this->muscles());
        if (m_plan && !m_plan->does.empty())
        {
            const auto &d = m_plan->does[std::min(m_plan->does.size() - 1, static_cast<size_t>(m_time / TICK / m_plan->window + 0.01))];
            for (size_t i = 0; i < all.size(); ++i) all[i] += d[i];
        }
        muscles = all.data();
        Rig &r = m_as.m_rig;
        const Quat home = m_as.m_facing, away = back(home);
        const double t = m_as.m_loops ? m_time + TICK : std::min(m_time + TICK, m_as.m_seconds);
        const double to = waits ? m_time : t;
        std::array<double, LIMBS> tense; // A muscle that has nothing to do is soft, and then a back lies on whatever is under it
        m_tense = 0;
        for (size_t l = 0; l < tense.size(); ++l) tense[l] = 0.1 + 0.9 / (1 + std::exp(-2 - 2 * muscles[3 * (m_parts - 1) + l])), m_tense += tense[l] / LIMBS;
        for (size_t p = 1; p < m_parts; ++p)
        {
            const float *m = muscles + 3 * (p - 1);
            const auto much = [](float v) { return 1.2 * std::tanh(v * 0.5); };
            const auto l = static_cast<size_t>(m_limb[p]);
            r.joints[p].strong = m_strong[p] * m_how[l] * tense[l], r.joints[p].stiff = m_stiff[p] * std::sqrt(m_how[l]) * tense[l];
            r.joints[p].aim = straight(home * this->bent(p, to) * fromVector({much(m[0]), much(m[1]), much(m[2])}) * away);
        }
        if (!waits)
        {
            const Follower::Moment &m = m_as.moment(m_time);
            m_from = m_from + turned(about(Vec3{0, 1, 0}, -(m_way + m_as.yawAt(m_time) - m_yaw)), m.goes) * (t - m_time);
            m_time = t;
        }
        double spent = 0, hurts = 0;
        for (int f = 0; f < FRAMES; ++f)
        {
            Rig::step({&r}, {1}, {}, Follower::FRAME, 14);
            spent += r.spent;
            for (size_t p = 1; p < m_parts; ++p) hurts += r.joints[p].strained / FRAMES;
        }
        m_effort = spent / FRAMES / (r.mass() * Follower::GRAVITY * Follower::TALL), m_pain = hurts;
    }
    double Whole::off() const
    {
        double sum = 0;
        for (size_t p = 0; p < m_parts; ++p) sum += m_size[p] * length(this->wants(p, m_time).at - m_as.m_rig.parts[p].at);
        return sum;
    }
    std::string Whole::why() const
    {
        const Rig::Part &h = m_as.m_rig.parts[0];
        const Want w = this->wants(0, m_time);
        double a = 0;
        for (size_t p = 1; p < m_parts; ++p) a += m_size[p] * apart(this->bend(p), this->bent(p, m_time));
        char out[160];
        std::snprintf(out, sizeof out, "%.1f off: %.1f along the ground, %.1f too high, turned %.0f, bends %.0f", this->off(), std::hypot(h.at.x - w.at.x, h.at.z - w.at.z), h.at.y - w.at.y, apart(straight(h.turn * m_as.m_facing), w.turn) * 57.3, a * 57.3);
        return out;
    }
    double Whole::well() const
    {
        const Rig &r = m_as.m_rig;
        double turns = 0, places = 0;
        const Want hips = this->wants(0, m_time);
        for (size_t p = 0; p < m_parts; ++p)
        {
            const Want w = p ? this->wants(p, m_time) : hips;
            const double a = p ? apart(this->bend(p), this->bent(p, m_time)) : 0;
            const Vec3 d = (w.at - hips.at) - (r.parts[p].at - r.parts[0].at);
            turns += m_size[p] * a * a, places += m_size[p] * dot(d, d);
        }
        const double lies = apart(straight(r.parts[0].turn * m_as.m_facing), hips.turn), high = r.parts[0].at.y - hips.at.y, far = std::hypot(r.parts[0].at.x - hips.at.x, r.parts[0].at.z - hips.at.z);
        const Follower::Moment &m = m_as.moment(m_time);
        const Vec3 goes = turned(about(Vec3{0, 1, 0}, -(m_way + m_as.yawAt(m_time) - m_yaw)), this->ended() ? Vec3{} : m.goes), fast = Vec3{r.speed().x, 0, r.speed().z} - goes;
        return 0.35 * std::exp(-4 * turns) + 0.2 * std::exp(-0.12 * places) + 0.2 * std::exp(-2 * lies * lies) + 0.1 * std::exp(-0.15 * high * high) + 0.08 * std::exp(-0.03 * far * far) + 0.07 * std::exp(-0.01 * dot(fast, fast));
    }
}
