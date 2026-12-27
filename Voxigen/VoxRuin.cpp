#include "include/VoxRuin.hpp"
#include "include/VoxMaterial.hpp"
#include "include/VoxShell.hpp"

#include <algorithm>
#include <cmath>
#include <deque>
#include <random>

namespace voxigen
{
    static constexpr double PULL = 140; // As for people

    double Ruin::strongOf(Material material)
    {
        switch (material)
        {
        case Glass: return 6;
        case Paper: case Icing: case Cream: case TopLight: case Canvas: return 12;
        case Brick: case Stone: case Plate: case Chocolate: return 22;
        case Steel: case Iron: case Brass: case Bronze: return 90;
        default: return 34; // Wood, mostly
        }
    }

    Ruin::Ruin(Recipe &place, double lift) : m_place(place), m_lift(lift), m_side(4 * place.fine())
    {
        m_wide = (static_cast<int>(place.size()) + m_side - 1) / m_side, m_tall = (static_cast<int>(place.tall()) + m_side - 1) / m_side;
        const auto &v = place.view();
        m_floor = std::max(1, place.floor(v[0], v[2]));
    }

    const Ruin::Cell &Ruin::cell(uint32_t which)
    {
        const auto [found, fresh] = m_cells.try_emplace(which);
        Cell &c = found->second;
        if (!fresh) return c;
        const int s = m_side, x0 = static_cast<int>(which) % m_wide * s, y0 = static_cast<int>(which) / m_wide % m_tall * s, z0 = static_cast<int>(which) / m_wide / m_tall * s;
        const auto n = static_cast<uint32_t>(m_place.size());
        std::vector<Material> all(static_cast<size_t>(s * s * s));
        bool any = false;
        for (int z = 0, i = 0; z < s; ++z)
            for (int y = 0; y < s; ++y)
                for (int x = 0; x < s; ++x, ++i)
                    if (static_cast<uint32_t>(x0 + x) < n && static_cast<uint32_t>(z0 + z) < n)
                        any |= (all[static_cast<size_t>(i)] = m_place.get(static_cast<uint32_t>(x0 + x), static_cast<uint32_t>(y0 + y), static_cast<uint32_t>(z0 + z))) != 0;
        if (!any) return c;
        c.block.assign(all.size(), 0);
        const double size = 1.0 / (m_place.fine() * m_place.fine() * m_place.fine());
        std::vector<int> open;
        for (int i = 0; i < s * s * s; ++i)
        {
            if (!all[static_cast<size_t>(i)] || c.block[static_cast<size_t>(i)] || c.weight.size() > 250) continue;
            const auto id = static_cast<uint8_t>(c.weight.size() + 1);
            double weight = 0;
            Vec3 middle;
            int count = 0;
            bool ground = false;
            open = {i}, c.block[static_cast<size_t>(i)] = id;
            while (!open.empty())
            {
                const int at = open.back(), x = at % s, y = at / s % s, z = at / s / s;
                open.pop_back();
                weight += densityOf(all[static_cast<size_t>(at)]) * size, middle = middle + Vec3{x + 0.5, y + 0.5, z + 0.5}, ++count;
                ground |= y0 + y < m_floor;
                const auto go = [&](int to) { if (all[static_cast<size_t>(to)] && !c.block[static_cast<size_t>(to)]) c.block[static_cast<size_t>(to)] = id, open.push_back(to); };
                if (x) go(at - 1);
                if (x + 1 < s) go(at + 1);
                if (y) go(at - s);
                if (y + 1 < s) go(at + s);
                if (z) go(at - s * s);
                if (z + 1 < s) go(at + s * s);
            }
            c.weight.push_back(weight), c.ground.push_back(ground), c.middle.push_back(Vec3{static_cast<double>(x0), static_cast<double>(y0), static_cast<double>(z0)} + middle * (1.0 / count));
        }
        return c;
    }
    void Ruin::put(int x, int y, int z, Material material)
    {
        m_place.put(x, y, z, material);
        const uint32_t which = static_cast<uint32_t>((z / m_side * m_tall + y / m_side) * m_wide + x / m_side);
        m_cells.erase(which);
        if (m_todo.empty() || m_todo.back() != which) m_todo.push_back(which);
        m_where = {std::min(m_where[0], x), std::min(m_where[1], z), std::max(m_where[2], x), std::max(m_where[3], z)};
    }
    bool Ruin::changed(std::array<int, 4> &where)
    {
        if (m_where[2] < 0) return false;
        where = m_where, m_where = {1 << 30, 1 << 30, -1, -1};
        return true;
    }

