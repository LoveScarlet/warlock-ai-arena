#include "bot_brain.hpp"
using namespace warlock;
struct B : brain::GenericBot { B() : GenericBot(brain::Config{{MAGMA_ORB, METEOR, WIND_STEP}}) {} };
WARLOCK_MAIN(B)
