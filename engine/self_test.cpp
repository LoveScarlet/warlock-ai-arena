#include <fstream>
#include <tuple>
#include "../workspace/warlock.hpp"

#include <cstdlib>
#include <cstring>

using namespace warlock;

namespace {
void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}
bool near(double a, double b) { return std::abs(a - b) < 1e-6; }

Map pair_map(double separation, double island_radius = 3) {
    Map m;
    m.name = "fixture";
    m.islands = {{{-separation / 2, 0}, island_radius}, {{separation / 2, 0}, island_radius}};
    return m;
}

struct Match {
    Arena game;
    std::vector<Event> log;
    Match(Map m, const Build& a, const Build& b, std::uint64_t seed = 331)
        : game(std::move(m), 0, 2, seed) { game.set_builds({a, b}); }
    void actions(Action a = {}, Action b = {}) {
        game.step({a, b});
        log.insert(log.end(), game.events().begin(), game.events().end());
    }
    void step(Action a = {}, Action b = {}) { game.begin_tick(); actions(a, b); }
    void until(int end) { while (game.tick() < end && !game.finished()) step(); }
    Vec pos(int seat) const { return game.frame().players[seat].pos; }
    Action aim(int skill, int target) const { return {{}, skill, pos(target)}; }
    std::vector<Event> events(const char* type, int skill = -1) const {
        std::vector<Event> result;
        for (const auto& e : log) if (!std::strcmp(e.type, type) && (skill < 0 || e.skill == skill))
            result.push_back(e);
        return result;
    }
};

void observation_and_economy() {
    check(valid_build({TELEPORT, SHIELD}), "9-gold shield + teleport");
    check(!valid_build({TELEPORT, SHIELD, FROSTBOLT}), "over-budget build");
    check(!valid_build({FROSTBOLT, FROSTBOLT}) && !valid_build({FIREBALL}), "duplicate/free purchase");
    Match m(pair_map(12), {}, {SHIELD});
    m.step(m.aim(FIREBALL, 1), m.aim(SHIELD, 1));
    for (int t = 1; t <= 8; ++t) {
        m.game.begin_tick();
        const auto own = m.game.observe(0);
        const auto other = m.game.observe(1);
        check(own.delayed_tick == std::max(0, t - 4), "delayed tick");
        check(own.self().cd_end[FIREBALL] == 52 && other.self().shield_end == 10, "own cooldown and shield");
        check(own.players[1].shield_end == (t < 5 ? 0 : 10), "enemy shield must use history");
        check(other.players[0].cd_end[FIREBALL] == (t < 5 ? 0 : 52), "enemy CD must use history");
        check(own.projectiles.size() == (t >= 4 ? 1u : 0u), "own projectile current");
        check(other.projectiles.size() == (t >= 8 ? 1u : 0u), "enemy projectile delay");
        m.actions();
    }
    Arena teams(pair_map(12), 2, 4, 3, {0, 0, 1, 1});
    teams.begin_tick();
    teams.step({Action{{}, -1, {}, 65535}, {}, {}, {}});
    teams.begin_tick();
    check(teams.observe(1).players[0].msg == 65535 && teams.observe(2).players[0].msg == 0, "team message isolation");
    check(near(teams.frame().radius, 17), "four-player initial radius");
    for (auto name : {"caldera", "glacier", "pillars", "twin_bridge"}) {
        std::ifstream map(std::string("workspace/maps/") + name + ".txt");
        Arena layout(read_map(map), 1, 8, 77);
        check(layout.info().spawns.size() == 8, "all maps spawn eight players");
    }
}

void swept_clash_and_reflection() {
    Match m(pair_map(2.60), {FROSTBOLT}, {});
    m.step(m.aim(FROSTBOLT, 1), m.aim(FIREBALL, 0));
    m.until(5);
    const auto clash = m.events("CLASH");
    check(clash.size() == 2 && clash.front().tick == 4, "high-relative-speed swept clash");
    check(near(clash.front().phase, (.775 - .64) / 1.825), "clash time of impact");
    check(m.game.frame().projectiles.size() == 1, "surviving projectile");
    const auto shot = m.game.frame().projectiles.front();
    check(shot.skill == FIREBALL && shot.power == 1 && near(shot.damage, 6) &&
          near(shot.knockback, 6.75), "snapshot power and scaling");

    Match reflect(pair_map(3), {SHIELD}, {SHIELD});
    reflect.step(reflect.aim(FIREBALL, 1));
    reflect.until(4);
    reflect.step({}, reflect.aim(SHIELD, 1));
    reflect.until(6);
    const auto reflected = reflect.game.frame().projectiles.front();
    check(reflected.owner == 1 && near(norm(reflected.velocity), 20.625), "reflection owner and speed");
    reflect.step(reflect.aim(SHIELD, 0));
    check(reflect.game.frame().players[0].gcd_end == 12, "shield must preserve longer GCD");
    reflect.until(11);
    const auto reflects = reflect.events("REFLECT");
    check(reflects.size() == 2 && reflects[1].detail == "absorbed", "second shield absorbs");
    check(reflect.events("HIT").empty(), "reflected shot may not hit through a second shield");
}

