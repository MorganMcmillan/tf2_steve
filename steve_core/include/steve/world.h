// SteveWorld: the server-side simulation of Steve's blocks. Stands in for
// net.minecraft.world.World in the ported code:
//   - setBlock / neighbour updates / onPlace / onRemove     (World, Chunk, Block)
//   - scheduled block ticks                                (ServerTickList)
//   - TNT blocks, primed TNT and explosions                (TNTBlock, TNTEntity, Explosion)
//   - fire                                                 (FireBlock)
//   - rails and minecarts                                  (AbstractRailBlock, RailBlock, RailState,
//                                                           AbstractMinecartEntity)
//   - arrows                                               (AbstractArrowEntity)
//   - entity movement against blocks                       (Entity.move / collideBoundingBox)
//
// One call to tick() is one Minecraft game tick (1/20 s). Everything the
// engine owns (players, brushes, sounds, damage) goes through WorldHooks.
#pragma once

#include <cstdint>
#include <memory>
#include <queue>
#include <set>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "steve/block_grid.h"
#include "steve/java_random.h"
#include "steve/optional.h"
#include "steve/placement.h"
#include "steve/shapes.h"

namespace steve {

class SteveWorld;

struct BlockOwner {
    int playerId = -1;
    int team = -1;
};

struct WorldTraceHit {
    Vec3d location;
    Direction face;  // face of the brush that was hit
};

struct PlayerTraceHit {
    int playerId;
    Vec3d location;
};

struct Explosion {
    Vec3d center;
    float radius = 4.0f;  // TNTEntity.explode: 4.0
    BlockOwner owner;     // who the damage is credited to
    float damageScale = 0;  // the engine's damage per half-heart for this blast; 0 = its default (TNT's)
    int sourceId = 0;       // the engine's id for what exploded (a creeper), for the kill feed; 0 = none
    std::vector<BlockPos> toBlow;
};

// Result of Explosion.explode's per-entity maths.
struct ExplosionImpact {
    bool affected = false;
    float damage = 0;  // Minecraft half-hearts; the engine scales to TF2 damage
    Vec3d knockback;   // blocks/tick added to velocity
};

enum class WorldEventType {
    TntPrimed,                    // TNTBlock.explode sound
    Explosion,                    // Explosion.finalizeExplosion sound/particles
    BlockDestroyed,               // explosion, fire, damage or lost support
    FireIgnited, FireExtinguished,
};

struct WorldEvent {
    WorldEventType type;
    Vec3d position;
    BlockPos block;
    BlockState state;  // the block involved, if any
};

// Engine hooks. All positions and boxes are in grid space (blocks).
class WorldHooks {
public:
    virtual ~WorldHooks() = default;
    // A brush directly below `cell` provides a solid top face.
    virtual bool worldSupportsFloor(const BlockPos& cell) const = 0;
    // A brush covers the side of `cell` that `face` points at, so a ladder can hang on it.
    virtual bool worldSupportsWall(const BlockPos& /*cell*/, Direction /*face*/) const { return false; }
    // Any brush or static prop overlaps the cell.
    virtual bool cellInsideWorldGeometry(const BlockPos& cell) const = 0;
    // VoxelShapes.collide against world geometry: move `box` along one axis
    // by up to `distance`; return how far it can go.
    virtual double worldCollide(Axis axis, const AABB& box, double distance) const = 0;
    // Smallest straight-line offset (up to `maxDistance`) that moves `box` out of
    // world geometry it overlaps; zero if it overlaps nothing or cannot get out.
    // Blocks may sink into brushes (see placement), but Minecraft entities never
    // start inside a solid, so primed TNT is pushed out when it spawns.
    virtual Vec3d worldPushOut(const AABB& box, double maxDistance) const = 0;
    // Line trace against world brushes only. A ray that starts on (or a hair
    // inside) a surface and moves away from it does not hit that surface,
    // matching VoxelShape.clip.
    virtual Optional<WorldTraceHit> worldClip(const Vec3d& from, const Vec3d& to) const = 0;
    // First player (or engine-side target such as a building, reported by its
    // entity index) the segment hits, excluding `ignorePlayerId` (arrows).
    virtual Optional<PlayerTraceHit> playerClip(const Vec3d& from, const Vec3d& to, int ignorePlayerId) const = 0;
    // Explosion.explode, entity half: hurt and push players. Use
    // SteveWorld::explosionImpactOn for Minecraft's falloff and line-of-sight.
    virtual void onExplosion(const SteveWorld& world, const Explosion& explosion) = 0;
    // Sounds and particles.
    virtual void onEvent(const WorldEvent&) {}
};

// TF2 damage against blocks (replaces Minecraft mining). Values are TBD in the
// design doc, so they are configuration.
struct BlockHealthConfig {
    float wool = 100, tnt = 25, rail = 40, ladder = 40;
    float ice = 25, planks = 150, endStone = 300, obsidian = 1000;
    // Design doc open question: enemy damage either breaks TNT quietly (like
    // stickies) or lights it. Teammates never set it off either way.
    bool enemyDamageIgnitesTnt = false;
};

// TNTEntity
struct PrimedTnt {
    int id = 0;
    Vec3d pos;    // feet centre
    Vec3d delta;  // blocks/tick
    int fuse = 80;
    bool onGround = false;
    bool removed = false;
    BlockOwner owner;
    int visualTeam = 0;  // texture only: the team that primed or last airblasted it (0 = owner's)

