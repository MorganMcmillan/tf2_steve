# Minecraft Java → C++ translation list (Steve class)

## Context
The Steve design doc ports parts of Minecraft's block system into a Source (TF2) grid entity, and Source is C++. This list ties each feature in the design doc and How Placement Works.md to the Java classes that implement it.

**Naming:** I checked the names against the decompiled jar (`forge-1.14.4-28.2.26_mapped_official_1.14.4.jar`). For 1.14.4, Forge's `official` channel keeps the **MCP class names and packages**, such as `net.minecraft.block.TNTBlock`, and uses Mojang names only for methods and fields. All class names below come from that jar. Method names marked ✓ were confirmed with `javap`.

Each item is tagged:
- **Port**: translate the logic closely.
- **Adapt**: translate the core idea only and rewrite it around Source systems.
- **Skip**: Source already does this; use the TF2/Source equivalent.

## 1. Core block data (grid entity)
| Class | Tag | Why |
|---|---|---|
| `util.math.BlockPos`, `util.Direction` | Port | Grid coordinates and face normals |
| `block.Block` (shape, `onPlace`, `neighborChanged`, `shouldRenderFace` ✓) | Adapt | Base block behaviour, without registries |
| `block.BlockState`, `state.StateContainer`, `state.BooleanProperty`/`EnumProperty`/`IntegerProperty`, `state.properties.BlockStateProperties` | Port (small) | Rail shape, plate powered state, wool color |
| `world.chunk.ChunkSection`, `world.chunk.BlockStateContainer`, `IBlockStatePalette` (+ `Linear`/`HashMap`), `util.BitArray` | Adapt | Chunked, compact storage that also serializes for networking |
| `block.Blocks` (wool, rail, TNT, stone pressure plate only) | Adapt | Becomes a small C++ block table |

## 2. Placement (How Placement Works.md)
| Class | Tag | Why |
|---|---|---|
| `item.BlockItem`: `place` ✓, `updatePlacementContext` ✓, `getPlacementState` ✓, `canPlace` ✓, `placeBlock` ✓ | Port | Placement flow |
| `item.BlockItemUseContext`, `item.ItemUseContext` | Port | "Adjacent cell on the clicked face" and replaceable-cell rules |
| `util.math.BlockRayTraceResult`, `util.math.RayTraceContext`, `world.IBlockReader` ray march | Port | Voxel ray against the grid layer. Brushes use Source traces, and the nearer hit wins |
| `canPlace` entity-overlap check (`IWorldReader`/collision reader) | Adapt | "No placing inside players" becomes a Source hull test |

## 3. Collision shapes
| Class | Tag | Why |
|---|---|---|
| `util.math.shapes.VoxelShape`, `VoxelShapes`, `VoxelShapePart`, `BitSetVoxelShapePart` | Adapt | Per-block shapes: full cube, thin plate, flat rail |
| `util.math.AxisAlignedBB` | Port | Box math |
| Per-chunk collision mesh | New code | Minecraft has no equivalent. Merge shapes into a `CPhysCollide` per chunk |

## 4. Wool
| Class | Tag | Why |
|---|---|---|
| Wool entries in `Blocks` + `item.DyeColor` | Port (trivial) | Team colors |
| `block.FireBlock` (wool flammability and burn odds) | Adapt | Pyro ignition. Use TF2 burn timers, shorter than Pyro's |
| Block mining/break progress | Skip | Replaced by TF2 damage → block health |

## 5. TNT
| Class | Tag | Why |
|---|---|---|
| `block.TNTBlock`: `explode` ✓, `catchFire` ✓, `onPlace` ✓, `neighborChanged` ✓, `wasExploded` ✓ | Port | Activation and chain reactions (`wasExploded` = chained TNT) |
| `entity.item.TNTEntity` (fuse, motion, gravity) | Port | Fuse countdown, plus explosion knockback for TNT cannons |
| `world.Explosion`: `explode` ✓, `finalizeExplosion` ✓, `getSeenPercent` ✓ | Adapt | Block destruction and chaining come from Minecraft. Player damage and falloff use TF2 |

## 6. Pressure plate and signal
| Class | Tag | Why |
|---|---|---|
| `block.AbstractPressurePlateBlock` (`checkPressed` ✓, `getSignalStrength` ✓), `block.PressurePlateBlock` | Port | Trigger, tick delay, powered state |
| `World.hasNeighborSignal` ✓, `World.updateNeighborsAt` ✓ | Adapt | Only plate → adjacent TNT. No general redstone |