    // All that hangs together with what is in or beside these cells, up to the ground
    Ruin::Graph Ruin::around(const std::vector<uint32_t> &from)
    {
        Graph g;
        std::unordered_map<uint64_t, int> known;
        std::deque<int> open;
        const auto node = [&](uint32_t which, uint8_t block)
        {
            const auto [at, fresh] = known.try_emplace(static_cast<uint64_t>(which) << 8 | block, static_cast<int>(g.blocks.size()));
            if (fresh)
            {
                const Cell &c = this->cell(which);
                const size_t i = block - 1u;
                g.blocks.emplace_back(which, block), g.weight.push_back(c.weight[i]), g.middle.push_back(c.middle[i]), g.ground.push_back(c.ground[i]);
                open.push_back(at->second);
            }
            return at->second;
        };
        const int s = m_side, across = m_wide, up = m_wide * m_tall;
        for (uint32_t w : from)
        {
            const int x = static_cast<int>(w) % across, y = static_cast<int>(w) / across % m_tall, z = static_cast<int>(w) / up;
            for (int k = std::max(0, z - 1); k <= std::min(m_wide - 1, z + 1); ++k)
                for (int j = std::max(0, y - 1); j <= std::min(m_tall - 1, y + 1); ++j)
                    for (int i = std::max(0, x - 1); i <= std::min(m_wide - 1, x + 1); ++i)
                    {
                        const auto which = static_cast<uint32_t>((k * m_tall + j) * across + i);
                        const size_t many = this->cell(which).weight.size();
                        for (size_t b = 0; b < many; ++b) node(which, static_cast<uint8_t>(b + 1));
                    }
        }
        std::vector<std::array<double, 2>> touch(256);
        std::vector<uint8_t> seen;
        while (!open.empty() && g.blocks.size() < 60000)
        {
            const int a = open.front();
            open.pop_front();
            if (g.ground[static_cast<size_t>(a)]) continue; // The ground holds itself
            const auto [which, block] = g.blocks[static_cast<size_t>(a)];
            const int at[3]{static_cast<int>(which) % across, static_cast<int>(which) / across % m_tall, static_cast<int>(which) / up}, most[3]{m_wide, m_tall, m_wide}, jump[3]{1, across, up};
            for (int d = 0; d < 6; ++d)
            {
                const int way = d / 2, side = d % 2 ? 1 : -1;
                if (at[way] + side < 0 || at[way] + side >= most[way]) continue;
                const auto other = static_cast<uint32_t>(static_cast<int>(which) + side * jump[way]);
                const Cell &q = this->cell(other);
                if (q.block.empty()) continue;
                const Cell &p = this->cell(which);
                const uint64_t key = static_cast<uint64_t>(std::min(which, other)) * 3 + static_cast<uint64_t>(way);
                if (m_cracks.contains(key)) continue;
                const int one = way == 0 ? 1 : way == 1 ? s : s * s, u = way == 0 ? s : 1, v = way == 2 ? s : s * s;
                const int mine = side > 0 ? (s - 1) * one : 0, theirs = side > 0 ? 0 : (s - 1) * one;
                seen.clear();
                for (int j = 0; j < s; ++j)
                    for (int i = 0; i < s; ++i)
                    {
                        const int in = i * u + j * v;
                        if (p.block[static_cast<size_t>(mine + in)] != block) continue;
                        const uint8_t b = q.block[static_cast<size_t>(theirs + in)];
                        if (!b) continue;
                        if (touch[b][0] == 0) seen.push_back(b);
                        const int c = mine + in, x = c % s + at[0] * s, y = c / s % s + at[1] * s, z = c / s / s + at[2] * s;
                        const Material m = m_place.get(static_cast<uint32_t>(x), static_cast<uint32_t>(y), static_cast<uint32_t>(z)), o = m_place.get(static_cast<uint32_t>(x + (way == 0) * side), static_cast<uint32_t>(y + (way == 1) * side), static_cast<uint32_t>(z + (way == 2) * side));
                        touch[b][0] += 1, touch[b][1] += std::min(strongOf(m) * densityOf(m), strongOf(o) * densityOf(o));
                    }
                const double face = 1.0 / (m_place.fine() * m_place.fine());
                for (uint8_t b : seen)
                {
                    const int c = node(other, b);
                    if (c > a || g.ground[static_cast<size_t>(c)]) g.links.push_back({a, c, touch[b][0] * face, touch[b][1] * face, way, key});
                    touch[b] = {};
                }
            }
        }
        // Those that were opened later have been seen from both sides: keep one of each
        std::sort(g.links.begin(), g.links.end(), [](const Link &a, const Link &b) { return std::pair{std::min(a.a, a.b), std::max(a.a, a.b)} < std::pair{std::min(b.a, b.b), std::max(b.a, b.b)}; });
        g.links.erase(std::unique(g.links.begin(), g.links.end(), [](const Link &a, const Link &b) { return a.key == b.key && std::min(a.a, a.b) == std::min(b.a, b.b) && std::max(a.a, a.b) == std::max(b.a, b.b); }), g.links.end());
        return g;
    }

