# Client Prediction

How the Crafter's own game shows what his clicks do before the server answers, and how the server stays in step. All of it is skipped when the player has `cl_predictweapons 0`, which is also what the server reads (`IsPredictingWeapons`) to decide whether to leave the shooter out of a sound or effect.

## The idea

Steve's clicks are `IN_ATTACK` and `IN_ATTACK2` in the usercmd. The server runs them in `SteveServer_RunCommand` (`steve_weapons_server.cpp`, called from `CTFPlayer::PostThink`, once per command) and the client runs the same rules in `SteveClient_RunCommand` (`c_steve_grid.cpp`, called from `C_TFPlayer::PostThink`, once per predicted command). The client gets the answer immediately; the server's reply only confirms it. Wherever the client can't be sure, it does nothing and the server's result arrives as it always did.

## What is predicted

| Action | On the client | The server |
| --- | --- | --- |
| Placing a block | `C_SteveGrid::PredictBlock` sets it in the client's copy of the grid and rebuilds collision; plays the place sound | Places it; the owner is left out of the sound |
| Breaking a block | A 20 Hz mining mirror advances the crack and breaks the block with its sound | Mines as before; `SteveServer_SetMiner` leaves the miner out of the break sound |
| Melee swing | Plays the swing sound; the attack indicator empties from the predicted swing (`SteveMeleeRechargeLeft`) | Lag-compensated hit; owner left out of the sound |
| Bow, crossbow, pearl, fireball, wind charge | Plays the sound and flies its own copy of the shot | Spawns the shot; owner left out of the sound; his copy of the shot is hidden once it arrives |
| Crossbow loading, firing, and its creaks | `C_TFPlayer::IsSteveCrossbowLoaded` answers with the state he has just made (loaded on a full-charge release, empty on firing) until the server's catches up, so the held crossbow, the hotbar icon and the next click agree at once; plays the string's sounds as he charges | Tracks the same state; leaves the owner out of those sounds |
| Flint and steel | Runs `igniteTeam` on the client's copy of the blocks (with the map's real floors, walls and brushes) and draws the fire at once (`PredictFire`; confirmed by the server's fire message, dropped if nobody answers); lighting TNT removes the block and shows a stand-in primed TNT until the server's arrives; plays the sounds | Lights it; leaves the owner out of the flint and priming sounds |
| Mace smash | When its own swing (a trace against what he sees) hits something after a long enough fall, stops his fall and bounces him with the wind burst in that same command, and plays the smash and burst; a smash the server didn't make is dropped once the server's state is past that command | Makes the smash in the same command with the same shared effect (`STEVE_EFFECT_MACE`), tells the client, and leaves him out of its sounds and gust; both keep the fall distance per command |
| Placement refusals | Knows the no-build zones (below) and the setup lock, so it shows no block there, hides the preview, and plays the refusal sound | Refuses; leaves the owner out of the refusal sound, except for metal |
| An arrow's landing | Plays `Steve.entity.arrow.hit` when its own flight hits a block or the map | Leaves the owner out of it for those hits (a hit on a player is still the server's) |
| Burst of his own shot on himself | Pushes or teleports him at the command the burst lands at; plays the burst's sound and smoke | Applies the same effect at that command; leaves him out of the sound and smoke |
| Spawn Egg Chicken | Draws the picked mob see-through where it will go, then opaque there when placed | Places the mob and sends the client back to its last weapon; the client's stand-in goes when it arrives |
| Every projectile (everyone's) | Flies it from its replicated state | Replicates its exact state after each sim tick |

## Blocks

`PredictBlock` records `{cell, before, predicted, expiry}` and sets the block. When a block message arrives (`ReceiveFragment`) the predictions are taken back, the message applied, and the predictions it didn't touch put back. `BlockGrid::setBlockState` only records real changes, so a cell the server set shows up in the changes, even when it set what we predicted, and is the server's from then on. A prediction nobody answered within the round trip plus 0.3 s is undone (`C_SteveGrid::ClientThink`). A section or clear message replaces whole parts of the grid without recording changes, so it drops the predictions.

## Shots

`steve_shots.h` works out what a shot starts as (position, motion, acceleration) from the shooter's eye, view angles, velocity and footing, and draws its random numbers (the bow's inaccuracy, the pearl's spread) from the command's shared random seed (`CBaseEntity::GetPredictionRandomSeed`) instead of the world's. The server uses it when it runs the command, and the client when it predicts the same command, so the two fly the same path.

The client flies each shot with the same steve_core code (`tickArrow`, `tickPearl`, `tickFireball`) on its copy of the blocks and the map's brushes (`CSteveClientHooks::worldClip`). It can't see players, so a hit on one is the server's: the server's copy is removed, and the predicted one goes with it. When the server's copy arrives (`OnDataChanged`) it is matched, oldest first, with a waiting predicted shot of the same type and owner and hidden. The hiding is in `DrawModel` as well as `ShouldDraw`: the engine only asks `ShouldDraw` when visibility is updated, which happens before the match, so `ShouldDraw` alone left both copies on screen. A predicted shot nobody matches within the round trip plus 0.6 s is dropped.

## Smooth projectiles

Every projectile replicates its exact state after the server's last sim tick (`STEVE_PROJECTILE_NETVARS`: position, motion, a stopped flag, and the projectile's own regular clock `m_flSimTime`; fireballs also carry their acceleration and inertia). Each client restarts its own sim from that state on every snapshot and replays the ticks up to where the server is now (`SteveProjOrigin`). Ticks are deterministic, so when the two agree the replay lands where the client already was.

