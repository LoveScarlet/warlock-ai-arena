#include "bot_brain.hpp"
using namespace warlock;
struct B : brain::GenericBot { B() : GenericBot(brain::Config{{FROSTBOLT, GRAVITY, WIND_STEP}}) {} };
WARLOCK_MAIN(B)
