#include "include/VoxPerson.hpp"

#include <algorithm>

#include "include/VoxMaterial.hpp"
#include "include/VoxPersonNetwork.hpp"

namespace voxigen
{
    namespace
    {
        constexpr Vec3 X{1, 0, 0}, Y{0, 1, 0}, Z{0, 0, 1};
        constexpr double LEG = 10, ANKLE = 2, HIP_WIDE = 2.25, PI = 3.141592653589793;
        double smooth(double t) { return t <= 0 ? 0 : t >= 1 ? 1 : t * t * (3 - 2 * t); }
        double wrapped(double a) { return a - std::round(a / (2 * PI)) * 2 * PI; }
    }

    const BalanceNetwork &BalanceNetwork::learned()
    {
        static const BalanceNetwork network = []
        {
            static_assert(LEARNED_BALANCE.size() == SIZE + HABITS);
            BalanceNetwork n;
            std::copy_n(LEARNED_BALANCE.begin(), SIZE, n.weights.begin());
            std::copy_n(LEARNED_BALANCE.begin() + SIZE, HABITS, n.habits.begin());
            return n;
        }();
        return network;
    }

    VoxDag Person::growPart(int part, Look look)
    {
        const Material shirt = look == Manager ? Paper : look == Trucker ? SeedCube : look == Cowboy ? TopDark : BottomLight;
        const Material sleeve = look == Trucker ? static_cast<Material>(MiddleDark) : shirt, hair = look == Student ? TopDark : Hair;
        const Material trousers = look == Manager ? static_cast<Material>(Ink) : Denim;
        VoxDag tree{4};
        tree.build([&](uint32_t ux, uint32_t uy, uint32_t uz) -> Material
        {
            const int x = static_cast<int>(ux), y = static_cast<int>(uy), z = static_cast<int>(uz);
            switch (part)
            {
            case LeftFoot:
            case RightFoot:
                return x < 6 && y < 2 && z < 3 && !(y == 1 && x == 5) ? static_cast<Material>(y == 0 ? Ink : look == Student ? Cream : Chocolate) : 0u;
            case LeftShin:
            case RightShin:
            case LeftThigh:
            case RightThigh:
                return x < 3 && y < 5 && z < 3 ? trousers : 0u;
            case LeftArm:
            case RightArm: // The hand is at the bottom, and sleeves are short
                return x < 2 && y < 9 && z < 2 ? static_cast<Material>(y > 4 ? sleeve : Skin) : 0u;
            case Head:
                if (x < 7 && y < 7 && z < 7)
                {
                    const bool edge = (x == 0 || x == 6) && (z == 0 || z == 6);
                    if (edge)
                        return 0;
                    if (x > 0 && x < 6 && y > 0 && y < 6 && z > 0 && z < 6)
                        return Cream; // Heads are lighter than they look
                    if (x == 6 && (y == 3 || (y == 4 && look != Trucker)) && (z == 2 || z == 4))
                        return Ink;
                    if (y == 6 || (x == 0 && y > 1) || (x == 1 && y > 2))
                        return hair;
                    return Skin;
                }
                if (x == 7 && look == Manager && y == 1 && z > 0 && z < 6) // A proud moustache
                    return Hair;
                if (x == 7 && y == 2 && z == 3)
                    return Skin;
                if (look == Manager && y >= 7 && y < 9 && x > 0 && x < 6 && z > 1 && z < 5) // A paper hat
                    return y == 7 ? SeedCube : Cream;
                if (look == Trucker && ((y == 7 && x < 6 && z > 0 && z < 6) || (y == 6 && x > 6 && x < 9 && z > 0 && z < 6)))
                    return Matcha;
                if (look == Cowboy) // His hat is hollow, or he would be top-heavy and fall over
                {
                    const bool brim = y == 7 && x < 9 && z < 7 && !((x == 0 || x == 8) && (z == 0 || z == 6)) && (x < 2 || x > 4 || z < 2 || z > 4);
                    const bool side = (x == 1 || x == 5 || z == 1 || z == 5) && y < 10, top = y == 10 && z != 3, dent = y == 9 && z == 3;
                    if (brim || (x > 0 && x < 6 && z > 0 && z < 6 && y > 7 && (side || top || dent)))
                        return y == 8 ? Cream : MiddleLight;
                }
                if (look == Student && y == 7 && x < 5 && z > 0 && z < 6)
                    return TopLight;
                return 0;
            default:
                break;
            }
            // The trunk, wider in the manager
            const bool belly = look == Manager && x == 5 && y > 1 && y < 6 && z > 1 && z < 6;
            if (!(x < 5 && y < 10 && z < 8) && !belly)
                return 0;
            if (y < 2)
                return y == 1 && look != Student ? static_cast<Material>(Chocolate) : trousers;
            if (look == Manager && x >= 4 && y > 3 && (z == 3 || z == 4))
                return y == 9 ? static_cast<Material>(Paper) : static_cast<Material>(SeedCube); // His tie
            if (look == Trucker && (y + z) % 4 == 0)
                return MiddleDark;
            if (look == Cowboy && (z < 2 || z > 5 || x == 0)) // A waistcoat
                return Hair;
            if (look == Student && (y == 5 || y == 6))
                return Cream;
            return x > 0 && x < 4 && z > 0 && z < 7 ? static_cast<Material>(Skin) : shirt;
        });
        return tree;
    }

