# TF2 Steve Class Design Document

Nov 28, 2026 · @Morgan McMillan

## Overview and niche

Steve is a defense class who shapes the battlefield: he spends metal on wool blocks, rails and TNT and lights his TNT with flint and steel, changing the geometry of a chokepoint where Engineer adds firepower and Demoman adds area damage.

- **Source:** Steve from Minecraft (first public builds 2009, full release 2011).
- **Role:** defense. He builds cover, walls, traps and transport rather than dealing frontline damage.
- **Resource:** metal, which every class already carries (100 metal, dropped on death). Steve's item counts show his metal integer-divided by each item's cost.
- **UI:** Minecraft's hotbar and item counts. Overheal shows as golden hearts.
- **Skill expression:** where and when to place blocks, managing a metal budget, and chaining TNT.
- **Intended weakness:** enemies can destroy structures faster than Steve can rebuild them under pressure.

## Design-goals check

Steve meets the goals document on practicality, identity and freshness, but the panic-button and low-skill rules need explicit mitigations.

| Goal | How Steve meets it | Status |
| --- | --- | --- |
| Practicality: playable character from a decompiled 3D game | Java bytecode decompiles to readable code, and official mappings restore class, field and method names. The owner's reading is that the mapping licence allows reimplementing parts of the de-obfuscated code for this project, and a similar SM64 project implements far more of Minecraft. This document has not verified the licence text. | Confirm before release |
| Era bonus (2000-2010) | First public builds 2009; the full release is 2011. Early versions are smaller references for the block system. | Borderline |
| Class identity | Terrain-shaping defender. No vanilla class edits the map. | Meets |
| No panic buttons | Wool is cheap, so placement needs limits: a cooldown, a cap on live blocks, no placing inside players. | Needs work |
| Rewards skill, not low skill | Placement, metal budgeting and TNT chaining carry the skill. The bow or crossbow is intentionally weak. | Meets |
| Fair time-to-kill, no easy stun-and-gun | No stuns. | Meets |
| Keeps pace | Normal walk speed. Rails move teammates only along a placed line. | Meets |
| No revives | None. | Meets |
| Keeps things fresh | Placeable terrain is new to TF2. Keep the kit from borrowing other classes' jobs. | Meets |

## Loadout

The stock kit stays simple (sword, bow, build tools); the more complex weapons ship as alternates, the way TF2 handles loadout variants.

| Slot | Weapon | Role | Notes |
| --- | --- | --- | --- |
| Primary | Bow and arrow (stock) | Generic ranged weapon | Intentionally weaker than the Huntsman so Sniper keeps his niche. |
| Primary (alternate) | Multishot crossbow | Close-range, shotgun-like | Candidate alternate. |
| Secondary | TNT (stock) | Area damage and traps | Costs metal; see Build system. |
| Secondary (alternate) | Rails | Teammate transport | Costs metal; includes up-rails and down-rails. See Build system. |
| Secondary (alternate) | Fishing rod | Pulls an enemy | Replaces TNT when equipped. Held for review. Pulling an enemy onto TNT or a sword is a stun-and-gun risk, so if kept it needs a short, partial pull on a long cooldown. |
| Melee | Sword | Melee | Hitting while in the air (rising or falling) is a full TF2 crit. |
| Build tools | Wool, minecart rails | Defense and map control | Cost metal; see Build system. |
| Utility | Flint and steel | Lights TNT and fire | Free to use; replaces the pressure plate. See Build system. |

The hotbar parallels the Engineer's slots: 1 ranged, 2 melee, 3 wool, 4 the secondary, then its sub-items, and the lead last. TNT comes with flint and steel (`wool, TNT, flint, lead`); rails come with up-rails and down-rails (`wool, rails, up, down, lead`); other secondaries have no sub-items. Aimed at a rail while not crouching, any rail item extends that run past its end; plain rails keep it level, while up-rails and down-rails place the next rail one block higher or lower so the track slopes. All three cost the same metal.

Cut for now: the trident, which overlaps with Huntsman-style projectiles and adds complexity.

Flint and steel replaces the pressure plate and is only available with TNT, in the slot after it, because a plate was too hard to use to ignite TNT. Right-click lights the TNT you aim at, or puts fire on the face of the block you aim at, which can burn wool. It costs no metal.

## Build system

Metal is Steve's only build resource, and balance comes from build rate versus the rate enemies destroy structures. The proposed metal cap is 200, with build prices raised above the prototype values so metal is less powerful. Dispensers still refill metal, so price alone does not limit burst building.