    static constexpr double kWidth = 0.98, kHeight = 0.98;
    AABB box() const { return {pos.x - kWidth / 2, pos.y, pos.z - kWidth / 2, pos.x + kWidth / 2, pos.y + kHeight, pos.z + kWidth / 2}; }
};

// AbstractMinecartEntity / MinecartEntity (the rideable cart only).
class Minecart {
public:
    static constexpr double kWidth = 0.98, kHeight = 0.7;

    int id = 0;
    Vec3d pos;    // feet centre
    Vec3d delta;  // blocks/tick
    float yRot = 0, xRot = 0;
    bool removed = false;  // also set the tick it is off the rails
    bool hasRider = false;
    Vec3d riderInput;  // the rider's own movement (PlayerEntity.getDeltaMovement)

    // Forge IForgeEntityMinecart: getMaxCartSpeedOnRail() = 1.2; the rail caps
    // it at 0.4. The design doc wants it no faster than Heavy's walk speed.
    void setSpeedCapOnRail(float cap) { speedCapOnRail_ = cap < 1.2f ? cap : 1.2f; }
    float speedCapOnRail() const { return speedCapOnRail_; }
    // Rails behave like a slow powered rail: a cart on one is accelerated to this speed (blocks/tick), 0 = off.
    void setRailSpeed(double speed) { railSpeed_ = speed; }
    double railSpeed() const { return railSpeed_; }
    // Facing state, so a client copy of the cart can start out turned exactly as the server's.
    bool flipped() const { return flipped_; }
    void setYaw(float yaw, bool flipped) { yRot = yRotO_ = yaw; flipped_ = flipped; }

    AABB box() const { return {pos.x - kWidth / 2, pos.y, pos.z - kWidth / 2, pos.x + kWidth / 2, pos.y + kHeight, pos.z + kWidth / 2}; }

    void tick(SteveWorld& world);

    // Position on the track at (x,y,z), or none if not on a rail. getPosOffs
    // moves `offset` blocks along the track first (used to orient the model).
    // Static so the client, which only has a BlockGrid, can pose the model.
    static Optional<Vec3d> getPos(const BlockGrid& grid, double x, double y, double z);
    static Optional<Vec3d> getPosOffs(const BlockGrid& grid, double x, double y, double z, double offset);

private:
    void moveAlongTrack(SteveWorld& world, const BlockPos& railPos, BlockState rail);
    void applyNaturalSlowdown();
    void moveMinecartOnRail(SteveWorld& world, const BlockPos& railPos);
    double getMaxSpeedWithRail(const SteveWorld& world) const;