    Person::Person(std::function<double(double, double)> ground, Look look, const BalanceNetwork &network) : m_network(network)
    {
        m_rig.ground = std::move(ground);
        m_rig.gravity = GRAVITY;
        m_rig.parts.resize(PARTS);
        m_rig.joints.resize(PARTS);
        for (int i = 0; i < PARTS; ++i)
            m_rig.weigh(i, growPart(i, look));
        for (int l = 0; l < 2; ++l)
        {
            const int thigh = LeftThigh + 3 * l;
            const double z = 4 + (l ? HIP_WIDE : -HIP_WIDE);
            m_rig.joints[thigh] = {Trunk, {2.5, 0, z}, {1.5, 5, 1.5}, 900000, 6000000, 30};
            m_rig.joints[thigh + 1] = {thigh, {1.5, 0, 1.5}, {1.5, 5, 1.5}, 800000, 6000000, 30, {}, 40000};
            m_rig.joints[thigh + 2] = {thigh + 1, {1.5, 0, 1.5}, {2, 2, 1.5}, 380000, 4000000, 30, {}, 40000};
            m_rig.joints[LeftArm + l] = {Trunk, {2.5, 9, l ? 9.0 : -1.0}, {1, 8, 1}, 60000, 150000, 14};
            for (int c = 0; c < 4; ++c)
                m_rig.feet.push_back({thigh + 2, {c & 1 ? 6.0 : 0.0, 0, c & 2 ? 3.0 : 0.0}});
            m_rig.rest.push_back({thigh + 1, {3, 5, 1.5}});
            m_rig.rest.push_back({LeftArm + l, {1, 0, 1}});
        }
        m_rig.joints[Head] = {Trunk, {2.5, 10, 4}, {3, 0, 3.5}, 160000, 900000, 26};
        for (int c = 0; c < 8; ++c)
        {
            m_rig.rest.push_back({Trunk, {c & 1 ? 5.0 : 0.0, c & 4 ? 10.0 : 0.0, c & 2 ? 8.0 : 0.0}});
            m_rig.rest.push_back({Head, {c & 1 ? 7.0 : 0.0, c & 4 ? 7.0 : 0.0, c & 2 ? 7.0 : 0.0}});
        }
        place(0, 0, 0);
    }

