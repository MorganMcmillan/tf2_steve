# Steve Balance Tuning

Where to change Steve's numbers, and whether each change needs a rebuild. Paths are relative to the repository root. The game code lives in the `source-sdk-2013/` submodule.

The **Line** columns give where each value is defined in the code, so the code is the only copy of the number. Line numbers may drift as the code changes. If a line no longer shows the named value, search for the name in the Where column.

## Class and movement

| Value | Where | Line |
| --- | --- | --- |
| Max speed | `source-sdk-2013/game/mod_tf/scripts/playerclasses/steve.txt` (`speed_max`) | 9 |
| Max health | same file (`health_max`) | 10 |
| Ammo caps | same file (`AmmoMax`): primary, secondary, metal, ender pearls, fireballs | 19-25 |
| Jump height scale | `source-sdk-2013/src/game/shared/tf/tf_gamemovement.cpp` (`steve_jump_height_scale`) | 101 |

Steve's max health also sets mob health, because mobs are scaled from it (see Mobs below).

## Building

| Value | Where | Line |
| --- | --- | --- |
| Wool cost (metal) | `source-sdk-2013/src/game/shared/tf/steve/steve_grid.cpp` (`steve_cost_wool`) | 81 |
| Ice, planks, end stone and obsidian cost (metal) | same file (`steve_cost_ice`, `steve_cost_planks`, `steve_cost_end_stone`, `steve_cost_obsidian`) | 85-88 |
| Rail cost (metal) | same file (`steve_cost_rail`) | 82 |
| TNT cost (metal) | same file (`steve_cost_tnt`) | 84 |
| Placement reach | same file (`steve_reach`) | 851 |
| Rail range (server-owned, needs `sv_cheats`) | same file (`steve_rail_range`) | 852 |
| Placement repeat delay (seconds between blocks while right click is held) | `source-sdk-2013/src/game/server/tf/steve/steve_weapons_server.cpp`, `w.flNextPlace`. Not a ConVar, so changing it needs a server rebuild. Minecraft repeats every 4 ticks, so Steve's is faster. | 1608 |
| Block HP: wool, TNT, rail, ladder | `steve_core/include/steve/world.h`, `BlockHealthConfig` | 114 |
| Block HP: ice, planks, end stone, obsidian | same struct | 115 |
| Block hardness and blast resistance of those four (mining time, how far TNT reaches through them) | `steve_core/include/steve/block_state.h` (`hardness`), scaled from HP | 106-109 |
| Damage to blocks | `source-sdk-2013/src/game/server/tf/steve/steve_grid_server.cpp` (`steve_block_damage_scale`) | 53 |
| TNT damage per half-heart | same file (`steve_tnt_damage_scale`) | 51 |
| TNT knockback scale | same file (`steve_tnt_knockback_scale`) | 52 |
| Fire afterburn (seconds) | same file (`steve_fire_burn_time`) | 54 |
| Flamethrower range to wool and TNT (blocks) | same file (`steve_flame_range`) | 55 |
| Minecart speed (its description gives the max) | `source-sdk-2013/src/game/shared/tf/steve/steve_grid.cpp` (`steve_cart_speed`) | 79 |
| Enemy damage ignites TNT | `steve_grid_server.cpp` (`steve_enemy_ignites_tnt`) | 57 |

Only `steve_block_damage_scale` is a ConVar among the block HP values. The block HP values have no ConVar, so changing them means editing `steve_core` and rebuilding.

Which block the Crafter places with key 3 is his loadout's building slot (wool by default). Ice is slippery to stand on (the engine's `ice` surface, friction 0.1). The team planks burn like oak planks (flame 5, burn 20); wool burns, ice, end stone and obsidian don't.

## Weapons

ConVars, in `source-sdk-2013/src/game/server/tf/steve/steve_weapons_server.cpp` unless the Line says otherwise:

