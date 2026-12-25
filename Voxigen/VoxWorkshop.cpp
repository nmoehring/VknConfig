#include "include/VoxWorkshop.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <numeric>
#include <stdexcept>
#include <tuple>

#include "include/VoxRecipe.hpp"

namespace voxigen
{
    namespace
    {
        // A model as a plain block of voxels, x the fastest and z the slowest
        struct Grid
        {
            int n;
            std::vector<uint8_t> v;
            explicit Grid(int side) : n(side), v(static_cast<size_t>(side) * side * side) {}
            explicit Grid(const VoxDag &tree) : n(static_cast<int>(tree.size())), v(static_cast<size_t>(n) * n * n)
            {
                const auto all = tree.grid();
                std::transform(all.begin(), all.end(), v.begin(), [](Material m) { return static_cast<uint8_t>(m); });
            }
            bool in(int x, int y, int z) const { return x >= 0 && y >= 0 && z >= 0 && x < n && y < n && z < n; }
            uint8_t &at(int x, int y, int z) { return v[(static_cast<size_t>(z) * n + y) * n + x]; }
            uint8_t at(int x, int y, int z) const { return v[(static_cast<size_t>(z) * n + y) * n + x]; }
            uint8_t get(int x, int y, int z) const { return in(x, y, z) ? at(x, y, z) : uint8_t{0}; }
            VoxDag tree() const
            {
                uint32_t levels = 0;
                while ((1 << levels) < n)
                    ++levels;
                VoxDag out{levels};
                out.build([this](uint32_t x, uint32_t y, uint32_t z) -> Material { return at(static_cast<int>(x), static_cast<int>(y), static_cast<int>(z)); });
                return out;
            }
        };
        template <class F>
        void each(const Grid &g, F f)
        {
            for (int z = 0; z < g.n; ++z)
                for (int y = 0; y < g.n; ++y)
                    for (int x = 0; x < g.n; ++x)
                        f(x, y, z);
        }
        constexpr std::array<std::array<int, 3>, 6> SIDES{{{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}}};
    }

    Material closestMaterial(uint32_t color)
    {
        const int r = color & 255, g = color >> 8 & 255, b = color >> 16 & 255;
        Material best = 1;
        int64_t least = INT64_MAX;
        for (Material m = 1; m < MaterialCount; ++m)
        {
            if (m == Glass) // Can be seen through
                continue;
            const uint32_t c = MATERIAL_COLORS[m];
            const int R = static_cast<int>(c >> 16), G = c >> 8 & 255, B = c & 255, mean = (r + R) / 2;
            const int64_t off = (512 + mean) * static_cast<int64_t>(r - R) * (r - R) / 256 + 4 * (g - G) * (g - G) + (767 - mean) * static_cast<int64_t>(b - B) * (b - B) / 256;
            if (off < least)
                least = off, best = m;
        }
        return best;
    }