    // Which of them hang together, and whether anything of each is on the ground
    std::vector<int> Ruin::parts(const Graph &g, std::vector<char> &held)
    {
        std::vector<int> up(g.blocks.size());
        for (size_t i = 0; i < up.size(); ++i) up[i] = static_cast<int>(i);
        const auto top = [&](int i) { while (up[static_cast<size_t>(i)] != i) i = up[static_cast<size_t>(i)] = up[static_cast<size_t>(up[static_cast<size_t>(i)])]; return i; };
        for (const Link &l : g.links) up[static_cast<size_t>(top(l.a))] = top(l.b);
        held.assign(up.size(), 0);
        for (size_t i = 0; i < up.size(); ++i) up[i] = top(static_cast<int>(i)), held[static_cast<size_t>(up[i])] |= g.ground[i];
        return up;
    }

    // How far each block sinks until all of its weight is carried on. What goes through a link is how much further one end sinks.
    Ruin::Sinking::Sinking(const Graph &g, int side) : stiff(g.links.size()), all(g.blocks.size(), 1e-9), x(all.size()), r(all.size()), p(all.size()), q(all.size()), z(all.size())
    {
        for (size_t l = 0; l < g.links.size(); ++l)
        {
            const Link &k = g.links[l];
            stiff[l] = k.area * (k.way == 1 ? 1.0 : 0.4) / std::max(0.3, length(g.middle[static_cast<size_t>(k.a)] - g.middle[static_cast<size_t>(k.b)]) / side);
            all[static_cast<size_t>(k.a)] += stiff[l], all[static_cast<size_t>(k.b)] += stiff[l];
        }
        for (size_t i = 0; i < all.size(); ++i)
        {
            r[i] = g.ground[i] ? 0 : g.weight[i];
            z[i] = r[i] / all[i], p[i] = z[i], much += r[i] * z[i];
        }
        enough = much * 1e-5; // Within a third of a percent
    }
    bool Ruin::Sinking::on(Graph &g, int rounds) // Conjugate gradients
    {
        const size_t n = all.size();
        for (; rounds > 0 && done < 1500 && much > enough; --rounds, ++done)
        {
            std::fill(q.begin(), q.end(), 0.0);
            for (size_t l = 0; l < g.links.size(); ++l)
            {
                const auto a = static_cast<size_t>(g.links[l].a), b = static_cast<size_t>(g.links[l].b);
                const double f = stiff[l] * (p[a] - p[b]);
                q[a] += f, q[b] -= f;
            }
            double by = 0;
            for (size_t i = 0; i < n; ++i) if (g.ground[i]) q[i] = 0; else by += p[i] * q[i];
            if (by <= 0) { done = 1500; break; }
            const double k = much / by, was = much;
            much = 0;
            for (size_t i = 0; i < n; ++i)
            {
                if (g.ground[i]) continue;
                x[i] += k * p[i], r[i] -= k * q[i], z[i] = r[i] / all[i], much += r[i] * z[i];
            }
            const double more = much / was;
            for (size_t i = 0; i < n; ++i) if (!g.ground[i]) p[i] = z[i] + more * p[i];
        }
        if (done < 1500 && much > enough) return false;
        for (size_t l = 0; l < g.links.size(); ++l) g.links[l].flow = stiff[l] * (x[static_cast<size_t>(g.links[l].a)] - x[static_cast<size_t>(g.links[l].b)]);
        return true;
    }
    void Ruin::solve(Graph &g) { Sinking{g, m_side}.on(g, 1 << 30); }
    // Pressed together, things hold four times as much as when they are torn apart or sheared off
    static double holds(double strong, bool pressed) { return pressed ? strong * 4 : strong; }
    void Ruin::remember(const Graph &g)
    {
        for (const Link &l : g.links)
        {
            m_used.try_emplace(l.key * 256 + (g.blocks[static_cast<size_t>(l.a)].second ^ g.blocks[static_cast<size_t>(l.b)].second), std::abs(l.flow));
        }
    }
    static bool pressed(double flow, double under, double over) { return (flow > 0) == (over > under); } // a is over b, and sinks further
    double Ruin::strained(std::array<int, 3> voxel)
    {
        Graph g = this->around({static_cast<uint32_t>((voxel[2] / m_side * m_tall + voxel[1] / m_side) * m_wide + voxel[0] / m_side)});
        this->solve(g);
        double most = 0;
        for (const Link &l : g.links) most = std::max(most, std::abs(l.flow) / m_firm / holds(l.holds, l.way == 1 && pressed(l.flow, g.middle[static_cast<size_t>(l.b)].y, g.middle[static_cast<size_t>(l.a)].y)));
        return most;
    }