## 7. Rails and minecart (largest item)
| Class | Tag | Why |
|---|---|---|
| `block.AbstractRailBlock`, `block.RailBlock` | Port | Placement and auto-connect |
| `block.RailState` | Port | Neighbor connection resolution |
| `state.properties.RailShape` | Port | Straight, curve and slope shapes |
| `entity.item.minecart.AbstractMinecartEntity`: `moveAlongTrack` ✓, `getPos` ✓, `getPosOffs` ✓, `comeOffTrack` ✓ | Port | Movement, capped at Heavy walk speed |
| `entity.item.minecart.MinecartEntity` (ride interaction) | Adapt | Riding uses Source parenting/vehicle. Riders can still fire |
| Forge `IForgeEntityMinecart` hooks | Skip | Ignore the Forge additions mixed into the minecart |
| `PoweredRailBlock`, `DetectorRailBlock` | Skip | Not in the design |

## 8. Weapons (mostly behaviour references)
| Class | Tag | Why |
|---|---|---|
| `item.BowItem` (charge → velocity), `entity.projectile.AbstractArrowEntity`/`ArrowEntity` | Adapt | Charge curve and arc. Damage tuned below the Huntsman |
| `item.CrossbowItem` (multishot spread) | Adapt | Alternate primary |
| `entity.player.PlayerEntity.attack` (crit condition: not on ground, not in water; falling no longer required) | Port (logic only) | Air-crit → full crit |
| `item.SwordItem` | Skip | Plain TF2 melee |
| `item.MaceItem` (26.3 names: `hurtEnemy`, `getAttackDamageBonus`, `knockback`, `canSmashAttack`) | Port | The mace's smash: bonus by fall distance, knockback of nearby enemies, the fall stopping. Its air hits are mini-crits |
| Wind Burst enchantment (`enchantment/wind_burst.json`, `ServerExplosion.hurtEntities`) | Port (built into the mace) | A real Pyro airblast straight up from his feet (reflects, extinguishes, pushes enemies), plus the bounce for Steve |
| `item.WindChargeItem`, `entity.projectile.hurtingprojectile.windcharge.WindCharge`/`AbstractWindCharge` | Adapt | Straight flight and the burst's falloff are Minecraft's; the burst is a real Pyro airblast along the surface normal (`SteveAirblast`) |
| `item.FishingRodItem`, `entity.projectile.FishingBobberEntity.bringInHookedEntity` ✓ | Adapt, on hold | Only if the rod is kept |

## 9. Networking
| Class | Tag | Why |
|---|---|---|
| `network.play.server.SChangeBlockPacket`, `SMultiBlockChangePacket` | Adapt | Message format for single and batched block changes |
| `network.play.server.SChunkDataPacket` (section serialization only) | Adapt | Full sync for mid-round joiners |

## 10. Client rendering and UI
| Class | Tag | Why |
|---|---|---|
| `client.renderer.chunk.ChunkRender.compile` ✓, `ChunkRenderTask`, `ChunkRenderDispatcher`, `client.renderer.BlockModelRenderer` | Adapt | Per-chunk mesh rebuild with hidden-face culling |
| Block model JSONs + textures (wool, rail shapes, TNT, plate) | Adapt | Convert to Source materials and mesh data. These are assets, not code |
| `client.gui.IngameGui.renderHotbar` ✓ | Adapt | Hotbar HUD with metal ÷ cost counts |
| Health/absorption heart rendering (`IngameGui` / Forge `ForgeIngameGui`) | Adapt | Golden overheal hearts |
| `world.lighting.LightEngine` | Skip | Use Source lighting/ambient cubes |

## Explicitly not translated
World gen, mobs/AI, inventory/crafting, general redstone, mining, the sound engine, registries/data packs, and Forge hooks. Server tick scheduling is reduced to a simple per-block tick list (plate release, TNT fuse).

## Port status (Dec 1, 2026)
All Port and Adapt rows are translated into the engine-independent C++14 library in `steve_core/`, from the Vineflower decompile in `decompiled-1.14.4/src`. 248 tests pass (`steve_core/tests/tests.cpp`) on MSVC 2022 (Debug and Release) and Clang in strict C++14 mode, also with exceptions disabled as in the SDK. Source files are prefixed `steve_` (for example `steve_world.cpp`) so they don't clash with Valve's `world.cpp` and `fire.cpp`. The Mojang licence reading is confirmed.