    VoxDag voxelize(const TriangleModel &model, const Voxelize &how, std::vector<std::array<double, 3>> *points)
    {
        const size_t many = model.places.size() / 9;
        if (!many || model.colors.size() < many)
            throw std::runtime_error("There is nothing in this model.");
        const int size = std::clamp(how.size, 4, 128);
        // The way it was up, and then turned
        const auto stood = [&](const auto *p)
        {
            std::array<double, 3> v{p[0], p[1], p[2]};
            if (how.up == 0) v = {-v[1], v[0], v[2]};
            if (how.up == 2) v = {v[0], v[2], -v[1]};
            for (int i = 0; i < (how.turn & 3); ++i) v = {-v[2], v[1], v[0]};
            return v;
        };
        std::array<double, 3> low{1e300, 1e300, 1e300}, high{-1e300, -1e300, -1e300};
        for (size_t i = 0; i < many * 3; ++i)
        {
            const auto v = stood(&model.places[i * 3]);
            for (int a = 0; a < 3; ++a)
            {
                if (!std::isfinite(v[a]))
                    throw std::runtime_error("This model has numbers in it that are not numbers.");
                low[a] = std::min(low[a], v[a]), high[a] = std::max(high[a], v[a]);
            }
        }
        const double longest = std::max({high[0] - low[0], high[1] - low[1], high[2] - low[2], 1e-12});
        int n = 16;
        while (n < size) n *= 2;
        n = std::max(n, 32);
        const double scale = size / longest * (1 - 1e-9);
        // In the middle, and on the lines between voxels where it can be
        const auto middle = [&](int a) { const int wide = static_cast<int>(std::lround((high[a] - low[a]) * scale)); return n / 2 + (wide % 2) / 2.0 - (low[a] + high[a]) / 2 * scale; };
        const std::array<double, 3> shift{middle(0), -low[1] * scale, middle(2)};

        if (points)
            for (auto &p : *points)
            {
                p = stood(p.data());
                for (int a = 0; a < 3; ++a)
                    p[a] = p[a] * scale + shift[a];
            }
        Grid out{n};
        std::vector<float> near(out.v.size(), 1e9f); // How far the middle of each is from the triangle it took its colour from
        std::vector<uint8_t> sure; // What the first way found
        const auto mark = [&](size_t t, const std::array<double, 3> &p, double u, double v, bool only)
        {
            int c[3];
            for (int a = 0; a < 3; ++a)
                c[a] = std::clamp(static_cast<int>(std::floor(p[a])), 0, n - 1);
            const size_t at = (static_cast<size_t>(c[2]) * n + c[1]) * n + c[0];
            const double off = std::pow(p[0] - c[0] - 0.5, 2) + std::pow(p[1] - c[1] - 0.5, 2) + std::pow(p[2] - c[2] - 0.5, 2);
            if (only)
                for (int k = -1; k <= 1; ++k)
                    for (int j = -1; j <= 1; ++j)
                        for (int i = -1; i <= 1; ++i)
                            if (out.in(c[0] + i, c[1] + j, c[2] + k) && sure[(static_cast<size_t>(c[2] + k) * n + c[1] + j) * n + c[0] + i])
                                return; // Near enough to something
            if (off >= near[at])
                return;
            near[at] = static_cast<float>(off);
            uint32_t color = model.colors[t];
            if (how.numbered)
            {
                out.v[at] = static_cast<uint8_t>(color);
                return;
            }
            const int which = t < model.pictures.size() ? model.pictures[t] : -1;
            if (which >= 0 && which < static_cast<int>(model.all.size()) && model.onPicture.size() >= (t + 1) * 6)
            {
                const auto &picture = model.all[static_cast<size_t>(which)];
                const float *w = &model.onPicture[t * 6];
                double s = w[0] + (w[2] - w[0]) * u + (w[4] - w[0]) * v, r = w[1] + (w[3] - w[1]) * u + (w[5] - w[1]) * v;
                s -= std::floor(s), r -= std::floor(r);
                if (picture.wide > 0 && picture.tall > 0 && std::isfinite(s) && std::isfinite(r))
                {
                    const uint32_t pixel = picture.pixels[static_cast<size_t>(std::min(picture.tall - 1, static_cast<int>(r * picture.tall))) * picture.wide + std::min(picture.wide - 1, static_cast<int>(s * picture.wide))];
                    uint32_t both = 0;
                    for (int i = 0; i < 24; i += 8)
                        both |= ((pixel >> i & 255) * (color >> i & 255) / 255) << i;
                    color = both;
                }
            }
            out.v[at] = static_cast<uint8_t>(closestMaterial(color));
        };
        // Lines through the middles of all voxels, along each axis. Wherever one meets a triangle, that
        // voxel is part of the surface. So nothing can get from one side of it to the other unseen.
        const auto corners = [&](size_t t)
        {
            std::array<std::array<double, 3>, 3> p;
            for (size_t i = 0; i < 3; ++i)
            {
                p[i] = stood(&model.places[t * 9 + i * 3]);
                for (int a = 0; a < 3; ++a)
                    p[i][a] = p[i][a] * scale + shift[a];
            }
            return p;
        };
        for (size_t t = 0; t < many; ++t)
        {
            const auto p = corners(t);
            for (int a = 0; a < 3; ++a)
            {
                const int b = (a + 1) % 3, c = (a + 2) % 3;
                const double bx = p[1][b] - p[0][b], by = p[1][c] - p[0][c], cx = p[2][b] - p[0][b], cy = p[2][c] - p[0][c], area = bx * cy - by * cx;
                if (std::abs(area) < 1e-12)
                    continue;
                const auto first = [&](int axis) { return std::max(0, static_cast<int>(std::ceil(std::min({p[0][axis], p[1][axis], p[2][axis]}) - 0.5))); };
                const auto last = [&](int axis) { return std::min(n - 1, static_cast<int>(std::floor(std::max({p[0][axis], p[1][axis], p[2][axis]}) - 0.5))); };
                for (int j = first(c); j <= last(c); ++j)
                    for (int i = first(b); i <= last(b); ++i)
                    {
                        const double dx = i + 0.5 - p[0][b], dy = j + 0.5 - p[0][c], u = (dx * cy - dy * cx) / area, v = (bx * dy - by * dx) / area;
                        if (u < -1e-9 || v < -1e-9 || u + v > 1 + 1e-9)
                            continue;
                        std::array<double, 3> at;
                        at[b] = i + 0.5, at[c] = j + 0.5, at[a] = p[0][a] + (p[1][a] - p[0][a]) * u + (p[2][a] - p[0][a]) * v;
                        mark(t, at, u, v, false);
                    }
            }
        }
        sure = out.v;
        // What is thinner than a voxel can slip between all of the lines. Follow the edges for those.
        for (size_t t = 0; t < many; ++t)
        {
            const auto p = corners(t);
            for (int e = 0; e < 3; ++e)
            {
                const auto &a = p[static_cast<size_t>(e)], &b = p[static_cast<size_t>((e + 1) % 3)];
                const int steps = static_cast<int>(std::ceil(std::sqrt(std::pow(a[0] - b[0], 2) + std::pow(a[1] - b[1], 2) + std::pow(a[2] - b[2], 2)) / 0.9)) + 1;
                for (int i = 0; i <= steps; ++i)
                {
                    const double k = static_cast<double>(i) / steps;
                    const double u = e == 0 ? k : e == 1 ? 1 - k : 0, v = e == 0 ? 0 : e == 1 ? k : 1 - k;
                    mark(t, {a[0] + (b[0] - a[0]) * k, a[1] + (b[1] - a[1]) * k, a[2] + (b[2] - a[2]) * k}, u, v, true);
                }
            }
        }
        if (how.solid)
        {
            // Outside is whatever can be reached from the edge of the box
            const int m = n + 2;
            std::vector<uint8_t> outside(static_cast<size_t>(m) * m * m);
            std::vector<std::array<int, 3>> go{{0, 0, 0}};
            const auto place = [m](int x, int y, int z) { return (static_cast<size_t>(z) * m + y) * m + x; };
            outside[0] = 1;
            while (!go.empty())
            {
                const auto c = go.back();
                go.pop_back();
                for (const auto &s : SIDES)
                {
                    const int x = c[0] + s[0], y = c[1] + s[1], z = c[2] + s[2];
                    if (x < 0 || y < 0 || z < 0 || x >= m || y >= m || z >= m || outside[place(x, y, z)] || out.get(x - 1, y - 1, z - 1))
                        continue;
                    outside[place(x, y, z)] = 1;
                    go.push_back({x, y, z});
                }
            }
            // The inside takes after the surface, one layer after the other
            std::vector<std::array<int, 3>> layer, next;
            each(out, [&](int x, int y, int z) { if (out.at(x, y, z)) layer.push_back({x, y, z}); });
            while (!layer.empty())
            {
                next.clear();
                for (const auto &c : layer)
                    for (const auto &s : SIDES)
                    {
                        const int x = c[0] + s[0], y = c[1] + s[1], z = c[2] + s[2];
                        if (!out.in(x, y, z) || out.at(x, y, z) || outside[place(x + 1, y + 1, z + 1)])
                            continue;
                        out.at(x, y, z) = out.at(c[0], c[1], c[2]);
                        next.push_back({x, y, z});
                    }
                std::swap(layer, next);
            }
        }
        return out.tree();
    }

