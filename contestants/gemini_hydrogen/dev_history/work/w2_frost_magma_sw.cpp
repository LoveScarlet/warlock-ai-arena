#include "bot_brain.hpp"
using namespace warlock;
struct B : brain::GenericBot { B() : GenericBot(brain::Config{{FROSTBOLT, MAGMA_ORB, SHOCKWAVE}}) {} };
WARLOCK_MAIN(B)
