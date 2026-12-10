#include "bot_brain.hpp"
using namespace warlock;
struct B : brain::GenericBot { B() : GenericBot(brain::Config{{DRAIN, FROSTBOLT, TELEPORT}}) {} };
WARLOCK_MAIN(B)