    bool Cutter::has(double x, double y, double z) const
    {
        x -= at[0], y -= at[1], z -= at[2];
        if (turn != 0)
        {
            const double c = std::cos(turn * M_PI / 180), s = std::sin(turn * M_PI / 180), u = x * c + z * s;
            z = z * c - x * s, x = u;
        }
        if (tilt != 0)
        {
            const double c = std::cos(tilt * M_PI / 180), s = std::sin(tilt * M_PI / 180), u = x * c + y * s;
            y = y * c - x * s, x = u;
        }
        x /= size[0], y /= size[1], z /= size[2]; // Now it is one wide, from -0.5 to 0.5
        if (x < -0.5 || y < -0.5 || z < -0.5 || x >= 0.5 || y >= 0.5 || z >= 0.5)
            return false;
        switch (shape)
        {
        case Box: return true;
        case Ball: return x * x + y * y + z * z < 0.25;
        case Tube: return x * x + z * z < 0.25;
        case Cone: return std::sqrt(x * x + z * z) < (0.5 - y) / 2;
        case Wedge: return y < x;
        case Model:
        {
            const double n = model->size();
            return model->get(static_cast<uint32_t>((x + 0.5) * n), static_cast<uint32_t>((y + 0.5) * n), static_cast<uint32_t>((z + 0.5) * n)) != 0;
        }
        }
        return false;
    }

