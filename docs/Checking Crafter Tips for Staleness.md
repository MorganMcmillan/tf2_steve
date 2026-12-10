# Checking Crafter tips for staleness

The Crafter's respawn-screen tips are `Tip_10_1` … `Tip_10_<Tip_10_Count>` in `source-sdk-2013/game/mod_tf/resource/mod_tf_english.txt` (10 = `TF_CLASS_STEVE`). Several quote numbers or behaviour that live in code, so they go stale when the class is rebalanced. Nothing checks this automatically. Re-verify each tip against its source below.

## How to run the check

1. Read every `Tip_10_*` line.
2. For each tip, open the source in the table and compare. Numbers can be ConVar defaults (check the `ConVar` line, not a comment), and a hardcoded literal can differ from its comment.
3. Edit only tips that are wrong. Keep the wording style: plain words ("right-click", "left click"), because Steve's mouse buttons are handled by the HUD (`SteveHandlesKeyInput`), not bound to `+attack` / `+attack2`, so `%+attack2%` key substitution would show the wrong key.
4. If you add or remove a tip, renumber them with no gaps and update `Tip_10_Count`. `CTFTips` reads `Tip_<class>_<n>` for 1..Count (`source-sdk-2013/src/game/client/tf/tf_tips.cpp`), so a missing number shows a blank tip.
5. Keep each tip well under 512 characters (the client copies it into a 512-wide buffer). The longest are 15 and 24.
6. Report what you changed and anything you couldn't verify. Don't fix unrelated strings without asking (see "Known drift" below).

## Tip → source of truth

Paths are under `source-sdk-2013/src/game/` unless they start with `steve_core/`.

| Tip | Claim | Where to verify |
| --- | --- | --- |
| 1 | Any class can ride rails by right-clicking; riders keep firing | `server/tf/steve/steve_weapons_server.cpp` (`FrameUpdatePostEntityThink`, `SteveServer_RideRail`), `steve_grid_server.cpp` (minecart rider section) |
| 2 | Aiming at a rail's end with rails extends it; up/down rails slope | `shared/tf/steve/steve_grid.cpp`, `docs/TF2 Realms Steve Class Design Document.md` (Loadout) |
| 3 | Crouch places wool/TNT on a rail instead of riding | `StevePlaceSlot` in `steve_weapons_server.cpp` |
| 4 | Sword hits in the air are crits (full, rising or falling) | `isMeleeJumpCrit` in `steve_core/include/steve/weapons.h`, header comment in `steve_weapons_server.cpp` |
| 5 | Full-draw bow shot is a crit | `bowIsCrit` in `weapons.h` |
| 6, 7 | Explosions light TNT on a short fuse, and push lit TNT and minecarts | `steve_core/src/steve_explosion.cpp` (`explosionFinalize`, `explosionPushEntities`) |
| 8 | Enemies in flint-and-steel fire burn; teammates are unaffected | `steve_grid_server.cpp` (fire section, `steve_fire_burn_time`) |
| 9 | Wool blocks bullets and sentry fire | `steve_grid_server.cpp` (shot and building collision) |
| 10 | Enemy Pyros ignite wool/TNT; a Pyro's airblast extinguishes fire | `steve_grid_server.cpp` (flame ignite and airblast block) |
| 11 | Blocks cost metal; Dispensers and ammo packs refill it | `Steve_CostOf` and `canAfford` in `steve_grid_server.cpp` |
| 12 | Ender pearl teleports; costs a quarter of your health | `kPearlFallDamage` (5 of 20 half-hearts) in `steve_core/include/steve/weapons.h`, `steve_pearl_damage_scale` in `steve_weapons_server.cpp` |
| 13-16 | Wither is the Ubercharge-style stalemate breaker; opening blast; invulnerable while growing for 11 seconds; shield at half health halves bullets | Wither section of `server/tf/steve/steve_mob_server.cpp` (`makeInvulnerable`, "220 ticks" = 11 s; shield around the `isPowered` and `invulnerable()` checks) |
| 17, 18 | Creeper blast hits everyone nearby and breaks blocks | `steve_mob_server.cpp` (creeper explosion, radius 3) |
| 19 | Zombie egg has the shortest cooldown | `steve_egg_cooldown_*` ConVars in `steve_weapons_server.cpp` (zombie is the lowest). Re-check the whole list whenever any cooldown changes |
| 20, 21 | Vindicator and ravager are strong up close; ravager roars after a stun | `steve_mob_server.cpp` (ravager section) |
| 22 | Skeletons keep distance and shoot | `steve_mob_server.cpp` (skeleton goals) |
| 23 | Wither skeleton hits cause 5 seconds of bleed | `MakeBleed( ..., 5.0f, ...)` in `steve_mob_server.cpp` |
| 24 | Ghasts target enemies near their height; a reflected fireball kills one; only a Pyro airblast reflects | `steve_mob_server.cpp` (ghast), `steve_weapons_server.cpp` (fireball redirect) |
| 25 | Mobs target the nearest visible enemy | `NearestAttackableTargetGoal` comment in `steve_mob_server.cpp` |