    float speedCapOnRail_ = 1.2f;
    double railSpeed_ = 0.0;
    bool flipped_ = false;
    float yRotO_ = 0;
};

// AbstractArrowEntity flight state. The engine owns the projectile entity and
// calls SteveWorld::tickArrow once per game tick.
struct ArrowState {
    Vec3d pos;
    Vec3d delta;
    double baseDamage = 2.0;  // AbstractArrowEntity.baseDamage
    bool crit = false;
    bool onFire = false;
    bool inGround = false;
    bool stuckInBlock = false;  // false when stuck in a brush or entity: it stays until the engine removes it
    BlockPos stuckBlock;        // the block it is stuck in; it falls out if that block goes
    int ownerId = -1;
};

struct ArrowTickResult {
    enum class Kind { Flying, HitBlock, HitWorld, HitPlayer } kind = Kind::Flying;
    Vec3d location;
    BlockPos block;
    int playerId = -1;
    int damage = 0;  // Minecraft half-hearts for HitPlayer
};

// ThrowableEntity / EnderPearlEntity flight state. Any hit (block, brush or player other than
// the thrower) ends the pearl's flight and teleports the thrower; the engine does the teleport.
struct PearlState {
    Vec3d pos;
    Vec3d delta;
    int ownerId = -1;
};

// DamagingProjectileEntity / FireballEntity (a ghast's fireball) flight state. It has no gravity:
// each tick it adds `power` to its motion and keeps 95% of the result. Any hit explodes it.
struct FireballState {
    Vec3d pos;
    Vec3d delta;
    Vec3d power;      // xPower/yPower/zPower: acceleration per tick
    int ownerId = -1; // never hits this player (changes when it is reflected)
    BlockOwner owner; // who the explosion is credited to
    float inertia = 0.95f;  // DamagingProjectileEntity.getInertia (a "dangerous" wither skull's is 0.73)
};

// A projectile's segment trace for one tick: Steve's blocks and brushes (nearest wins), then players.
using ProjectileTickResult = ArrowTickResult;

class SteveWorld {
public:
    // Minecraft setBlock flags. 1: notify neighbours. (2, send to clients, is implicit.)
    static constexpr int kNotifyNeighbors = 1;
    static constexpr int kDefaultFlags = 3;
    static constexpr int kTntFuse = 80;  // TNTEntity.life

    explicit SteveWorld(WorldHooks& hooks, int64_t seed = 0);

    // --- blocks ---
    BlockGrid& grid() { return grid_; }
    const BlockGrid& grid() const { return grid_; }
    BlockState getBlockState(const BlockPos& pos) const { return grid_.getBlockState(pos); }
    bool setBlock(const BlockPos& pos, BlockState state, int flags = kDefaultFlags);
    bool removeBlock(const BlockPos& pos) { return setBlock(pos, BlockState::air()); }

    // Placement with ownership; runs onPlace (rail connections).
    PlaceResult tryPlace(const PlacementWorld& placement, const PlacementHit& hit, BlockState state,
                         const BlockOwner& owner, BlockPos* placedAt = nullptr);
    BlockOwner ownerOf(const BlockPos& pos) const;
    // Live blocks placed by this player (for the design doc's per-Steve block cap).
    int countOwnedBy(int playerId) const;

    // TF2 damage against a block. Returns true if it was destroyed.
    bool damageBlock(const BlockPos& pos, float amount, int attackerTeam);
    // A TF2 explosion reached this block: TNT is primed (and the block removed) whatever its health or team.
    // Returns true if it was TNT.
    // primerTeam: the team whose explosion set it off (its texture only; the owner, and damage credit, stay the block's).
    bool blastTnt(const BlockPos& pos, int primerTeam = 0);
    // A Pyro's airblast: pushes primed TNT within radius of center along dir and hands it (texture and credit) to owner.
    // Teammates' TNT is left alone. Returns how many it moved.
    int airblastTnt(const Vec3d& center, double radius, const Vec3d& dir, const BlockOwner& owner);
    float healthOf(const BlockPos& pos) const;
    // The block's full health, and how much of it has been dealt so far (0 = untouched, 1 = destroyed).
    float maxHealthOf(const BlockPos& pos) const;
    float damageFractionOf(const BlockPos& pos) const;
    // Blocks that have taken damage, with their fraction (for syncing clients that join late).
    std::vector<std::pair<BlockPos, float>> damagedBlocks() const;
    // Blocks whose accumulated damage changed since the last call (fraction 0 = cleared). For the network.
    std::vector<std::pair<BlockPos, float>> takeDamageChanges();
    BlockHealthConfig& healthConfig() { return healthConfig_; }

