#include "bot_brain.hpp"
using namespace warlock;
struct B : brain::GenericBot { B() : GenericBot(brain::Config{{GRAVITY, METEOR, FROSTBOLT}}) {} };
WARLOCK_MAIN(B)
