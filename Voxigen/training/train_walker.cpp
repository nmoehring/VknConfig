// Teaches the leg network in VoxWalker.hpp, and writes it to VoxWalkerNetwork.hpp.
//
//   g++ -std=c++20 -Ofast -march=native -I../include train_walker.cpp ../VoxWalker.cpp ../VoxDag.cpp -pthread -o train
//   ./train <minutes> <file to write> [the file to go on from]
//
// Evolution strategies: try the network with many small random changes, each on the same made-up
// lives, and move towards the changes that did well. There is no other teacher. A life has bumpy
// ground, a trunk that is heavier on some side, orders that keep changing, jumps and pushes.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <numeric>
#include <random>
#include <string>
#include <thread>

#include "VoxWalker.hpp"

using namespace voxigen;
constexpr int N = LegNetwork::SIZE, PAIRS = 32, LIVES = 4, THREADS = 2;

struct Result
{
    double reward{0};
    bool fell{false};
};
Result live(const LegNetwork &network, uint32_t seed, double hard, bool reflexes = true, int frames = 360)
{
    std::mt19937 random{seed};
    const auto between = [&](double a, double b) { return a + (b - a) * (random() % 100001) / 100000.0; };
    const double bumps = random() % 2 ? between(0, 1.6) * hard : 0;
    const uint32_t land = random();
    const auto post = [&](int x, int z) { uint32_t h = (x * 73856093u) ^ (z * 19349663u) ^ land; h = (h ^ (h >> 13)) * 1274126177u; return bumps * ((h >> 8) % 1000) / 1000.0; };
    Walker w{[&](double x, double z)
    {
        if (bumps == 0) return 0.0;
        x /= 5, z /= 5;
        const int ix = static_cast<int>(std::floor(x)), iz = static_cast<int>(std::floor(z));
        const double u = x - ix, v = z - iz;
        return (post(ix, iz) * (1 - u) + post(ix + 1, iz) * u) * (1 - v) + (post(ix, iz + 1) * (1 - u) + post(ix + 1, iz + 1) * u) * v;
    }, network};
    w.reflexes = reflexes;
    if (random() % 2)
        w.setLoad(static_cast<Walker::Load>(random() % Walker::Loads));
    w.unbalance(between(0.8, 1 + 0.5 * hard), {between(-1, 1) * hard, between(-0.5, 1) * hard, between(-1, 1) * hard});
    w.place(0, 0, between(-3, 3));

    Result out;
    double forward = 0, turn = 0, along = 0, across = 0, turning = 0, lastWay = w.way();
    int next = 40, shove = 60 + random() % 60;
    for (int i = 0; i < frames; ++i)
    {
        if (i == next)
        {
            next += 60 + random() % 60;
            const uint32_t what = random() % 8;
            forward = what < 2 ? 0 : what < 6 ? between(0.4, 1) : what == 6 ? between(-0.8, -0.3) : 0;
            turn = what == 2 || what == 7 ? between(-1, 1) : 0;
            w.order(forward, turn);
            if (random() % 4 == 0)
                w.jump();
        }
        if (i == shove)
        {
            shove += 70 + random() % 80;
            const double a = between(0, 6.283), fast = between(4, 8 + 18 * hard);
            w.push({fast * std::cos(a), 0, fast * std::sin(a)}, between(0, 3));
        }
        w.step();
        if (w.fallen())
        {
            out.fell = true;
            break;
        }
        const double way = w.way(), c = std::cos(way), s = std::sin(way);
        double d = way - lastWay;
        lastWay = way;
        if (d > 3.1416) d -= 6.2832;
        if (d < -3.1416) d += 6.2832;
        const Vec3 v = w.speed();
        along += (v.x * c + v.z * s - along) * 0.12;
        across += (v.z * c - v.x * s - across) * 0.12;
        turning += (d * 60 - turning) * 0.12;
        const auto near = [](double off, double wide) { return std::exp(-off * off / (wide * wide)); };
        const double up = w.upright();
        out.reward += 0.5 + 1.2 * near(along - 18 * forward, 7) + 0.5 * near(across, 5) + 0.8 * near(turning - 1.6 * turn, 0.8) + 0.8 * near(1 - up, 0.12) - 0.4 * w.effort();
        if (forward == 0 && turn == 0 && !w.jumping()) // Rest is rest: no treading on the spot
        {
            double busy = 0;
            for (int part = 1; part < 9; ++part)
                busy += std::min(8.0, w.speedOf(part)) / 8;
            out.reward -= 0.1 * busy;
        }
        const Vec3 spin = w.spin();
        out.reward -= 0.02 * std::min(10.0, std::abs(spin.x) + std::abs(spin.z));
        // Without this it learns to sprawl, which is hard to tip over, and never to leave the ground
        double wide = 0;
        for (int leg = 1; leg < 9; leg += 2)
        {
            const Vec3 hip = w.pose(leg).at, foot = w.pose(leg + 1).at;
            wide += std::hypot(foot.x - hip.x, foot.z - hip.z) / 4;
        }
        if (w.jumping())
            out.reward += 0.12 * std::clamp(w.height() - 10, 0.0, 12.0);
        else
            out.reward += 1.0 * near(w.height() - 9.7, 1.7) - 0.25 * std::max(0.0, wide - 1.6);
    }
    return out;
}

