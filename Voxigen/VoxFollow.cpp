#include "include/VoxFollow.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>

#include "include/VoxFollowNetwork.hpp"
#include "include/VoxTurns.hpp"

namespace voxigen
{
    using namespace turns;

    namespace
    {
        constexpr Vec3 X{1, 0, 0}, Y{0, 1, 0}, Z{0, 0, 1};
        double wrapped(double a) { return a - std::round(a / (2 * PI)) * 2 * PI; }
        Quat blend(Quat a, Quat b, double t) // Part of the way from one to the other
        {
            if (a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z < 0) b = {-b.w, -b.x, -b.y, -b.z};
            return straight({a.w + (b.w - a.w) * t, a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t});
        }
        double near(double off, double wide) { return std::exp(-off * off / (wide * wide)); }

        // What a part weighs, of all of it, and how strong the muscle above it is, for bodies like ours
        struct Like { const char *name; double share, strong, stiff, drag; };
        constexpr std::array<Like, 13> LIKE{{{"hips", 0.145, 0, 0, 0}, {"belly", 0.12, 6, 40, 2.5}, {"chest", 0.25, 6, 40, 2.5}, {"neck", 0.02, 1.5, 9, 0.15}, {"head", 0.07, 1, 6, 0.12},
                                             {"thigh", 0.12, 6.5, 42, 0.7}, {"shin", 0.048, 6, 42, 0.45}, {"foot", 0.013, 3, 26, 0.28}, {"toes", 0.005, 0.7, 3, 0.05},
                                             {"collar", 0.02, 1.5, 9, 0.15}, {"upperarm", 0.028, 1, 5, 0.06}, {"forearm", 0.018, 0.6, 3, 0.03}, {"hand", 0.007, 0.2, 1, 0.01}}};
        const Like *like(const std::string &name)
        {
            const std::string p = plain(name);
            const auto at = std::find_if(LIKE.begin(), LIKE.end(), [&](const Like &l) { return p == l.name; });
            return at == LIKE.end() ? nullptr : &*at;
        }

        struct Habit { double first, wide; };
        constexpr std::array<Habit, FollowNetwork::HABITS> HABIT{{
            {0.45, 0.4},  // 0 A leg in the air goes further, the faster the body does than it should
            {0.7, 0.5},   // 1 And sideways
            {0.7, 0.3},   // 2 It points where the motion says in the world, and not as seen from the hips
            {0.6, 0.3},   // 3 A leg that carries keeps the hips upright
            {0.8, 0.8},   // 4 Its ankle presses the toes down when the weight goes ahead
            {0.8, 0.8},   // 5 And to the side
            {0.6, 0.3},   // 6 The back stays as upright as the motion says
            {0.0, 0.3},   // 7 It leans against going too fast
            {0.12, 0.3},  // 8 Knees bend more in the air
            {0.4, 0.4},   // 9 The hips turn towards where they should face
            {0.0, 0.4},   // 10 A leg that carries pushes sideways
            {0.0, 0.4},   // 11 And ahead
            {0.5, 0.4},   // 12 A foot in the air is held level
            {0.0, 0.3},   // 13 Everything bends a little more
            {0.9, 0.3},   // 14 How stiff a leg in the air is, of all it could be
            {0.7, 0.3},   // 15 A knee that carries
            {0.6, 0.3},   // 16 And an ankle
            {0.4, 0.4},   // 17 A foot that lands early or late takes the motion along
            {1.4, 0.9},   // 18 How much a leg that carries takes the bounce out of it
            {0.15, 0.15}}}; // 19 And one in the air
        constexpr double LEAD = 0.05;
        constexpr double WIDEST = 3; // Of any number of the network, when it is written down
    }

    std::vector<float> FollowNetwork::numbers() const
    {
        std::vector<float> out(weights.begin(), weights.end());
        out.insert(out.end(), habits.begin(), habits.end());
        return out;
    }
    FollowNetwork FollowNetwork::from(const std::vector<float> &all)
    {
        FollowNetwork n;
        for (size_t i = 0; i < all.size() && i < static_cast<size_t>(ALL); ++i)
            (i < static_cast<size_t>(SIZE) ? n.weights[i] : n.habits[i - SIZE]) = all[i];
        return n;
    }
    // Ninety signs that mean nothing to a recipe, finer close to nothing, where most of them are
    static constexpr char FIRST = '%';
    static constexpr int SIGNS = 89;
    std::string FollowNetwork::write() const
    {
        std::string out;
        for (float v : this->numbers())
        {
            const double s = std::sqrt(std::min(1.0, std::abs(v) / WIDEST)) * (v < 0 ? -1 : 1);
            out += static_cast<char>(FIRST + std::lround((s + 1) / 2 * (SIGNS - 1)));
        }
        return out;
    }
    std::optional<FollowNetwork> FollowNetwork::read(const std::string &letters)
    {
        if (letters.size() != static_cast<size_t>(ALL)) return std::nullopt;
        std::vector<float> all;
        for (char c : letters)
        {
            if (c < FIRST || c >= FIRST + SIGNS) return std::nullopt;
            const double s = 2.0 * (c - FIRST) / (SIGNS - 1) - 1;
            all.push_back(static_cast<float>(s * std::abs(s) * WIDEST));
        }
        return from(all);
    }

