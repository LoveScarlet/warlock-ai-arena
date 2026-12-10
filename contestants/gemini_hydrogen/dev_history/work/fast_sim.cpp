#include "bot_brain.hpp"
#include <atomic>
#include <chrono>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <memory>
#include <mutex>
#include <numeric>
#include <sstream>
#include <thread>

using namespace warlock;

static std::string build_name(const Build& b) {
    std::string s;
    for (size_t i = 0; i < b.size(); ++i) {
        if (i) s += "+";
        s += SKILLS[b[i]].key;
    }
    return s;
}

static int build_cost(const Build& b) {
    int c = 0;
    for (int s : b) c += SKILLS[s].cost;
    return c;
}

struct Stats {
    int duel_games = 0;
    double duel_pts = 0.0;
    int ffa_games = 0;
    int ffa_wins = 0;
    double ffa_rank_sum = 0.0;
    double pub_duel_pts = 0.0;
    int pub_duel_games = 0;
    double syn_duel_pts = 0.0;
    int syn_duel_games = 0;
};

int main() {
    std::vector<std::string> map_paths = {
        "maps/caldera.txt", "maps/glacier.txt", "maps/pillars.txt", "maps/twin_bridge.txt",
        "work/test_maps/syn_ice_ring.txt", "work/test_maps/syn_archipelago.txt", "work/test_maps/syn_gauntlet.txt"
    };
    std::vector<Map> maps;
    std::vector<bool> is_public;
    for (const auto& p : map_paths) {
        std::ifstream f(p);
        if (!f) { std::cerr << "Cannot open " << p << "\n"; return 1; }
        maps.push_back(read_map(f));
        is_public.push_back(p.rfind("maps/", 0) == 0);
    }

    // Diverse candidate pool: mainstream meta + sleeper/cold combinations (<= 10 gold, <= 3 skills)
    std::vector<Build> builds = {
        // Mainstream Meta Benchmarks
        {FROSTBOLT, LIGHTNING, TELEPORT},      // 10g
        {FROSTBOLT, MAGMA_ORB, TELEPORT},      // 10g
        {SHIELD, FIRE_BARRAGE, BOOMERANG},     // 10g
        {SHIELD, LIGHTNING, WIND_STEP},        // 10g
        {SHIELD, FROSTBOLT, HOOK},             // 10g
        {SHIELD, FROSTBOLT, SWAP},             // 10g
        {GRAVITY, METEOR, FROSTBOLT},          // 10g
        {GRAVITY, LIGHTNING, SWAP},            // 10g
        {SHIELD, MAGMA_ORB, FROSTBOLT},        // 10g
        {TELEPORT, DRAIN, LIGHTNING},          // 10g

        // Cold-Pick / Sleeper Synergies (DRAIN=2, WIND_STEP=2, HOOK=3, SHOCKWAVE=4, SWAP=3, FIRE_MINE=2, RUSH=3, ARCANE_LANCE=4)
        {DRAIN, WIND_STEP, SHIELD},            // 9g (2+2+5)
        {DRAIN, WIND_STEP, SHOCKWAVE},         // 8g (2+2+4)
        {DRAIN, SHIELD, HOOK},                 // 10g (2+5+3)
        {DRAIN, SHIELD, LIGHTNING},            // 10g (2+5+3)
        {DRAIN, SHIELD, MAGMA_ORB},            // 10g (2+5+3)
        {DRAIN, SHOCKWAVE, LIGHTNING},         // 9g (2+4+3)
        {DRAIN, SHOCKWAVE, HOOK},              // 9g (2+4+3)
        {DRAIN, SHOCKWAVE, MAGMA_ORB},         // 9g (2+4+3)
        {DRAIN, TELEPORT, HOOK},               // 10g (2+5+3)
        {DRAIN, TELEPORT, MAGMA_ORB},          // 10g (2+5+3)
        {DRAIN, TELEPORT, RUSH},               // 10g (2+5+3)
        {DRAIN, WIND_STEP, GRAVITY},           // 8g (2+2+4)
        {DRAIN, GRAVITY, METEOR},              // 10g (2+4+4)
        {DRAIN, FROSTBOLT, TELEPORT},          // 9g (2+2+5)
        {DRAIN, FROSTBOLT, SHIELD},            // 9g (2+2+5)
        {WIND_STEP, SHOCKWAVE, METEOR},        // 10g (2+4+4)
        {WIND_STEP, SHOCKWAVE, GRAVITY},       // 10g (2+4+4)
        {WIND_STEP, SHOCKWAVE, LIGHTNING},     // 9g (2+4+3)
        {WIND_STEP, SHOCKWAVE, HOOK},          // 9g (2+4+3)
        {WIND_STEP, SHIELD, MAGMA_ORB},        // 10g (2+5+3)
        {WIND_STEP, SHIELD, SWAP},             // 10g (2+5+3)
        {WIND_STEP, SHIELD, HOOK},             // 10g (2+5+3)
        {WIND_STEP, GRAVITY, METEOR},          // 10g (2+4+4)
        {WIND_STEP, LIGHTNING, METEOR},        // 9g (2+3+4)
        {WIND_STEP, HOOK, METEOR},             // 9g (2+3+4)
        {WIND_STEP, HOOK, GRAVITY},            // 9g (2+3+4)
        {HOOK, SHOCKWAVE, RUSH},               // 10g (3+4+3)
        {HOOK, TELEPORT, FROSTBOLT},           // 10g (3+5+2)
        {HOOK, DRAIN, FROSTBOLT},              // 7g -> wait {HOOK, DRAIN, MAGMA_ORB} 8g
        {HOOK, DRAIN, FIRE_BARRAGE},           // 8g
        {DRAIN, FROSTBOLT, SHOCKWAVE},         // 8g
        {DRAIN, FROSTBOLT, ARCANE_LANCE},      // 8g
        {WIND_STEP, FROSTBOLT, ARCANE_LANCE},  // 8g
        {DRAIN, WIND_STEP, FIRE_BARRAGE},      // 7g -> add {DRAIN, WIND_STEP, METEOR} 8g
        {DRAIN, WIND_STEP, METEOR},            // 8g
        {DRAIN, WIND_STEP, LIGHTNING},         // 7g
        {DRAIN, RUSH, SHOCKWAVE},              // 9g
        {DRAIN, RUSH, LIGHTNING},              // 8g
        {DRAIN, SWAP, SHOCKWAVE},              // 9g
        {DRAIN, SWAP, LIGHTNING},              // 8g
        {WIND_STEP, RUSH, METEOR},             // 9g
        {WIND_STEP, SWAP, METEOR},             // 9g
        {FIRE_MINE, SHOCKWAVE, GRAVITY},       // 10g
        {FIRE_MINE, DRAIN, SHIELD},            // 9g
        {FIRE_MINE, TELEPORT, LIGHTNING},      // 10g
        {BOOMERANG, DRAIN, SHIELD},            // 9g
        {BOOMERANG, WIND_STEP, SHIELD},        // 9g
        {BOOMERANG, SHOCKWAVE, DRAIN},         // 8g
    };

    // Deduplicate and verify valid_build
    std::vector<Build> valid_builds;
    for (auto b : builds) {
        std::sort(b.begin(), b.end());
        if (!valid_build(b)) continue;
        bool dup = false;
        for (const auto& vb : valid_builds) if (vb == b) { dup = true; break; }
        if (!dup) valid_builds.push_back(b);
    }
    int N = int(valid_builds.size());
    std::cout << "Testing " << N << " builds across " << maps.size() << " maps..." << std::endl;

    std::vector<Stats> stats(N);
    std::mutex mtx;
    auto t0 = std::chrono::steady_clock::now();

    // Step 1: Screening vs 6 strong anchors (all 7 maps x 1 seed x 2 seats = 84 games/build)
    std::vector<int> anchors = {0, 1, 2, 3, 4, 6};
    std::atomic<int> next_idx{0};
    int num_threads = std::max(1u, std::thread::hardware_concurrency());
    std::vector<std::thread> pool;

    auto run_duel = [&](int i, int j, int m_idx, uint64_t seed) {
        Arena arena(maps[m_idx], 0, 2, seed);
        arena.set_builds({valid_builds[i], valid_builds[j]});
        brain::GenericBot b0(brain::Config{valid_builds[i]});
        brain::GenericBot b1(brain::Config{valid_builds[j]});
        b0.init(arena.info());
        b1.init(arena.info());
        while (!arena.finished()) {
            arena.begin_tick();
            std::vector<Action> acts(2);
            acts[0] = b0.decide(arena.observe(0));
            acts[1] = b1.decide(arena.observe(1));
            arena.step(acts);
        }
        const auto& res = arena.results();
        double p0 = res[0].rank < res[1].rank ? 1.0 : (res[0].rank == res[1].rank ? 0.5 : 0.0);
        return p0;
    };

    for (int th = 0; th < num_threads; ++th) {
        pool.emplace_back([&]() {
            while (true) {
                int i = next_idx.fetch_add(1);
                if (i >= N) break;
                Stats local;
                for (int a : anchors) {
                    for (int m = 0; m < int(maps.size()); ++m) {
                        for (uint64_t seed = 1; seed <= 1; ++seed) {
                            double p0 = run_duel(i, a, m, seed);
                            double p1 = 1.0 - run_duel(a, i, m, seed);
                            double pts = p0 + p1;
                            local.duel_pts += pts;
                            local.duel_games += 2;
                            if (is_public[m]) { local.pub_duel_pts += pts; local.pub_duel_games += 2; }
                            else { local.syn_duel_pts += pts; local.syn_duel_games += 2; }
                        }
                    }
                }
                std::lock_guard<std::mutex> lk(mtx);
                stats[i] = local;
            }
        });
    }
    for (auto& t : pool) t.join();
    auto t1 = std::chrono::steady_clock::now();
    double sec = std::chrono::duration<double>(t1 - t0).count();
    std::cout << "Duel screen finished in " << std::fixed << std::setprecision(2) << sec << "s\n";

    std::vector<int> order(N);
    std::iota(order.begin(), order.end(), 0);
    std::sort(order.begin(), order.end(), [&](int a, int b) {
        return stats[a].duel_pts / stats[a].duel_games > stats[b].duel_pts / stats[b].duel_games;
    });

    std::cout << "\n=== TOP 25 BUILDS (1v1 vs 6 Meta Anchors, 168 games each) ===\n";
    for (int rank = 0; rank < std::min(25, N); ++rank) {
        int idx = order[rank];
        const auto& st = stats[idx];
        std::cout << std::setw(2) << (rank + 1) << ". [" << std::setw(2) << build_cost(valid_builds[idx]) << "g] "
                  << std::left << std::setw(34) << build_name(valid_builds[idx]) << std::right
                  << " | ALL=" << std::setprecision(1) << 100.0 * st.duel_pts / st.duel_games << "%"
                  << " | PUB=" << 100.0 * st.pub_duel_pts / st.pub_duel_games << "%"
                  << " | SYN=" << 100.0 * st.syn_duel_pts / st.syn_duel_games << "%\n";
    }

    // Step 2: Run 4-player FFA among top 16 builds (400 random 4-tuples across all 7 maps)
    int K = std::min(16, N);
    std::vector<int> topK(order.begin(), order.begin() + K);
    std::atomic<int> ffa_idx{0};
    int total_ffa = 448; // 64 per map
    std::vector<Stats> ffa_stats(K);
    pool.clear();
    for (int th = 0; th < num_threads; ++th) {
        pool.emplace_back([&]() {
            while (true) {
                int g = ffa_idx.fetch_add(1);
                if (g >= total_ffa) break;
                int m = g % int(maps.size());
                uint64_t seed = 100 + g;
                // Deterministic pseudo-random 4 distinct topK picks
                uint64_t h = seed * 6364136223846793005ULL + 1442695040888963407ULL;
                std::vector<int> picked;
                while (int(picked.size()) < 4) {
                    h = h * 6364136223846793005ULL + 1442695040888963407ULL;
                    int c = int((h >> 32) % K);
                    if (std::find(picked.begin(), picked.end(), c) == picked.end()) picked.push_back(c);
                }
                std::vector<Build> bs;
                std::vector<std::unique_ptr<brain::GenericBot>> bots;
                for (int idx : picked) bs.push_back(valid_builds[topK[idx]]);
                Arena arena(maps[m], 1, 4, seed);
                arena.set_builds(bs);
                for (int s = 0; s < 4; ++s) {
                    bots.push_back(std::make_unique<brain::GenericBot>(brain::Config{bs[s]}));
                    bots.back()->init(arena.info());
                }
                while (!arena.finished()) {
                    arena.begin_tick();
                    std::vector<Action> acts(4);
                    for (int s = 0; s < 4; ++s) acts[s] = bots[s]->decide(arena.observe(s));
                    arena.step(acts);
                }
                const auto& res = arena.results();
                std::lock_guard<std::mutex> lk(mtx);
                for (int s = 0; s < 4; ++s) {
                    int kidx = picked[s];
                    ffa_stats[kidx].ffa_games++;
                    ffa_stats[kidx].ffa_rank_sum += res[s].rank;
                    if (res[s].rank == 1) ffa_stats[kidx].ffa_wins++;
                }
            }
        });
    }
    for (auto& t : pool) t.join();

    std::cout << "\n=== 4p FFA AMONG TOP 16 BUILDS ===\n";
    std::vector<int> f_ord(K);
    std::iota(f_ord.begin(), f_ord.end(), 0);
    std::sort(f_ord.begin(), f_ord.end(), [&](int a, int b) {
        double wa = double(ffa_stats[a].ffa_wins) / std::max(1, ffa_stats[a].ffa_games);
        double wb = double(ffa_stats[b].ffa_wins) / std::max(1, ffa_stats[b].ffa_games);
        return wa > wb;
    });
    for (int r = 0; r < K; ++r) {
        int kidx = f_ord[r];
        int orig = topK[kidx];
        const auto& fs = ffa_stats[kidx];
        const auto& ds = stats[orig];
        std::cout << std::setw(2) << (r + 1) << ". " << std::left << std::setw(34) << build_name(valid_builds[orig]) << std::right
                  << " | FFA_1st=" << std::setprecision(1) << 100.0 * fs.ffa_wins / std::max(1, fs.ffa_games) << "%"
                  << " (avgR=" << std::setprecision(2) << fs.ffa_rank_sum / std::max(1, fs.ffa_games) << ")"
                  << " | 1v1=" << std::setprecision(1) << 100.0 * ds.duel_pts / ds.duel_games << "%\n";
    }
    return 0;
}