    void Person::place(double x, double z, double way)
    {
        m_facing = way;
        m_going = m_turning = m_beat = m_shift = m_rested = m_arms = 0;
        m_stepping = false;
        m_press = {0.5, 0.5};
        m_planted = {way, way};
        m_along = m_across = {};
        for (Rig::Joint &j : m_rig.joints)
            j.aim = {};
        const Quat facing = about(Y, -way);
        m_rig.assemble(Vec3{x, m_rig.ground(x, z) + LEG + ANKLE, z} + turned(facing, m_rig.parts[Trunk].center - Vec3{2.5, 0, 4}), facing);
    }
    double Person::height() const { return m_rig.parts[Trunk].at.y - m_rig.ground(m_rig.parts[Trunk].at.x, m_rig.parts[Trunk].at.z); }
    double Person::way() const
    {
        const Vec3 f = turned(m_rig.parts[Trunk].turn, X);
        return std::atan2(f.z, f.x);
    }

    void Person::decide()
    {
        const auto habit = [&](int i, double first, double wide) { return first + wide * m_network.habits[i]; };
        const Rig::Part &trunk = m_rig.parts[Trunk];
        m_going += std::clamp(m_forward - m_going, -0.03, 0.03);
        m_turning += std::clamp(m_turn - m_turning, -0.05, 0.05);
        // The way they mean to face goes round a little ahead of them, never far
        const double actual = way();
        m_facing = actual + std::clamp(wrapped(m_facing + 2.0 * m_turning * FRAME - actual), -0.5, 0.5);
        const Quat facing = about(Y, -m_facing), home = back(facing);
        // A foot that carries stays as it was put down, and the hip turns over it
        std::array<Quat, 2> planted;
        for (int l = 0; l < 2; ++l)
        {
            const Vec3 toe = turned(m_rig.parts[LeftFoot + 3 * l].turn, X);
            if (m_press[l] < 0.1)
                m_planted[l] = std::atan2(toe.z, toe.x);
            planted[l] = about(Y, -m_planted[l]);
        }

        // What they feel, as seen from the way they face
        const Vec3 up = turned(home, turned(trunk.turn, Y)), spin = turned(home, trunk.spin);
        const Vec3 middle = m_rig.center(), speed = turned(home, m_rig.speed());
        std::array<Vec3, 2> foot; // Each ankle, next to the middle of their weight
        for (int l = 0; l < 2; ++l)
        {
            const Rig::Part &f = m_rig.parts[LeftFoot + 3 * l];
            foot[l] = turned(home, f.at + turned(f.turn, Vec3{3, 0, 1.5} - f.center) - middle);
        }
        const double wanted = PACE * m_going, tall = middle.y - m_rig.ground(middle.x, middle.z);
        const double swayTime = std::sqrt(std::max(4.0, tall) / GRAVITY); // How long a fall takes to get going

        // Where they would come to rest, if a foot were put there. Outside their feet means falling.
        const double catchX = (speed.x) * swayTime, catchZ = speed.z * swayTime;
        const double between = (foot[0].x + foot[1].x) / 2, spread = foot[1].z - foot[0].z;
        const bool tipping = catchX > std::max(foot[0].x, foot[1].x) + 2.2 || catchX < std::min(foot[0].x, foot[1].x) - 2.2
            || catchZ > foot[1].z + 1.2 || catchZ < foot[0].z - 1.2 || std::hypot(up.x, up.z) > 0.3;
        const bool untidy = std::abs(foot[0].x - foot[1].x) > 2.2 || spread < 3 || spread > 7 || std::abs(between) > 2.5
            || std::abs(wrapped(m_facing - actual)) > 0.3;
        const bool must = std::abs(m_going) > 0.05 || std::abs(m_turning) > 0.05 || tipping;
        if (!m_stepping && must)
        { // The first foot to go is the one with less weight on it, or the one on the side they fall to
            m_stepping = true;
            const int first = std::abs(catchZ) > 2.5 ? catchZ > 0 : m_press[0] > m_press[1];
            m_beat = first ? 0.5 : 0.0;
            for (int l = 0; l < 2; ++l)
                m_from[l] = std::atan2(foot[l].x, LEG), m_fromOut[l] = 0;
        }
        const double rate = habit(0, 1.2, 0.3);
        if (m_stepping)
        {
            const int before = m_beat >= 0.5;
            m_beat += rate * FRAME;
            if (m_beat >= 1)
                m_beat -= 1;
            const int now = m_beat >= 0.5;
            if (now != before)
            {
                if (!must && !untidy && std::hypot(speed.x, speed.z) < 4)
                    m_stepping = false, m_rested = 0;
                const Vec3 leg = turned(home, turned(m_rig.parts[LeftThigh + 3 * now].turn, Y));
                m_from[now] = std::atan2(-leg.x, leg.y);
                m_fromOut[now] = std::atan2(-leg.z, leg.y);
            }
        }
        const double walking = m_stepping ? 1 : 0;

        // Resting: most of the weight on one leg, until it has had enough
        if (!m_stepping && (m_rested += FRAME) > m_stay)
        {
            m_favourite = -m_favourite;
            m_rested = 0;
            m_stay = 3 + std::fmod(m_stay * 7.3 + 1.7, 5); // Never quite the same
        }
        m_shift += (m_favourite * (1 - walking) - m_shift) * (walking > 0 ? 0.15 : 0.03);
        m_arms += ((tipping ? 1 : 0) - m_arms) * (tipping ? 0.2 : 0.04);

        // The trunk's aim: upright, and leaning a little into the walk
        const double lean = habit(1, 0.06, 0.1) * m_going;
        const Quat upright_ = facing * about(Z, -lean);
        m_effort = 0;
        for (int l = 0; l < 2; ++l)
        {
            const int thigh = LeftThigh + 3 * l;
            const double side = l ? 1 : -1;
            const double u = 2 * std::fmod(m_beat + (l ? 0.5 : 0), 1.0); // 0 to 1 while this leg swings, 1 to 2 while it carries
            const bool swings = m_stepping && u < 1;
            const double favoured = m_favourite * side;

            std::array<double, 6> fix{};
            if (reflexes)
            {
                const Vec3 ankle = m_rig.parts[thigh + 2].at;
                const double here = m_rig.ground(middle.x, middle.z);
                const auto sight = [&](double far) { const Vec3 p = ankle + turned(facing, {far, 0, 0}); return (m_rig.ground(p.x, p.z) - here) / 2; };
                fix = m_network.think({up.x * 4, up.z * side * 4, spin.x * side / 3, spin.y * side / 3, spin.z / 3,
                                       speed.x / 15, speed.z * side / 10, (speed.x - wanted) / 10, foot[l].x / 5, foot[l].z * side / 5 - 0.5, foot[1 - l].x / 5, -foot[1 - l].z * side / 5 - 0.5,
                                       m_press[l], m_along[l], m_across[l] * side, m_press[1 - l],
                                       walking * std::sin(PI * u), walking * std::cos(PI * u), walking, m_going, m_turning * side, favoured * (1 - walking), (tall - 16) / 3,
                                       sight(0), sight(5), sight(10), std::sin(m_facing - actual) * 2 * side});
                for (double f : fix)
                    m_effort += std::abs(f) / 12;
            }

            Quat &hip = m_rig.joints[thigh].aim, &knee = m_rig.joints[thigh + 1].aim, &sole = m_rig.joints[thigh + 2].aim;
            if (!m_stepping)
            { // Both legs lean the same way, which carries the hips over one foot. The other leg goes slack.
                const double sway = habit(2, 0.17, 0.08) * m_shift, slack = std::max(0.0, -m_shift * side) * habit(3, 0.22, 0.1) + 0.05;
                const double out = sway - side * 0.02 + 0.15 * fix[1] * side, pitch = slack * 0.5 + 0.15 * fix[0];
                hip = about(X, out) * about(Z, pitch);
                knee = about(Z, -slack + 0.15 * fix[2] - 0.05);
                sole = about(Z, slack * 0.5 + 0.05 - 0.15 * fix[0] + 0.3 * fix[3]) * about(X, -out + 0.3 * fix[4] * side);
                continue;
            }
            if (swings)
            { // Towards the place that would catch them
                const double toX = habit(4, 0.55, 0.3) * speed.x * swayTime + habit(5, 0.25, 0.3) * (speed.x - wanted) * swayTime + habit(6, 0.0, 1.5) * m_going - 0.0;
                const double toZ = side * habit(7, 1.6, 1.0) + habit(8, 0.75, 0.4) * speed.z * swayTime;
                const double reach = std::clamp(toX / (LEG + 1), -0.75, 0.8), wide = std::clamp((toZ - side * 0.0) / (LEG + 1) - side * HIP_WIDE / (LEG + 1), -0.7, 0.7);
                const double t = smooth(u / habit(9, 0.75, 0.15)), lift = std::sin(PI * std::min(1.0, u / 0.9));
                const double bend = habit(10, 1.25, 0.4) * lift + 0.08 + 0.35 * fix[2];
                const double pitch = m_from[l] + (reach - m_from[l]) * t + 0.5 * std::max(0.0, bend) + 0.4 * fix[0];
                const double out = m_fromOut[l] + (wide - m_fromOut[l]) * t + 0.3 * fix[1] * side;
                const Quat leg = facing * about(X, -out) * about(Z, pitch);
                hip = back(trunk.turn) * leg;
                knee = about(Z, -std::max(0.0, bend));
                sole = back(m_rig.parts[thigh + 1].turn) * facing * about(Z, 0.12 * lift + 0.3 * fix[3]) * about(X, 0.2 * fix[4]);
            }
            else
            { // The leg that carries holds the trunk up, pushing against the ground
                const double push = smooth((u - 1.55) / 0.45) * habit(11, 0.25, 0.3) * std::abs(m_going);
                const Quat trunkAim = upright_ * about(Z, 0.3 * fix[0]) * about(X, 0.3 * fix[1] * side);
                hip = back(trunkAim) * m_rig.parts[thigh].turn;
                knee = about(Z, -habit(12, 0.1, 0.15) + 0.25 * fix[2]);
                // The sole rests flat. Pressing its front or its edge moves where the weight is.
                const double along = std::clamp(habit(13, 0.10, 0.15) * (foot[l].x + 0.5 - catchX) / 3 + 0.25 * fix[3], -0.35, 0.35);
                const double across = std::clamp(habit(14, 0.10, 0.15) * (catchZ - foot[l].z) / 2 + 0.25 * fix[4] * side, -0.3, 0.3);
                sole = back(m_rig.parts[thigh + 1].turn) * planted[l] * about(Z, along - push) * about(X, across);
            }
        }

        // Arms swing against the legs, and go out when falling. The head stays level.
        const double swing = walking * habit(15, 0.5, 0.3) * m_going * std::cos(2 * PI * m_beat);
        for (int l = 0; l < 2; ++l)
        {
            const double side = l ? 1 : -1;
            m_rig.joints[LeftArm + l].aim = about(X, -side * (0.08 + 0.9 * m_arms)) * about(Z, side * swing + 0.05);
        }
        m_looking += std::clamp(m_look - m_looking, -0.05, 0.05);
        Quat level = back(trunk.turn) * about(Y, -(actual + m_looking));
        if (level.w < 0)
            level = {-level.w, -level.x, -level.y, -level.z};
        m_rig.joints[Head].aim = level.w > 0.8 ? level : Quat{};
    }

    void Person::step()
    {
        decide();
        m_rig.step(FRAME, 12, upright() < 0.75 || height() < 14);
        const double weight = m_rig.mass() * GRAVITY;
        for (int l = 0; l < 2; ++l)
        {
            const Rig::Corner *c = &m_rig.feet[4 * l];
            const double sum = c[0].press + c[1].press + c[2].press + c[3].press, soft = 0.4;
            m_press[l] += (std::min(2.5, sum / weight) - m_press[l]) * soft;
            m_along[l] += ((sum > 0 ? (c[1].press + c[3].press - c[0].press - c[2].press) / sum : 0) - m_along[l]) * soft;
            m_across[l] += ((sum > 0 ? (c[2].press + c[3].press - c[0].press - c[1].press) / sum : 0) - m_across[l]) * soft;
        }
    }
}