## Bursts on the shooter

A wind charge or fireball that hits a block or the map pushes its own shooter; a pearl teleports him. The effect has to land at the same command on both sides, or the client would be corrected:

- Both sides know the command that fired the shot (`CurrentCommandNumber`) and count the shot's sim ticks, so both work out the same landing command (`SteveBurstCommand`).
- Both work out the effect from the shooter's state *at that command* (`SteveApplySelfEffect`), so they agree.
- The server's own flight runs on its clock, which trails the shooter's commands, so the burst it finds would often land a command or two after the client's. The client would then be corrected back and forth until the server caught up (the pearl's oscillation). So the server runs the flight ahead on a copy when the shot is fired (`SteveForeseePearl`, `SteveForeseeFireball`; ticks are deterministic and side-effect free), and queues the effect then for the burst's command. It tells the client (the `SteveSelfEffect` message), and when the real burst comes it checks it against the foreseen one (`SteveBurstQueued`). If the burst is somewhere else (a player stepped in, a block changed), the queued effect is taken back (a `STEVE_EFFECT_NONE` message) and the real one queued for the next command.
- The client applies the effect every time that command is predicted, not only the first, because prediction re-runs the commands the server hasn't acknowledged from the state the server last sent.
- Both sides use the same rule for whether a burst is predicted (`SteveBurstIsPredicted`: it hit a block or the map, and was near its shooter). Only then does the server leave the shooter out of the burst's sound and smoke. Anything else is exactly as before.
- His own fireball's push is `SteveApplySelfEffect`'s formula (TF's knockback for a blast on its own attacker); the server undoes TF's own push on him in that case.

## No-build zones

`func_nobuild` and respawn rooms exist only on the server, so it sends each Crafter's client the active ones as boxes (`SteveNoBuild`, when they change and with a join's sync). A box is a little wider than a slanted brush, which only makes the client not try to place there. The attackers' setup lock comes from the game rules (`InSetup` and the replicated `tf_attack_defend_map`) and `steve_ignore_nobuild` is replicated.

## Health

What a burst costs him (a fireball's blast, a pearl's fall) is taken off the health he sees at once (`C_TFPlayer::GetHealth`), and dropped from the pending amount as his networked health falls, which is the server catching up. The amounts are the client's working out of the damage, so the hearts may settle a point differently when the server's arrives.

## A flight that sees players

The client's flights stop at players and Steve's mobs as the client sees them (`CSteveClientHooks::playerClip`, `SteveClientMobClip`), so a predicted shot at a player doesn't play a landing behind them. They see them where interpolation puts them, so a fast target can still differ from the server's; then the server's own sound and effects arrive as they always did.

## Not predicted

The goat horn, boarding a minecart, and anything that touches another player (damage, hit sounds, knockback of enemies).

## Checking it

Join a server (or a listen server with a second client) and add latency on the client: `net_fakelag 150` and `net_fakejitter 20` (needs `sv_cheats 1` on a listen server). With `cl_predictweapons 1`:

- Wool shows, and you collide with it, the moment you click; placing in a no-build zone shows the block and then removes it after about half a second.
- Holding left click on wool shows the crack growing and breaks it with its sound; no flicker back.
- Bow, crossbow, pearl, fireball and wind charge shots leave the moment you fire. Each sound plays once.
- Wind charge or fireball at your feet pushes you the moment it lands, with its sound and smoke; a pearl at a wall teleports you the moment it lands. Shooting at an enemy in front of a wall doesn't push you early.
- The Spawn Egg Chicken shows the mob at once; in a no-build zone it isn't shown, and the menu's mob picks go to the server (`steve_egg_pick`) before the right click.
- Other players' arrows, pearls and fireballs fly smoothly at any `cl_updaterate`.

With `cl_predictweapons 0` nothing above is predicted and everything behaves as it did before.