    const FollowNetwork &FollowNetwork::learned()
    {
        static const FollowNetwork network = read(LEARNED_FOLLOW).value_or(FollowNetwork{});
        return network;
    }

    Follower::Follower(const Puppet &puppet, const Motion &motion, std::function<double(double, double)> ground)
        : m_facing(puppet.m_facing), m_scale(TALL / puppet.m_height), m_seconds(motion.seconds), m_go(motion.go / 100 * TALL), m_loops(motion.loops), m_free(motion.free), m_practice(motion.practice)
    {
        const size_t many = puppet.m_pieces.size();
        m_rig.gravity = GRAVITY;
        m_rig.ground = ground ? std::move(ground) : [](double, double) { return 0.0; };
        m_partOf.assign(many, 0);
        const auto &names = puppet.m_names;
        for (int i : puppet.m_order)
            m_partOf[static_cast<size_t>(i)] = static_cast<int>(m_pieceOf.size()), m_pieceOf.push_back(i);
        m_rig.parts.resize(many), m_rig.joints.resize(many);
        // Weight. A body like ours is as heavy as ours is, everywhere, however large it is drawn.
        for (size_t p = 0; p < many; ++p)
        {
            const auto piece = static_cast<size_t>(m_pieceOf[p]);
            if (puppet.m_corners[piece].empty()) { m_rig.parts[p] = {}; m_rig.parts[p].center = puppet.m_centers[piece] * m_scale; m_rig.parts[p].lighter = 1, m_rig.parts[p].inertia = m_rig.parts[p].ease = {1, 1, 1, 0, 0, 0}; continue; }
            m_rig.weigh(static_cast<int>(p), puppet.m_pieces[piece], m_scale, 1.1);
        }
        const auto has = [&](const char *name) { return std::any_of(names.begin(), names.end(), [&](const std::string &n) { return plain(n) == name && !n.empty(); }); };
        const bool ours = has("thigh") && has("shin") && has("chest") && (has("head") || has("neck"));
        const double all = m_rig.mass();
        for (size_t p = 0; p < many; ++p)
        {
            const Like *l = ours ? like(names[static_cast<size_t>(m_pieceOf[p])]) : nullptr;
            const double share = l ? l->share : std::max(0.004, 1 / m_rig.parts[p].lighter / all);
            m_rig.unbalance(static_cast<int>(p), share * all * m_rig.parts[p].lighter, {});
            // Something thin is hard to hold still. It counts as a little thicker.
            Rig::Part &part = m_rig.parts[p];
            for (size_t a = 0; a < 3; ++a) part.inertia[a] += 0.12 / part.lighter;
            const Rig::Part was = part;
            const auto &m = was.inertia;
            const double a = m[0], b = m[1], c = m[2], d = m[3], e = m[4], f = m[5], k = 1 / (a * (b * c - e * e) - d * (d * c - e * f) + f * (d * e - b * f));
            part.ease = {(b * c - e * e) * k, (a * c - f * f) * k, (a * b - d * d) * k, (f * e - d * c) * k, (d * f - a * e) * k, (d * e - b * f) * k};
        }
        const double weight = m_rig.mass() * GRAVITY;
        // What hangs below each
        std::vector<double> below(many);
        for (size_t p = many; p-- > 0;)
        {
            below[p] += 1 / m_rig.parts[p].lighter;
            if (p) below[static_cast<size_t>(m_partOf[static_cast<size_t>(puppet.m_above[static_cast<size_t>(m_pieceOf[p])])])] += below[p];
        }
        m_matters.assign(many, 0.4);
        for (size_t p = 0; p < many; ++p)
        {
            const auto piece = static_cast<size_t>(m_pieceOf[p]);
            if (names[piece] == "chest" || (names[piece] == "belly" && m_chest == 0)) m_chest = static_cast<int>(p);
            if (finger(names[piece]) || plain(names[piece]) == "toes" || plain(names[piece]) == "hand") m_matters[p] = 0.1;
            else if (limb(names[piece]) || p == 0) m_matters[p] = 1;
            if (p == 0) continue;
            const double heavy = below[p] / m_rig.mass();
            const Like *l = like(names[piece]);
            Rig::Joint &j = m_rig.joints[p];
            j.above = m_partOf[static_cast<size_t>(puppet.m_above[piece])];
            j.on = j.self = puppet.m_pivots[piece] * m_scale;
            const double strong = l ? l->strong : std::clamp(heavy * 14, 0.15, 6.0), stiff = l ? l->stiff : std::clamp(heavy * 90, 0.8, 40.0);
            j.strong = strong * weight, j.stiff = stiff * weight, j.damp = 12, j.drag = (l ? l->drag : std::clamp(heavy * 1.5, 0.008, 0.9)) * weight;
        }

        for (const Rig::Joint &j : m_rig.joints) m_stiff.push_back(j.stiff);

        // The motion, as it should be at every moment
        const int steps = std::max(2, static_cast<int>(std::lround(m_seconds / FRAME)));
        const Quat home = back(m_facing);
        const auto low = [&](size_t part, const Moment &m)
        {
            double y = 1e9;
            const auto piece = static_cast<size_t>(m_pieceOf[part]);
            for (const Vec3 &c : puppet.m_corners[piece]) y = std::min(y, (m.at[part] + turned(m.turns[part], turned(home, (c - puppet.m_centers[piece]) * m_scale))).y);
            return y;
        };
        const double half = static_cast<double>(puppet.m_pieces.empty() ? 0 : puppet.m_pieces[0].size()) / 2;
        for (int s = 0; s <= steps; ++s)
        {
            const double t = m_seconds * s / steps;
            const std::vector<Quat> world = puppet.turns(motion, t);
            const auto poses = puppet.placed(world, motion.move(t) * puppet.m_height, motion.flies);
            Moment m;
            double heavy = 0;
            for (size_t p = 0; p < many; ++p)
            {
                const auto piece = static_cast<size_t>(m_pieceOf[p]);
                m.turns.push_back(straight(home * world[piece] * m_facing));
                m.at.push_back(turned(home, poses[piece].at - Vec3{half, puppet.m_low, half}) * m_scale);
                const double w = 1 / m_rig.parts[p].lighter;
                m.middle = m.middle + m.at.back() * w, heavy += w;
            }
            m.middle = m.middle * (1 / heavy);
            m.up = turned(m.turns[static_cast<size_t>(m_chest)], Y);
            m.hips = m.at[0].y;
            m_moments.push_back(std::move(m));
        }

        // Legs are whatever limbs come to the ground in it
        for (size_t p = 1; p < many; ++p)
        {
            const std::string &name = names[static_cast<size_t>(m_pieceOf[p])], kind = plain(name);
            if (kind != "thigh" && kind != "upperarm") continue;
            Leg leg;
            leg.thigh = static_cast<int>(p), leg.side = name.back() == 'l' ? -1 : 1, leg.front = kind == "upperarm" ? 1 : 0;
            const auto next = [&](int from, std::initializer_list<const char *> any) { for (size_t q = 1; q < many; ++q) if (from >= 0 && m_rig.joints[q].above == from) for (const char *k : any) if (plain(names[static_cast<size_t>(m_pieceOf[q])]) == k) return static_cast<int>(q); return -1; };
            leg.shin = next(leg.thigh, {"shin", "forearm"}), leg.foot = next(leg.shin, {"foot", "hand"}), leg.toes = next(leg.foot, {"toes"});
            const int last = leg.foot >= 0 ? leg.foot : leg.shin >= 0 ? leg.shin : leg.thigh;
            double lowest = 1e9;
            for (const Moment &m : m_moments) lowest = std::min({lowest, low(static_cast<size_t>(last), m), leg.toes >= 0 ? low(static_cast<size_t>(leg.toes), m) : 1e9});
            if (lowest > 0.06 * TALL) continue;
            for (int part : {last, leg.toes})
            {
                if (part < 0) continue;
                // The furthest it reaches along the ground, to the four corners
                const auto piece = static_cast<size_t>(m_pieceOf[static_cast<size_t>(part)]);
                double bottom = 1e9;
                for (const Vec3 &c : puppet.m_corners[piece]) bottom = std::min(bottom, c.y);
                std::vector<Vec3> own;
                for (int k = 0; k < 4; ++k)
                {
                    double most = -1e9;
                    Vec3 best;
                    for (const Vec3 &c : puppet.m_corners[piece])
                    {
                        const Vec3 q = turned(home, c - puppet.m_centers[piece]);
                        const double far = (k & 1 ? q.x : -q.x) + (k & 2 ? q.z : -q.z) - 3 * (c.y - bottom);
                        if (far > most) most = far, best = c;
                    }
                    if (std::none_of(own.begin(), own.end(), [&](const Vec3 &o) { return length(o - best) * m_scale < 0.1; })) own.push_back(best);
                }
                for (const Vec3 &c : own) leg.corners.push_back(static_cast<int>(m_rig.feet.size())), m_rig.feet.push_back({part, turned(Quat{}, c * m_scale)});
            }
            m_legs.push_back(leg);
        }
        // Everything else is only felt for once it is down
        for (size_t p = 0; p < many; ++p)
        {
            const auto &corners = puppet.m_corners[static_cast<size_t>(m_pieceOf[p])];
            std::vector<Vec3> own;
            for (size_t k = 0; k < corners.size(); k += 3)
                if (std::none_of(own.begin(), own.end(), [&](const Vec3 &o) { return length(o - corners[k]) * m_scale < 0.6; })) own.push_back(corners[k]);
            for (const Vec3 &c : own) (m_legs.empty() ? m_rig.feet : m_rig.rest).push_back({static_cast<int>(p), c * m_scale});
        }
        for (Moment &m : m_moments)
            for (const Leg &l : m_legs)
            {
                const auto last = static_cast<size_t>(l.foot >= 0 ? l.foot : l.shin >= 0 ? l.shin : l.thigh);
                m.feet.push_back(m.at[last] - m.middle);
                m.down.push_back(std::min(low(last, m), l.toes >= 0 ? low(static_cast<size_t>(l.toes), m) : 1e9) < 0.025 * TALL);
            }
        double reach = 0;
        for (const Moment &m : m_moments) for (const Vec3 &a : m.at) reach = std::max(reach, length(a - m.at[0]));
        m_rig.reach = reach * 2 + 3;
        this->place(0, 0, 0, 0);
    }

