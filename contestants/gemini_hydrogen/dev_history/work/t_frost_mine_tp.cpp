#include "bot_brain.hpp"
using namespace warlock;
struct B : brain::GenericBot { B() : GenericBot(brain::Config{{FROSTBOLT, FIRE_MINE, TELEPORT}}) {} };
WARLOCK_MAIN(B)
