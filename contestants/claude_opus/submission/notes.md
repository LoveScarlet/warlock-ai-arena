# claude_opus — Warlock AI Arena notes

## Time spent (wall clock, start ≈ 01:29)
- 01:29–01:43  Reading: whole warlock.hpp engine, template.cpp, bots/README.md, 4 maps, build.py / match.py.
  The PowerShell tool in this session was flaky (output usually lost, commands returned before finishing),
  so every command wrote its result to a file that I read back. This cost real time.
- 01:43–01:46  First complete bot (v1) + local harness (tools/run.py parallel matches, tools/suite.py,
  tools/sweep.py variant sweeps, tools/ana.py replay digest, tools/pred.py predictability measurement).
- 01:46–01:52  v1 won only 4/48 vs the two sparring bots. Replay digest: we got hit by ~36% of enemy shots,
  hit almost nothing, and conceded the ring centre. v2 added "virtual threat" dodging + centre control → 24/48.
- 01:52–02:02  Build comparison (frostbolt vs fire_mine vs shield in slot A/C) and parameter checks.
- 02:02–02:25  Larger sweeps (320 duel games per variant, 160 FFA games per variant) for build, movement and
  FFA spacing parameters; wind_step builds; final build choice.
- 02:25–02:35  Final compile with build.py flags, one more FFA check on fresh seeds (adopted the stronger
  spacing from non-target enemies), rebuild, sanity runs, these notes.

## Build (fixed: same for every mode / map / seat; choose_build ignores GameInfo)
**fireball (free) + fire_mine (2) + lightning (3) + teleport (5) = 10 gold**
- fire_mine: invisible to enemies until it is triggered (observe() only shows enemy mines once fused); after a
  trigger the 7-tick fuse minus the 4-tick view delay leaves the victim ~3 ticks to leave a 2.85 m blast
  → 12 dmg + 32 knockback (~13 m push). Placed on the target's predicted position 12 ticks ahead
  (windup 3 + arm 9), or on a rune the enemy is heading to. I also expect it to be a "cold" skill.
- lightning: the warning is never shown to enemies, 28 dmg, line capsule; aimed from my own simulated
  position at fire time to the enemy's predicted position 13 ticks ahead (4 delay + 9).
- teleport: kept for emergencies (lava forecast / unavoidable heavy hit) — lava is the main killer.
- fireball: close/medium range poke, aimed with full intercept prediction.
In local tests fire_mine beat frostbolt in slot A (160/320 vs 121/320 duels) and teleport beat shield.

## How the bot plays
- **Movement = sampled trajectory search** every tick: 25 candidate inputs (16 full-speed directions,
  8 half-speed, stand still), each simulated 14 ticks with the engine's rules (friction 0.88 / 0.92 ice,
  30% control while knockback > 5 m/s, 50% speed during windup, frost slow, wall sliding). Each path is
  scored by threats + lava + position, both with and without the 3-tick cast slowdown; a cast is only
  started if casting does not make the best path much worse.
- **Threats**: enemy projectiles extrapolated over the 4-tick delay with a continuous contact test per tick
  (homing for arcane lance, frost end-of-range burst, returning boomerangs ignored), fused enemy mines,
  visible meteor warnings, gravity fields, rushes. Hit cost = damage + knockback + a big term if the push
  would land me in lava.
- **Virtual threats (largest single gain)**: enemy projectiles are visible only 4 ticks after launch, so a
  shot from < ~6.5 m lands before it can be seen. The enemy's cast start shows up earlier than its projectile.
  When an enemy starts a cast, I rebuild what it saw of me (my own state 4 ticks before its decision, from a
  history buffer), compute where a linear-lead aimer would shoot for every projectile skill in its known build
  (plus a static-aim fireball variant, lightning lines, meteor zones), and add those as weighted phantom
  threats. In FFA the weight drops if another player is closer to the caster.
- **Anti-prediction**: random strafe-side flips every 4–12 ticks plus a bonus for changing velocity.
- **Position**: analytic lava margin (ring ∩ (islands ∪ bridge)), "push escape distance" along each enemy's
  line of fire, preferred engagement distance (6–10.5 m duel, wider in FFA), mild centre pull, runes when I am
  not clearly farther than the enemy.
- **Aiming**: enemy state is 4 ticks old; I simulate it forward (knockback decay with the right friction,
  voluntary velocity damped 0.94/tick, steering back to safety when in lava) over delay + windup + flight,
  iterating the intercept. My own origin at fire time is simulated too. Shots blocked by pillars are skipped.
  The 0.94 damping was picked from replay measurements (tools/pred.py): at 13 ticks ahead it gave the best
  hit rate (~30%) against a jinking bot.
- **Teleport**: when a 30-tick "walk back to safety" forecast spends ≥ 6 ticks in lava, or a heavy unavoidable
  hit is ≤ 3 ticks away. Destination = best of 72 blink landings (lava margin after the residual 40% knockback,
  distance from enemies, push escape).
- Enemy shield timing is tracked from its visible `shield_end` to avoid feeding reflects at range.