    void Follower::ground(Motion::Practice::Ground kind, double much, uint32_t seed)
    {
        using enum Motion::Practice::Ground;
        std::mt19937 random{seed * 2654435761u + 9u};
        const auto any = [&](double a, double b) { return a + (b - a) * static_cast<double>(random() % 10001) / 10000; };
        const double a = any(0, 6.28), b = any(0, 6.28), c = any(0, 6.28), way = any(0, 6.28);
        const auto start = [](double x, double z) { return std::clamp((std::hypot(x, z) - 4) / 8, 0.0, 1.0); };
        const auto rolling = [=](double x, double z) { return (std::sin(x * 0.13 + a) + std::sin(z * 0.16 + b) + 0.6 * std::sin((x + z) * 0.23 + c)) / 2.6; };
        if (kind == Hills)
            m_rig.ground = [=](double x, double z) { return 3.4 * much * start(x, z) * (rolling(x, z) + 1); };
        else if (kind == Steps) // Terraces, each as high as a stair
            m_rig.ground = [=](double x, double z) { return 1.1 * much * std::floor(start(x, z) * (rolling(x, z) + 1) * 3.5); };
        else if (kind == Rubble)
            m_rig.ground = [=](double x, double z)
            {
                const auto i = static_cast<uint32_t>(static_cast<int>(std::floor(x / 2.6))), k = static_cast<uint32_t>(static_cast<int>(std::floor(z / 2.6)));
                uint32_t h = (i * 374761393u + k * 668265263u + seed * 2246822519u);
                h = (h ^ (h >> 13)) * 1274126177u;
                return 1.5 * much * start(x, z) * static_cast<double>((h ^ (h >> 16)) % 4) / 3;
            };
        else if (kind == Slope)
            m_rig.ground = [=](double x, double z) { return 0.28 * much * (x * std::cos(way) + z * std::sin(way)); };
        else
            m_rig.ground = [](double, double) { return 0.0; };
    }