    VoxDag cut(const VoxDag &tree, const Cutter &cutter, Cut how, Material material, VoxDag *off)
    {
        Grid g{tree}, piece{off ? g.n : 0};
        each(g, [&](int x, int y, int z)
        {
            uint8_t &m = g.at(x, y, z);
            if (!m && how != Cut::Fill)
                return;
            const bool in = cutter.has(x + 0.5, y + 0.5, z + 0.5);
            if (how == Cut::Fill) { if (in && !m) m = static_cast<uint8_t>(material); }
            else if (how == Cut::Paint) { if (in) m = static_cast<uint8_t>(material); }
            else if (in != (how == Cut::Keep))
            {
                if (off)
                    piece.at(x, y, z) = m;
                m = 0;
            }
        });
        if (off)
            *off = piece.tree();
        return g.tree();
    }
    VoxDag showCut(const VoxDag &tree, const Cutter &cutter)
    {
        Grid g{tree}, in{g.n};
        each(g, [&](int x, int y, int z) { in.at(x, y, z) = cutter.has(x + 0.5, y + 0.5, z + 0.5); });
        each(g, [&](int x, int y, int z)
        {
            if (!in.at(x, y, z))
                return;
            uint8_t &m = g.at(x, y, z);
            if (m)
                m = (x + y + z) % 2 ? Icing : SeedCube;
            else // Only its skin, and most of that left out
                for (const auto &s : SIDES)
                    if (!in.get(x + s[0], y + s[1], z + s[2]) && (x + y * 2 + z * 3) % 5 == 0)
                        m = Icing;
        });
        return g.tree();
    }