| Value | ConVar | Line |
| --- | --- | --- |
| Arrow damage scale | `steve_arrow_damage_scale` | 61 |
| Sword damage scale | `steve_sword_damage_scale` | 62 |
| Sword reach (blocks), shared by the axe, pickaxe and hoe | `steve_sword_reach` | 96 (`steve_grid.cpp`) |
| Pickaxe kill speed boost (s) | `steve_pickaxe_boost_time` | 64 |
| Hoe heal per jump-crit (fraction of max health) | `steve_hoe_heal_fraction` | 65 |
| Hoe heal per full-meter, non-crit hit (fraction of max health) | `steve_hoe_charged_heal_fraction` | 66 |
| Ender pearl fall damage scale | `steve_pearl_damage_scale` | 93 (`steve_grid.cpp`) |
| Ender pearl cooldown (s) | `steve_pearl_cooldown` | 73 |
| Fireball cooldown (s) | `steve_fireball_cooldown` | 74 |
| Fireball blast damage scale | `steve_fireball_damage_scale` | 125 (`steve_grid.cpp`) |
| Fireball blast radius (Hammer units) | `steve_fireball_radius` | 127 (`steve_grid.cpp`) |
| Wind charge cooldown (s) | `steve_wind_charge_cooldown` | 68 |
| Wind charge push scale (Steve's own push; enemies get the Pyro airblast's) | `steve_wind_charge_knockback_scale` | 124 (`steve_grid.cpp`) |
| Hammer units per second of push per block/tick of Minecraft knockback, for the wind charge, wind burst and mace knockback (Minecraft's own is 960; TF2's gravity is weaker) | `steve_wind_speed` | 123 (`steve_grid.cpp`) |
| Mace smash bonus damage scale | `steve_mace_smash_scale` | 70 |
| Mace smash knockback scale (enemies near the victim) | `steve_mace_knockback_scale` | 71 |
| Mace wind burst level (0 off, 1-3) | `steve_mace_wind_burst_level` | 97 (`steve_grid.cpp`) |
| Spawn Egg Chicken cooldowns (s, started afresh at every respawn) | `steve_egg_cooldown_<mob>` | zombie 159, skeleton 160, wither skeleton 161, creeper 162, vindicator 163, ghast 165, enderman 168, magma cube 169, piglin brute 170, ravager 164 (200). The wither (167) is only for `steve_spawn_mob`'s tests. |
| Most of a mob alive at once, per Crafter | `steve_mob_cap_<mob>` (in `steve_grid.cpp`) | zombie 106, skeleton 107, wither skeleton 108, creeper 109, vindicator 110, ravager 111, ghast 112, wither 113, enderman 114, magma cube 115, piglin brute 116 |

Weapon damage is Minecraft's half-hearts × Steve's max health ÷ 20 × the scale above, the same conversion mobs use (`steve::mobTf2Scale`, via `SteveTfScale()` in `steve_weapons_server.cpp`). So raising `health_max` raises his weapon damage along with mob health and damage, and a scale of 1 means exactly Minecraft's hearts. The base half-hearts are the sword's `kSwordDamage` (6, the iron sword), the pearl's `kPearlFallDamage` (5, a quarter of his health at any `health_max`), the fireball's `kFireballImpactDamage` (6, applied to the whole rocket-style blast) and the bow's and crossbow's arrow physics. At 120 health that is 36 for a full-strength sword swing, 30 for a pearl and 72 for a fireball (its scale defaults to 2). Arrow damage to blocks is a fixed 10.5 and does not scale. The fireball's radius is still a Soldier rocket's.

Minecraft-derived constants, in `steve_core/include/steve/weapons.h` unless the Line says otherwise. These are not ConVars, so changing them needs a rebuild:

| Value | Line |
| --- | --- |
| Bow draw speed multiplier | 18 |
| Arrow base damage | 28 |
| Crossbow charge ticks | 32 |
| Crossbow arrow velocity | 33 |
| Crossbow inaccuracy | 34 |
| Multishot spread (degrees) | 39 |
| Pearl velocity | 62 |
| Pearl gravity | 64 |
| Pearl cooldown (ticks) | 65 |
| Pearl fall damage (half-hearts) | 66 |
| Fireball acceleration | 72 |
| Fireball inertia | 73 |
| Sword attack speed | 89 |
| Sword damage (half-hearts) | 90 |
| Diamond axe attack speed / damage (`kDiamondAxe`) | 95 |
| Diamond pickaxe attack speed / damage (`kDiamondPickaxe`) | 96 |
| Netherite hoe attack speed / damage (`kNetheriteHoe`) | 97 |
| Mace attack speed / damage (`kMace`) | 98 |
| Mace smash bonus (half-hearts per block fallen, by height band; none under the threshold) | `maceSmashBonus` in `steve_core/src/steve_weapons.cpp` 242; threshold in `weapons.h` 106 |
| Wind burst knockback multiplier, levels I-III (`kWindBurstKnockback`) | 127 |
| Wind charge speed / burst radius / burst knockback | 119 / 121 / 122 |