    const Follower::Moment &Follower::moment(double t) const
    {
        const auto last = static_cast<double>(m_moments.size() - 1);
        double u = t / m_seconds;
        u = m_loops ? u - std::floor(u) : std::clamp(u, 0.0, 1.0);
        return m_moments[static_cast<size_t>(std::lround(u * last))];
    }

    void Follower::place(double x, double z, double way, double when)
    {
        m_way = way, m_time = when * m_seconds, m_fallen = false, m_effort = 0;
        const Moment &now = this->moment(m_time), &next = this->moment(m_time + 2 * FRAME);
        const bool moves = m_loops || m_time + 2 * FRAME <= m_seconds;
        const Quat facing = about(Y, -way);
        const Vec3 middle{x - turned(facing, now.at[0]).x, m_rig.ground(x, z), z - turned(facing, now.at[0]).z};
        for (size_t p = 0; p < m_rig.parts.size(); ++p)
        {
            Rig::Part &part = m_rig.parts[p];
            part.at = part.oldAt = middle + turned(facing, now.at[p]);
            // Pieces are turned from how they lie in their tree, which faces its own way
            part.turn = part.oldTurn = straight(facing * now.turns[p] * back(m_facing));
            part.speed = moves ? turned(facing, (next.at[p] - now.at[p]) * (1 / (2 * FRAME)) + Vec3{m_go, 0, 0}) : Vec3{};
            part.spin = moves ? turned(facing, asVector(next.turns[p] * back(now.turns[p])) * (1 / (2 * FRAME))) : Vec3{};
        }
        for (auto *corners : {&m_rig.feet, &m_rig.rest})
            for (Rig::Corner &c : *corners) c.press = c.pressed = 0, c.holds = false;
        for (size_t l = 0; l < m_legs.size(); ++l) m_legs[l].press = now.down[l] ? 1.0 / static_cast<double>(m_legs.size()) : 0;
    }

    void Follower::push(Vec3 speed) { m_rig.push(m_chest, speed, 0); }
    Vec3 Follower::at() const { return m_rig.parts[0].at; }
    double Follower::way() const
    {
        const Vec3 f = turned(m_rig.parts[0].turn, turned(m_facing, turned(back(this->moment(m_time).turns[0]), X)));
        return std::atan2(f.z, f.x);
    }
    Rig::Pose Follower::pose(int piece) const
    {
        const Rig::Part &p = m_rig.parts[static_cast<size_t>(m_partOf[static_cast<size_t>(piece)])];
        return {p.at, p.turn};
    }

