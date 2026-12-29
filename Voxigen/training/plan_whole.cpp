// Finds how a body can do a recording, without any nerves: many tries of a tenth of a second each, and the next tries go on from the best of them.
// What is found is true to the physics, so nerves can copy it. (After Liu, van de Panne and others, "Sampling-based contact-rich motion control", 2010.)
//   ./plan_whole <list> <folder to write to>    TRIES a tenth of a second, KEEP of them
#include "VoxWhole.hpp"
#include "lessons.hpp"
#include <atomic>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <memory>
#include <random>
#include <thread>
using namespace voxigen;

int main(int, char **args)
{
    const auto env = [](const char *n, double other) { const char *v = std::getenv(n); return v ? std::atof(v) : other; };
    const Puppet who = Puppet::whole(3);
    const int TRIES = static_cast<int>(env("TRIES", 600)), KEEP = static_cast<int>(env("KEEP", 60)), hands = static_cast<int>(std::max(1u, std::thread::hardware_concurrency()));
    constexpr int WINDOW = 3;
    const double WIDE = env("WIDE", 0.3);
    for (const Lesson &l : lessonsOf(args[1]))
    {
        const auto t0 = std::chrono::steady_clock::now();
        std::vector<std::unique_ptr<Whole>> bodies;
        for (int h = 0; h < hands; ++h) bodies.push_back(std::make_unique<Whole>(who, l.motion));
        const auto M = static_cast<size_t>(bodies[0]->muscles());
        struct Try { std::shared_ptr<const Whole::Kept> from, to; std::vector<float> does, state; int parent{-1}; double score{0}, now{0}, off{0}; bool lost{false}; };
        std::vector<std::vector<Try>> all; // Those that were kept, after each tenth of a second
        bodies[0]->place(0, 0, 0, 0);
        const auto start = std::make_shared<const Whole::Kept>(bodies[0]->keep());
        std::vector<Try> last(1);
        last[0].to = start, last[0].does.assign(M, 0);
        const int windows = std::max(1, static_cast<int>(bodies[0]->seconds() / Whole::TICK / WINDOW));
        double sum = 0;
        int w = 0;
        for (; w < windows; ++w)
        {
            std::vector<Try> tries(static_cast<size_t>(TRIES));
            std::atomic<int> next{0};
            std::vector<std::thread> crew;
            for (int h = 0; h < hands; ++h)
                crew.emplace_back([&, h]
                {
                    Whole &b = *bodies[static_cast<size_t>(h)];
                    for (int i; (i = next++) < TRIES;)
                    {
                        std::mt19937 r{static_cast<uint32_t>(w * 100003 + i)};
                        std::normal_distribution<float> n;
                        Try &t = tries[static_cast<size_t>(i)];
                        t.parent = i % static_cast<int>(last.size());
                        const Try &p = last[static_cast<size_t>(t.parent)];
                        t.does.assign(M, 0);
                        const float goes = i % 3 == 0 ? 0.0f : i % 3 == 1 ? 0.6f : 0.9f, wide = static_cast<float>(WIDE) * (i % 2 ? 1.0f : 0.5f);
                        for (size_t m = 0; m < M; ++m) t.does[m] = goes * p.does[m] + (i < static_cast<int>(last.size()) ? 0 : wide * n(r));
                        for (size_t m = M - Whole::LIMBS; m < M; ++m) t.does[m] = 1.5f;
                        b.returns(*p.to);
                        for (int k = 0; k < WINDOW; ++k)
                        {
                            b.act(t.does.data());
                            t.now += b.well() / WINDOW - 0.01 * std::min(3.0, b.effort()) / WINDOW - 0.01 * std::min(3.0, b.pain()) / WINDOW;
                        }
                        t.off = b.off(), t.lost = !std::isfinite(t.off) || t.off > 7;
                        t.score = 0.7 * p.score + t.now;
                        t.state = b.state();
                        t.to = std::make_shared<const Whole::Kept>(b.keep());
                    }
                });
            for (auto &c : crew) c.join();
            std::erase_if(tries, [](const Try &t) { return t.lost; });
            if (tries.empty()) break;
            std::sort(tries.begin(), tries.end(), [](const Try &a, const Try &b) { return a.score > b.score; });
            // The best, and some of the others that are still good
            std::vector<Try> kept;
            const size_t pool = std::min(tries.size(), static_cast<size_t>(TRIES * 2 / 5));
            for (size_t i = 0; i < static_cast<size_t>(KEEP) && i < tries.size(); ++i) kept.push_back(i < static_cast<size_t>(KEEP) / 2 ? tries[i] : tries[i * (pool - 1) / static_cast<size_t>(KEEP)]);
            sum += tries[0].now;
            if (w) for (Try &t : all.back()) t.to = nullptr; // No longer needed
            all.push_back(kept), last = std::move(kept);
            if (std::getenv("SAY") && w % 5 == 0) std::printf("  %.1f s: now %.2f, off %.1f\n", (w + 1) * WINDOW * Whole::TICK, last[0].now, last[0].off);
        }
        const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        std::printf("PLAN %s: %.1f of %.1f s, well %.3f, took %.0f s\n", l.name.c_str(), w * WINDOW * Whole::TICK, bodies[0]->seconds(), sum / std::max(1, w), took), std::fflush(stdout);
        if (all.empty()) continue;
        // The way that led to the best end, as what the muscles were told
        std::vector<std::vector<float>> path, states;
        int at = 0;
        for (size_t k = all.size(); k-- > 0;) path.push_back(all[k][static_cast<size_t>(at)].does), states.push_back(all[k][static_cast<size_t>(at)].state), at = all[k][static_cast<size_t>(at)].parent;
        states.push_back([&] { bodies[0]->returns(*start); return bodies[0]->state(); }()); // How it was before each, and at the end
        std::reverse(path.begin(), path.end()), std::reverse(states.begin(), states.end());
        std::ofstream out{std::string{args[2]} + "/" + l.name + ".plan", std::ios::binary};
        const int32_t head[3]{static_cast<int32_t>(path.size()), WINDOW, static_cast<int32_t>(M)};
        out.write(reinterpret_cast<const char *>(head), 12);
        const auto many = static_cast<int32_t>(states[0].size());
        out.write(reinterpret_cast<const char *>(&many), 4);
        for (const auto &p : states) out.write(reinterpret_cast<const char *>(p.data()), static_cast<std::streamsize>(4 * p.size()));
        for (const auto &p : path) out.write(reinterpret_cast<const char *>(p.data()), static_cast<std::streamsize>(4 * M));
    }
}
