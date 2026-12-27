// Teaches the people of the town all that they do on their feet, with one set of nerves: to stand, set off, walk, turn and
// stop, shoved or not, on any ground and in any of the four bodies.
//   train_folk motion.txt out.txt rounds [level] [loose]      EXAM=1 only tells how well it goes. MINUTES ends it earlier, SEED is what they meet,
//   and MOST is how many neurons it may grow to. NEW puts new nerves on what the motion comes with, that many.
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <thread>

#include "../include/VoxFolk.hpp"

using namespace voxigen;

struct Out { double score{0}, up{0}, on{0}, falls{0}, after{0}; };
// Someone, in some round, from standing to standing again
static Out live(const Folk::Gait &gait, Person::Look look, uint32_t seed, double level)
{
    std::mt19937 r{seed * 2654435761u + 17u};
    const auto u = [&](double a, double b) { return a + (b - a) * static_cast<double>(r() % 10000) / 10000; };
    const double slope = u(0, 1) < 0.3 ? u(-0.06, 0.06) * std::min(1.0, level) : 0;
    Folk p{[slope](double x, double) { return slope * x; }, look};
    const auto shared = std::shared_ptr<const Folk::Gait>(std::shared_ptr<void>{}, &gait);
    p.walks(shared), p.place(0, 0, u(-3, 3));
    // Now and then they are told something else, for a moment or for long, and often before they are done with the last
    double forward = 0, turn = 0, tf = 0, tt = 0, next = u(0.3, 2.5), turns = 0, shoves = u(1.5, 4);
    bool goes = false;
    const double ends = u(0, 1) < 0.2 ? 16 : 9, fast = u(0, 1) < 0.7 ? 1 : u(0.4, 1);
    Out out;
    for (double t = 0; t < ends; t += Person::FRAME)
    {
        if (t > next) goes = !goes, next = t + (goes ? u(1, 1) : 0) + (u(0, 1) < 0.3 ? u(0.3, 1) : u(1, 6)), tt = goes || u(0, 1) > 0.3 ? 0 : u(-0.4, 0.4);
        if (goes && t > turns) turns = t + u(0.5, 1.6), tt = u(0, 1) < 0.45 ? 0 : u(-0.4, 0.4);
        tf = goes ? 0.6 * fast * (1 - std::abs(tt)) : 0;
        forward += std::clamp(tf - forward, -0.02, 0.02), turn += std::clamp(tt - turn, -0.02, 0.02);
        p.order(forward, turn);
        if (t > shoves) { shoves = t + u(2, 4); const double b = u(0, 6.28), much = u(2, 11) * level; p.push({std::cos(b) * much, 0, std::sin(b) * much}, 2); }
        p.step();
        if (p.down() || !p.nerved()) { out.falls = 1, out.after = !goes; break; }
        out.up += 1, out.on += p.walking();
        out.score += std::clamp(p.gait()->well(), 0.0, 1.2);
    }
    const double all = ends / Person::FRAME;
    out.score /= all, out.up /= all, out.on /= all;
    return out;
}