    VoxDag join(const VoxDag &a, const VoxDag &b, int x, int y, int z, int turn)
    {
        Grid g{a};
        const Grid h{b};
        each(h, [&](int i, int j, int k)
        {
            const uint8_t m = h.at(i, j, k);
            if (!m)
                return;
            int u = 2 * i + 1 - h.n, v = 2 * k + 1 - h.n; // From its middle, in half voxels
            for (int t = 0; t < (turn & 3); ++t)
                std::tie(u, v) = std::pair{-v, u};
            const int px = (u + g.n - 1) / 2 + x, pz = (v + g.n - 1) / 2 + z, py = j + y;
            if (g.in(px, py, pz))
                g.at(px, py, pz) = m;
        });
        return g.tree();
    }
    VoxDag inBox(const VoxDag &tree, uint32_t levels)
    {
        VoxDag empty{levels};
        return join(empty, tree, 0, 0, 0, 0);
    }
    VoxDag fitted(const VoxDag &tree, uint32_t least)
    {
        const Grid g{tree};
        std::array<int, 3> low{g.n, g.n, g.n}, high{0, 0, 0};
        each(g, [&](int x, int y, int z)
        {
            if (!g.at(x, y, z))
                return;
            const std::array<int, 3> p{x, y, z};
            for (int a = 0; a < 3; ++a)
                low[a] = std::min(low[a], p[a]), high[a] = std::max(high[a], p[a] + 1);
        });
        if (high[0] == 0)
            return VoxDag{least};
        const int longest = std::max({high[0] - low[0], high[1] - low[1], high[2] - low[2]});
        while ((1 << least) < longest)
            ++least;
        Grid out{1 << least};
        const int sx = (out.n - (high[0] - low[0])) / 2 - low[0], sz = (out.n - (high[2] - low[2])) / 2 - low[2];
        for (int z = low[2]; z < high[2]; ++z)
            for (int y = low[1]; y < high[1]; ++y)
                for (int x = low[0]; x < high[0]; ++x)
                    out.at(x + sx, y - low[1], z + sz) = g.at(x, y, z);
        return out.tree();
    }

    VoxDag grow(const VoxDag &tree, const Automaton &rule)
    {
        Grid g{tree};
        const int n = g.n;
        std::vector<uint8_t> around(g.v.size());
        std::vector<std::array<int, 3>> full;
        std::vector<std::pair<size_t, uint8_t>> changes;
        std::vector<std::array<int, 3>> beside;
        for (int k = -1; k <= 1; ++k)
            for (int j = -1; j <= 1; ++j)
                for (int i = -1; i <= 1; ++i)
                    if (const int off = i * i + j * j + k * k; off == 1 || (off && rule.corners))
                        beside.push_back({i, j, k});
        uint32_t chance = rule.seed * 2654435761u + 1;
        for (int step = 0; step < std::clamp(rule.steps, 0, 200); ++step)
        {
            full.clear();
            std::fill(around.begin(), around.end(), uint8_t{0});
            each(g, [&](int x, int y, int z) { if (g.at(x, y, z)) full.push_back({x, y, z}); });
            for (const auto &c : full)
                for (const auto &b : beside)
                    if (const int x = c[0] + b[0], y = c[1] + b[1], z = c[2] + b[2]; g.in(x, y, z))
                        ++around[(static_cast<size_t>(z) * n + y) * n + x];
            changes.clear();
            size_t at = 0;
            each(g, [&](int x, int y, int z)
            {
                const size_t i = at++;
                const bool on = g.v[i] != 0;
                if (!on && !around[i] && !(rule.birth & 1))
                    return;
                if (on)
                {
                    if (!(rule.stay >> around[i] & 1))
                        changes.emplace_back(i, uint8_t{0});
                    return;
                }
                if (!(rule.birth >> around[i] & 1))
                    return;
                if (rule.chance < 100)
                {
                    chance = chance * 1664525 + 1013904223;
                    if (static_cast<int>((chance >> 8) % 100) >= rule.chance)
                        return;
                }
                uint8_t m = static_cast<uint8_t>(rule.material);
                if (rule.material < 0)
                    m = static_cast<uint8_t>(CrystalFirst + step % 7);
                else if (!rule.material)
                { // Whatever there is most of
                    std::array<uint8_t, MaterialCount> count{};
                    int most = 0;
                    m = Cream;
                    for (const auto &b : beside)
                        if (const uint8_t k = g.get(x + b[0], y + b[1], z + b[2]); k && ++count[k] > most)
                            most = count[k], m = k;
                }
                changes.emplace_back(i, m);
            });
            if (changes.empty())
                break;
            for (const auto &[i, m] : changes)
                g.v[i] = m;
        }
        return g.tree();
    }

