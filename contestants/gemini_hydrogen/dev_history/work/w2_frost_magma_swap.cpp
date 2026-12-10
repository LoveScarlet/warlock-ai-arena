#include "bot_brain.hpp"
using namespace warlock;
struct B : brain::GenericBot { B() : GenericBot(brain::Config{{FROSTBOLT, MAGMA_ORB, SWAP}}) {} };
WARLOCK_MAIN(B)