int main(int n, char **a)
{
    std::ifstream in{a[1]};
    Motion motion = Motion::read({std::istreambuf_iterator<char>(in), {}});
    const int rounds = n > 3 ? std::atoi(a[3]) : 0;
    const unsigned cores = std::max(1u, std::thread::hardware_concurrency());
    std::array<std::shared_ptr<const Folk::Gait>, 4> gaits;
    for (int l = 0; l < 4; ++l) gaits[static_cast<size_t>(l)] = Folk::Gait::of(motion, static_cast<Person::Look>(l));
    if (!gaits[0]) { std::cout << "nothing learned in it\n"; return 1; }
    const auto each = [&](int many, const std::function<void(int)> &what)
    {
        std::atomic<int> next{0};
        std::vector<std::thread> all;
        for (unsigned c = 0; c < cores; ++c) all.emplace_back([&] { for (int i; (i = next++) < many;) what(i); });
        for (auto &t : all) t.join();
    };
    const auto exam = [&](const Knowledge &knows, double level, const char *said)
    {
        constexpr int MANY = 48;
        std::vector<Out> outs(MANY * 4);
        std::array<Folk::Gait, 4> own{*gaits[0], *gaits[1], *gaits[2], *gaits[3]};
        for (auto &g : own) g.knows = knows;
        each(MANY * 4, [&](int i) { outs[static_cast<size_t>(i)] = live(own[static_cast<size_t>(i % 4)], static_cast<Person::Look>(i % 4), 900000u + static_cast<uint32_t>(i / 4), level); });
        double all = 0;
        std::cout << said << " level " << level << ":";
        for (size_t l = 0; l < 4; ++l)
        {
            Out s;
            for (size_t i = l; i < outs.size(); i += 4) s.score += outs[i].score / MANY, s.on += outs[i].on / MANY, s.falls += outs[i].falls, s.after += outs[i].after;
            std::cout << "  " << l << " score " << s.score << " with it " << s.on << " falls " << s.falls << " (" << s.after << " standing)", all += s.score / 4;
        }
        std::cout << "  all " << all << std::endl;
        return all;
    };
    if (std::getenv("BASE")) // Not what the motion comes with, but what every body starts from
        for (auto &g : gaits) g = std::make_shared<const Folk::Gait>(Folk::Gait{g->body, Knowledge{FollowNetwork::learned()}});
    if (const char *fresh = std::getenv("NEW"))
    {
        Follower body = gaits[3]->body;
        body.wants(1, 0);
        const Knowledge knows = Teacher::onTop(gaits[0]->knows, "town", std::atoi(fresh), body);
        for (auto &g : gaits) g = std::make_shared<const Folk::Gait>(Folk::Gait{g->body, knows});
    }
    const uint32_t seed = std::getenv("SEED") ? static_cast<uint32_t>(std::atoi(std::getenv("SEED"))) * 1000003u : 0;
    const double minutes = std::getenv("MINUTES") ? std::atof(std::getenv("MINUTES")) : 1e9;
    double best = exam(gaits[0]->knows, 0.7, "before");
    exam(gaits[0]->knows, 0, "before");
    if (std::getenv("EXAM")) return 0;
    Teacher teacher{gaits[0]->knows, n > 5 ? std::atof(a[5]) : 0.5, std::getenv("MOST") ? std::atoi(std::getenv("MOST")) : 0, n > 4 ? std::atof(a[4]) : 0.3};
    const auto began = std::chrono::steady_clock::now();
    constexpr int TRIES = Teacher::PAIRS * 2;
    for (int round = 0; round < rounds; ++round)
    {
        const double spent = std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count() / 60;
        if (spent > minutes) break;
        std::vector<Out> outs(TRIES * 4);
        std::vector<Knowledge> knows;
        for (int i = 0; i < TRIES; ++i) { Knowledge k = teacher.knows(); k.numbers(teacher.attempt(i)); knows.push_back(std::move(k)); }
        const double level = std::min(1.0, teacher.level());
        each(TRIES * 4, [&](int i)
        {
            const auto l = static_cast<size_t>(i % 4);
            const Folk::Gait g{gaits[l]->body, knows[static_cast<size_t>(i / 4)]};
            outs[static_cast<size_t>(i)] = live(g, static_cast<Person::Look>(l), seed + teacher.meets(i / 4) * 4 + static_cast<uint32_t>(l), level);
        });
        std::vector<float> scores(TRIES);
        double up = 0;
        for (size_t i = 0; i < outs.size(); ++i) scores[i / 4] += static_cast<float>(outs[i].score / 4), up += outs[i].up / static_cast<double>(outs.size());
        teacher.learn(scores, up);
        if (round % 50 == 49)
        {
            std::cout << round + 1 << " after " << std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - began).count() << " s, at " << teacher.level() << " ";
            if (const double now = exam(teacher.now(), 0.7, "RESULT"); now > best)
            {
                best = now;
                Motion m = motion;
                teacher.now().write(m);
                std::ofstream{a[2]} << m.write();
            }
        }
    }
}