    Puppet::Floor Follower::floor() const
    {
        const Vec3 hips = m_rig.parts[0].at;
        const Quat out = back(m_facing * back(about(Y, -m_way)));
        return [this, hips, out, under = m_rig.ground(hips.x, hips.z)](double x, double z) -> std::pair<double, Material>
        {
            const Vec3 at = turned(out, Vec3{x, 0, z}) * m_scale + hips;
            const int square = static_cast<int>(std::floor(at.x / 6)) + static_cast<int>(std::floor(at.z / 6));
            return {(m_rig.ground(at.x, at.z) - under) / m_scale, square & 1 ? Paper : Plate};
        };
    }

    std::vector<Rig::Pose> Follower::drawn(double half, double low) const
    {
        std::vector<Rig::Pose> out;
        Vec3 hips = m_rig.parts[0].at;
        low -= m_rig.ground(hips.x, hips.z) / m_scale;
        const Quat home = back(about(Y, -m_way));
        for (int p : m_partOf)
        {
            const Rig::Part &part = m_rig.parts[static_cast<size_t>(p)];
            out.push_back({turned(m_facing * home, (part.at - Vec3{hips.x, 0, hips.z}) * (1 / m_scale)) + Vec3{half, low, half}, straight(m_facing * home * part.turn)});
        }
        return out;
    }