void shield_piercing_and_rush() {
    for (const auto& [skill, shield_tick, damage, push] :
         std::vector<std::tuple<int, int, double, double>>{{LIGHTNING, 8, 26, 4}, {METEOR, 23, 18, 0},
                                                         {FIRE_MINE, 17, 12, 0}}) {
        Match m(pair_map(3.0), {skill}, {SHIELD});
        m.step(m.aim(skill, 1), skill == FIRE_MINE ? m.aim(FIREBALL, 0) : Action{});
        m.until(shield_tick);
        m.step({}, m.aim(SHIELD, 1));
        m.until(26);
        const auto hits = m.events("HIT", skill);
        check(hits.size() == 1 && near(hits.front().value, damage), "full spell damage through shield");
        if (push) check(near(norm(hits.front().direction), push), "full lightning impulse through shield");
    }
    Match rush(pair_map(3), {RUSH}, {SHIELD});
    rush.step(rush.aim(RUSH, 1), rush.aim(SHIELD, 1));
    rush.until(10);
    const auto hits = rush.events("HIT", RUSH);
    check(hits.size() == 1 && near(hits.front().value, 10) &&
          near(norm(hits.front().direction), 8.1), "shield rush receives reduced impulse");
    check(rush.events("REFLECT", RUSH).size() == 1 &&
          near(norm(rush.events("HIT", SHIELD).front().direction), 6), "shield rush rebound");

    Match drain(pair_map(10), {DRAIN, SHIELD}, {});
    drain.step(drain.aim(DRAIN, 0));
    drain.step(drain.aim(SHIELD, 0));
    check(drain.game.frame().players[0].cast == DRAIN && drain.game.frame().players[0].gcd_end == 12,
          "shield must not interrupt channel or shorten GCD");
    drain.until(15);
    check(drain.events("DRAIN").size() == 1 && drain.events("DRAIN").front().detail == "completed" &&
          drain.game.frame().players[0].armor_end == 64, "drain completes after exactly 14 ticks");
    Match broken(pair_map(10), {DRAIN}, {});
    broken.step(broken.aim(DRAIN, 0));
    broken.step({{1, 0}, -1, {}});
    check(broken.events("DRAIN").front().detail == "interrupted" &&
          broken.game.frame().players[0].cd_end[DRAIN] == 210, "drain break spends full CD");
}

void lava_map_and_gravity() {
    Match m(pair_map(6, 1.2), {SWAP, TELEPORT}, {});
    m.step({{}, TELEPORT, {0, 3}});
    m.until(12);
    check(near(m.pos(0).x, 0) && near(m.pos(0).y, 3) && m.game.frame().players[0].hp < 100,
          "Blink may land in lava");
    m.step(m.aim(SWAP, 1));
    m.until(200);
    const auto swaps = m.events("SWAP");
    const auto kills = m.events("KILL_LAVA");
    check(swaps.size() == 1 && swaps.front().target == 1 && near(swaps.front().pos.y, 3),
          "Swap may place a target in lava");
    check(kills.size() == 1 && kills.front().actor == 0 && m.game.results()[0].rank == 1,
          "lava kill attributed to swap");

    Map solid = pair_map(6);
    solid.walls.push_back({{2, 0}, 1});
    const auto snapped = physics::blink_landing(solid, {}, {2, 0}, 6.8);
    check(near(snapped.x, .55), "blink snaps to near face of a forbidden destination");
    check(near(physics::blink_landing(solid, {}, {4, 0}, 6.8).x, 4), "blink crosses pillar to legal destination");

    Match field(pair_map(6), {GRAVITY}, {SHIELD});
    field.step({{0, 1}, GRAVITY, {1.7, 0}}, field.aim(FIREBALL, 0));
    field.until(6);
    check(field.game.frame().fields.empty(), "Gravity may not deploy before completing windup");
    field.step({}, field.aim(SHIELD, 1));
    check(field.game.frame().fields.size() == 1 && near(field.game.frame().fields.front().pos.x, 1.7) &&
          near(field.game.frame().fields.front().pos.y, 0), "Gravity deploys at fixed aim through shield");
    field.until(55);
    const auto blooms = field.events("BLAST", GRAVITY);
    check(blooms.size() == 2 && blooms[0].detail == "deploy" && blooms[1].detail == "impact" &&
          near(blooms[0].tick + blooms[0].phase, 6) &&
          near((blooms[1].tick + blooms[1].phase) - (blooms[0].tick + blooms[0].phase), 36) &&
          field.events("CLASH", GRAVITY).empty() && field.events("REFLECT", GRAVITY).empty(),
          "Gravity is nonprojectile and lasts exactly 1.8 seconds");
}

void barrage_and_shrink() {
    Match b(pair_map(1), {FIRE_BARRAGE}, {});
    b.step(b.aim(FIRE_BARRAGE, 1));
    b.until(23);
    const auto fires = b.events("CAST_FIRE", FIRE_BARRAGE);
    const auto hits = b.events("HIT", FIRE_BARRAGE);
    check(fires.size() == 6 && fires.front().tick == 1 && fires.back().tick == 6, "barrage cadence");
    check(hits.size() >= 2 && near(hits[0].value, 6) && near(hits[1].value, 3), "barrage same target attenuation");
    for (const auto& e : fires) check(std::abs(std::atan2(e.direction.y, e.direction.x)) <= PI / 12 + EPS,
                                     "barrage angle bound");

    Match idle(pair_map(4), {}, {});
    idle.until(161);
    idle.game.begin_tick();
    check(idle.game.shrink_rate() == 2 && near(idle.game.frame().radius, 14 - .022), "8s no-damage shrink speed");
    idle.actions();
    idle.until(790);
    check(idle.game.shrink_rate() == 1, "lava damage ends acceleration");
    idle.until(1500);
    check(idle.game.finished() && idle.game.results()[0].rank == 1 && idle.game.results()[1].rank == 1,
          "same lava batch draw");
}
} // namespace

int main() {
    try {
        observation_and_economy();
        swept_clash_and_reflection();
        shield_piercing_and_rush();
        lava_map_and_gravity();
        barrage_and_shrink();
        std::cout << "v1.2 rule self-tests passed\n";
        return EXIT_SUCCESS;
    } catch (const std::exception& e) {
        std::cerr << "v1.2 self-test: " << e.what() << '\n';
        return EXIT_FAILURE;
    }
}