#include "bot_brain.hpp"
using namespace warlock;
struct B : brain::GenericBot { B() : GenericBot(brain::Config{{DRAIN, MAGMA_ORB, TELEPORT}}) {} };
WARLOCK_MAIN(B)