    void Follower::step(const FollowNetwork &network)
    {
        const Moment &want = this->moment(m_time), &soon = this->moment(m_time + 0.12), &aims = this->moment(m_time + LEAD); // Muscles take a moment
        const auto habit = [&](size_t i) { return HABIT[i].first + HABIT[i].wide * network.habits[i]; };
        const Quat facing = about(Y, -m_way), home = back(facing);
        const auto turnOf = [&](int p) { return straight(m_rig.parts[static_cast<size_t>(p)].turn * m_facing); }; // As the motion counts them
        const auto wanted = [&](int p) { return facing * aims.turns[static_cast<size_t>(p)]; };

        const Vec3 middle = m_rig.center(), speed = turned(home, m_rig.speed()), spin = turned(home, m_rig.parts[static_cast<size_t>(m_chest)].spin);
        const Vec3 up = turned(home, turned(turnOf(m_chest), Y)) - want.up, hipsUp = turned(home, turned(turnOf(0), Y)) - turned(want.turns[0], Y);
        const double heading = wrapped(m_way - this->way()), fast = speed.x - m_go;
        const double ground = m_rig.ground(m_rig.parts[0].at.x, m_rig.parts[0].at.z), tall = m_rig.parts[0].at.y - ground - want.hips;
        const double sway = std::sqrt(std::max(4.0, middle.y - ground) / m_rig.gravity), legLong = TALL;
        const double u = m_time / m_seconds, phase = m_loops ? 2 * PI * u : PI * std::min(1.0, u);

        if (help > 0)
        {
            // A hand on its back: turns it upright and carries a part of its speed
            Rig::Part &hips = m_rig.parts[0];
            const Vec3 off = asVector(wanted(0) * back(turnOf(0)));
            hips.spin = hips.spin + (off * 160 - hips.spin * 18) * (help * FRAME);
            Rig::Part &chest = m_rig.parts[static_cast<size_t>(m_chest)];
            chest.spin = chest.spin + (asVector(wanted(m_chest) * back(turnOf(m_chest))) * 160 - chest.spin * 18) * (help * FRAME);
            const Vec3 by = turned(facing, Vec3{-fast, 0, -speed.z}) * (help * 4 * FRAME) + Vec3{0, std::clamp(-tall * 30, 0.0, 60.0) * help * FRAME, 0};
            for (Rig::Part &p : m_rig.parts) p.speed = p.speed + by;
        }

        // Every joint aims for what the motion says, as seen from the part above it
        for (size_t p = 1; p < m_rig.parts.size(); ++p)
        {
            Rig::Joint &j = m_rig.joints[p];
            const auto a = static_cast<size_t>(j.above);
            j.aim = m_facing * back(aims.turns[a]) * aims.turns[p] * back(m_facing);
        }
        // From how it is counted to how the pieces lie, which is the same but for where the model faces
        const auto aim = [&](int p, Quat q) { m_rig.joints[static_cast<size_t>(p)].aim = straight(m_facing * q * back(m_facing)); };
        const auto relative = [&](int p) { return back(aims.turns[static_cast<size_t>(m_rig.joints[static_cast<size_t>(p)].above)]) * aims.turns[static_cast<size_t>(p)]; };

        const size_t legs = m_legs.size();
        std::vector<Vec3> feet(legs);
        for (size_t l = 0; l < legs; ++l)
        {
            const Leg &leg = m_legs[l];
            const int last = leg.foot >= 0 ? leg.foot : leg.shin >= 0 ? leg.shin : leg.thigh;
            feet[l] = turned(home, m_rig.parts[static_cast<size_t>(last)].at - middle);
        }
        double leanX = 0, leanZ = 0, tempo = 1;
        m_effort = 0;
        const double loose = habit(13);
        for (size_t l = 0; l < legs; ++l)
        {
            const Leg &leg = m_legs[l];
            const double s = leg.side;
            Vec3 others, othersWant;
            double othersPress = 0, othersDown = 0;
            for (size_t k = 0; k < legs; ++k)
                if (k != l) others = others + feet[k], othersWant = othersWant + want.feet[k], othersPress += m_legs[k].press, othersDown += want.down[k];
            const double n = std::max<double>(1, static_cast<double>(legs) - 1);
            // Without a motion there is only a beat. One side has it when the other does not, and front legs when hind ones do not.
            const bool finds = m_free && m_go != 0;
            const double beat = finds && (leg.side > 0) != (leg.front > 0) ? phase + PI : phase, bold = m_free ? 1.8 : 1;
            const bool down = finds ? std::sin(beat) < 0.35 : want.down[l] != 0, downSoon = finds ? std::sin(beat + 0.12 / m_seconds * 2 * PI) < 0.35 : soon.down[l] != 0;
            const Vec3 off = feet[l] - want.feet[l], offOthers = (others - othersWant) * (1 / n);
            std::array<double, 8> fix = network.think({up.x * 3, up.z * s * 3, hipsUp.x * 3, hipsUp.z * s * 3, spin.x * s / 3, spin.y * s / 3, spin.z / 3, fast / 10, speed.z * s / 8,
                                                             off.x / 4, off.z * s / 4, offOthers.x / 4, offOthers.z * s / 4, leg.press * 2 - 0.5, othersPress * 2 - 0.5,
                                                             down ? 1.0 : 0.0, downSoon ? 1.0 : 0.0, othersDown / n, std::sin(beat), std::cos(beat), std::sin(2 * beat), heading * 2 * s, tall / 3,
                                                             leg.front, speed.x / 15, s});
            for (double &f : fix) f *= bold;
            for (double f : fix) m_effort += std::abs(f) / (8.0 * static_cast<double>(legs));
            // A foot that brushes the ground on its way ahead goes on, as long as there is another to stand on
            const bool brushes = leg.press > 0.06 && !down && !downSoon && othersPress > 0.3, carries = leg.press > 0.06 && !brushes;
            const double catchX = fast * sway, catchZ = speed.z * sway;

            const int above = m_rig.joints[static_cast<size_t>(leg.thigh)].above;
            const Quat over = turnOf(above), rel = relative(leg.thigh);
            Quat hip;
            double swing = 0.45 * fix[0], out = 0.35 * fix[1], turn = 0.35 * fix[2] * s;
            if (carries)
            {
                hip = blend(rel, back(wanted(above)) * turnOf(leg.thigh), std::clamp(habit(3), 0.0, 0.95));
                swing += habit(11) * catchX / legLong, out += habit(10) * s * catchZ / legLong, turn -= habit(9) * heading;
            }
            else
            {
                hip = blend(rel, back(over) * wanted(leg.thigh), std::clamp(habit(2), 0.0, 1.0));
                swing += habit(0) * catchX / legLong, out += habit(1) * s * catchZ / legLong, turn += 0.5 * habit(9) * heading;
            }
            swing = std::clamp(swing, -0.9, 0.9), out = std::clamp(out, -0.6, 0.6);
            const Quat bend = facing * about(Y, -turn) * about(X, -s * out) * about(Z, swing) * home;
            aim(leg.thigh, back(over) * bend * over * hip);
            const auto stiffly = [&](int p, double much) { m_rig.joints[static_cast<size_t>(p)].stiff = m_stiff[static_cast<size_t>(p)] * std::clamp(much, 0.15, 1.6); };
            for (int p : {leg.thigh, leg.shin, leg.foot})
                if (p >= 0) m_rig.joints[static_cast<size_t>(p)].drag = std::max(0.05, habit(carries ? 18 : 19)) * (p == leg.foot ? 0.6 : 1) * m_rig.mass() * GRAVITY;
            stiffly(leg.thigh, carries ? 1 : habit(14));
            if (leg.foot >= 0) stiffly(leg.foot, habit(16));
            if (carries && !down && downSoon) tempo += habit(17);
            if (!finds && !carries && want.down[l] && !this->moment(m_time - 0.12).down[l]) tempo -= habit(17);
            if (leg.shin >= 0)
            {
                stiffly(leg.shin, carries ? habit(15) : habit(14));
                // Knees and elbows only bend one way, which is about the axis that the motion bends them about
                const double more = 0.5 * fix[3] + loose * 0.3 + (carries ? 0 : habit(8)) + (brushes ? 0.35 : 0);
                aim(leg.shin, relative(leg.shin) * about(Z, (leg.front > 0 ? 1 : -1) * more));
            }
            if (leg.foot >= 0)
            {
                const Quat shin = turnOf(leg.shin);
                Quat sole = relative(leg.foot);
                const double ahead = middle.y > 0 ? (-off.x + catchX) / legLong : 0, aside = (-off.z + catchZ) / legLong;
                double toe = -0.4 * fix[4], edge = 0.3 * fix[5] * s;
                if (carries) toe += habit(4) * ahead, edge += habit(5) * aside;
                else sole = blend(sole, back(shin) * wanted(leg.foot), std::clamp(habit(12), 0.0, 1.0));
                const Quat press = facing * about(X, std::clamp(edge, -0.4, 0.4)) * about(Z, -std::clamp(toe, -0.6, 0.6)) * home;
                aim(leg.foot, back(shin) * press * shin * sole);
            }
            leanX += fix[6] / static_cast<double>(legs), leanZ += fix[7] * s / static_cast<double>(legs);
        }
        if (m_chest && legs)
        {
            const int above = m_rig.joints[static_cast<size_t>(m_chest)].above;
            const Quat over = turnOf(above), lean = facing * about(X, 0.3 * leanZ) * about(Z, 0.4 * leanX + habit(7) * fast / 20) * home;
            aim(m_chest, blend(relative(m_chest), back(over) * lean * wanted(m_chest), std::clamp(habit(6), 0.0, 1.0)));
        }

        m_rig.step(FRAME, 10, m_fallen);
        m_time += FRAME * std::clamp(tempo, 0.4, 1.8);
        const double weight = m_rig.mass() * m_rig.gravity;
        for (Leg &leg : m_legs)
        {
            double press = 0;
            for (int c : leg.corners) press += m_rig.feet[static_cast<size_t>(c)].press;
            leg.press += (std::min(2.0, press / weight) - leg.press) * 0.5;
        }
        if (legs)
        {
            const Moment &now = this->moment(m_time);
            const Vec3 stands = turned(back(about(Y, -this->way())), turned(turnOf(m_chest), Y));
            m_fallen = m_fallen || dot(stands, now.up) < 0.45 || m_rig.parts[0].at.y - m_rig.ground(m_rig.parts[0].at.x, m_rig.parts[0].at.z) < 0.6 * std::min(now.hips, TALL);
        }
    }

