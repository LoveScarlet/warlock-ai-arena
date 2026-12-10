#include "trial_policy.hpp"

struct PressBot : warlock_trial::TrialBot {
    PressBot() : TrialBot({5.8, .22, 1.2, 9.0, false, 2}) {}
};

WARLOCK_MAIN(PressBot)