    // canSupportRigidBlock: a full block, or a brush whose top is at pos's top.
    bool canSupportRigidBlock(const BlockPos& pos) const;

    void updateNeighborsAt(const BlockPos& pos, BlockType source);

    // --- fire (FireBlock) ---
    bool hasFire(const BlockPos& pos) const { return fire_.count(pos) != 0; }
    int fireAge(const BlockPos& pos) const;
    // Light ordinary fire in an empty cell (Pyro flames, cheats). False if it can't burn there.
    bool ignite(const BlockPos& cell);
    // Flint and steel: team fire in `cell`, clinging to the surface on its `into` side. Burns on any surface.
    bool igniteTeam(const BlockPos& cell, Direction into, const BlockOwner& owner);
    // Who lit the fire at `pos` (team < 0: ordinary fire or none).
    BlockOwner fireOwner(const BlockPos& pos) const;
    // Every fire as a "lit" change, for a full sync.
    std::vector<FireChange> allFires() const;
    // Light the cell on `face` of a block, like flint and steel on that face.
    bool igniteFace(const BlockPos& block, Direction face) { return ignite(block.relative(face)); }
    // Flint and steel used on a TNT block: it is removed and primed at once, credited to `owner`.
    bool igniteTnt(const BlockPos& pos, const BlockOwner& owner);
    void extinguish(const BlockPos& cell);
    // Friendly airblast: put out every fire cell within `radius` of `center`.
    int extinguishInRadius(const Vec3d& center, double radius);
    std::vector<BlockPos> fireCells() const;

    // --- TNT and explosions ---
    PrimedTnt& primeTnt(const BlockPos& pos, const BlockOwner& owner, int fuse = kTntFuse);
    std::vector<PrimedTnt>& primedTnt() { return tnt_; }
    const std::vector<PrimedTnt>& primedTnt() const { return tnt_; }
    // World.explode(..., Explosion.Mode.BREAK)
    // damageScale: see Explosion::damageScale (a creeper's blast hits like a mob, not like TNT).
    void explode(const Vec3d& center, float radius, const BlockOwner& owner, float damageScale = 0.0f, int sourceId = 0);
    // Explosion.getSeenPercent: fraction of sample points on `box` with a clear
    // line to `center`, through Steve's blocks and world brushes.
    float seenPercent(const Vec3d& center, const AABB& box) const;
    // Explosion.explode's damage and knockback for an entity with this box and eye height.
    ExplosionImpact explosionImpactOn(const Explosion& explosion, const AABB& box, double eyeHeight) const;

    // --- minecarts ---
    Minecart& spawnMinecart(const Vec3d& pos);
    std::vector<std::unique_ptr<Minecart>>& minecarts() { return carts_; }
    Minecart* minecartById(int id);

    // --- arrows ---
    ArrowTickResult tickArrow(ArrowState& arrow);
    // Ender pearl: on a hit the result says where (kind != Flying); it deals no damage itself.
    ProjectileTickResult tickPearl(PearlState& pearl);
    // Ghast fireball: on a hit the result says where; HitPlayer carries Minecraft's 6 half-heart impact
    // damage. In game the server ignores that and explodes it like a Soldier rocket (TF radius damage,
    // which also reaches Steve's blocks); explodeFireball is Minecraft's own power-1 explosion.
    ProjectileTickResult tickFireball(FireballState& fireball);
    // FireballEntity.onHit: a power-1 explosion that breaks blocks (no fire).
    void explodeFireball(const FireballState& fireball, const Vec3d& at) { explode(at, kFireballExplosionRadius, fireball.owner); }
    static constexpr float kFireballExplosionRadius = 1.0f;  // FireballEntity.explosionPower
    static constexpr int kFireballImpactDamage = 6;           // FireballEntity.onHit: hurt(..., 6.0F)