    // One look at all that is different. What has no way to the ground falls at once.
    void Ruin::look()
    {
        std::vector<uint32_t> todo;
        todo.swap(m_todo);
        std::sort(todo.begin(), todo.end()), todo.erase(std::unique(todo.begin(), todo.end()), todo.end());
        m_graph = this->around(todo);
        Graph &g = m_graph;
        std::vector<char> held;
        const std::vector<int> part = parts(g, held);
        std::map<int, std::vector<std::pair<uint32_t, uint8_t>>> gone;
        for (size_t i = 0; i < part.size(); ++i)
            if (!held[static_cast<size_t>(part[i])]) gone[part[i]].push_back(g.blocks[i]), g.ground[i] = 1; // It isn't there any more, so it weighs on nobody
        std::erase_if(g.links, [&](const Link &l) { return !held[static_cast<size_t>(part[static_cast<size_t>(l.a)])]; });
        for (const auto &[which, blocks] : gone) this->fall(blocks, {});
        m_todo.clear(); // What fell left nothing to look at
        m_sinking = std::make_unique<Sinking>(g, m_side);
    }
    // What has to hold too much cracks: the worst first. Then the others may hold, or not.
    void Ruin::crack()
    {
        const Graph &g = m_graph;
        double worst = 0;
        std::vector<double> how(g.links.size());
        for (size_t i = 0; i < g.links.size(); ++i)
        {
            const Link &l = g.links[i];
            const auto [a, one] = g.blocks[static_cast<size_t>(l.a)];
            const auto [b, two] = g.blocks[static_cast<size_t>(l.b)];
            const auto was = m_used.find(l.key * 256 + (one ^ two));
            double most = m_firm * holds(l.holds, l.way == 1 && pressed(l.flow, g.middle[static_cast<size_t>(l.b)].y, g.middle[static_cast<size_t>(l.a)].y));
            if (was != m_used.end()) most = std::max(most, was->second * 1.5);
            if (m_rubble.contains(a) || m_rubble.contains(b)) most *= 20; // It lies there because that holds it
            how[i] = std::abs(l.flow) / std::max(1e-9, most), worst = std::max(worst, how[i]);
        }
        m_rounds = worst > 1 ? m_rounds + 1 : 0;
        if (worst > 1)
            for (size_t i = 0; i < g.links.size(); ++i)
                if (how[i] > std::max(1.0, worst * (m_rounds > 25 ? 0.3 : 0.6))) m_cracks.insert(g.links[i].key), m_todo.push_back(g.blocks[static_cast<size_t>(g.links[i].a)].first);
        m_sinking.reset();
    }

