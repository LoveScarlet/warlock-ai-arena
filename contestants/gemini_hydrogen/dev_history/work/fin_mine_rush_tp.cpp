#include "bot_brain.hpp"
using namespace warlock;
struct B : brain::GenericBot { B() : GenericBot(brain::Config{{FIRE_MINE, RUSH, TELEPORT}}) {} };
WARLOCK_MAIN(B)