    // --- finding the words
    namespace
    {
        using Six = std::array<int, 6>; // x0 x1 y0 y1 z0 z1
        struct Row // So many boxes, each different from the last by the same amounts
        {
            int m;
            Six first, step{}, outer{};
            int count{1}, rows{1};
        };
        std::vector<Row> boxes(const Grid &g, std::array<int, 3> order)
        {
            std::vector<uint8_t> done(g.v.size());
            std::vector<Row> out;
            const int n = g.n;
            const auto place = [n](const std::array<int, 3> &p) { return (static_cast<size_t>(p[2]) * n + p[1]) * n + p[0]; };
            std::array<int, 3> p;
            for (p[order[2]] = 0; p[order[2]] < n; ++p[order[2]])
                for (p[order[1]] = 0; p[order[1]] < n; ++p[order[1]])
                    for (p[order[0]] = 0; p[order[0]] < n; ++p[order[0]])
                    {
                        const size_t at = place(p);
                        const uint8_t m = g.v[at];
                        if (!m || done[at])
                            continue;
                        std::array<int, 3> long_{1, 1, 1};
                        for (int a : order) // As far as it goes one way, then the next, then the last
                            for (;;)
                            {
                                if (p[a] + long_[a] >= n)
                                    break;
                                bool same = true;
                                std::array<int, 3> q;
                                const std::array<int, 3> from{a == 0 ? long_[0] : 0, a == 1 ? long_[1] : 0, a == 2 ? long_[2] : 0};
                                const std::array<int, 3> to{a == 0 ? long_[0] + 1 : long_[0], a == 1 ? long_[1] + 1 : long_[1], a == 2 ? long_[2] + 1 : long_[2]};
                                for (q[2] = from[2]; same && q[2] < to[2]; ++q[2])
                                    for (q[1] = from[1]; same && q[1] < to[1]; ++q[1])
                                        for (q[0] = from[0]; same && q[0] < to[0]; ++q[0])
                                        {
                                            const size_t k = place({p[0] + q[0], p[1] + q[1], p[2] + q[2]});
                                            same = g.v[k] == m && !done[k];
                                        }
                                if (!same)
                                    break;
                                ++long_[a];
                            }
                        for (int z = 0; z < long_[2]; ++z)
                            for (int y = 0; y < long_[1]; ++y)
                                for (int x = 0; x < long_[0]; ++x)
                                    done[place({p[0] + x, p[1] + y, p[2] + z})] = 1;
                        out.push_back({m, {p[0], p[0] + long_[0], p[1], p[1] + long_[1], p[2], p[2] + long_[2]}});
                        if (out.size() > 4000)
                            return {};
                    }
            return out;
        }
        // Finds those that follow each other in even steps. kind says which could belong together.
        template <class Key, class Kind, class Take>
        void follow(std::vector<Row> &all, Kind kind, Take take, int least)
        {
            std::map<Key, std::map<Six, size_t>> known;
            for (size_t i = 0; i < all.size(); ++i)
                known[kind(all[i])][all[i].first] = i;
            std::vector<char> used(all.size());
            std::vector<Row> out;
            for (auto &[key, some] : known)
                for (auto it = some.begin(); it != some.end(); ++it)
                {
                    if (used[it->second])
                        continue;
                    int best = 1;
                    Six step{};
                    int tries = 0;
                    for (auto other = std::next(it); other != some.end() && tries < 160; ++other)
                    {
                        if (used[other->second])
                            continue;
                        ++tries;
                        Six d, p = other->first;
                        for (int a = 0; a < 6; ++a)
                            d[a] = p[a] - it->first[a];
                        int count = 2;
                        for (;; ++count)
                        {
                            for (int a = 0; a < 6; ++a)
                                p[a] += d[a];
                            const auto next = some.find(p);
                            if (next == some.end() || used[next->second])
                                break;
                        }
                        if (count > best)
                            best = count, step = d;
                    }
                    Row row = all[it->second];
                    used[it->second] = 1;
                    if (best >= least)
                    {
                        Six p = it->first;
                        for (int i = 1; i < best; ++i)
                        {
                            for (int a = 0; a < 6; ++a)
                                p[a] += step[a];
                            used[some.at(p)] = 1;
                        }
                        take(row, step, best);
                    }
                    out.push_back(row);
                }
            all = std::move(out);
        }
        std::string words(std::vector<Row> all, int shift)
        {
            follow<int>(all, [](const Row &r) { return r.m; }, [](Row &r, const Six &d, int n) { r.step = d, r.count = n; }, 3);
            using Long = std::array<int, 8>;
            follow<Long>(all, [](const Row &r) { return Long{r.m, r.count, r.step[0], r.step[1], r.step[2], r.step[3], r.step[4], r.step[5]}; },
                         [](Row &r, const Six &d, int n) { r.outer = d, r.rows = n; }, 3);
            const auto &names = Recipe::materials();
            const auto line = [&](const Row &r)
            {
                std::string out = "box";
                for (int a = 0; a < 3; ++a)
                {
                    const auto side = [&](int k)
                    {
                        const int from = r.first[k] - (a == 1 ? 0 : shift);
                        std::string s;
                        const auto add = [&](int much, const char *what)
                        {
                            if (!much)
                                return;
                            if (much > 0 && !s.empty())
                                s += '+';
                            if (much < 0)
                                s += '-', much = -much;
                            s += what;
                            if (much != 1)
                                s += "*" + std::to_string(much);
                        };
                        if (from)
                            s = std::to_string(from);
                        add(r.outer[k], "j"), add(r.step[k], "i");
                        return s.empty() ? std::string("0") : s;
                    };
                    const int lo = a * 2, hi = lo + 1;
                    out += " " + side(lo);
                    if (r.first[hi] - r.first[lo] != 1 || r.step[hi] != r.step[lo] || r.outer[hi] != r.outer[lo])
                        out += ":" + side(hi);
                }
                return out + " " + names[static_cast<size_t>(r.m)] + "\n";
            };
            // Whatever is repeated the same number of times can share its repeat
            std::map<std::pair<int, int>, std::string> loops;
            for (const Row &r : all)
                loops[{r.rows, r.count}] += line(r);
            std::string out;
            for (const auto &[many, inside] : loops)
            {
                if (many.first > 1) out += "repeat j 0:" + std::to_string(many.first) + "\n";
                if (many.second > 1) out += "repeat i 0:" + std::to_string(many.second) + "\n";
                out += inside;
                if (many.second > 1) out += "end\n";
                if (many.first > 1) out += "end\n";
            }
            return out;
        }
    }

