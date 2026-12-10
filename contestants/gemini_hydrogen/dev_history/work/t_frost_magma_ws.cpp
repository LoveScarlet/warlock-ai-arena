#include "bot_brain.hpp"
using namespace warlock;
struct B : brain::GenericBot { B() : GenericBot(brain::Config{{FROSTBOLT, MAGMA_ORB, WIND_STEP}}) {} };
WARLOCK_MAIN(B)