## Class select bullets

The three bullets next to the chalkboard on the class select screen are `ClassTips_10_1` … `ClassTips_10_3` (with `ClassTips_10_Count`) in the same file. They are separate from the respawn tips, and each repeats a claim checked above:

| Bullet | Claim | Same as |
| --- | --- | --- |
| 1 | Blocks cost metal; Dispensers and ammo packs refill it | tip 11 |
| 2 | Right-click a rail to ride; riders keep shooting | tip 1 |
| 3 | Flint and steel lights TNT; right-clicking the ground with a spawn egg puts a mob on your team | tips 6, 7, 25 and the mob section of the README |

## What usually goes stale

- ConVar defaults: pearl damage, egg cooldowns, creeper fuse speed, fire burn time, cart speed.
- Wither timings (growth ticks), shield threshold, and the bleed duration.
- New mobs or items. If one is added, consider a tip for it.
- Controls. If binds or hotbar slots change, check tips 1-3 and 8.
- Balance values. Every tunable number is listed in [Steve Balance Tuning.md](Steve%20Balance%20Tuning.md), with its ConVar or `steve_core` constant. When you change one, check any tip or item description that quotes it. Values that tips and descriptions commonly quote: class health (120), speed (300), metal costs (wool 2, rail 2, TNT 8), egg cooldowns, wither growth (11 seconds) and shield (half health), creeper fuse, wither skeleton bleed (5 seconds), and sword and bow crit rules.
- Mob health and damage. Mob health scales with Steve's `health_max`, so changing that also changes what the mob tips and descriptions imply. Check them together.

## Also check the item descriptions

The item descriptions in the same file (`Steve_Item_*_Desc`) quote numbers too and went stale before the tips existed. Check them in the same pass. The code is always the source of truth, never another string.

| Description | Claim | Where to verify |
| --- | --- | --- |
| `Steve_Item_SpawnChicken_Desc` | the ten mobs it lists, in cooldown order; keys 1-9 and 0; per-mob limits | `steve_egg_cooldown_*`; `steve_mob_cap_*`; `SteveEggOrder` in `hud_steve.cpp` |
| `Steve_Item_EggZombie_Desc` | N second cooldown | `steve_egg_cooldown_zombie` |
| `Steve_Item_EggSkeleton_Desc` | N second cooldown | `steve_egg_cooldown_skeleton` |
| `Steve_Item_EggWitherSkeleton_Desc` | N second cooldown; bleeds for 5 seconds | `steve_egg_cooldown_wither_skeleton`; `MakeBleed` in `steve_mob_server.cpp` |
| `Steve_Item_EggCreeper_Desc` | N second cooldown; fuse length | `steve_egg_cooldown_creeper`; `steve_mob_creeper_fuse_speed` (1 = 30 ticks, 2 = 15 ticks = 0.75 s, so "under a second" at the default) |
| `Steve_Item_EggVindicator_Desc` | N second cooldown; hits harder than anything but a ravager | `steve_egg_cooldown_vindicator`; mob damage in `steve_mob_server.cpp` |
| `Steve_Item_EggRavager_Desc` | N second cooldown | `steve_egg_cooldown_ravager` |
| `Steve_Item_EggGhast_Desc` | N second cooldown | `steve_egg_cooldown_ghast` |
| `Steve_Item_EggEnderman_Desc` | N second cooldown; teleports away from projectiles, and toward a target over 16 blocks off | `steve_egg_cooldown_enderman`; `OnTakeDamage_Alive` and `TeleportTowards` in `steve_mob_server.cpp` |
| `Steve_Item_EggMagmaCube_Desc` | N second cooldown; large, medium, small | `steve_egg_cooldown_magma_cube`; `CubeSplit` in `steve_mob_server.cpp` |
| `Steve_Item_EggPiglinBrute_Desc` | N second cooldown; hits as hard as a vindicator | `steve_egg_cooldown_piglin_brute`; the `piglin_brute` row of `kMobStats` |
| `Steve_Item_SummonWither_Desc` | N second cooldown; grows 11 seconds | `steve_egg_cooldown_wither`; Wither growth ticks in `steve_mob_server.cpp` |
| `Steve_Item_Fireball_Desc`, `Steve_Item_EnderPearl_Desc` | cooldown or health cost if quoted | `steve_fireball_cooldown`, `steve_pearl_cooldown`, `steve_pearl_damage_scale` |

All the `steve_egg_cooldown_*` ConVars are in `server/tf/steve/steve_weapons_server.cpp`. Quote the default value in plain words ("3 second cooldown"). The ConVars can be changed on a server, so the text describes the shipped default.

`Steve_Item_Sword_Desc` ("Hits while in the air are crits.") must match `isMeleeJumpCrit` in `steve_core/include/steve/weapons.h` and tip 4. It once said falling hits were mini-crits.

## Editing `mod_tf_english.txt`

The file is UTF-16. Use the Edit tool. `sed` and `grep` in Bash will silently match nothing, which looks like a successful no-op.