    bool Ruin::solid(Vec3 at) const
    {
        const double f = m_place.fine();
        const int x = static_cast<int>(std::floor(at.x * f)), y = static_cast<int>(std::floor((at.y - m_lift) * f)), z = static_cast<int>(std::floor(at.z * f)), n = static_cast<int>(m_place.size());
        if (y < 0) return true;
        if (x < 0 || z < 0 || x >= n || z >= n) return y < m_floor;
        return y < static_cast<int>(m_place.tall()) && m_place.get(static_cast<uint32_t>(x), static_cast<uint32_t>(y), static_cast<uint32_t>(z));
    }

    // Large things don't come down in one piece: they are divided where that takes the least
    void Ruin::fall(const std::vector<std::pair<uint32_t, uint8_t>> &blocks, Vec3 speed)
    {
        const int s = m_side;
        const size_t many = std::min<size_t>(12, 1 + blocks.size() / 45);
        std::vector<Vec3> seeds;
        std::vector<double> far(blocks.size(), 1e18);
        std::vector<int> own(blocks.size(), 0);
        std::vector<Vec3> at(blocks.size());
        for (size_t i = 0; i < blocks.size(); ++i) at[i] = this->cell(blocks[i].first).middle[blocks[i].second - 1u];
        size_t next = blocks.size() / 3;
        for (size_t k = 0; k < many; ++k) // Each as far from the others as it can be
        {
            const Vec3 seed = at[next];
            for (size_t i = 0; i < blocks.size(); ++i)
                if (const Vec3 d = at[i] - seed; dot(d, d) < far[i]) far[i] = dot(d, d), own[i] = static_cast<int>(k);
            next = static_cast<size_t>(std::max_element(far.begin(), far.end()) - far.begin());
        }
        std::vector<std::vector<std::array<int, 4>>> all(many);
        for (size_t i = 0; i < blocks.size(); ++i)
        {
            const auto [which, block] = blocks[i];
            const int x0 = static_cast<int>(which) % m_wide * s, y0 = static_cast<int>(which) / m_wide % m_tall * s, z0 = static_cast<int>(which) / m_wide / m_tall * s;
            const Cell &c = this->cell(which);
            for (int v = 0; v < s * s * s; ++v)
                if (c.block[static_cast<size_t>(v)] == block)
                    all[static_cast<size_t>(own[i])].push_back({x0 + v % s, y0 + v / s % s, z0 + v / s / s, 0});
        }
        for (auto &voxels : all)
            for (auto &v : voxels) v[3] = static_cast<int>(m_place.get(static_cast<uint32_t>(v[0]), static_cast<uint32_t>(v[1]), static_cast<uint32_t>(v[2])));
        for (const auto &voxels : all)
            for (const auto &v : voxels) this->put(v[0], v[1], v[2], 0);
        for (const auto &voxels : all) this->loose(voxels, speed, 1.5);
    }

