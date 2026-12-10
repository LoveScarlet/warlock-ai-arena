#include "bot_brain.hpp"
using namespace warlock;
struct B : brain::GenericBot { B() : GenericBot(brain::Config{{FROSTBOLT, METEOR, WIND_STEP}}) {} };
WARLOCK_MAIN(B)
