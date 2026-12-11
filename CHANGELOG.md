# Changelog

## Unreleased

### Random crits for bows and fire charges
Steve's bow, multishot crossbow and ghast fire charge can now randomly crit when random crits are on the server (`tf_weapon_criticals`). A random crit does full damage (3x), as TF's do, and a fire charge's blast is a crit too. The melee weapons (iron sword, diamond axe and pickaxe, netherite hoe and mace) can't randomly crit, and their descriptions now say so.

### Enderman, Magma Cube, Piglin Brute and the Ravager's return
Three new mobs join the Spawn Egg Chicken's menu, and the Ravager comes back to it (200 s cooldown, 1 at once, `steve_egg_cooldown_ravager`). The menu now takes keys 1-9 and 0 (the tenth), in cooldown order, and the corner grid centres a last row of fewer than three eggs, so the lone Ravager sits in the middle:

- **Enderman** (30 s cooldown, 2 at once): always hunts the nearest enemy. A projectile (arrow, rocket, flare, grenade, fireball, pearl) does nothing to it: it teleports to a random spot within 32 blocks of the nav mesh instead (`steve_mob_enderman_teleport_range`). With its target more than 16 blocks off it teleports toward it every 30 ticks, as Minecraft's does. Its eyes glow in the team's colour, and it screams while it has a target.
- **Magma Cube** (60 s cooldown, 1 at once): hatches large and hops after the nearest enemy. Each size has Minecraft's health (size squared), speed, armor and touch damage (size + 2). A dying cube splits into 2-4 cubes of half its size, large into medium into small. The pieces stay on the team and its owner's side and don't count against the cap, the server's mob limit or the egg's cooldown.
- **Touch damage:** a magma cube hurts every enemy player or mob it touches (not just its target), at most every 10 ticks each and with no knockback, as vanilla.
- **Fixes:** magma cubes now hop (they never left the ground), with no target turning a new way every 2-5 s; endermen speed up to 0.45 while they have a target (2.25 times their walk), as vanilla; magma cubes are fire immune and only pick targets within 4 blocks of their height.
- **Piglin Brute** (180 s cooldown, 1 at once): 50 health and a golden axe worth 13 half-hearts (7 plus the axe's 6), as vanilla.

New ConVars: `steve_egg_cooldown_enderman|magma_cube|piglin_brute`, `steve_mob_cap_*` and `steve_mob_*_damage_scale` for each, and `steve_mob_enderman_teleport_range`. Run `tools/extract_minecraft_assets.py` again for the new textures, egg icons and sounds. Added `steve_core` tests for the new stats, models and split counts.

### Flint and steel cooldown
Flint and steel now has its own 0.4 s cooldown between uses, separate from the block placing cooldown.

### Crafter options menu
The Advanced options menu's Class Specific section now has the Crafter's options: `steve_egg_quick`, the new `steve_egg_stay` (stay on the Spawn Egg Chicken's menu after placing a mob instead of going back to your last weapon), `steve_leather_armor`, `steve_leather_armor_team` and `steve_leather_armor_enemy`.

### Goat Horn replaces the lead
The lead is gone. The **Goat Horn** takes its hotbar slot (always last) and commands all of your mobs at once, including ones you place later, so Steve plays a bit like an RTS. Holding it opens a menu like the Spawn Egg Chicken's: press 1-4 (left-click backs out). Each mode plays a Minecraft goat horn sound, heard map-wide, and takes effect `steve_horn_delay` (0.5 s) later. Mobs only obey their own Crafter.

- **1 Attack** (Ponder): the mobs' normal AI.
- **2 Target** (Admire): the mobs pathfind to where you aimed and hold there. Only you see the mark: a team-coloured ground circle with a capture-point arrow floating over it.
- **3 Stop** (Yearn): mobs stand in place, and a mob placed during Stop stays still. They still attack whatever comes within their reach or range (a skeleton shoots, a creeper explodes), but don't walk, hop or teleport. In Target and Return they attack what they reach on the way.
- **4 Return** (Seek): the mobs pathfind to you from anywhere on the map. Ghasts and Withers fly straight at the spot instead, as they have no navigation mesh.

The horn has no cooldown. The mode persists until the next toot.

- **Back to your last weapon:** blowing the horn returns you to the weapon you had, as the Chicken and the Engineer's PDA do.
- **Target is aim, then confirm:** pressing 2 shows the marker at your crosshair. Right-click sends the mobs, left-click goes back to the menu.
- **Binds:** `steve_horn <attack|target|stop|return>` works from any weapon; `steve_horn target 1` sends the spot you're aiming at at once.
- **Re-import needed:** an import from before the horn has no horn sounds, so the importer opens again on the next start.

### Spawn Egg Chicken, per-mob limits, no Wither or Ravager
Steve could spawn an army and lock the enemy in their spawn, and the Wither and Ravager weren't fun to fight, so mobs changed:

- **Spawn Egg Chicken:** the eight separate spawn eggs are replaced by one secondary item, "level 10 Benedict", a 3D chicken you hold like a block. Holding it opens a menu like the Engineer's PDA: press 1-6 to pick a mob, a see-through copy appears in front of you facing away, and right-click places it and takes you back to your last weapon. Left-click backs out. Big mobs (the ghast) are only shown where their whole body fits, so they never overlap a wall. The menu shows each mob's cooldown length, the time left, or "Ready", and how many are alive out of the most allowed.
- **Compact HUD:** with `cl_hud_minmode 1` the menu drops the cooldown rows and hint and shows only the key, the icon and alive/most allowed; a mob on cooldown has its icon dimmed. The menu no longer shows the picked mob's name in either mode.
- **Quick placement:** `steve_egg_quick 1` skips the preview: pressing a mob's number places it at once where you're aiming. If it can't go there, you're left with the preview as usual.
- **Binds:** `steve_egg <mob> [0|1]` takes out the chicken from any weapon and picks that mob (`bind z "steve_egg creeper"`), like the Engineer's `build`. A trailing 1 places it at once, 0 shows the preview, and left out `steve_egg_quick` decides.
- **Limits per mob:** a Crafter can have 10 zombies, 6 skeletons, 4 creepers, 2 ghasts, 1 wither skeleton and 1 vindicator alive at once (`steve_mob_cap_*`), instead of one limit on all mobs. Another is refused. The count turns yellow at its limit.
- **Health bars:** each mob in the corner grid shows the health of your weakest one as Minecraft's durability bar, once it's hurt.
- **New cooldowns:** zombie 9 s, skeleton 16 s, creeper 24 s, ghast 40 s, vindicator 55 s, wither skeleton 70 s. Placing mobs from anywhere removed the trip to the resupply cabinet that used to slow the cheap ones, so their cooldowns rose most.
- **Cooldowns start on respawn:** every mob's cooldown now begins when Steve respawns, so the time spent dead no longer counts.
- **Spawn delay:** a newly placed mob's AI stays off for 1 second (`steve_mob_spawn_ai_delay`); it still drops to the ground.
- **No Wither or Ravager:** they are gone from the menu and the corner grid, which is now 3 wide. They still exist: `sv_cheats 1`, then `steve_spawn_mob wither` or `steve_spawn_mob ravager`.
- Run `tools/extract_minecraft_assets.py` again so the menu's panel and the chicken's icon are imported.

### Wind charge and mace bursts are real airblasts
The wind charge's burst and the mace's Wind Burst now work as a Pyro's airblast: they put out burning teammates, reflect rockets, grenades and fireballs, and throw enemies with the airblast's force. Your own push is unchanged.

### Mob counts keep updating while Steve is dead
The spawn egg grid's alive-mob counts froze at their last value while Steve waited to respawn; they now keep following his mobs dying.

### Switching slots animates
The held item now drops out of view and the new one rises in, as in Minecraft, instead of swapping instantly.

### Steve's actions no longer wait for the server
Over a network, a Crafter's clicks used to show their results a full round trip late: the block, the break, the shot, the push from a blast, the mob. The Crafter's own game now works out what his click does, as the server will, and shows it at once; the server's answer only confirms it. Everyone else sees nothing different, except that projectiles are smooth.

- **Blocks:** placed blocks appear, and collide, the moment you click, so pillar-jumping and walking into a wall you just placed no longer rubber-band. A block the server refuses (a no-build zone) vanishes again after the round trip. Breaking shows the crack as you mine and breaks the block with its sound.
- **Shots:** arrows, crossbow bolts, ender pearls, ghast fireballs and wind charges leave the moment you fire and fly their path on your screen; the server's copy is hidden for you.
- **Blasts on yourself:** a wind charge or fireball that hits a block or the map pushes you, and an ender pearl teleports you, at the same moment you see it land, and the burst's sound and smoke play then. Fireball pushes on Steve now use one formula for the server and the client (TF's usual knockback for his own blast, about the same as before). Blasts that hit a player, or land far from you, are the server's, as before.
- **Mobs:** a spawn egg shows its mob where the server will put it, until the server's own mob arrives.
- **Sounds:** the sword swing, bow and crossbow shots, pearls, fireballs, wind charges, and placing and breaking blocks play the instant you click.
- **Smooth projectiles for everyone:** every arrow, pearl, fireball, wind charge and wither skull now flies its path on each player's screen from the server's exact state, instead of being interpolated between snapshots, so it is smooth at any server update rate.
- **Needs:** `cl_predictweapons 1` (the default). With it off, everything works as it did and nothing is predicted.
- **Fire and TNT:** flint and steel lights its fire, and primes TNT, the moment you click.
- **Refusals:** the client now knows the no-build zones, respawn rooms and the attackers' setup lock, so a block isn't shown where the server will refuse it, and you hear the refusal at once.
- **Landing sounds:** an arrow landing in a block or the map, and a fireball's blast or a wind charge's burst, are heard the moment you see them land.
- **Hearts:** the damage a fireball's blast or a pearl's fall costs you comes off your hearts as it lands.
- **Mace:** a smash stops your fall and its wind burst bounces you the moment you hit, with its sounds. If the server decides the swing missed (the target had moved), you're put back a moment later.
- **Not predicted:** the lead, boarding a minecart, and anything that hits another player (their damage, the hit sounds), which stay the server's.

### Fixes
- **Crouch-jumping into ceilings:** crouching or standing up in mid-air no longer pushes the Crafter's head into a ceiling and gets him stuck. It moved him by another class's crouch height, not his own.

### For developers
- `docs/Client Prediction.md` describes how the Crafter's client predicts and how the server stays in step with it.
- New convars are replicated so the client can work out the same numbers: `steve_wind_speed`, `steve_wind_charge_knockback_scale`, `steve_fireball_damage_scale`, `steve_fireball_radius`, `steve_mob_max_hull`, `steve_mob_max_hull_height` and `steve_mob_spawn_reach`.

## v0.1.6

### Steve's knockback matches other classes
Steve was pushed about 2.6 times as hard as an Engineer: TF2 scales knockback by 1 / body volume, and his Minecraft-sized body (0.6 x 1.8 blocks) is much smaller. A single shotgun hit while barely off the ground could launch him into lethal fall damage.

- **Fix:** knockback now uses the standard TF body size for Steve, standing or crouched, so he takes the same push as any other class from bullets, sentries, arrows, explosions, airblast and the Force-A-Nature. His collision box is unchanged, so he still fits through one-block gaps.
- **Not changed:** mob knockback (such as the Ravager's roar) has its own force code and is unaffected.

### Clicks follow your latency properly
Left and right click are now part of the normal player input instead of console commands, so bow draw time, sword cooldown and block placement no longer jitter with ping. The Iron Sword is lag-compensated like TF2's own melee weapons.

### For developers
- The Balance docs list where block placement speed is set, and the TNT cost and reach defaults are corrected (with the lead reach added).
- `steve_grid.cpp`, `steve_mob_server.cpp` and `steve_weapons_server.cpp` were reformatted.

## v0.1.3

### Wither boss bars
Every live Wither now has a Minecraft-style boss bar, so you can see how hurt it is without aiming at it.

- **Where:** under the round timer, centred. The bars follow what the timer actually draws, so they clear the KOTH timer and the "waiting for players" label.
- **Who sees them:** every class, not only the Crafter. The Crafter's hotbar and hearts still show only for the Crafter.
- **Colour and name:** a bar is blue for a BLU Wither and red for a RED one, with the name "Wither (username)" above it, where the username is the Crafter who summoned it.
- **Order:** the enemy team's Withers are on top, then your team's. Within each group the Wither with the least health comes first.
- **Cap:** as in Minecraft, no new bar starts a third of the way down the screen, so a crowded screen shows only the first few (about three at 720p). When bars have to be left out, they are dropped from the bottom of the list, and your own Withers on your own team are kept ahead of everyone else's.
- **Always up to date:** Withers are now sent to every player whether or not they are in view, so a bar never shows stale health for a Wither across the map.
- **Setup:** the bars use Minecraft's `bars.png`, so re-run the asset import (`tools/extract_minecraft_assets.py`, or the importer's first-start window) to pick it up. Without it the bars won't draw.

### Also in this version
- **Headshots:** mobs now have head hitboxes. A headshot crits, and the Wither's outer heads can be hit.
- **Demos:** the block grid resyncs when demo recording starts, so a recording begins with the right blocks.

### For developers
- `+steve_autotest 15` spawns 10 enemy and 2 friendly Withers (with `god` and `buddha`) to check the bar cap and priority. Mode 10 now also spawns a friendly Wither.
