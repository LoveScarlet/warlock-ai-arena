#include "bot_brain.hpp"
using namespace warlock;
struct B : brain::GenericBot { B() : GenericBot(brain::Config{{DRAIN, MAGMA_ORB, WIND_STEP}}) {} };
WARLOCK_MAIN(B)
