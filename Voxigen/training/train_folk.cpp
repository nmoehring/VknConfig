// Teaches a walk to the people of the town: to take the body over from someone who sets off, to walk and turn with it, shoved
// or not, on any of the four, and to leave it so that they come to stand.
//   train_folk motion.txt out.txt rounds [level] [loose]      EXAM=1 only tells how well it goes. MINUTES ends it earlier, SEED is what they meet,
//   and MOST is how many neurons it may grow to. NEW puts a new network of so many on what everybody starts from.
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
    p.place(0, 0, u(-3, 3)), p.walks(shared);
    const double sets = u(0.2, 1.2), stops = sets + u(2, 4.5), again = stops + u(0.6, 2.6), stops2 = again + u(1.5, 3.5), ends = stops2 + 2.2; // Often they set off again before they stand quite still
    double forward = 0, turn = 0, turns = 0, next = 0, shoves = sets + u(1.5, 4);
    Out out;
    double all = 0;
    for (double t = 0; t < ends; t += Person::FRAME)
    {
        const bool goes = (t > sets && t < stops) || (t > again && t < stops2);
        if (t > next) next = t + u(0.5, 1.6), turns = u(0, 1) < 0.45 ? 0 : u(-0.4, 0.4);
        const double tf = goes ? 0.6 * (1 - std::abs(turns)) : 0, tt = goes ? turns : 0;
        forward += std::clamp(tf - forward, -0.02, 0.02), turn += std::clamp(tt - turn, -0.02, 0.02);
        p.order(forward, turn);
        if (t > shoves) { shoves = t + u(2, 4); const double b = u(0, 6.28), much = u(2, 10) * level; p.push({std::cos(b) * much, 0, std::sin(b) * much}, 2); }
        p.step();
        if (t > sets) all += 1;
        if (p.down()) { out.falls = 1, out.after = (t > stops && t < again + 1.5) || t > stops2; break; }
        if (t <= sets) continue;
        const double tilt = p.upright();
        out.up += 1;
        if (p.walking()) out.on += 1, out.score += std::clamp(p.gait()->well(), 0.0, 1.2);
        else out.score += goes && t > (t > again ? again : sets) + 1.2 ? 0.35 : 0.5 + 0.35 * std::clamp((tilt - 0.8) / 0.18, 0.0, 1.0);
    }
    all = (ends - sets) / Person::FRAME;
    out.score /= all, out.up /= all, out.on /= (stops - sets + stops2 - again) / Person::FRAME;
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
            std::cout << "  " << l << " score " << s.score << " with it " << s.on << " falls " << s.falls << " (" << s.after << " stopping)", all += s.score / 4;
        }
        std::cout << "  all " << all << std::endl;
        return all;
    };
    if (const char *fresh = std::getenv("NEW"))
    {
        Follower body = gaits[3]->body;
        const Knowledge knows = Teacher::onTop(Knowledge{FollowNetwork::learned()}, "town", std::atoi(fresh), body);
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
        if (round % 100 == 99)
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