    double Follower::off() const
    {
        const Moment &want = this->moment(m_time);
        const Quat facing = about(Y, -this->way());
        double sum = 0, all = 0;
        for (size_t p = 0; p < m_rig.parts.size(); ++p)
            sum += m_matters[p] * apart(straight(m_rig.parts[p].turn * m_facing), facing * want.turns[p]), all += m_matters[p];
        return sum / all / DEGREE;
    }

    double Follower::well() const
    {
        const Moment &want = this->moment(m_time);
        const Vec3 speed = turned(back(about(Y, -m_way)), m_rig.speed());
        const double wideness = std::max(5.0, 0.35 * m_go), tall = m_rig.parts[0].at.y - m_rig.ground(m_rig.parts[0].at.x, m_rig.parts[0].at.z) - want.hips;
        double feet = 0; // Whether the right ones are on the ground
        for (size_t l = 0; l < m_legs.size(); ++l) feet += (m_legs[l].press > 0.05) == (want.down[l] != 0);
        feet = m_legs.empty() ? 1 : feet / static_cast<double>(m_legs.size());
        if (m_free) // It may do it as it likes, as long as it stays up, gets on, and looks where it goes
        {
            const double gets = std::abs(m_go) < 1 ? near(length(Vec3{speed.x, 0, speed.z}), 4) : std::clamp(speed.x / m_go, -0.5, 1.0) - 0.5 * std::clamp(speed.x / m_go - 1.3, 0.0, 1.0);
            return 0.3 + 0.42 * gets + 0.05 * near(speed.z, 6) + 0.08 * near(wrapped(m_way - this->way()), 0.5) + 0.06 * near(tall, 3) + 0.12 * near(this->off(), 45) - 0.03 * m_effort;
        }
        return 0.14 + 0.32 * near(this->off(), 22) + 0.2 * near(speed.x - m_go, wideness) + 0.05 * near(speed.z, 5) + 0.08 * near(wrapped(m_way - this->way()), 0.4) + 0.14 * near(tall, 1.3) + 0.12 * feet - 0.05 * m_effort;
    }

    // --- learning