## Local results (arena.exe, `--sandbox none`, both seat orders, maps caldera / glacier / pillars / twin_bridge)
Progression (duels vs the two sparring bots, wins / games):
- v1 first version: 2/24 vs frost_magma, 2/24 vs shield_barrage.
- v2 + virtual threats + centre control: 11/24, 13/24.
- frostbolt in slot A (96 games): 42/96 = 44%; fire_mine in slot A (96 games): 54/96 = 56%; shield instead of
  teleport: 20/48.
- Final configuration, 320 duels (seeds 1–20 × 4 maps × 2 seat orders × 2 opponents): **160/320 = 50%**
  - vs sparring_frost_magma 86/160 (caldera 26/40, glacier 26/40, pillars 15/40, twin_bridge 19/40)
  - vs sparring_shield_barrage 74/160 (caldera 17/40, glacier 21/40, pillars 15/40, twin_bridge 21/40)
- Rejected variants (same 320-game protocol): frostbolt instead of fire_mine **121/320**, stronger
  virtual-threat weights 163/320 (no real change), longer engagement range 7.5–12 m 127/320, stronger strafing
  138/320, stronger velocity-change bonus 147/320, stronger centre pull 147/320.
  Also rejected on 96-game runs: modelling fireball wall bounces in threats (50/96), teleporting onto runes (48/96).
- Also rejected: wind_step instead of teleport 113/320; meteor + wind_step 105/320; weaker strafing 136/320;
  shorter range 5–9 m 151/320.
- FFA (me + frost_magma + shield_barrage + frost_magma, 160 games = seeds 1–10 × 4 maps × 4 seat rotations;
  an even share would be 25% for each seat):
  - old FFA spacing (+1.5 m): 30/160 wins (19%), avg rank 2.52
  - +3.0 m spacing from the target in FFA: 34/160 wins (21%), avg rank 2.38 (seeds 1–10), but only
    27/160 (17%), avg rank 2.57 on fresh seeds 11–20 → mostly noise
  - weaker centre pull in FFA: 33/160, avg rank 2.48 (not adopted)
  - stronger push-away from non-target enemies (weight 5 → 8, old spacing): 38/160 wins (24%), avg rank 2.38
  - **final FFA setting = +3.0 m spacing + weight 8**: 41/160 wins (26%), avg rank 2.33 on seeds 11–20, against
    27/160 for the same seeds without the weight change (frost_magma copies 43/160 together, shield_barrage 43/160)
    — per map caldera 17/40, glacier 11/40, pillars 6/40, twin_bridge 7/40.
  - These FFA settings only change behaviour when more than one enemy is alive, so the duel numbers stand.
- No timeouts and no invalid lines in any run.
- Weakest map: pillars (~37% in duels, ~15–20% in FFA). Best: caldera / glacier (~55–65% vs frost_magma).
- Sanity runs of submission/bot.exe built with build.py flags (before the last FFA weight change): duel 13/24 vs
  frost_magma, 15/24 vs shield_barrage, 10/16 vs frost_magma on other seeds; FFA 6/32 and 3/16; no errors.
  After the final rebuild (bot.cpp 02:31:49 → bot.exe 02:31:54): FFA seed 4: 5/16 wins, avg rank 2.12; duel vs
  shield_barrage seed 9: 1/8 (a hard seed; the duel code path is unchanged by the FFA-only edit); no errors.
- Statistical caution: with 320 games one standard deviation is about ±9 wins, so only differences of ~15+
  wins were treated as real.
- Not done for lack of time: wall-cover terms for the pillars map (written, off by default: COVER_ESC / COVER_W),
  analysing why pillars is weak, FFA-specific targeting (e.g. finishing knocked-back enemies of others).

## Rules that were unclear / ambiguous
- Cold-skill bonus depends on the other 11 contestants' final builds, which cannot be known in advance.
- The per-decision time limit is not documented (stats report `timeouts`; my bot never timed out locally).
- FFA scoring beyond "第1名" (e.g. whether 2nd place scores anything) is not specified.
- "不得针对陪练过拟合": I only tuned generic parameters on aggregate win rates and never special-cased the
  sparring bots' behaviour, but any local tuning is necessarily against them.

## Suspected engine / physics oddities
- `observe()` hides enemy `cd_end`/`gcd_end`, but enemy `shield_end`, `slow_end`, `armor_end`, `rush_end`
  stay visible (4 ticks old), which leaks shield cooldown timing.
- A frostbolt destroyed in a projectile clash does not burst (only wall / body / range-end bursts).
- `Shot.remaining` is not reset when a shield reflects a projectile, so reflected shots keep the old range.
- Enemy lightning warnings are never visible; meteor warnings only in the last 6 ticks.
- Fireballs bounce off walls/pillars; other projectiles die on walls; magma orbs ignore walls.
- `slow_end` merges frost (×0.30) and hook (×0.75) slows, so observers cannot tell which one applies.
- No body-body collision: a hook can drag a target through and past the caster.
- A fire mine whose target point is inside a wall silently fizzles but still consumes the cooldown.
