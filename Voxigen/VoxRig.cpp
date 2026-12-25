#include "include/VoxRig.hpp"

#include <algorithm>

#include "include/VoxMaterial.hpp"

namespace voxigen
{
    namespace
    {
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

        constexpr double GRIP = 0.9;
    }

    Vec3 Rig::easily(const Part &p, Vec3 v) { return ease(p, v); }

    void Rig::weigh(int part, const VoxDag &voxels, double scale, double heaviest)
    {
        const Moments m = voxels.weigh([heaviest](Material material) { return std::min(densityOf(material), heaviest); });
        const auto c = m.center();
        Part &p = parts[part];
        p.center = {c[0] * scale, c[1] * scale, c[2] * scale};
        p.lighter = 1 / (m.mass * scale * scale * scale);
        p.inertia = m.inertia();
        for (double &i : p.inertia)
            i *= scale * scale * scale * scale * scale;
        p.ease = inverse(p.inertia);
    }
    void Rig::unbalance(int part, double heavier, Vec3 shift)
    {
        Part &p = parts[part];
        p.lighter /= heavier;
        for (double &i : p.inertia)
            i *= heavier;
        p.ease = inverse(p.inertia);
        p.center = p.center + shift;
        p.at = p.at + turned(p.turn, shift);
    }
    double Rig::mass() const
    {
        double sum = 0;
        for (const Part &p : parts)
            sum += 1 / p.lighter;
        return sum;
    }
    Vec3 Rig::center() const
    {
        Vec3 sum;
        for (const Part &p : parts)
            sum = sum + p.at * (1 / p.lighter);
        return sum * (1 / mass());
    }
    Vec3 Rig::speed() const
    {
        Vec3 sum;
        for (const Part &p : parts)
            sum = sum + p.speed * (1 / p.lighter);
        return sum * (1 / mass());
    }
    void Rig::assemble(Vec3 at, Quat turn)
    {
        parts[0].at = at;
        parts[0].turn = turn;
        for (auto *corners : {&feet, &rest})
            for (Corner &c : *corners)
                c.press = c.pressed = 0, c.holds = false;
        for (size_t i = 0; i < parts.size(); ++i)
        {
            Part &p = parts[i];
            p.speed = p.spin = {};
            if (i == 0)
                continue;
            const Part &a = parts[joints[i].above];
            p.turn = a.turn * joints[i].aim;
            p.at = a.at + turned(a.turn, joints[i].on - a.center) + turned(p.turn, p.center - joints[i].self);
        }
    }
    void Rig::push(int part, Vec3 speed, double above)
    {
        Part &p = parts[part];
        p.speed = p.speed + speed;
        p.spin = p.spin + ease(p, cross(Vec3{0, above, 0}, speed * (1 / p.lighter)));
    }
    void Rig::step(double frame, int substeps, bool lying)
    {
        for (Corner &c : feet)
            c.pressed = c.press, c.press = 0;
        for (int i = 0; i < substeps; ++i)
            substep(frame / substeps, lying);
        for (Corner &c : feet)
            c.press /= substeps;
    }

    // Moves a corner that has gone into the ground back out, and holds it there by friction
    void Rig::pushApart(Corner &c, double dt)
    {
        Part &p = parts[c.part];
        const Vec3 &corner = c.at;
        Vec3 r = turned(p.turn, corner - p.center);
        const Vec3 now = p.at + r;
        const double deep = ground(now.x, now.z) - now.y;
        if (deep <= 0)
        {
            c.holds = c.holds && deep > -0.06; // Rests are full of tiny hops
            return;
        }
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
        c.press += held / (dt * dt);
        // It holds on to the place where it touched down, and not only to where it was a moment ago,
        // or it would creep. Pulled harder than friction can hold, it slides, and holds on again there.
        if (!c.holds)
            c.hold = p.oldAt + turned(p.oldTurn, corner - p.center), c.holds = true;
        r = turned(p.turn, corner - p.center);
        Vec3 slid = p.at + r - c.hold;
        slid.y = 0;
        const double far = length(slid), most = GRIP * std::max(held, 0.5 * (held + c.pressed * dt * dt));
        if (far > 1e-9 && shove(slid * (-1 / far), most, far) >= most)
            c.hold = p.at + turned(p.turn, corner - p.center);
    }

    // Extended position-based dynamics: move everything as if it were loose, put right what that
    // broke, a little at a time, and take the speeds from where things ended up.
    void Rig::substep(double dt, bool lying)
    {
        for (Part &p : parts)
        {
            p.oldAt = p.at;
            p.oldTurn = p.turn;
            p.speed.y -= gravity * dt;
            p.at = p.at + p.speed * dt;
            const Vec3 own = turned(back(p.turn), p.spin);
            p.spin = p.spin + turned(p.turn, times(p.ease, cross(times(p.inertia, own), own))) * dt;
            spinBy(p.turn, p.spin * dt);
        }
        for (size_t i = 1; i < parts.size(); ++i) // Muscles
        {
            Part &a = parts[joints[i].above], &b = parts[i];
            Quat off = a.turn * joints[i].aim * back(b.turn);
            if (off.w < 0)
                off = {-off.w, -off.x, -off.y, -off.z};
            const Vec3 v{off.x, off.y, off.z};
            const double s = length(v);
            if (s < 1e-9)
                continue;
            const Vec3 axis = v * (1 / s);
            const double angle = 2 * std::atan2(s, off.w);
            const double k = std::min(joints[i].strong * dt * dt, angle / (dot(axis, ease(a, axis)) + dot(axis, ease(b, axis)) + 1 / (joints[i].stiff * dt * dt)));
            spinBy(b.turn, ease(b, axis * k));
            spinBy(a.turn, ease(a, axis * -k));
        }
        for (size_t i = 1; i < parts.size(); ++i) // Joints
        {
            Part &a = parts[joints[i].above], &b = parts[i];
            const Vec3 ra = turned(a.turn, joints[i].on - a.center), rb = turned(b.turn, joints[i].self - b.center);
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
        // Taking turns at who goes first, or those standing still would slowly be turned round
        m_odd = !m_odd;
        for (size_t i = 0; i < feet.size(); ++i)
            pushApart(feet[m_odd ? i : feet.size() - 1 - i], dt);
        if (lying)
            for (Corner &c : rest)
                pushApart(c, dt);
        for (Part &p : parts)
        {
            p.speed = (p.at - p.oldAt) * (1 / dt);
            const Quat d = p.turn * back(p.oldTurn);
            p.spin = Vec3{d.x, d.y, d.z} * ((d.w < 0 ? -2 : 2) / dt);
        }
        for (size_t i = 1; i < parts.size(); ++i) // Muscles also resist being moved
        {
            Part &a = parts[joints[i].above], &b = parts[i];
            const Vec3 off = b.spin - a.spin;
            const double fast = length(off);
            if (fast < 1e-9)
                continue;
            const Vec3 n = off * (1 / fast);
            const double loose = dot(n, ease(a, n)) + dot(n, ease(b, n));
            const Vec3 by = n * (std::min(fast * std::min(1.0, joints[i].damp * dt) / loose + std::min(fast * joints[i].drag, joints[i].strong) * dt, fast / loose));
            a.spin = a.spin + ease(a, by);
            b.spin = b.spin - ease(b, by);
        }
    }
}