| Section | Where | Notes |
|---|---|---|
| §1 Core block data | `direction.h`, `block_state.h`, `bit_array.cpp`, `chunk_section.cpp`, `block_grid.cpp` | Block states are a fixed table of 30 states. The hash-map palette tier is dropped. |
| §2 Placement | `placement.cpp`, `raycast.cpp`, `SteveWorld::tryPlace` | Players block the whole cell, so a plate can't be slipped under an enemy. |
| §3 Collision shapes | `shapes.cpp`, `SteveWorld::collide`, `meshing.cpp` (`buildSectionCollision`) | The per-section collision mesh uses greedy box merging. |
| §4 Wool / fire | `fire.cpp` | Fire is kept in a side table, not as a block. Spread uses vanilla flame odds; this Forge build reads burn odds there. No rain or humidity. |
| §4 Mining → health | `SteveWorld::damageBlock`, `BlockHealthConfig` | The values, and whether enemy damage lights TNT, are config because the design doc leaves them open. |
| §5 TNT | `explosion.cpp` | Includes `TNTBlock`, `TNTEntity` and `Explosion` (block rays, `getSeenPercent`, knockback on TNT and carts for TNT cannons). Rays stop at brushes. Player damage goes through `WorldHooks::onExplosion`. |
| §6 Pressure plate and signal | `world.cpp` | Plates are stone (`Sensitivity.MOBS`) and only trigger for enemies of the owner's team. Weak and strong power work through wool. |
| §7 Rails and minecart | `rail.cpp`, `minecart.cpp` | `RailState` is ported in full, with slopes and curves. Rails act as a slow powered rail: a cart on one is eased up to `steve_cart_speed` (Scout's 400 u/s) and held there. Carts are not an item: looking at a rail shows a white wireframe cart (hidden while Steve holds rails or anyone crouches), and right click puts the player in one, with any held item and from any class (carts are free; crouch to place a rail instead). Cart-on-cart pushing is dropped. |
| §8 Weapons | `weapons.h/.cpp`, `SteveWorld::tickArrow` | Bow, crossbow multishot, arrow flight and damage, jump-crit, attack recharge, and the fishing pull. |
| §9 Networking | `network.cpp` | Single and multi block changes, full sync and fire changes, with bounds-checked decoding. |
| §10 Rendering and UI | `meshing.cpp`, `hud.cpp`, `entity_models.cpp` | Face culling, face shading, and rail, plate and TNT model geometry. Fire uses the multipart model baked like `FaceBakery`. Primed TNT swells and flashes as in `TNTRenderer`. The minecart uses the `MinecartModel` cuboids posed on slopes as in `MinecartRenderer`. Hotbar and heart layout come from `ForgeIngameGui.renderHealth`, with TF2 health mapped to hearts and golden overheal hearts. |

## Source integration (Source SDK 2013 Multiplayer, TF)
`source-sdk-2013` builds `client.dll` and `server.dll` with Steve included: Release, win64, no errors and no warnings from Steve's code. They are deployed to `game/mod_tf/bin/x64`.

| Piece | Where | Notes |
|---|---|---|
| Grid entity | `game/shared/tf/steve/steve_grid.*` | One `steve_grid` entity per map, created automatically and recreated after round restarts. It uses `SOLID_CUSTOM` with one `CPhysCollide` per 16³ section, so players, bullets, rockets and stickies hit blocks, including in client prediction. 1 block = 48 units. |
| Server simulation | `game/server/tf/steve/steve_grid_server.cpp` | Runs `SteveWorld` at 20 Hz. `WorldHooks`/`PlacementWorld` are implemented with world-and-props traces, `func_nobuild`, respawn rooms and players. TNT damage and knockback go through TF damage. Bullets and melee damage one block. TF explosions damage blocks in their radius via one hook line in `CTFGameRules::RadiusDamage`. Enemy flamethrowers light wool and TNT, airblast puts fire out, and standing in fire gives short afterburn. |
| Networking | `STEVE_USERMSG` (registered in `tf_usermessages.cpp`) | `steve::net` messages are split into 240-byte reliable user messages. A joining client requests a full sync. A malformed message triggers a re-sync instead of a crash. |
| Primed TNT and carts | `steve_entities.*` | Lightweight networked entities that mirror `SteveWorld`, drawn with the ported models. |
| Client rendering | `game/client/tf/steve/c_steve_grid.cpp` | Per-section meshes are rebuilt when a section changes, lit with `GetLightForPoint` and drawn with dynamic meshes. Fire, primed TNT (with flash) and minecarts are drawn too. |
| HUD | `game/client/tf/steve/hud_steve.cpp` | Minecraft hotbar (metal ÷ cost counts) and hearts, with golden overheal, at Minecraft's GUI scale. Turned on with `steve_hud 1`. |

**Commands:** `steve_place <wool|tnt|plate|rail|rail_up|rail_down>`, `steve_cart`, `steve_ride` (jump to get off), `steve_slot <1-5>` and `steve_use` (bind these). **Tuning convars:** `steve_cost_*`, `steve_reach`, `steve_rail_range`, `steve_tnt_damage_scale`, `steve_tnt_knockback_scale`, `steve_block_damage_scale`, `steve_fire_burn_time`, `steve_flame_range`, `steve_cart_speed`, `steve_enemy_ignites_tnt`, and `steve_allowed_class` (0 = any class until a Steve class exists).

**Assets:** these are Mojang's and are not shipped. Each player runs `tools/extract_minecraft_assets.py --out source-sdk-2013/game/mod_tf`. It reads from their own Minecraft install, or signs in with Microsoft, checks they own the game, and downloads from Mojang. It writes block textures (including the 32-frame animated fire and the minecart skin), HUD sheets and item icons, 16-bit WAVs, and `scripts/game_sounds_steve.txt`. It is tested against 1.14.4 (pixels verified), 1.12 (no longer imported: the importer requires 1.14.4 or newer) and a synthetic 1.20.2+ sprite jar. The Microsoft path needs a Mojang-approved Azure app id and is untested. The extracted files are listed in the SDK clone's `.git/info/exclude` so they can't be committed.

**The Steve class (done):** `TF_CLASS_STEVE` is the 10th class (id 10, before Civilian), listed under **Defense** on the class-select screen (`resource/ui/ClassSelection.res` in the mod folder, with four icons fitted into the Defense frame; icons are generated from the player skin by the extractor). `scripts/playerclasses/steve.txt` defines it. Its studio model is Engineer's, which supplies hitboxes and animations. The client draws Minecraft's blocky player model over it (`appendPlayerQuads`, a port of `PlayerModel`/`BipedModel` with walk swing and idle sway). Controls: left click places the selected item, **1-5** or the mouse wheel select the slot. The hotbar shows automatically for Steve.

**Playtested in TF2:** a scripted session (`+steve_autotest 1` for the building test, `+map itemtest +steve_autotest 2` for class select and the class) joins a team, picks Steve, places blocks and takes screenshots. Placing, metal costs and the model were checked this way. Not yet checked by hand: rails and carts, TNT, fire and plates in a real match, and multiplayer.

**Weapons and controls (built; being hand-tested):** Minecraft's controls. **Left click** (hold) breaks the block you look at as if holding shears (wool, 5 ticks) or an iron pickaxe (rails, 4 ticks); the wooden pressure plate takes 15 ticks and TNT is instant and is removed without being set off (`miningTicks` in `weapons.h`). With the sword (slot 6) left click swings instead. **Right click** places the item in slots 1-5 (hold to repeat), draws the bow (7) or crossbow (8) and releases to shoot, and casts the fishing rod (9). Arrows are `steve_arrow` entities (`CSteveArrowEntity`) stepped by `SteveWorld::tickArrow` and drawn with `ArrowRenderer`'s model. The first-person right arm is `renderArmFirstPerson`'s transform with the player skin, drawn in place of the weapon view model (`steve_hand_scale` sets its size). The pressure plate is now the wooden one (oak planks texture, wood sounds). Tuning convars: `steve_arrow_damage_scale`, `steve_sword_damage_scale`, `steve_sword_reach`, `steve_rod_range`, `steve_rod_cooldown`, `steve_rod_pull_scale`, `steve_cost_arrow`. These are Steve-specific code, not TF item-schema weapons.

**Still open:**
- **Hand playtest of the weapons, mouse/key input, and multiplayer.** The scripted runs only covered placement, fire, plate-triggered TNT, carts and the class-select screen.
- No view models or loadout entries for the weapons; the class-select preview and tips still show Engineer's.
- `steve.txt` still lists a placeholder bat entry.
- The grid's 48-unit lattice starts at the world origin, so floors that aren't multiples of 48 can make placement fail on world geometry.

## Verification
- Every class above exists in the mapped 1.14.4 jar (already checked with `tar -tf` / `javap`).
- Every buildable, weapon and UI element in the design doc maps to a row or to "not translated".
- `steve_core` tests cover every section above (248 checks).
- The SDK's TF client and server build with Steve included (MSBuild, Release win64).
