# Steve in TF2: The Crafter

A Team Fortress 2 mod that adds a tenth class, the **Crafter** (internally `Steve`, after Minecraft's player character). The Crafter is a defender who reshapes the map instead of out-shooting it. TF2 has no class that edits geometry, so this adds one.

The mod runs on a fork of the Source SDK 2013 and uses TF2's own weapons, damage, teams and game modes. Block, rail, fire, explosion and mob rules are ported from Minecraft 1.14.4.

## Installing

Download `tf2_steve-<version>-windows.zip` (or `-linux.zip`) from Releases, extract it into `<Steam>/steamapps/sourcemods`, and restart Steam. You should see "Team Fortress 2 + Steve" in your Steam Library. On Linux the folder is `~/.local/share/Steam/steamapps/sourcemods`, and you restart the game by hand after the first-run import.

When you first run the game, you will be prompted to extract Minecraft's assets. You'll be warned about an unrecognized executable; this is the extractor, and it will not run until you allow it. Make sure you've installed the latest version of Java Edition. The game will restart and you will be prompted to input your Minecraft username for your skin. You can click "no thanks" to keep using the default Steve skin.

## What the Crafter does

The Crafter can spend metal to place blocks in the world. These can be used to block enemies or assist teammates.

### Building
- **Wool** is cheap cover. It stops bullets and sentry fire, and it is damaged by almost anything. Enemy Pyros can set it on fire, and a friendly Pyro's airblast puts the fire out.
- **Other blocks** are chosen in the loadout screen's fourth slot (hotbar key 2 places whichever you picked, and wool is the default). **Ice** has 25 health, costs 1 metal and is slippery to stand on. **Crimson Planks** (RED) and **Warped Planks** (BLU) have 150 health, cost 4 metal and burn. **End Stone** has 300 health and costs 10 metal. **Obsidian** has 1000 health and costs 50 metal.
- **Rails and minecarts** are transport for the whole team. Rails are a secondary, with up-rails and down-rails alongside. Right-click a rail to ride it, and riders can keep shooting. Placing rails is simplified so you can quickly set up infrastructure.
- **Ladders** are a secondary. Place one on a wall (Steve's own blocks or the map's) and anyone can climb it with TF2's ladder movement: hold toward it, and look up or down to go that way. A ladder drops off if the wall behind it is destroyed. Steve stands still on a ladder, as in Minecraft; the other classes have no climbing animation and run in place.
- **TNT** is placed for metal and lit with **flint and steel** (free, and only available with TNT). Explosions and fire set it off too, so lines of TNT chain, and blasts throw lit TNT and minecarts around, which makes TNT cannons possible. You can also use flint and steel to light the ground, creating traps.
- Blocks can't be placed inside players, in no-build zones, or in respawn rooms. The attacking team can't build or break blocks during setup.
- Left click breaks blocks, and mining one gives back its metal (except TNT). All damage to blocks is shared, so enemies and friendly fire can tear structures down faster than the Crafter can rebuild them. That is the class's intended weakness.

### Weapons
- **Bow** (stock): hold to draw. A full draw is a mini-crit arrow. Alternate **Multishot Crossbow**: hold to load it, then right-click again to fire three mini-crit arrows in a spread. It stays loaded when you switch slots.
- **Iron Sword**: swings scale with their cooldown, and hits while airborne are crits.
- **Alternate melee**: the **Diamond Axe** hits hardest and swings slowest. The **Diamond Pickaxe** grants a short speed boost when it kills. The **Netherite Hoe** barely hurts, but each fully charged hit heals 10% of your health, and each jump-crit 20%. All swing and crit like the sword. The **Mace** is for diving: after a fall of more than 1.5 blocks, its hit adds damage by how far you fell, throws nearby enemies away from the target and bursts you back up into the air, so you can chain smashes from enemy to enemy. Its air hits are mini-crits, and it recharges slowly.
- **Ender Pearl**: teleport to where it lands, for a little health. It is a jumper, so you can't pick up the intelligence while it's equipped.
- **Ghast Fireball**: a fireball that accelerates. Airblast can reflect it.
- **Wind Charge**: a gust that flies straight and bursts off the surface it hits as a real Pyro airblast along that surface's normal: it puts out burning teammates, reflects projectiles and throws enemies. It deals no damage, so aim it at your feet to jump, or at a wall to be pushed sideways. It shares the fireball's ammo, and Pyros can reflect it. It is a jumper, so you can't pick up the intelligence while it's equipped.

### Mobs
The Crafter's secondary slot can hold the **Spawn Egg Chicken** (level 10 Benedict). Hold it and a menu opens: press 1-9 or 0 to pick a mob, and a see-through copy appears in front of you, facing away. Right-click to place it on your team, and you go back to the weapon you had; left-click to back out. Each mob hunts the nearest enemy it can see and has its own cooldown, which starts when you respawn. The menu shows each mob's cooldown (its length, and how long is left) and how many you have alive out of the most allowed.

The last hotbar slot is the **Goat Horn**, which commands all your mobs at once, like an RTS. Hold it and press 1-4 (each plays a Minecraft goat horn sound, and the mobs obey `steve_horn_delay` = 0.5 s later; the horn has no cooldown). Like the Chicken, you go back to the weapon you had afterwards. `steve_horn <attack|target|stop|return>` does the same from any weapon, for binds (`bind z "steve_horn stop"`):
- **Attack** (Ponder): the mobs' normal AI.
- **Target** (Admire): the marker follows your crosshair; right-click sends the mobs there, left-click goes back to the menu. The spot is marked by a team-coloured Capture Point sign pointing down at it, which only you can see. `steve_horn target 1` sends the spot you're aiming at at once.
- **Stop** (Yearn): the mobs stand in place, including ones placed later. They still attack whatever comes within their reach or range, but don't walk, hop or teleport.
- **Return** (Seek): the mobs pathfind to you from anywhere on the map (flyers fly straight at you).

A Crafter can have only so many of each mob alive at once: 10 zombies, 6 skeletons, 4 creepers, 2 endermen, 2 ghasts, 1 wither skeleton, 1 vindicator, 1 magma cube, 1 piglin brute and 1 ravager. A count at its limit turns yellow, and another is refused. Under each mob's icon in the corner grid, a Minecraft durability bar shows the health of your weakest one.

| Mob | Role |
| --- | --- |
| Zombie | Short cooldown. Cheap distraction. One time in twenty it's a chicken jockey: a faster baby zombie on a chicken that can't be hurt. The chicken stays after the baby dies, until its Crafter stops playing the class. |
| Skeleton | Keeps its distance and shoots arrows. |
| Wither Skeleton | Hits hard and makes its victim bleed. |
| Creeper | Hisses, then explodes: hits several enemies and breaks blocks. |
| Vindicator | Fast and strong up close. |
| Ghast | Floats overhead and fires explosive fireballs. |
| Enderman | Always aggressive. Teleports away from projectiles instead of taking them. |
| Magma Cube | Hops after enemies; splits into medium cubes, then small ones, when it dies. |
| Ravager | Charges and bites hard, and roars everyone back after shaking off a stun. Longest cooldown of any mob in the menu. |
| Piglin Brute | Tough, and swings a golden axe. Long cooldown. |

The Wither (a growing, invulnerable boss that bursts out in a huge explosion) is not in the menu, but still exists: `sv_cheats 1` then `steve_spawn_mob wither`.

Cooldowns and numbers are ConVars (`steve_egg_cooldown_*`, `steve_mob_cap_*`, `steve_pearl_damage_scale`, `steve_mob_creeper_fuse_speed`, and others), so servers can tune them.

### Skins and name tags
- **Account skins:** a Crafter whose TF2 name is a Minecraft username is drawn with that account's skin, including its second layer and slim arms. You and other account skins will be wearing dyed leather armor so you can still recognize who's on which team. Everyone else uses Steve's skin. Client settings: `steve_leather_armor_team` and `steve_leather_armor_enemy` choose whose armor you see; `steve_leather_armor 0` turns it off for everyone. 

The first start after the Minecraft import asks for your Minecraft username in a window; "No thanks" keeps the original Steve skin. To change it later, enable the developer console (settings > input > advanced settings), open it, and type `steve_skin_name <username>` (or `steve_skin_name default`). You should then see your skin on the title screen.

`steve_skin_status` shows what each Crafter is using and why a skin failed to load. Each client fetches skins from Mojang's servers itself and caches them in `minecraft_skins/` for a day. `steve_account_skins 0` turns this off and stops all requests. Nothing is verified: choosing a name is enough to get that account's skin, so it is cosmetic only.
- **Name tags:** every Crafter has a Minecraft-style name tag in their team's colour. Unlike Minecraft's, it can't be seen through walls or blocks and crouching doesn't hide it. `steve_nametags 0` turns it off.

## Repository layout

| Path | What it is |
| --- | --- |
| `source-sdk-2013/` | Submodule: the game code fork (branch `steve`). Crafter code is in `src/game/{client,server,shared}/tf/steve/`; strings, scripts and cfgs are in `game/mod_tf/`. |
| `steve_core/` | A standalone C++14 library with the Minecraft-derived logic: block grid, placement, raycasts, explosions, fire, rails, minecarts, weapons, mobs, meshing and networking. It has no Source dependency, so it has its own tests. |
| `tools/` | Build scripts, the Minecraft asset extractor, and art helpers. |
| `docs/` | Design and implementation notes (below). |

## Building

The Visual Studio solution has no Release x64 configuration, so build the projects directly from PowerShell:

```powershell
tools/build_client.ps1
tools/build_server.ps1
```

Each takes optional `-Configuration` and `-Platform` arguments (default `Release`, `x64`). They need Visual Studio with MSBuild.

On Linux (or Windows with Docker), `tools/build_linux.sh` builds `client.so` and `server.so` in Valve's Steam Runtime container (podman, or `CONTAINER=docker`), and `tools/build_linux.sh freeze` builds the importer.

To build and run the `steve_core` tests on their own:

```
cmake -S steve_core -B steve_core/build
cmake --build steve_core/build
ctest --test-dir steve_core/build
```

## Map exporter

`map_exporter/` is a standalone Rust program that turns part of a Minecraft 26.3 world into a Hammer `.vmf` lined up with the Crafter's 48-unit grid. Run it with no arguments for the window (3D view of the world, click two blocks to mark the box), or `map_exporter --help` for the command line. It builds optimized brushes, a 3D skybox of nearby terrain, a rendered 2D panorama, water, lava that kills, ramp collision for stairs and slabs, and `light` entities for glowing blocks.

The panorama uses Minecraft's own sky: `--time` (ticks; 6000 is noon) sets the sky colours, sun, moon, stars, sunrise glow and the map's `light_environment`, `--moon-phase 0-7` picks the moon, and the clouds sit at Minecraft's real cloud height, so they look higher or lower depending on the y level you export. `compile_map.ps1` compiles an export and installs it into a mod's `custom` folder.

## Minecraft assets are not included

The Crafter's code is ported, but its textures and sounds belong to Mojang and are not in this repository. Run `tools/extract_minecraft_assets.py` against your own copy of Minecraft 1.14.4 Java Edition. It reads the Launcher's local files, or it can download them after checking that your account owns the game. It converts them into the Source formats the mod needs. See the script's header for the options. `tools/recolor_team_assets.py` makes each team's variants.

## Docs

- [Design document](docs/TF2%20Realms%20Steve%20Class%20Design%20Document.md): role, loadout, balance goals, open questions.
- [How placement works](docs/How%20Placement%20Works.md): how a block is placed and validated.
- [Minecraft translation list](docs/Minecraft%20Translation%20List.md): which Java classes each feature is ported from.
- [Steve's loadout](docs/Steve's%20Loadout.md) and [current issues](docs/current%20issues.md).
- [Checking Crafter tips for staleness](docs/Checking%20Crafter%20Tips%20for%20Staleness.md): how to keep the respawn tips and item descriptions in line with the code.

## Status

This is a work in progress. Balance values, the build limits and a few design questions are still open; the design doc lists them. Numbers in this README describe the current defaults and may change.
