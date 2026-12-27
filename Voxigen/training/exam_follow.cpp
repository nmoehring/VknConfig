// How well the first network follows what comes with the engine, by itself: how long it stays up, how well, how much it shakes, and what it spends of what it should.
//   ./exam_follow [file with its letters] -- in the folder of the recipes
#include "VoxFollow.hpp"
#include <cstdio>
#include <fstream>
#include <iterator>
using namespace voxigen;
int main(int many, char **args)
{
    const auto read = [](const std::string &f) { std::ifstream in{f}; return std::string{std::istreambuf_iterator<char>(in), {}}; };
    const FollowNetwork network = many > 1 ? FollowNetwork::read(read(args[1])).value() : FollowNetwork::learned();
    double all = 0;
    int count = 0;
    for (const char *name : {"breathe", "wave", "dance", "walk", "sidestep", "turn", "run", "trot", "jump"})
    {
        double up = 0, well = 0, shakes = 0, spends = 0, paces = 0, one;
        int frames = 0;
        for (int who = 0; who < 4; ++who)
        {
            const Motion motion = Motion::read(read(std::string{"motions/"} + name + ".txt"));
            Follower f{Puppet::person(who), motion};
            for (uint32_t s = 0; s < 6; ++s) well += Teacher::live(f, network.numbers(), 800000 + s, 1.2, &one) / 24, up += one / 24;
            const Knowledge knows{network};
            f.help = 0, f.gravity(1), f.wind({}), f.place(0, 0, 0, 0);
            std::vector<Vec3> a(f.rig().parts.size()), b = a;
            for (int t = 0; t < 300 && !f.fallen(); ++t)
            {
                f.steer(f.turns() * t * Follower::FRAME + f.base()), f.step(knows);
                for (size_t k = 0; k < a.size(); ++k) { const Vec3 s = f.rig().parts[k].spin; if (t > 20) shakes += length(s - a[k] * 2 + b[k]) / static_cast<double>(a.size()); b[k] = a[k], a[k] = s; }
                if (t > 20) spends += f.spends() / f.needs(), paces += f.pace(), ++frames;
            }
        }
        std::printf("RESULT %s: up %.2f, well %.3f, shakes %.2f, spends %.2f, pace %.2f\n", name, up, well, shakes / std::max(1, frames), spends / std::max(1, frames), paces / std::max(1, frames));
        all += well, ++count;
    }
    std::printf("RESULT all %.3f\n", all / count);
}
