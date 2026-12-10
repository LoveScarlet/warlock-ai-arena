#include "bot_brain.hpp"
using namespace warlock;
struct B : brain::GenericBot { B() : GenericBot(brain::Config{{FROSTBOLT, MAGMA_ORB, TELEPORT}}) {} };
WARLOCK_MAIN(B)