    Teacher::Teacher(std::vector<float> from, int pairs) : m_mean(std::move(from)), m_pairs(pairs), m_new(m_mean.empty())
    {
        if (m_mean.empty()) m_mean.assign(FollowNetwork::ALL, 0);
        else m_level = 0.8; // It can do something already
        m_mean.resize(FollowNetwork::ALL);
        m_fast.assign(m_mean.size(), 0), m_wild.assign(m_mean.size(), 0);
    }
    static constexpr double STEP = 0.07;
    static constexpr uint32_t THUMBS = 80; // Rounds for the rules of thumb alone. There are only a few of them, so that is quick.
    std::vector<float> Teacher::noise(int pair) const
    {
        std::mt19937 random{m_round * 7919u + static_cast<uint32_t>(pair) * 104729u + 17u};
        std::normal_distribution<float> normal;
        std::vector<float> out(FollowNetwork::ALL);
        for (size_t i = 0; i < out.size(); ++i) out[i] = normal(random) * (i >= static_cast<size_t>(FollowNetwork::SIZE) ? 3.0f : m_new && m_round < THUMBS ? 0.0f : 1.0f); // Rules of thumb count for more
        return out;
    }
    std::vector<float> Teacher::attempt(int which) const
    {
        std::vector<float> out = m_mean;
        const std::vector<float> by = this->noise(which / 2);
        for (size_t i = 0; i < out.size(); ++i) out[i] += static_cast<float>((which % 2 ? -STEP : STEP) * (m_new ? 1 : 0.6)) * by[i];
        return out;
    }
    double Teacher::live(Follower &body, const std::vector<float> &numbers, uint32_t round, double level, double *lasted)
    {
        const FollowNetwork network = FollowNetwork::from(numbers);
        std::mt19937 random{round * 31337u + 5u};
        const auto any = [&](double a, double b) { return a + (b - a) * static_cast<double>(random() % 10001) / 10000; };
        double sum = 0, stood = 0;
        // Whoever stands alone has to for longer, as what goes wrong late is another thing to learn
        const int LIVES = level > 0.9 ? 1 : 2, FRAMES = level > 0.9 ? LONG : 210;
        for (int life = 0; life < LIVES; ++life)
        {
            body.help = std::clamp(1 - level, 0.0, 1.0);
            // It gets as rough as it should be little by little, and one time in four it is level
            const Motion::Practice &as = body.practice();
            const double rough = std::clamp(level / 0.9, 0.0, 1.0);
            body.ground(random() % 4 ? as.ground : Motion::Practice::Flat, as.much / 100.0 * rough, round * 3 + static_cast<uint32_t>(life));
            body.gravity(1 + (as.gravity / 100.0 - 1) * rough);
            body.place(0, 0, 0, any(0, 1));
            // Those that go somewhere have to be able to turn
            const double turns = body.fast() > 3 && random() % 3 ? any(-0.55, 0.55) * std::clamp(level * 1.2, 0.0, 1.0) : 0;
            double way = 0;
            const double shoved = std::clamp(level - 0.9, 0.0, 1.1) * 8 * as.shoves / 100.0;
            int next = 20 + static_cast<int>(random() % 50);
            for (int f = 0; f < FRAMES; ++f)
            {
                if (f == next && shoved > 0)
                {
                    const double a = any(0, 2 * PI), much = any(0.4, 1) * shoved;
                    body.push({std::cos(a) * much, 0, std::sin(a) * much}), next += 60 + static_cast<int>(random() % 60);
                }
                body.steer(way += turns * Follower::FRAME);
                body.step(network);
                if (body.fallen()) break;
                sum += body.well(), stood += 1;
            }
        }
        if (lasted) *lasted = stood / (LIVES * FRAMES);
        return sum / (LIVES * FRAMES);
    }
    void Teacher::learn(const std::vector<float> &scores, double lasted)
    {
        const size_t many = std::min(scores.size() & ~size_t{1}, static_cast<size_t>(2 * m_pairs));
        std::vector<size_t> order(many);
        std::iota(order.begin(), order.end(), size_t{0});
        std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return scores[a] < scores[b]; });
        std::vector<double> rank(many);
        for (size_t i = 0; i < many; ++i) rank[order[i]] = static_cast<double>(i) / static_cast<double>(many - 1) - 0.5;
        std::vector<double> way(m_mean.size());
        for (size_t p = 0; p < many / 2; ++p)
        {
            const std::vector<float> by = this->noise(static_cast<int>(p));
            for (size_t i = 0; i < way.size(); ++i) way[i] += (rank[2 * p] - rank[2 * p + 1]) * by[i] / (static_cast<double>(many) / 2);
        }
        ++m_round;
        const double rate = (m_new ? m_round <= THUMBS ? 0.09 : 0.03 : m_pairs > PAIRS ? 0.025 : 0.012) / (1 + m_round / (m_pairs > PAIRS ? 1500.0 : 400.0)), b1 = 0.9, b2 = 0.98;
        for (size_t i = 0; i < way.size(); ++i)
        {
            const double g = way[i] - 0.004 * m_mean[i];
            m_fast[i] = static_cast<float>(b1 * m_fast[i] + (1 - b1) * g), m_wild[i] = static_cast<float>(b2 * m_wild[i] + (1 - b2) * g * g);
            m_mean[i] += static_cast<float>(rate * (m_fast[i] / (1 - std::pow(b1, m_round))) / (std::sqrt(m_wild[i] / (1 - std::pow(b2, m_round))) + 1e-8));
            m_mean[i] = std::clamp(m_mean[i], -3.0f, 3.0f);
        }
        m_level = std::clamp(m_level + (lasted > 0.85 ? 0.03 : lasted > 0.7 ? 0.01 : lasted < 0.4 ? -0.02 : 0), 0.0, 2.0);
    }
}