The item scripts in `source-sdk-2013/game/mod_tf/scripts/items/items_steve.txt` and `tf_weapon_steve_*.txt` set each weapon's slot, icon and class use. Their `Damage` fields are 0 and do not set damage.

## Mobs

ConVars, in `source-sdk-2013/src/game/server/tf/steve/steve_mob_server.cpp` unless the Line says otherwise:

| Value | ConVar | Line |
| --- | --- | --- |
| Walking speed scale | `steve_mob_speed_scale` | 45 |
| Most mobs alive at once | `steve_mob_max` | 49 |
| Knockback from a mob's hit | `steve_mob_knockback_scale` | 50 |
| Zombie hit damage | `steve_mob_zombie_damage_scale` | 51 |
| Skeleton arrow damage | `steve_mob_skeleton_damage_scale` | 52 |
| Wither skeleton sword and bleed | `steve_mob_wither_skeleton_damage_scale` | 53 |
| Creeper explosion | `steve_mob_creeper_damage_scale` | 54 |
| Vindicator axe | `steve_mob_vindicator_damage_scale` | 55 |
| Ghast fireball | `steve_mob_ghast_damage_scale` | 56 |
| Wither skulls and spawn blast | `steve_mob_wither_damage_scale` | 57 |
| Enderman hit | `steve_mob_enderman_damage_scale` | 58 |
| Magma cube touch (size + 2 half-hearts) | `steve_mob_magma_cube_damage_scale` | 59 |
| Piglin brute axe | `steve_mob_piglin_brute_damage_scale` | 60 |
| Enderman dodge teleport range (blocks) | `steve_mob_enderman_teleport_range` | 61 |
| Ravager bite and roar | `steve_mob_ravager_damage_scale` | 66 |
| Creeper fuse speed (whole number, clamped) | `steve_mob_creeper_fuse_speed` | 62 |
| Ghast fire rate (whole number, clamped) | `steve_mob_ghast_fire_rate` | 63 |
| Skeleton fire rate (clamped) | `steve_mob_skeleton_fire_rate` | 64 |
| Movement hull max height and width (blocks) | `steve_mob_max_hull_height`, `steve_mob_max_hull` (in `steve_grid.cpp`) | 100, 101 |
| Ravager roar knockback cap | `steve_mob_roar_knockback_max` | 67 |
| Spawn egg reach (blocks) | `steve_mob_spawn_reach` (in `steve_grid.cpp`) | 102 |
| Goat horn cooldown (s) | `steve_horn_cooldown` | 7 (Minecraft) |
| Goat horn delay before mobs obey (s) | `steve_horn_delay` | 0.5 |

Base stats, in `steve_core`:

- `steve_core/src/steve_mobs.cpp`, `kMobStats` (line 20): each mob's base health, speed and attack numbers.
- `steve_core/include/steve/mobs.h`: timings and radii, including the ravager (lines 104-106), vindicator (134-136), creeper (169-170) and wither (255-261).

### Mob health

Each mob's base health is the `hp` column of `kMobStats` (`steve_core/src/steve_mobs.cpp`), in Minecraft half-hearts (2 per heart). It is converted to TF2 health with `mobTf2Scale` (`steve_core/src/steve_mobs.cpp`, line 597): TF2 health = `hp` × Steve's max health ÷ 20, rounded. At the default `health_max` of 120 that is × 6. Changing `health_max` changes every mob's health too.

| Mob | `hp` line in `kMobStats` | Notes |
| --- | --- | --- |
| Zombie | 27 | |
| Skeleton | 28 | |
| Wither skeleton | 29 | |
| Creeper | 30 | |
| Vindicator | 31 | |
| Ravager | 32 | |
| Ghast | 34 | |
| Wither | 36 | Spawns at a third of its health, and is invulnerable while growing (`steve_mob_server.cpp` line 998) |
| Enderman | 38 | |
| Magma cube | 41 | The large one (size 4): health is size squared, so medium is 4 and small 1 (`magmaCube*` in `mobs.h`) |
| Piglin brute | 43 | |
| Chicken | 46 | Never fights; it carries a jockey |

The wither's spawn health is set in `steve_mob_server.cpp` (`makeInvulnerable`, line 998), not in `kMobStats`, so change its table value and that code together.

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