    std::string describe(const VoxDag &tree, const std::string &name, bool asShape)
    {
        const Grid g{tree.size() < 16 ? inBox(tree, 4) : tree};
        std::string best;
        for (const std::array<int, 3> order : {std::array<int, 3>{0, 1, 2}, {0, 2, 1}, {1, 0, 2}, {1, 2, 0}, {2, 0, 1}, {2, 1, 0}})
        {
            const auto all = boxes(g, order);
            if (all.empty())
                continue;
            const std::string now = words(all, 0);
            if (best.empty() || now.size() < best.size())
                best = now;
        }
        const std::string whole = "name " + name + "\nworld " + std::to_string(g.n) + "\n" + best;
        if (best.empty() || whole.size() > Recipe::LONGEST)
            return {};
        // It only counts if it gives the same thing back, voxel for voxel
        Recipe again{whole, 0};
        again.grow(again.steps());
        if (!again.good())
            return {};
        bool same = true;
        each(g, [&](int x, int y, int z) { same = same && again.get(static_cast<uint32_t>(x), static_cast<uint32_t>(y), static_cast<uint32_t>(z)) == g.at(x, y, z); });
        if (!same)
            return {};
        if (!asShape)
            return whole;
        // Around its own middle, to be put anywhere
        std::string shape;
        for (const std::array<int, 3> order : {std::array<int, 3>{0, 1, 2}, {0, 2, 1}, {1, 0, 2}, {1, 2, 0}, {2, 0, 1}, {2, 1, 0}})
            if (const std::string now = words(boxes(g, order), g.n / 2); shape.empty() || now.size() < shape.size())
                shape = now;
        return "make " + name + "\n" + shape + "end\n";
    }
}
