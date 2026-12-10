#include "bot_brain.hpp"

struct TestBot : brain::GenericBot {
    TestBot() : GenericBot(brain::Config{{warlock::FROSTBOLT, warlock::LIGHTNING, warlock::TELEPORT}}) {}
};

WARLOCK_MAIN(TestBot)
