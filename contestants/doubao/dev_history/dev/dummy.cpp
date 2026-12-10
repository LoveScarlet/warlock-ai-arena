#include "warlock.hpp"
using namespace warlock;
struct Dummy {
    Build choose_build(const GameInfo&) { return {}; }
    void init(const GameInfo&) {}
    Action decide(const Observation&) { return {}; }
};
WARLOCK_MAIN(Dummy)