int main(int count, char **args)
{
    const double minutes = count > 1 ? std::stod(args[1]) : 1;
    const std::string file = count > 2 ? args[2] : "network.hpp";
    std::mt19937 random{7};
    std::normal_distribution<double> normal;
    std::vector<double> best(N), mean(N), first(N), second(N);
    for (double &m : mean)
        m = normal(random) * 0.12;
    if (count > 3)
    {
        std::ifstream in{args[3]};
        std::string all{std::istreambuf_iterator<char>(in), {}};
        const char *p = all.c_str() + all.find("LEARNED{") + 8;
        for (double &m : mean)
        {
            char *end;
            m = std::strtod(p, &end);
            p = *end == 'f' ? end + 2 : end + 1;
        }
    }
    const auto network = [](const std::vector<double> &w) { LegNetwork n; std::copy(w.begin(), w.end(), n.weights.begin()); return n; };
    const auto began = std::chrono::steady_clock::now();
    const auto passed = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count() / 60; };
    const auto exam = [&](const std::vector<double> &w, bool reflexes, double &standing)
    {
        const LegNetwork n = network(w);
        double reward[THREADS]{};
        int fell[THREADS]{};
        std::vector<std::thread> threads;
        for (int t = 0; t < THREADS; ++t)
            threads.emplace_back([&, t] { for (int i = t; i < 200; i += THREADS) { const Result r = live(n, 1000000u + i, 0.8, reflexes); reward[t] += r.reward; fell[t] += r.fell; } });
        for (auto &t : threads) t.join();
        standing = 1 - std::accumulate(fell, fell + THREADS, 0) / 200.0;
        return std::accumulate(reward, reward + THREADS, 0.0) / 200;
    };
    double standing, top = exam(mean, false, standing);
    std::printf("no reflexes: %.0f, still standing %.0f%%\n", top, standing * 100);
    top = -1;
    for (int step = 1; passed() < minutes; ++step)
    {
        const double done = passed() / minutes, sigma = 0.07 - 0.04 * done, rate = 0.03 * (1 - 0.8 * done), hard = std::min(1.0, 0.15 + (count > 3 ? 0.85 : 2.0 * done));
        std::vector<std::vector<double>> noise(PAIRS, std::vector<double>(N));
        for (auto &n : noise)
            for (double &x : n)
                x = normal(random);
        const uint32_t seed = random();
        std::vector<double> score(2 * PAIRS);
        std::vector<std::thread> threads;
        for (int t = 0; t < THREADS; ++t)
            threads.emplace_back([&, t]
            {
                for (int i = t; i < 2 * PAIRS; i += THREADS)
                {
                    std::vector<double> w = mean;
                    for (int k = 0; k < N; ++k)
                        w[k] += (i % 2 ? -sigma : sigma) * noise[i / 2][k];
                    const LegNetwork n = network(w);
                    for (int l = 0; l < LIVES; ++l)
                        score[i] += live(n, seed + l, hard).reward;
                }
            });
        for (auto &t : threads) t.join();
        std::vector<int> order(2 * PAIRS);
        std::iota(order.begin(), order.end(), 0);
        std::sort(order.begin(), order.end(), [&](int a, int b) { return score[a] < score[b]; });
        std::vector<double> rank(2 * PAIRS);
        for (int i = 0; i < 2 * PAIRS; ++i)
            rank[order[i]] = i / (2.0 * PAIRS - 1) - 0.5;
        const double b1 = 0.9, b2 = 0.99;
        for (int k = 0; k < N; ++k)
        {
            double g = 0;
            for (int i = 0; i < PAIRS; ++i)
                g += (rank[2 * i] - rank[2 * i + 1]) * noise[i][k];
            g = g / PAIRS - 0.003 * mean[k];
            first[k] = b1 * first[k] + (1 - b1) * g;
            second[k] = b2 * second[k] + (1 - b2) * g * g;
            mean[k] += rate * (first[k] / (1 - std::pow(b1, step))) / (std::sqrt(second[k] / (1 - std::pow(b2, step))) + 1e-8);
        }
        if (step % 20 == 0)
        {
            const double r = exam(mean, true, standing);
            std::printf("%5.1f min, step %d: %.0f, still standing %.0f%%\n", passed(), step, r, standing * 100);
            std::fflush(stdout);
            if (r > top)
            {
                top = r;
                std::ofstream out{file};
                out << "// Written by training/train_walker.cpp\n#pragma once\n#include <array>\nnamespace voxigen\n{\n    constexpr std::array<float, " << N << "> LEARNED{";
                for (int k = 0; k < N; ++k)
                {
                    char text[32];
                    std::snprintf(text, sizeof text, "%.5ff%s", mean[k], k + 1 < N ? "," : "");
                    out << (k % 12 ? " " : "\n        ") << text;
                }
                out << "};\n}\n";
            }
        }
    }
}