    void Ruin::loose(const std::vector<std::array<int, 4>> &voxels, Vec3 speed, double spread)
    {
        const int f = m_place.fine();
        if (static_cast<int>(voxels.size()) < 5 * f * f * f) return; // Dust
        std::array<int, 3> from{1 << 30, 1 << 30, 1 << 30}, to{};
        for (const auto &v : voxels)
            for (size_t d = 0; d < 3; ++d) from[d] = std::min(from[d], v[d]), to[d] = std::max(to[d], v[d] + 1);
        const int wide = std::max({to[0] - from[0], to[1] - from[1], to[2] - from[2]});
        uint32_t levels = 2;
        while (1 << levels < wide) ++levels;
        if (levels > 8) return;
        const auto n = static_cast<size_t>(1) << levels;
        std::vector<uint8_t> grid(n * n * n);
        for (const auto &v : voxels) grid[(static_cast<size_t>(v[2] - from[2]) * n + static_cast<size_t>(v[1] - from[1])) * n + static_cast<size_t>(v[0] - from[0])] = static_cast<uint8_t>(v[3]);
        auto piece = std::make_unique<Piece>();
        piece->tree = VoxDag{levels};
        piece->tree.buildIn({0, 0, 0}, {to[0] - from[0], to[1] - from[1], to[2] - from[2]}, [&](uint32_t x, uint32_t y, uint32_t z) -> Material { return grid[(z * n + y) * n + x]; });
        piece->id = ++m_ids, piece->voxels = voxels.size();
        piece->rig = std::make_unique<Rig>();
        Rig &r = *piece->rig;
        r.parts.resize(1), r.joints.resize(1);
        r.weigh(0, piece->tree, 1.0 / f);
        // Something as thin as a wall would be too hard to turn gently
        const double least = 0.5 / r.parts[0].lighter;
        for (size_t a = 0; a < 3; ++a) r.parts[0].inertia[a] += least;
        r.unbalance(0, 1, {});
        r.shells = {Shell::of(piece->tree, 1.0 / f, 24)};
        if (!r.shells[0]) return;
        std::minstd_rand random{static_cast<uint32_t>(piece->id) * 977u + 3u};
        const auto some = [&] { return (static_cast<double>(random() % 2001) / 1000 - 1) * spread; };
        r.parts[0].at = r.parts[0].oldAt = Vec3{static_cast<double>(from[0]), static_cast<double>(from[1]), static_cast<double>(from[2])} * (1.0 / f) + Vec3{0, m_lift, 0} + r.parts[0].center;
        r.parts[0].speed = speed + Vec3{some(), some() * 0.3, some()}, r.parts[0].spin = Vec3{some(), some(), some()} * 0.15;
        r.reach = r.shells[0]->reach + length(r.shells[0]->middle - r.parts[0].center) + 0.5;
        r.gravity = PULL * m_place.gravity() / 100.0;
        r.ground = [](double, double) { return -1e6; };
        r.solid = [this](Vec3 at) { return this->solid(at); };
        r.grain = 1.0 / f, r.walled = true;
        m_pieces.push_back(std::move(piece));
        while (m_pieces.size() > MOST)
            m_pieces.erase(std::min_element(m_pieces.begin(), m_pieces.end(), [](const auto &a, const auto &b) { return (a->ball ? 1u << 30 : a->voxels) < (b->ball ? 1u << 30 : b->voxels); }));
    }