    // --- movement (Entity.move / collideBoundingBox) ---
    // includeWorld = false collides with Steve's blocks only, not map brushes.
    Vec3d collide(const AABB& box, const Vec3d& delta, bool includeWorld = true) const;
    double collideAxis(Axis axis, const AABB& box, double distance, bool includeWorld = true) const;

    // --- time ---
    void tick();
    int64_t gameTime() const { return gameTime_; }
    JavaRandom& random() { return random_; }
    WorldHooks& hooks() { return hooks_; }
    const WorldHooks& hooks() const { return hooks_; }

    // Fire cells lit or put out since the last call (for network messages).
    std::vector<FireChange> takeFireChanges();

    // Scheduled ticks (ServerTickList). Duplicate (pos, kind) requests are ignored.
    enum class TickKind : uint8_t { Fire };
    void scheduleTick(const BlockPos& pos, TickKind kind, int delay);

private:
    friend class RailState;
    friend class Minecart;

    void onPlace(BlockState state, const BlockPos& pos, BlockState oldState);
    void onRemove(BlockState state, const BlockPos& pos, BlockState newState);
    void neighborChanged(const BlockPos& pos, BlockType source, const BlockPos& fromPos);
    void runScheduledTicks();

    // Projectiles: one tick's segment trace from `from` to `from + delta`, nearest hit first.
    ProjectileTickResult traceProjectile(const Vec3d& from, const Vec3d& delta, int ownerId) const;

    // TNT
    void tntCatchFire(const BlockPos& pos, const BlockOwner& owner, int primerTeam = 0);
    void tickTnt();
    void explosionFindBlocks(Explosion& e);
    void explosionPushEntities(const Explosion& e);
    void explosionFinalize(const Explosion& e);

    // fire
    void setFire(const BlockPos& pos, int age, const BlockOwner& owner = BlockOwner(), int attach = -1);
    void removeFire(const BlockPos& pos);
    bool attachedSurfaceSolid(const BlockPos& pos) const;
    bool fireCanSurvive(const BlockPos& pos) const;
    bool isValidFireLocation(const BlockPos& pos) const;
    int getFireOdds(const BlockPos& pos) const;
    void tryCatchFire(const BlockPos& pos, int chance, int age, const BlockOwner& fireOwner);
    void fireTick(const BlockPos& pos);

    // rails
    BlockState railUpdateDir(const BlockPos& pos, BlockState state, bool alwaysPlace);

    void emit(WorldEventType type, const BlockPos& pos, BlockState state);

    struct ScheduledTick {
        int64_t time;
        uint64_t seq;
        BlockPos pos;
        TickKind kind;
        bool operator>(const ScheduledTick& o) const { return time != o.time ? time > o.time : seq > o.seq; }
    };
    struct TickKey {
        BlockPos pos;
        TickKind kind;
        bool operator==(const TickKey& o) const { return pos == o.pos && kind == o.kind; }
    };
    struct TickKeyHash {
        size_t operator()(const TickKey& k) const { return BlockPosHash()(k.pos) * 31 + static_cast<size_t>(k.kind); }
    };

    WorldHooks& hooks_;
    BlockGrid grid_;
    JavaRandom random_;
    int64_t gameTime_ = 0;
    uint64_t tickSeq_ = 0;
    int nextEntityId_ = 1;

    std::unordered_map<BlockPos, BlockOwner, BlockPosHash> owners_;
    std::unordered_map<BlockPos, float, BlockPosHash> damage_;
    std::vector<std::pair<BlockPos, float>> damageChanges_;
    struct FireCell {
        int age = 0;  // FireBlock.AGE
        BlockOwner owner;
        int attach = -1;
    };
    std::unordered_map<BlockPos, FireCell, BlockPosHash> fire_;
    std::vector<FireChange> fireChanges_;
    std::priority_queue<ScheduledTick, std::vector<ScheduledTick>, std::greater<ScheduledTick>> ticks_;
    std::unordered_set<TickKey, TickKeyHash> scheduled_;
    std::vector<PrimedTnt> tnt_;
    std::vector<std::unique_ptr<Minecart>> carts_;
    BlockHealthConfig healthConfig_;
};

}  // namespace steve
