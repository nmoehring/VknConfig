#include "include/VoxWalker.hpp"

#include <algorithm>
#include <cmath>

#include "include/VoxMaterial.hpp"
#include "include/VoxWalkerNetwork.hpp"

namespace voxigen
{
    namespace
    {
        Vec3 operator+(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
        Vec3 operator-(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
        Vec3 operator*(Vec3 a, double k) { return {a.x * k, a.y * k, a.z * k}; }
        double dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
        Vec3 cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
        double length(Vec3 a) { return std::sqrt(dot(a, a)); }

        Quat operator*(Quat a, Quat b)
        {
            return {a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z, a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
                    a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x, a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w};
        }
        Quat back(Quat q) { return {q.w, -q.x, -q.y, -q.z}; }
        Vec3 turned(Quat q, Vec3 v)
        {
            const Vec3 u{q.x, q.y, q.z}, t = cross(u, v) * 2;
            return v + t * q.w + cross(u, t);
        }
        Quat about(Vec3 axis, double angle)
        {
            const double s = std::sin(angle / 2);
            return {std::cos(angle / 2), axis.x * s, axis.y * s, axis.z * s};
        }
        void spinBy(Quat &q, Vec3 a) // A small turn
        {
            const Quat d = Quat{0, a.x, a.y, a.z} * q;
            q = {q.w + d.w / 2, q.x + d.x / 2, q.y + d.y / 2, q.z + d.z / 2};
            const double k = 1 / std::sqrt(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z);
            q = {q.w * k, q.x * k, q.y * k, q.z * k};
        }
        Vec3 times(const std::array<double, 6> &m, Vec3 v) // xx, yy, zz, xy, yz, zx
        {
            return {m[0] * v.x + m[3] * v.y + m[5] * v.z, m[3] * v.x + m[1] * v.y + m[4] * v.z, m[5] * v.x + m[4] * v.y + m[2] * v.z};
        }
        std::array<double, 6> inverse(const std::array<double, 6> &m)
        {
            const double a = m[0], b = m[1], c = m[2], d = m[3], e = m[4], f = m[5];
            const double k = 1 / (a * (b * c - e * e) - d * (d * c - e * f) + f * (d * e - b * f));
            return {(b * c - e * e) * k, (a * c - f * f) * k, (a * b - d * d) * k, (f * e - d * c) * k, (d * f - a * e) * k, (d * e - b * f) * k};
        }
        template <class P>
        Vec3 ease(const P &p, Vec3 v) { return turned(p.turn, times(p.ease, turned(back(p.turn), v))); }

        constexpr int SUBSTEPS = 10;
        constexpr double STIFF = 650000, STRONG = 260000, DAMP = 26, GRIP = 0.9;
        constexpr double STAND = 0.42;                        // How far a resting leg is folded
        constexpr double HIP_X[4]{12, 12, 4, 4}, HIP_Z[4]{5.5, 10.5, 5.5, 10.5}; // On the trunk
        constexpr Vec3 HIP{1.5, 3.5, 1.5}, KNEE_ABOVE{1.5, 0.25, 1.5}, KNEE_BELOW{1.5, 3.75, 1.5};
        constexpr double TAU = 6.283185307179586;
        int above(int part) { return part & 1 ? 0 : part - 1; }
    }

    std::array<double, LegNetwork::MUSCLES> LegNetwork::think(const std::array<double, SENSES> &senses) const
    {
        const float *w = weights.data();
        std::array<double, NEURONS> neurons;
        for (double &n : neurons)
        {
            double sum = *w++;
            for (double s : senses)
                sum += *w++ * s;
            n = std::tanh(sum);
        }
        std::array<double, MUSCLES> out;
        for (double &o : out)
        {
            double sum = *w++;
            for (double n : neurons)
                sum += *w++ * n;
            o = std::tanh(sum);
        }
        return out;
    }
    const LegNetwork &LegNetwork::learned()
    {
        static const LegNetwork network{LEARNED};
        return network;
    }

    VoxDag Walker::growPart(int part, Load load)
    {
        VoxDag tree{4};
        tree.build([&](uint32_t ux, uint32_t uy, uint32_t uz) -> Material
        {
            const int x = static_cast<int>(ux), y = static_cast<int>(uy), z = static_cast<int>(uz);
            if (part > 0) // Legs, with dark feet
                return x < 3 && y < 4 && z < 3 ? (part & 1 ? Icing : y == 0 ? Chocolate : Cream) : 0u;
            if (load == Stone && x >= 5 && x < 11 && y >= 2 && y < 7 && z >= 12 && z < 15)
                return static_cast<Material>(voxigen::Stone);
            const bool corner = (x == 2 || x == 13) && (z == 4 || z == 11);
            if (x < 2 || x > 13 || z < 4 || z > 11 || corner)
                return 0u;
            if (load == Bitten && y > 0 && (x - 3) * (x - 3) + (y - 6) * (y - 6) + (z - 11) * (z - 11) < 30)
                return 0u;
            if (y < 7)
            {
                if (x == 13 && y >= 3 && y <= 4 && (z == 6 || z == 9))
                    return Ink;
                if (x == 13 && y == 2 && (z == 5 || z == 10))
                    return Icing;
                if (y == 6)
                    return Cream;
                return y < 2 ? (x + z) % 4 < 2 ? BottomLight : BottomDark : y < 4 ? MiddleLight : TopLight;
            }
            if (y == 7) // Cream on top, and a strawberry
                return (x + z) % 3 ? static_cast<Material>(Cream) : 0u;
            return y < 11 && std::abs(x - 9) + std::abs(z * 2 - 15) / 2 < 12 - y ? static_cast<Material>(y == 10 ? Matcha : SeedCube) : 0u;
        });
        return tree;
    }

    Walker::Walker(std::function<double(double, double)> ground, const LegNetwork &network) : m_ground(std::move(ground)), m_network(network)
    {
        for (int i = 0; i < PARTS; ++i)
            weigh(i, Whole);
        place(0, 0, 0);
    }

    void Walker::weigh(int part, Load load)
    {
        const Moments m = growPart(part, load).weigh(densityOf);
        const auto c = m.center();
        Part &p = m_parts[part];
        p.center = {c[0], c[1], c[2]};
        p.lighter = 1 / m.mass;
        p.inertia = m.inertia();
        p.ease = inverse(p.inertia);
    }
    void Walker::setLoad(Load load)
    {
        const Vec3 before = m_parts[0].center;
        weigh(0, load);
        m_parts[0].at = m_parts[0].at + turned(m_parts[0].turn, m_parts[0].center - before); // The voxels stay where they are
    }
    void Walker::unbalance(double heavier, Vec3 shift)
    {
        Part &p = m_parts[0];
        p.lighter /= heavier;
        for (double &i : p.inertia)
            i *= heavier;
        p.ease = inverse(p.inertia);
        p.center = p.center + shift;
        p.at = p.at + turned(p.turn, shift);
    }
    double Walker::mass() const
    {
        double sum = 0;
        for (const Part &p : m_parts)
            sum += 1 / p.lighter;
        return sum;
    }

    void Walker::place(double x, double z, double way)
    {
        const Quat facing = about({0, 1, 0}, -way);
        m_going = m_turning = m_beat = 0;
        m_jump = -1;
        m_touch.fill(false);
        const auto put = [&](int part, Vec3 joint, Vec3 on, Quat turn)
        {
            Part &p = m_parts[part];
            p.turn = turn;
            p.at = joint + turned(turn, p.center - on);
            p.speed = p.spin = {};
        };
        const double leg = 2 * 3.4 * std::cos(STAND) + 0.6;
        put(0, {x, m_ground(x, z) + leg, z}, {8, 0.5, 8}, facing);
        for (int l = 0; l < 4; ++l)
        {
            const Part &t = m_parts[0];
            const Vec3 hip = t.at + turned(t.turn, Vec3{HIP_X[l], 0.5, HIP_Z[l]} - t.center);
            put(1 + 2 * l, hip, HIP, facing * about({0, 0, 1}, STAND));
            const Part &thigh = m_parts[1 + 2 * l];
            put(2 + 2 * l, thigh.at + turned(thigh.turn, KNEE_ABOVE - thigh.center), KNEE_BELOW, facing * about({0, 0, 1}, -STAND));
        }
        decide();
    }

    double Walker::upright() const { return turned(m_parts[0].turn, {0, 1, 0}).y; }
    double Walker::height() const { return m_parts[0].at.y - m_ground(m_parts[0].at.x, m_parts[0].at.z); }
    double Walker::way() const
    {
        const Vec3 f = turned(m_parts[0].turn, {1, 0, 0});
        return std::atan2(f.z, f.x);
    }
    bool Walker::fallen() const { return upright() < 0.35 || height() < 4.5; }

    void Walker::jump()
    {
        if (m_jump < 0 && !fallen())
            m_jump = m_gather = 0;
    }
    void Walker::push(Vec3 speed, double above_)
    {
        Part &p = m_parts[0];
        p.speed = p.speed + speed;
        p.spin = p.spin + ease(p, cross(Vec3{0, above_, 0}, speed * (1 / p.lighter)));
    }

    void Walker::decide()
    {
        const Part &trunk = m_parts[0];
        const Quat home = back(trunk.turn);
        const Vec3 up = turned(home, {0, 1, 0}), speed = turned(home, trunk.speed), spin = turned(home, trunk.spin);
        const double tall = height();

        // Orders are followed gently
        m_going += std::clamp(m_forward - m_going, -0.05, 0.05);
        m_turning += std::clamp(m_turn - m_turning, -0.06, 0.06);
        m_beat = std::fmod(m_beat + 3.0 * FRAME, 1.0);

        // The jump: fold, stretch, tuck in the air, and reach for the ground
        double fold = STAND, lean = 0, crouch = 0, air = 0;
        if (m_jump >= 0)
        {
            m_jump += FRAME;
            const auto feet = std::count(m_touch.begin(), m_touch.end(), true);
            const bool down = feet > 0;
            if (m_jump >= 0.24 && m_jump < 0.24 + FRAME && feet < 3 && m_gather < 0.5)
                m_jump -= FRAME, m_gather += FRAME; // Stays folded until it has something to push against
            if (m_jump < 0.24)
                fold = STAND + 0.32 * std::min(1.0, m_jump / 0.15), crouch = 1;
            else if (m_jump < 0.36)
                fold = 0.42, lean = -0.22 * m_going, crouch = 1;
            else
                fold = trunk.speed.y > 0 ? 0.8 : 0.5, lean = 0.12 * m_going, air = 1;
            if ((m_jump > 0.5 && down) || m_jump > 1.6)
                m_jump = -1;
        }

        // Being pushed or tipped is enough to start the legs stepping
        const double stumble = 1.6 * std::max(0.0, std::hypot(speed.x - 20 * m_going, speed.z) / 12 + std::hypot(up.x, up.z) * 1.5 - 0.35);
        m_effort = 0;
        for (int l = 0; l < 4; ++l)
        {
            // The legs of one side are the mirror image of the other's
            const double side = l & 1 ? 1 : -1, front = l < 2 ? 1 : -1;
            const double beat = TAU * (m_beat + (l == 0 || l == 3 ? 0 : 0.5));
            const double stride = std::clamp(m_going - 0.75 * side * m_turning, -1.2, 1.2);
            const double stepping = std::min(1.0, std::max(1.5 * std::max(std::abs(m_going), std::abs(m_turning)), stumble));
            double hip = fold + lean, out = 0.14, knee = -2 * fold;
            if (m_jump < 0)
            {
                const double lift = stepping * std::max(0.0, std::sin(beat));
                hip += -0.32 * stride * std::cos(beat) + 0.35 * lift;
                knee -= 0.75 * lift;
            }
            if (reflexes)
            {
                const Part &shin = m_parts[2 + 2 * l];
                const Vec3 foot = turned(home, shin.at - trunk.at) - (Vec3{HIP_X[l], -6, HIP_Z[l]} - trunk.center);
                const auto fix = m_network.think({up.x * 2, up.z * side * 2, (tall - 9) / 4, speed.x / 20, speed.y / 20, speed.z * side / 20,
                                                  spin.x * side / 4, spin.y * side / 4, spin.z / 4, std::sin(beat), std::cos(beat), m_going, m_turning * side,
                                                  m_touch[l] ? 1.0 : 0.0, front, foot.x / 4, foot.z * side / 4 + crouch, air});
                const double say = crouch > 0 ? 0.08 : 1; // While it folds and stretches to jump, rhythm has the last word
                hip += 0.7 * say * fix[0];
                out += 0.8 * say * fix[1];
                knee += 0.7 * say * fix[2];
                m_effort += (std::abs(fix[0]) + std::abs(fix[1]) + std::abs(fix[2])) / 12;
            }
            m_aim[1 + 2 * l] = about({1, 0, 0}, -side * out) * about({0, 0, 1}, std::clamp(hip, -1.4, 1.6));
            m_aim[2 + 2 * l] = about({0, 0, 1}, std::clamp(knee, -2.4, 0.1));
        }
    }

    void Walker::step()
    {
        decide();
        m_touch.fill(false);
        for (int i = 0; i < SUBSTEPS; ++i)
            substep(FRAME / SUBSTEPS);
    }

    // Moves a corner that has gone into the ground back out, and holds it there by friction
    void Walker::pushApart(Part &p, const Vec3 &corner, double dt, bool *touched)
    {
        Vec3 r = turned(p.turn, corner - p.center);
        const Vec3 now = p.at + r;
        const double deep = m_ground(now.x, now.z) - now.y;
        if (deep <= 0)
            return;
        if (touched)
            *touched = true;
        const auto shove = [&](Vec3 n, double most, double far)
        {
            const Vec3 a = cross(r, n);
            const double k = std::min(most, far / (p.lighter + dot(a, ease(p, a))));
            const Vec3 by = n * k;
            p.at = p.at + by * p.lighter;
            spinBy(p.turn, ease(p, cross(r, by)));
            return k;
        };
        const double held = shove({0, 1, 0}, 1e30, std::min(deep, 40 * dt));
        r = turned(p.turn, corner - p.center);
        Vec3 slid = p.at + r - (p.oldAt + turned(p.oldTurn, corner - p.center));
        slid.y = 0;
        const double far = length(slid);
        if (far > 1e-9)
            shove(slid * (-1 / far), GRIP * held, far);
    }

    // Extended position-based dynamics: move everything as if it were loose, put right what that
    // broke, a little at a time, and take the speeds from where things ended up.
    void Walker::substep(double dt)
    {
        for (Part &p : m_parts)
        {
            p.oldAt = p.at;
            p.oldTurn = p.turn;
            p.speed.y -= GRAVITY * dt;
            p.at = p.at + p.speed * dt;
            const Vec3 own = turned(back(p.turn), p.spin);
            p.spin = p.spin + turned(p.turn, times(p.ease, cross(times(p.inertia, own), own))) * dt;
            spinBy(p.turn, p.spin * dt);
        }
        for (int i = 1; i < PARTS; ++i) // Muscles
        {
            Part &a = m_parts[above(i)], &b = m_parts[i];
            Quat off = a.turn * m_aim[i] * back(b.turn);
            if (off.w < 0)
                off = {-off.w, -off.x, -off.y, -off.z};
            const Vec3 v{off.x, off.y, off.z};
            const double s = length(v);
            if (s < 1e-9)
                continue;
            const Vec3 axis = v * (1 / s);
            const double angle = 2 * std::atan2(s, off.w);
            const double k = std::min(STRONG * dt * dt, angle / (dot(axis, ease(a, axis)) + dot(axis, ease(b, axis)) + 1 / (STIFF * dt * dt)));
            spinBy(b.turn, ease(b, axis * k));
            spinBy(a.turn, ease(a, axis * -k));
        }
        for (int i = 1; i < PARTS; ++i) // Joints
        {
            Part &a = m_parts[above(i)], &b = m_parts[i];
            const int l = (i - 1) / 2;
            const Vec3 ra = turned(a.turn, (i & 1 ? Vec3{HIP_X[l], 0.5, HIP_Z[l]} : KNEE_ABOVE) - a.center);
            const Vec3 rb = turned(b.turn, (i & 1 ? HIP : KNEE_BELOW) - b.center);
            const Vec3 gap = a.at + ra - b.at - rb;
            const double far = length(gap);
            if (far < 1e-9)
                continue;
            const Vec3 n = gap * (1 / far), na = cross(ra, n), nb = cross(rb, n);
            const Vec3 by = n * (far / (a.lighter + b.lighter + dot(na, ease(a, na)) + dot(nb, ease(b, nb))));
            b.at = b.at + by * b.lighter;
            spinBy(b.turn, ease(b, cross(rb, by)));
            a.at = a.at - by * a.lighter;
            spinBy(a.turn, ease(a, cross(ra, by)) * -1);
        }
        for (int l = 0; l < 4; ++l)
            for (int c = 0; c < 4; ++c)
                pushApart(m_parts[2 + 2 * l], {c & 1 ? 3.0 : 0.0, 0, c & 2 ? 3.0 : 0.0}, dt, &m_touch[l]);
        if (upright() < 0.8 || height() < 7)
        {
            for (int c = 0; c < 8; ++c)
                pushApart(m_parts[0], {c & 1 ? 14.0 : 2.0, c & 4 ? 8.0 : 0.0, c & 2 ? 12.0 : 4.0}, dt, nullptr);
            for (int l = 0; l < 4; ++l)
                pushApart(m_parts[1 + 2 * l], {1.5, 0, 1.5}, dt, nullptr);
        }
        for (Part &p : m_parts)
        {
            p.speed = (p.at - p.oldAt) * (1 / dt);
            const Quat d = p.turn * back(p.oldTurn);
            p.spin = Vec3{d.x, d.y, d.z} * ((d.w < 0 ? -2 : 2) / dt);
        }
        for (int i = 1; i < PARTS; ++i) // Muscles also resist being moved
        {
            Part &a = m_parts[above(i)], &b = m_parts[i];
            const Vec3 off = b.spin - a.spin;
            const double fast = length(off);
            if (fast < 1e-9)
                continue;
            const Vec3 n = off * (1 / fast), by = n * (std::min(fast * DAMP * dt, fast) / (dot(n, ease(a, n)) + dot(n, ease(b, n))));
            a.spin = a.spin + ease(a, by);
            b.spin = b.spin - ease(b, by);
        }
    }
}