    bool Ruin::hit(Vec3 at, double radius, Vec3 way)
    {
        const double f = m_place.fine(), r = radius * f;
        const Vec3 c{at.x * f, (at.y - m_lift) * f, at.z * f};
        const int n = static_cast<int>(m_place.size()), t = static_cast<int>(m_place.tall());
        const auto each = [&](auto what)
        {
            for (int z = std::max(0, static_cast<int>(c.z - r)); z <= std::min(n - 1, static_cast<int>(c.z + r)); ++z)
                for (int y = std::max(m_floor, static_cast<int>(c.y - r)); y <= std::min(t - 1, static_cast<int>(c.y + r)); ++y)
                    for (int x = std::max(0, static_cast<int>(c.x - r)); x <= std::min(n - 1, static_cast<int>(c.x + r)); ++x)
                        if (const Material m = m_place.get(static_cast<uint32_t>(x), static_cast<uint32_t>(y), static_cast<uint32_t>(z)))
                        {
                            const double far = length(Vec3{x + 0.5, y + 0.5, z + 0.5} - c), rough = 0.85 + 0.3 * static_cast<double>((static_cast<uint32_t>(x / 2 * 73856093) ^ static_cast<uint32_t>(y / 2 * 19349663) ^ static_cast<uint32_t>(z / 2 * 83492791)) % 101) / 100;
                            if (far * rough < r * std::clamp(std::cbrt(34 / strongOf(m) / densityOf(m)), 0.35, 1.2)) what(x, y, z, m);
                        }
        };
        std::vector<std::array<int, 4>> out;
        each([&](int x, int y, int z, Material m) { out.push_back({x, y, z, static_cast<int>(m)}); });
        if (out.empty()) return false;
        { // What it holds as it is now, it can always hold
            std::vector<uint32_t> near;
            for (const auto &v : out)
                if (const auto w = static_cast<uint32_t>((v[2] / m_side * m_tall + v[1] / m_side) * m_wide + v[0] / m_side); near.empty() || near.back() != w) near.push_back(w);
            std::sort(near.begin(), near.end()), near.erase(std::unique(near.begin(), near.end()), near.end());
            if (std::any_of(near.begin(), near.end(), [&](uint32_t w) { return !m_known.contains(w); }))
            {
            Graph g = this->around(near);
            this->solve(g), this->remember(g);
            for (const auto &[w, block] : g.blocks) m_known.insert(w);
            if (m_cracks.empty() && !g.links.empty())
            {
                std::vector<double> how;
                for (const Link &l : g.links) how.push_back(std::abs(l.flow) / holds(l.holds, l.way == 1 && pressed(l.flow, g.middle[static_cast<size_t>(l.b)].y, g.middle[static_cast<size_t>(l.a)].y)));
                const auto most = how.begin() + static_cast<std::ptrdiff_t>(how.size() * 90 / 100);
                std::nth_element(how.begin(), most, how.end());
                m_firm = std::max(m_firm, *most / 0.4);
            }
            }
        }
        for (const auto &v : out) this->put(v[0], v[1], v[2], 0);
        // A few splinters fly on
        std::array<std::vector<std::array<int, 4>>, 4> bits;
        for (const auto &v : out)
            if (length(Vec3{v[0] + 0.5, v[1] + 0.5, v[2] + 0.5} - c) < r * 0.62) // The rest is dust, or they would fit back into the hole
                bits[static_cast<size_t>((v[1] + 0.5 > c.y) * 2 + (std::abs(way.x) > std::abs(way.z) ? v[2] + 0.5 > c.z : v[0] + 0.5 > c.x))].push_back(v);
        for (const auto &b : bits) this->loose(b, way, 9);
        m_wait = 0, m_rounds = 0;
        return true;
    }

    void Ruin::ball(Vec3 from, Vec3 speed)
    {
        const int f = m_place.fine(), wide = 5 * f;
        std::vector<std::array<int, 4>> voxels;
        for (int z = 0; z < wide; ++z)
            for (int y = 0; y < wide; ++y)
                for (int x = 0; x < wide; ++x)
                    if (length(Vec3{x + 0.5 - wide / 2.0, y + 0.5 - wide / 2.0, z + 0.5 - wide / 2.0}) < wide / 2.0) voxels.push_back({x, y, z, Iron});
        const size_t was = static_cast<size_t>(m_ids);
        this->loose(voxels, speed, 0);
        if (static_cast<size_t>(m_ids) == was || m_pieces.empty()) return;
        Piece &p = *m_pieces.back();
        p.ball = true, p.rig->parts[0].at = p.rig->parts[0].oldAt = from;
        p.rig->unbalance(0, 4, {}); // Solid iron
    }

    // It has come to rest, and is part of the place from now on
    void Ruin::rest(Piece &p)
    {
        const double f = m_place.fine();
        const Rig::Part &part = p.rig->parts[0];
        const Shell &s = *p.rig->shells[0];
        const Vec3 middle = part.at + turned(part.turn, s.middle - part.center);
        const int n = static_cast<int>(m_place.size()), t = static_cast<int>(m_place.tall()), side = static_cast<int>(p.tree.size());
        const auto low = [&](double v) { return std::max(0, static_cast<int>(std::floor((v - s.reach) * f))); };
        const auto high = [&](double v, int most) { return std::min(most - 1, static_cast<int>(std::ceil((v + s.reach) * f))); };
        const Quat home = back(part.turn);
        const auto axis = [&](Vec3 d) { return turned(home, d) ; };
        const Vec3 dx = axis({1, 0, 0}), start = turned(home, Vec3{} - part.at) * f + part.center * f;
        std::vector<uint32_t> todo;
        todo.swap(m_todo);
        for (int z = low(middle.z); z <= high(middle.z, n); ++z)
            for (int y = low(middle.y - m_lift); y <= high(middle.y - m_lift, t); ++y)
            {
                Vec3 q = start + turned(home, Vec3{0.5, y + 0.5 + m_lift * f, z + 0.5});
                const int x0 = low(middle.x);
                q = q + dx * x0;
                for (int x = x0; x <= high(middle.x, n); ++x, q = q + dx)
                {
                    const int a = static_cast<int>(std::floor(q.x)), b = static_cast<int>(std::floor(q.y)), c = static_cast<int>(std::floor(q.z));
                    if (a < 0 || b < 0 || c < 0 || a >= side || b >= side || c >= side) continue;
                    if (const Material m = p.tree.get(static_cast<uint32_t>(a), static_cast<uint32_t>(b), static_cast<uint32_t>(c)); m && !m_place.get(static_cast<uint32_t>(x), static_cast<uint32_t>(y), static_cast<uint32_t>(z)))
                        this->put(x, y, z, m);
                }
            }
        // Whatever is under it has more to carry now
        std::vector<uint32_t> fresh;
        fresh.swap(m_todo);
        for (uint32_t w : fresh)
        {
            m_rubble.insert(w);
            for (uint64_t way = 0; way < 3; ++way) m_cracks.erase(static_cast<uint64_t>(w) * 3 + way);
        }
        m_todo = std::move(todo);
        m_todo.insert(m_todo.end(), fresh.begin(), fresh.end());
    }

