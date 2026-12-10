#include "trial_policy.hpp"

struct RangeBot : warlock_trial::TrialBot {
    RangeBot() : TrialBot({8.8, .48, .95, 14.0, true, 6}) {}
};

WARLOCK_MAIN(RangeBot)