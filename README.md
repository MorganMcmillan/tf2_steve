# Steve in TF2: The Crafter

A Team Fortress 2 mod that adds a tenth class, the **Crafter** (internally `Steve`, after Minecraft's player character). The Crafter is a defender who reshapes the map instead of out-shooting it. TF2 has no class that edits geometry, so this adds one.

The mod runs on a fork of the Source SDK 2013 and uses TF2's own weapons, damage, teams and game modes. Block, rail, fire, explosion and mob rules are ported from Minecraft 1.14.4.

## What the Crafter does

**Metal is the only resource.** Every class already carries it, so the Crafter spends it on blocks and gets it back from Dispensers and ammo packs. Item counts and the HUD follow Minecraft's hotbar, and overheal shows as golden hearts.

### Building
- **Wool** is cheap cover. It stops bullets and sentry fire, and it is damaged by almost anything. Enemy Pyros can set it on fire, and a friendly Pyro's airblast puts the fire out.
- **Rails and minecarts** are transport for the whole team. Right-click a rail to ride it, and riders can keep shooting. Up-rails and down-rails make tracks that climb.
- **TNT** is placed for metal and lit with **flint and steel** (free). Explosions and fire set it off too, so lines of TNT chain, and blasts throw lit TNT and minecarts around, which makes TNT cannons possible.
- Blocks can't be placed inside players, in no-build zones, or in respawn rooms. The attacking team can't build during setup.
- Left click breaks blocks. All damage to blocks is shared, so enemies and friendly fire can tear structures down faster than the Crafter can rebuild them. That is the class's intended weakness.

### Weapons
- **Bow** (stock): hold to draw. A full draw is a crit arrow. Alternate **Multishot Crossbow**: three crit arrows in a spread.
- **Iron Sword**: swings scale with their cooldown, and hits while airborne are crits.
- **Ender Pearl**: teleport to where it lands, for a little health.
- **Ghast Fireball**: a fireball that accelerates. Pyros can reflect it.

### Mobs
The Crafter's secondary slot can hold a **spawn egg**. Right-click the ground to put a mob on your team. Each one hunts the nearest enemy it can see, has its own cooldown, and can be used as often as you like.

| Mob | Role |
| --- | --- |
| Zombie | Short cooldown. Cheap distraction. |
| Skeleton | Keeps its distance and shoots arrows. |
| Wither Skeleton | Hits hard and makes its victim bleed. |
| Creeper | Hisses, then explodes: hits several enemies and breaks blocks. |
| Vindicator | Fast and strong up close. |
| Ravager | Heavy bite, and a roar that knocks back everyone near it. |
| Ghast | Floats overhead and fires explosive fireballs. |
| **Wither** | Built from soul sand and three skulls. Invulnerable while it grows for 11 seconds, then bursts out with a huge explosion and hunts enemies from above. Meant to work like an Ubercharge, to break stalemates. |

Cooldowns and numbers are ConVars (`steve_egg_cooldown_*`, `steve_pearl_damage`, `steve_mob_creeper_fuse_speed`, and others), so servers can tune them.

### Skins and name tags
- **Account skins:** a Crafter whose TF2 name is a Minecraft username is drawn with that account's skin, including its second layer and slim arms, in dyed leather armor in their team's colour. Other Crafters keep the default skin. `steve_skin_name <username>` takes the skin from a different account, and `steve_skin_name default` keeps the original Steve skin. `steve_skin_status` shows what each Crafter is using and why a skin failed to load. Each client fetches skins from Mojang's servers itself and caches them in `minecraft_skins/` for a day. `steve_account_skins 0` turns this off and stops all requests. Nothing is verified: choosing a name is enough to get that account's skin, so it is cosmetic only.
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

To build and run the `steve_core` tests on their own:

```
cmake -S steve_core -B steve_core/build
cmake --build steve_core/build
ctest --test-dir steve_core/build
```

## Minecraft assets are not included

The Crafter's code is ported, but its textures and sounds belong to Mojang and are not in this repository. Run `tools/extract_minecraft_assets.py` against your own copy of Minecraft 1.14.4 Java Edition. It reads the Launcher's local files, or it can download them after checking that your account owns the game. It converts them into the Source formats the mod needs. See the script's header for the options. `tools/recolor_team_assets.py` makes the red team variants.

The design doc notes that the reading of Mojang's mapping licence behind the ported code has not been checked, and should be confirmed before any release.

## Docs

- [Design document](docs/TF2%20Realms%20Steve%20Class%20Design%20Document.md): role, loadout, balance goals, open questions. Taken from the TF2 Realms Project by Qersojan.
- [How placement works](docs/How%20Placement%20Works.md): how a block is placed and validated.
- [Minecraft translation list](docs/Minecraft%20Translation%20List.md): which Java classes each feature is ported from.
- [Steve's loadout](docs/Steve's%20Loadout.md) and [current issues](docs/current%20issues.md).
- [Checking Crafter tips for staleness](docs/Checking%20Crafter%20Tips%20for%20Staleness.md): how to keep the respawn tips and item descriptions in line with the code.

## Status

This is a work in progress. Balance values, the build limits and a few design questions are still open; the design doc lists them. Numbers in this README describe the current defaults and may change.