    void Ruin::step(const std::vector<const Rig *> &others, const std::vector<Rig::Post> &posts)
    {
        constexpr double FRAME = 1.0 / 60;
        // It can be seen coming down bit by bit, and a large house is thought about over a few frames
        if (m_sinking) { if (m_sinking->on(m_graph, std::max(12, static_cast<int>(400000 / (m_graph.links.size() + 1))))) this->crack(), m_wait = 4; }
        else if (!m_todo.empty() && --m_wait <= 0) this->look();
        if (m_pieces.empty()) return;
        // Whatever is fast and heavy breaks what it runs into
        for (size_t i = 0; i < m_pieces.size(); ++i)
        {
            Rig::Part &b = m_pieces[i]->rig->parts[0];
            const double fast = length(b.speed);
            if (!m_pieces[i]->ball || fast < 45) continue;
            const Vec3 way = b.speed * (1 / fast);
            for (double far = 0; far <= fast * FRAME + 2.5; far += 0.5)
                if (const Vec3 at = b.at + way * far; this->solid(at) && at.y > m_lift + m_floor / static_cast<double>(m_place.fine()))
                {
                    if (this->hit(at + way * 1.5, 3.6 + fast * 0.03, b.speed * 0.25)) m_pieces[i]->rig->parts[0].speed = m_pieces[i]->rig->parts[0].speed * 0.6;
                    break;
                }
        }
        std::vector<Rig *> rigs;
        for (auto &p : m_pieces) p->rig->others = others, rigs.push_back(p->rig.get());
        Rig::step(rigs, std::vector<char>(rigs.size(), 0), posts, FRAME, 8);
        for (auto &p : m_pieces)
        {
            Rig::Part &b = p->rig->parts[0];
            p->age += FRAME;
            // The air slows it a little, and lying on something it soon tires of rocking
            const double fast = length(b.speed) + length(b.spin) * p->rig->reach * 0.5;
            const double calm = fast < 6 ? 0.96 : 0.9985;
            b.speed = b.speed * calm, b.spin = b.spin * (fast < 6 ? 0.93 : 0.995);
            p->still = fast < 3.2 ? p->still + FRAME : 0;
        }
        const double n = m_place.size() / static_cast<double>(m_place.fine());
        bool rested = false; // One in each frame is enough to do
        for (size_t i = 0; i < m_pieces.size();)
        {
            Piece &p = *m_pieces[i];
            const Vec3 at = p.rig->parts[0].at;
            const bool lost = at.y < m_lift - 20 || at.x < -40 || at.z < -40 || at.x > n + 40 || at.z > n + 40 || !std::isfinite(at.x + at.y + at.z);
            const bool done = p.still > (p.ball ? 3 : 0.5) || p.age > 14;
            if (!lost && (!done || (rested && !p.ball))) { ++i; continue; }
            if (!lost && !p.ball) this->rest(p), rested = true;
            m_pieces.erase(m_pieces.begin() + static_cast<std::ptrdiff_t>(i));
        }
    }
}
