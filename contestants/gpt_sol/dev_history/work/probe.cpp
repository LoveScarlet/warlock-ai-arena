#include "warlock.hpp"

using namespace warlock;

bool run(std::uint64_t seed) {
    Map map;
    map.name = "drain_rune_probe";
    map.islands.push_back({{}, 4.2});
    Arena arena(map, 0, 2, seed);
    arena.set_builds({{DRAIN}, {}});
    bool draining = false;
    std::vector<std::pair<int, double>> pickups;
    double last_healed = 0.;
    while (!arena.finished()) {
        arena.begin_tick();
        const Observation o = arena.observe(0);
        const auto state = arena.frame();
        const double healed = arena.results()[0].healed;
        const auto& a = o.self();
        const auto& b = state.players[1];
        std::vector<Action> actions(2);
        Vec other = unit(b.pos) * std::min(5.05, o.radius - .10);
        if (!o.runes.empty()) {
            const Vec rune = o.runes[0].pos;
            if (norm2(rune - other) < 3.5)
                other = unit(b.pos + rotate(rune, PI * .5) * 1.2) * std::min(5.05, o.radius - .10);
        }
        actions[1].move = limit((other - b.pos) * 6., 1.);
        if (healed != last_healed) {
            pickups.emplace_back(o.tick, healed);
            last_healed = healed;
        }
        if (healed > 60.) {
            if (!draining) {
                actions[0] = {Vec{}, DRAIN, a.pos};
                draining = true;
            }
        } else if (a.hp > 128.0) {
            // Take 25 or more lava ticks between each two rune pickups.
            const double edge = std::min(5.25, o.radius);
            if (arena.info().map.safe(a.pos, o.radius, o.tick)) {
                Vec direction = unit(a.pos);
                if (norm2(direction) < .1) direction = {1, 0};
                actions[0].move = limit((direction * (edge + .19) - a.pos) * 9., 1.);
            }
        } else {
            const Vec goal = o.runes.empty() ? Vec{} : o.runes.front().pos;
            actions[0].move = limit((goal - a.pos) * 6., 1.);
        }
        arena.step(actions);
        for (const auto& e : arena.events()) {
            if (e.actor == 0 && std::string(e.type) == "DRAIN" && e.value < 0.) {
                std::cout << "seed=" << seed << "\n";
                for (const auto& p : pickups) std::cout << "pickup tick=" << p.first << " cumulative=" << p.second << "\n";
                std::cout << "DRAIN tick=" << e.tick << " heal=" << e.value << " detail=" << e.detail
                          << " hp_after=" << arena.frame().players[0].hp << "\n";
                return true;
            }
        }
    }
    return false;
}

int main() {
    for (std::uint64_t seed = 1; seed <= 256; ++seed) if (run(seed)) return 0;
    return 2;
}

