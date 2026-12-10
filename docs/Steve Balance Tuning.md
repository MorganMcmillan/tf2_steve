# Steve Balance Tuning

Where to change Steve's numbers, and whether each change needs a rebuild. Paths are relative to the repository root. The game code lives in the `source-sdk-2013/` submodule.

## Class and movement

| Value | Where | Default |
| --- | --- | --- |
| Max speed | `source-sdk-2013/game/mod_tf/scripts/playerclasses/steve.txt` (`speed_max`) | 300 |
| Max health | same file (`health_max`) | 120 |
| Ammo caps | same file (`AmmoMax`): primary and secondary 48, metal 200, ender pearls 8, fireballs 16 | |
| Jump height scale | `source-sdk-2013/src/game/shared/tf/tf_gamemovement.cpp` (`steve_jump_height_scale`) | 1.2 |

Steve's max health also sets mob health, because mobs are scaled from it (see Mobs below).

## Building

| Value | Where | Default |
| --- | --- | --- |
| Wool cost (metal) | `source-sdk-2013/src/game/shared/tf/steve/steve_grid.cpp` (`steve_cost_wool`) | 2 |
| Ice, planks, end stone and obsidian cost (metal) | same file (`steve_cost_ice`, `steve_cost_planks`, `steve_cost_end_stone`, `steve_cost_obsidian`) | 1, 4, 20, 100 |
| Rail cost (metal) | same file (`steve_cost_rail`) | 2 |
| TNT cost (metal) | same file (`steve_cost_tnt`) | 20 |
| Placement reach | same file (`steve_reach`) | 7 blocks |
| Rail range (server-owned, needs `sv_cheats`) | same file (`steve_rail_range`) | 4 |
| Placement repeat delay (seconds between blocks while right click is held) | `source-sdk-2013/src/game/server/tf/steve/steve_weapons_server.cpp`, `w.flNextPlace` (line 1003). Not a ConVar, so changing it needs a server rebuild. | 0.1 (Minecraft repeats every 4 ticks, 0.2 s, so Steve places twice as fast) |
| Block HP: wool, TNT, rail, ladder | `steve_core/include/steve/world.h`, `BlockHealthConfig` | 100, 25, 40, 40 |
| Block HP: ice, planks, end stone, obsidian | same struct | 25, 150, 300, 1000 |
| Block hardness and blast resistance of those four (mining time, how far TNT reaches through them) | `steve_core/include/steve/block_state.h` (`hardness`), scaled from HP at 0.8 per 100 | 0.2, 1.2, 2.4, 8 |
| Damage to blocks | `source-sdk-2013/src/game/server/tf/steve/steve_grid_server.cpp` (`steve_block_damage_scale`) | 1 |
| TNT damage per half-heart | same file (`steve_tnt_damage_scale`) | 3 |
| TNT knockback scale | same file (`steve_tnt_knockback_scale`) | 0.5 |
| Fire afterburn (seconds) | same file (`steve_fire_burn_time`) | 3 |
| Flamethrower range to wool and TNT (blocks) | same file (`steve_flame_range`) | 5.5 |
| Minecart speed | same file (`steve_cart_speed`), max 0.9 | 0.8333 |
| Enemy damage ignites TNT | same file (`steve_enemy_ignites_tnt`) | 0 |

Only `steve_block_damage_scale` is a ConVar among the block HP values. The block HP values have no ConVar, so changing them means editing `steve_core` and rebuilding.

Which block the Crafter places with key 3 is his loadout's building slot (wool by default). Ice is slippery to stand on (the engine's `ice` surface, friction 0.1). The team planks burn like oak planks (flame 5, burn 20); wool burns, ice, end stone and obsidian don't.

## Weapons

ConVars, in `source-sdk-2013/src/game/server/tf/steve/steve_weapons_server.cpp`:

| Value | ConVar | Default |
| --- | --- | --- |
| Arrow damage scale | `steve_arrow_damage_scale` | 1 |
| Sword damage scale | `steve_sword_damage_scale` | 1 |
| Sword reach (blocks), shared by the axe, pickaxe and hoe | `steve_sword_reach` | 3 |
| Pickaxe kill speed boost (s) | `steve_pickaxe_boost_time` | 3 |
| Hoe heal per jump-crit (fraction of max health) | `steve_hoe_heal_fraction` | 0.2 |
| Hoe heal per full-meter, non-crit hit (fraction of max health) | `steve_hoe_charged_heal_fraction` | 0.1 |
| Ender pearl fall damage scale | `steve_pearl_damage_scale` | 1 |
| Ender pearl cooldown (s) | `steve_pearl_cooldown` | 1 |
| Fireball cooldown (s) | `steve_fireball_cooldown` | 1 |
| Fireball blast damage scale | `steve_fireball_damage_scale` | 2 |
| Fireball blast radius (Hammer units) | `steve_fireball_radius` | 146 |
| Wind charge cooldown (s) | `steve_wind_charge_cooldown` | 0.5 |
| Wind charge push scale (Steve's own push; enemies get the Pyro airblast's) | `steve_wind_charge_knockback_scale` | 1 |
| Hammer units per second of push per block/tick of Minecraft knockback, for the wind charge, wind burst and mace knockback (Minecraft's own is 960; TF2's gravity is weaker) | `steve_wind_speed` | 500 |
| Mace smash bonus damage scale | `steve_mace_smash_scale` | 1 |
| Mace smash knockback scale (enemies near the victim) | `steve_mace_knockback_scale` | 0.5 |
| Mace wind burst level (0 off, 1-3) | `steve_mace_wind_burst_level` | 1 |
| Spawn Egg Chicken cooldowns (s, started afresh at every respawn) | `steve_egg_cooldown_<mob>` | zombie 9, skeleton 16, wither skeleton 70, creeper 24, vindicator 55, ghast 40 (ravager 90 and wither 200 are only for `steve_spawn_mob`'s tests) |
| Most of a mob alive at once, per Crafter | `steve_mob_cap_<mob>` | zombie 10, skeleton 6, creeper 4, ghast 2, wither skeleton 1, vindicator 1 |

Weapon damage is Minecraft's half-hearts × Steve's max health ÷ 20 × the scale above, the same conversion mobs use (`steve::mobTf2Scale`, via `SteveTfScale()` in `steve_weapons_server.cpp`). So raising `health_max` raises his weapon damage along with mob health and damage, and a scale of 1 means exactly Minecraft's hearts. The base half-hearts are the sword's `kSwordDamage` (6, the iron sword), the pearl's `kPearlFallDamage` (5, a quarter of his health at any `health_max`), the fireball's `kFireballImpactDamage` (6, applied to the whole rocket-style blast) and the bow's and crossbow's arrow physics. At 120 health that is 36 for a full-strength sword swing, 30 for a pearl and 72 for a fireball (its scale defaults to 2). Arrow damage to blocks is a fixed 10.5 and does not scale. The fireball's radius is still a Soldier rocket's.

Minecraft-derived constants, in `steve_core/include/steve/weapons.h`. These are not ConVars, so changing them needs a rebuild:

| Value | Line | Default |
| --- | --- | --- |
| Bow draw speed multiplier | 18 | 1.5 |
| Arrow base damage | 28 | 2.0 |
| Crossbow charge ticks | 32 | 25 |
| Crossbow arrow velocity | 33 | 3.15 |
| Crossbow inaccuracy | 34 | 1.0 |
| Multishot spread (degrees) | 39 | 0, -10, 10 |
| Pearl velocity | 62 | 1.5 |
| Pearl gravity | 64 | 0.03 |
| Pearl cooldown (ticks) | 65 | 20 |
| Pearl fall damage (half-hearts) | 66 | 5 |
| Fireball acceleration | 72 | 0.1 |
| Fireball inertia | 73 | 0.95 |
| Sword attack speed | 89 | 1.6 |
| Sword damage (half-hearts) | 90 | 6 |
| Diamond axe attack speed / damage | `kDiamondAxe` in `weapons.h` | 1.0 / 9 |
| Diamond pickaxe attack speed / damage | `kDiamondPickaxe` | 1.2 / 5 |
| Netherite hoe attack speed / damage | `kNetheriteHoe` | 4.0 / 1 |
| Mace attack speed / damage | `kMace` | 0.6 / 6 |
| Mace smash bonus (half-hearts per block fallen: 4 up to 3 blocks, 2 up to 8, then 1; none under 1.5) | `maceSmashBonus` | |
| Wind burst knockback multiplier, levels I-III | `kWindBurstKnockback` | 1.2 / 1.75 / 2.2 |
| Wind charge speed / burst radius / burst knockback | `kWindChargeVelocity`, `kWindChargeRadius`, `kWindChargeKnockback` | 1.5 / 1.2 / 1.22 |

The item scripts in `source-sdk-2013/game/mod_tf/scripts/items/items_steve.txt` and `tf_weapon_steve_*.txt` set each weapon's slot, icon and class use. Their `Damage` fields are 0 and do not set damage.

## Mobs

ConVars, in `source-sdk-2013/src/game/server/tf/steve/steve_mob_server.cpp`:

| Value | ConVar | Default |
| --- | --- | --- |
| Walking speed scale | `steve_mob_speed_scale` | 1 |
| Most mobs alive at once | `steve_mob_max` | 24 |
| Knockback from a mob's hit | `steve_mob_knockback_scale` | 0.5 |
| Zombie hit damage | `steve_mob_zombie_damage_scale` | 1 |
| Skeleton arrow damage | `steve_mob_skeleton_damage_scale` | 1 |
| Wither skeleton sword and bleed | `steve_mob_wither_skeleton_damage_scale` | 1 |
| Creeper explosion | `steve_mob_creeper_damage_scale` | 1 |
| Vindicator axe | `steve_mob_vindicator_damage_scale` | 1 |
| Ghast fireball | `steve_mob_ghast_damage_scale` | 1 |
| Wither skulls and spawn blast | `steve_mob_wither_damage_scale` | 1 |
| Ravager bite and roar | `steve_mob_ravager_damage_scale` | 1 |
| Creeper fuse speed (1 to 30) | `steve_mob_creeper_fuse_speed` | 2 |
| Ghast fire rate (1 to 20) | `steve_mob_ghast_fire_rate` | 2 |
| Skeleton fire rate (0.1 to 13) | `steve_mob_skeleton_fire_rate` | 1 |
| Movement hull max height and width (blocks) | `steve_mob_max_hull_height`, `steve_mob_max_hull` | 2.5, 1.25 |
| Ravager roar knockback cap | `steve_mob_roar_knockback_max` | 1.5 |
| Spawn egg reach (blocks) | `steve_mob_spawn_reach` | 5 |
| Lead reach (blocks) | Not a ConVar: hard-coded `3.0f * STEVE_BLOCK_HU` in `SteveServer_LeashUse`, `steve_mob_server.cpp` line 1928. Changing it needs a server rebuild. | 3 (Minecraft's entity reach) |

Base stats, in `steve_core`:

- `steve_core/src/steve_mobs.cpp`, `kMobStats` (line 20): each mob's base health, speed and attack numbers.
- `steve_core/include/steve/mobs.h`: timings and radii, including the ravager (lines 104-106), vindicator (134-136), creeper (169-170) and wither (255-261).

### Mob health

Each mob's base health is the `hp` column of `kMobStats`, in Minecraft half-hearts (2 per heart). It is converted to TF2 health with `mobTf2Scale` (`steve_core/include/steve/mobs.h`, line 57): TF2 health = `hp` × Steve's max health ÷ 20, rounded. At the default `health_max` of 120 that is × 6. Changing `health_max` changes every mob's health too.

| Mob | `hp` (half-hearts) | Hearts | TF2 health at 120 |
| --- | --- | --- | --- |
| Zombie | 20 | 10 | 120 |
| Skeleton | 20 | 10 | 120 |
| Wither skeleton | 20 | 10 | 120 |
| Creeper | 20 | 10 | 120 |
| Vindicator | 24 | 12 | 144 |
| Ravager | 100 | 50 | 600 |
| Ghast | 40 | 20 | 240 |
| Wither | 300 | 150 | 1800 (spawns at a third, 600, and is invulnerable while growing) |
| Chicken | 4 | 2 | 24 (never fights; it carries a jockey) |

The wither's spawn health is set in `steve_mob_server.cpp` (`makeInvulnerable`), not in `kMobStats`, so change its table value and that code together.

### Mob damage

Mob damage uses the same scale as mob health. Each hit is `dmg` from `kMobStats` (which includes the held weapon) × TF2 scale × that mob's `steve_mob_*_damage_scale` ConVar. The ConVar defaults are Minecraft units scaled for the default 120 health (× 6), so a zombie's 3 half-hearts is 18 TF2 damage. Raising Steve's `health_max` therefore raises mob damage, bleed, the ravager's roar and the wither's blasts, as well as mob health. His weapons use the same scale (see Weapons).

## Presentation only

`steve_core/include/steve/hud.h` lays out hearts and the hotbar. Changing these only changes how things look.

## Other files to update

- The Crafter's respawn tips in `source-sdk-2013/game/mod_tf/resource/mod_tf_english.txt` quote some of these numbers. See [Checking Crafter Tips for Staleness.md](Checking%20Crafter%20Tips%20for%20Staleness.md).
- The intended balance is in [TF2 Realms Steve Class Design Document.md](TF2%20Realms%20Steve%20Class%20Design%20Document.md).

## Rebuilding and syncing

- ConVars with `FCVAR_NOTIFY` can be changed in `server.cfg` without rebuilding.
- ConVars with `FCVAR_REPLICATED` (costs, reach, rail range, jump scale) must be set on the server so that clients match.
- Changes to `steve_core` or to the `.txt` scripts need a rebuild with `tools/build_client.ps1` and `tools/build_server.ps1`. Client and server must be built from the same source, or they will disagree about mob and projectile behaviour.

## Not yet checked

- Whether script edits (`playerclasses`, item scripts) take effect without a restart or map change.
- Whether every `steve_core` constant listed above is used at runtime.