| Buildable | Prototype cost (metal) | Purpose | Counters | Status |
| --- | --- | --- | --- | --- |
| Wool block | 2 | Cover from sentries, reshapes the battlefield | Damaged by almost any damage type. Enemy Pyros can ignite it; friendly Pyros can airblast the fire out. | Cost and health TBD |
| Minecart rail | 2 | Teammate transport, similar in purpose to the teleporter. Right-click to ride; riders can still fire. | Broken by friendly or enemy fire. Only Engineer repairs it. | Cost, speed and slope behavior TBD |
| TNT | 8 | Area damage and traps. Launched by explosions, so TNT cannons are possible. | Enemies may break it without setting it off, like sticky bombs. | Cost, fuse and enemy interaction TBD |
| Flint and steel | 0 | Lights TNT and fire. Replaces the pressure plate. | Enemies can still break TNT before it is lit. | Fuse, repeat rate and fire rules TBD |

Proposed limits on burst building, none yet agreed:

- A placement cooldown on wool.
- A cap on live blocks per Steve, similar to Engineer's one-sentry limit.
- Reduced metal from dispensers for Steve.
- No placing inside players and no placing in no-build zones.

Rail speed should be no faster than Heavy's walking speed, so a riding Heavy does not get both revved fire and extra mobility.

## Friendly fire and griefing

Friendly fire breaks Steve's structures so he can never trap teammates, at the cost that teammates can also grief him.

- **Blocks, rails and TNT:** friendly fire damages all three.
- **Rails:** only Engineer can repair damaged tracks.
- **TNT:** teammates cannot set it off.
- **Enemy TNT interaction:** under consideration. Either enemies can break TNT without setting it off, like sticky bombs, or enemy damage ignites it. One must be chosen.
- **Trap prevention:** Minecraft's own rule that blocks cannot be placed inside entities is kept, so players cannot be walled in.
- **Accepted trade-off:** teammates griefing Steve's structures is accepted.

## Interactions with existing classes

Steve's strongest interactions are with Engineer and Pyro; Demoman and Heavy are where the overlap and balance risks sit.

| Class | Interaction | Design note |
| --- | --- | --- |
| Engineer | Only Engineer repairs rails. Dispensers refill Steve's metal. Wool gives cover from sentries. | Cover from sentries makes wool a breaching tool as well as a defensive one. Either accept that Steve counters Engineer or make wool weak against sentries. |
| Demoman | TNT is similar to sticky traps. | Differences: no remote detonation, a flint and steel trigger that Steve must be in line of sight to use, and a fuse that gives victims time to run. |
| Pyro | Enemy Pyros ignite wool. Friendly Pyros airblast fires out. | Any fire Steve causes burns for less time than Pyro's. |
| Heavy | A teammate in a minecart can fire while moving. | Cart speed should be no faster than Heavy's walking speed. Watch the Brass Beast. |
| Sniper | The bow is a generic ranged weapon. | Intentionally weaker than the Huntsman. |
| Medic | Overheal appears as golden hearts. | Minecraft calls these absorption hearts. |

## Technical plan

Blocks live in one grid entity ported from Minecraft's block system, so a full server of Steves does not exhaust Source's networked entity count. The cost moves to collision, networking and rendering.

| Component | Approach | Risk |
| --- | --- | --- |
| Block data | One grid entity holding chunked block data, reimplemented from the de-obfuscated Minecraft block logic. | Scope of the port. |
| Collision | Rebuild a collision mesh per chunk when blocks change. Players, rockets, stickies and hitscan must all hit it. | Rebuild cost and projectile edge cases. |
| Networking | Send block changes as custom messages, with a full sync for players joining mid-round. | Bandwidth with many Steves. |
| Rendering | A client-side mesh per chunk. | Lighting and visibility handling. |
| Placement rules | No placing inside players, no placing in no-build zones, plus any cooldown or live-block cap. | Maps never designed for placeable terrain. |
| Damage and fire | Block health, friendly fire, and ignition and extinguishing of wool. | Interaction with Pyro flames. |
| Rails | Path and slope handling for the minecart. | Likely the most complex piece. |

Licensing: the owner's reading of the Mojang obfuscation licence is that reimplementing parts of the de-obfuscated code is allowed for this project. This document has not verified the licence text, so confirm it before release.

## Open questions and playtest checklist

The biggest open risks are cheap wool as a panic button and wool as a sentry-breaching tool.

**Open decisions**

- [ ] Final metal cap and build prices.
- [ ] Wool health relative to sentry and rocket damage.
- [ ] Placement cooldown and live-block cap.
- [ ] Whether dispensers give Steve less metal.
- [ ] Enemy TNT interaction: break without detonating, or ignite.
- [ ] Rail speed, direction rules, and slope behavior.
- [ ] Whether Steve can place new rails while only Engineer repairs them.
- [ ] Keep or cut the fishing rod.
- [ ] Confirm the Mojang licence reading.

**Playtest scenarios**

- [ ] Steve walls a chokepoint mid-fight: is it a panic button?
- [ ] Steve uses wool to push into a sentry nest.
- [ ] A Heavy riding a minecart with a revved minigun.
- [ ] TNT cannons and chained TNT.
- [ ] Engineer plus Steve on the same chokepoint, with dispenser refills.
- [ ] Map exploits: blocking objectives, spawn doors, or reaching unintended spots.
- [ ] Server load with several Steves building at once.
