// Dependency-free tests for steve_core. Run: ctest, or the steve_core_tests binary.
#include <cmath>
#include <cstdio>
#include <random>
#include <vector>

#include "steve/bit_array.h"
#include "steve/block_grid.h"
#include "steve/chunk_section.h"
#include "steve/placement.h"
#include "steve/raycast.h"
#include "steve/hud.h"
#include "steve/entity_models.h"
#include "steve/java_random.h"
#include "steve/meshing.h"
#include "steve/mobs.h"
#include "steve/network.h"
#include "steve/weapons.h"
#include "steve/world.h"

#include <algorithm>
#include <cstring>

using namespace steve;

static int g_failures = 0;
static int g_checks = 0;
#define CHECK(cond)                                                              \
    do {                                                                         \
        ++g_checks;                                                              \
        if (!(cond)) {                                                           \
            ++g_failures;                                                        \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);          \
        }                                                                        \
    } while (0)

static void testDirection() {
    CHECK(opposite(Direction::Down) == Direction::Up);
    CHECK(opposite(Direction::North) == Direction::South);
    CHECK(opposite(Direction::West) == Direction::East);
    CHECK(getNearest(0, 0, 0) == Direction::North);  // Java quirk: zero vector -> NORTH
    CHECK(getNearest(0.1, -5, 0.2) == Direction::Down);
    CHECK(getNearest(3, 1, -2) == Direction::East);
    // Looking straight down: DOWN first. Yaw 0 faces south in Minecraft.
    CHECK(orderedByNearest(90, 0)[0] == Direction::Down);
    CHECK(orderedByNearest(0, 0)[0] == Direction::South);
    CHECK(orderedByNearest(0, 90)[0] == Direction::West);
    CHECK(orderedByNearest(0, 180)[0] == Direction::North);
    CHECK(orderedByNearest(0, -90)[0] == Direction::East);
    const auto order = orderedByNearest(20, 30);
    CHECK(order[5] == opposite(order[0]));
    CHECK(BlockPos::containing({-0.5, 1.999, -1.0}) == (BlockPos{-1, 1, -1}));
}

static void testBitArray() {
    // 5 bits does not divide 64, so some entries straddle two words.
    for (int bits : {1, 4, 5, 7, 13, 32}) {
        BitArray a(bits, 4096);
        std::mt19937 rng(bits);
        std::vector<int> expected(4096);
        // Values are Java ints, so even 32-bit storage only holds 0..INT_MAX.
        const uint64_t limit = bits == 32 ? 0x7FFFFFFFu : (uint64_t{1} << bits) - 1;
        for (int i = 0; i < 4096; ++i) {
            expected[i] = static_cast<int>(rng() & limit);
            a.set(i, expected[i]);
        }
        bool ok = true;
        for (int i = 0; i < 4096; ++i) ok &= a.get(i) == expected[i];
        CHECK(ok);
        CHECK(a.getAndSet(12, 0) == expected[12]);
        CHECK(a.get(12) == 0);
        CHECK(a.get(11) == expected[11] && a.get(13) == expected[13]);
    }
    CHECK(BitArray::wordsFor(5, 4096) == 320);
}

static void testChunkSection() {
    ChunkSection s;
    CHECK(s.isEmpty());
    CHECK(s.setBlockState(1, 2, 3, BlockState::tnt()) == BlockState::air());
    CHECK(s.getBlockState(1, 2, 3) == BlockState::tnt());
    CHECK(s.nonEmptyBlockCount() == 1);

    // 17 distinct states forces the 4-bit linear palette to grow to global.
    int n = 0;
    for (BlockState::Id id = 1; id < BlockState::kCount; ++id, ++n)
        s.setBlockState(n % 16, n / 16, 0, BlockState::fromId(id));
    bool ok = true;
    n = 0;
    for (BlockState::Id id = 1; id < BlockState::kCount; ++id, ++n)
        ok &= s.getBlockState(n % 16, n / 16, 0) == BlockState::fromId(id);
    CHECK(ok);
    CHECK(s.getBlockState(1, 2, 3) == BlockState::tnt());  // survived the resize

    ByteWriter w;
    s.write(w);
    ChunkSection copy;
    ByteReader r(w.bytes());
    CHECK(copy.read(r));
    CHECK(r.atEnd());
    ok = true;
    for (int y = 0; y < 16; ++y)
        for (int z = 0; z < 16; ++z)
            for (int x = 0; x < 16; ++x) ok &= copy.getBlockState(x, y, z) == s.getBlockState(x, y, z);
    CHECK(ok);
    CHECK(copy.nonEmptyBlockCount() == s.nonEmptyBlockCount());

    // Malformed input: truncated section.
    std::vector<uint8_t> bad = w.bytes();
    bad.resize(bad.size() / 2);
    ByteReader rb(bad);
    ChunkSection junk;
    CHECK(!junk.read(rb));  // malformed input is rejected, not read out of bounds
}

static void testBlockGrid() {
    BlockGrid g;
    const BlockPos p{-1, 0, 17};  // negative coords must map to the right section
    CHECK(BlockGrid::sectionOf(p) == (BlockPos{-1, 0, 1}));
    g.setBlockState(p, BlockState::wool(DyeColor::Red));
    CHECK(g.getBlockState(p) == BlockState::wool(DyeColor::Red));
    CHECK(g.getBlockState({0, 0, 17}).isAir());
    CHECK(g.takeDirtySections().size() == 3);  // its own section plus the x+1 and y-1 neighbours it touches
    CHECK(g.takeChanges().size() == 1);
    g.setBlockState(p, BlockState::wool(DyeColor::Red));  // no-op
    CHECK(g.takeChanges().empty());

    ByteWriter w;
    CHECK(g.writeSection(BlockGrid::sectionOf(p), w));
    BlockGrid client;
    ByteReader r(w.bytes());
    CHECK(client.readSection(r));
    CHECK(client.getBlockState(p) == BlockState::wool(DyeColor::Red));

    g.setBlockState(p, BlockState::air());
    CHECK(g.nonEmptySections().empty());  // empty sections are freed
}

static void testRaycast() {
    BlockGrid g;
    g.setBlockState({5, 0, 0}, BlockState::wool(DyeColor::Blue));
    auto hit = clip(g, {0.5, 0.5, 0.5}, {10.5, 0.5, 0.5});
    CHECK(!hit.miss);
    CHECK(hit.blockPos == (BlockPos{5, 0, 0}));
    CHECK(hit.direction == Direction::West);
    CHECK(std::fabs(hit.location.x - 5.0) < 1e-9);

    // Diagonal ray passing over the block misses.
    hit = clip(g, {0.5, 1.5, 0.5}, {10.5, 1.5, 0.5});
    CHECK(hit.miss);

    // Rails are thin: a ray at y=0.5 passes over a rail.
    g.setBlockState({3, 0, 0}, BlockState::rail(RailShape::NorthSouth));
    hit = clip(g, {0.5, 0.5, 0.5}, {10.5, 0.5, 0.5});
    CHECK(hit.blockPos == (BlockPos{5, 0, 0}));
    // Looking down onto it hits its top face at y = 2/16.
    hit = clip(g, {3.5, 2.0, 0.5}, {3.5, -1.0, 0.5});
    CHECK(hit.blockPos == (BlockPos{3, 0, 0}) && hit.direction == Direction::Up);
    CHECK(std::fabs(hit.location.y - 2.0 / 16.0) < 1e-9);

    // Negative direction and negative coordinates.
    g.setBlockState({-4, -2, -7}, BlockState::tnt());
    hit = clip(g, {-3.5, 3.0, -6.5}, {-3.5, -10.0, -6.5});  // cell -4 spans [-4, -3)
    CHECK(!hit.miss && hit.blockPos == (BlockPos{-4, -2, -7}) && hit.direction == Direction::Up);
}

class FakeWorld : public PlacementWorld {
public:
    AABB player{100, 100, 100, 101, 102, 101};
    int floorY = 0;  // brush top surface at y = floorY
    bool affordable = true;
    bool isPlayerInside(const AABB& b) const override { return b.intersects(player); }
    bool isNoBuildZone(const BlockPos& c) const override { return c.x >= 50; }
    bool intersectsWorldGeometry(const AABB& b) const override { return b.minY < floorY; }
    bool worldSupportsFloor(const BlockPos& c) const override { return c.y == floorY; }
    bool canAfford(BlockState) const override { return affordable; }
};

static void testMining() {
    CHECK(miningTicks(BlockState::wool(DyeColor::Red)) == 5);       // shears: 5 / 0.8 / 30 = 0.208/tick
    CHECK(miningTicks(BlockState::rail(RailShape::NorthSouth)) == 4); // iron pickaxe: 6 / 0.7 / 30 = 0.286/tick
    CHECK(miningTicks(BlockState::tnt()) == 1);                      // instabreak
    CHECK(miningProgressPerTick(BlockState::tnt()) >= 1.0f);
}

class OffLatticeWorld : public PlacementWorld {
public:
    double floorTop = 0.3;  // a floor that is not on a cell boundary
    bool isPlayerInside(const AABB&) const override { return false; }
    bool isNoBuildZone(const BlockPos&) const override { return false; }
    bool intersectsWorldGeometry(const AABB& b) const override { return b.minY < floorTop; }
    bool worldSupportsFloor(const BlockPos&) const override { return true; }
    bool canAfford(BlockState) const override { return true; }
};

static void testPlacementOffLattice() {
    BlockGrid g;
    OffLatticeWorld w;
    BlockPos at;
    // A floor 0.3 into the cell: the block sinks into it rather than being refused.
    PlacementHit hit{PlacementHit::Layer::World, {2.5, 0.3, 2.5}, Direction::Up, {}};
    CHECK(tryPlace(g, w, hit, BlockState::wool(DyeColor::Red), &at) == PlaceResult::Placed);
    CHECK(at == (BlockPos{2, 0, 2}));
    // A floor 0.7 into the cell is too deep to sink into: the block is pushed up the surface normal.
    w.floorTop = 0.7;
    PlacementHit deep{PlacementHit::Layer::World, {5.5, 0.7, 5.5}, Direction::Up, {}};
    CHECK(tryPlace(g, w, deep, BlockState::wool(DyeColor::Red), &at) == PlaceResult::Placed);
    CHECK(at == (BlockPos{5, 1, 5}));
}

static void testLadders() {
    BlockGrid g;
    FakeWorld w;
    // Hanging on a wool wall at x=5: clicking its west face puts the ladder in x=4, facing west.
    g.setBlockState({5, 3, 5}, BlockState::wool(DyeColor::Red));
    PlacementHit hit{PlacementHit::Layer::Grid, {5.0, 3.5, 5.5}, Direction::West, {5, 3, 5}, Direction::North};
    BlockPos at;
    BlockState placed;
    CHECK(validatePlacement(g, w, hit, BlockState::ladder(Direction::North), &at, &placed) == PlaceResult::Placed);
    CHECK(at == (BlockPos{4, 3, 5}) && placed == BlockState::ladder(Direction::West));
    CHECK(BlockState::ladder(Direction::West).isLadder() && BlockState::ladder(Direction::West).facing() == Direction::West);
    // The slab hugs the wall behind it, and a ladder has no collision.
    CHECK(BlockState::ladder(Direction::West).outlineShape().box->minX == 13.0 / 16.0);
    CHECK(BlockState::ladder(Direction::West).collisionShape().isEmpty());
    // No wall, no ladder: the floor brush is no wall either.
    PlacementHit open{PlacementHit::Layer::Cell, {8.5, 3.5, 8.5}, Direction::Up, {8, 3, 8}};
    CHECK(validatePlacement(g, w, open, BlockState::ladder(Direction::North), &at, &placed) == PlaceResult::NoSupport);
    // Looking at a wall from the side picks the facing that has one behind it.
    PlacementHit cell{PlacementHit::Layer::Cell, {4.5, 3.5, 5.5}, Direction::Up, {4, 3, 5}};
    cell.look = Direction::East;  // looking east at the wool, so the ladder faces west
    CHECK(validatePlacement(g, w, cell, BlockState::ladder(Direction::North), &at, &placed) == PlaceResult::Placed);
    CHECK(placed == BlockState::ladder(Direction::West));
}

static void testPlacement() {
    BlockGrid g;
    FakeWorld w;

    // Clicking the floor brush at y=0 places in the cell above.
    PlacementHit floorHit{PlacementHit::Layer::World, {2.3, 0.0, 4.7}, Direction::Up, {}};
    BlockPos at;
    CHECK(tryPlace(g, w, floorHit, BlockState::wool(DyeColor::Red), &at) == PlaceResult::Placed);
    CHECK(at == (BlockPos{2, 0, 4}));

    // Clicking that block's top face pillars upward.
    PlacementHit top{PlacementHit::Layer::Grid, {2.5, 1.0, 4.5}, Direction::Up, {2, 0, 4}};
    CHECK(targetCell(g, top) == (BlockPos{2, 1, 4}));
    CHECK(tryPlace(g, w, top, BlockState::tnt(), &at) == PlaceResult::Placed && at == (BlockPos{2, 1, 4}));

    // Bridging: clicking a side face places next to it.
    PlacementHit side{PlacementHit::Layer::Grid, {3.0, 0.5, 4.5}, Direction::East, {2, 0, 4}};
    CHECK(targetCell(g, side) == (BlockPos{3, 0, 4}));

    // Occupied cell (world hit pointing into an existing block).
    PlacementHit intoBlock{PlacementHit::Layer::World, {2.5, 0.0, 4.5}, Direction::Up, {}};
    CHECK(tryPlace(g, w, intoBlock, BlockState::tnt()) == PlaceResult::CellOccupied);

    // A player standing in the cell blocks placement, including thin rails.
    PlacementHit underPlayer{PlacementHit::Layer::World, {100.5, 100.0, 100.5}, Direction::Up, {}};
    w.floorY = 100;
    CHECK(tryPlace(g, w, underPlayer, BlockState::rail(RailShape::NorthSouth)) == PlaceResult::PlayerInside);
    w.floorY = 0;

    PlacementHit noBuild{PlacementHit::Layer::World, {60.5, 0.0, 0.5}, Direction::Up, {}};
    CHECK(tryPlace(g, w, noBuild, BlockState::tnt()) == PlaceResult::NoBuildZone);

    // A ceiling hit below the floor puts the block inside geometry: refused for
    // rails only.
    PlacementHit below{PlacementHit::Layer::World, {7.5, 0.0, 7.5}, Direction::Down, {}};
    CHECK(tryPlace(g, w, below, BlockState::rail(RailShape::NorthSouth)) == PlaceResult::IntersectsWorld);
    CHECK(tryPlace(g, w, below, BlockState::tnt()) == PlaceResult::Placed);

    PlacementHit onWool{PlacementHit::Layer::Grid, {2.5, 2.0, 4.5}, Direction::Up, {2, 1, 4}};
    CHECK(tryPlace(g, w, onWool, BlockState::rail(RailShape::NorthSouth)) == PlaceResult::Placed);

    w.affordable = false;
    PlacementHit elsewhere{PlacementHit::Layer::World, {9.5, 0.0, 9.5}, Direction::Up, {}};
    CHECK(tryPlace(g, w, elsewhere, BlockState::tnt()) == PlaceResult::CannotAfford);

    CHECK(stateForPlacement(BlockType::Wool, DyeColor::Blue) == BlockState::wool(DyeColor::Blue));
    CHECK(stateForPlacement(BlockType::Rail, DyeColor::Red).railShape() == RailShape::NorthSouth);
    // BLU places blue TNT: a different look, the same block in every other way.
    CHECK(stateForPlacement(BlockType::Tnt, DyeColor::Blue) == BlockState::tntBlue());
    CHECK(stateForPlacement(BlockType::Tnt, DyeColor::Red) == BlockState::tnt());
    CHECK(BlockState::tntBlue().is(BlockType::Tnt) && BlockState::tntBlue().isFullBlock() && BlockState::tntBlue().isFlammable());
    CHECK(BlockState::tntBlue().hardness() == BlockState::tnt().hardness() && BlockState::tntBlue().canOcclude());
}

static void testRailExtension() {
    BlockGrid g;
    FakeWorld w;
    const BlockState rail = BlockState::rail(RailShape::NorthSouth);
    g.setBlockState({0, 0, 0}, rail);
    PlacementHit onRail{PlacementHit::Layer::Grid, {0.5, 0.0625, 0.5}, Direction::Up, {0, 0, 0}};
    PlacementHit tries[2];

    // Aiming at a rail with a rail: forward first, then behind.
    CHECK(placementAttempts(g, onRail, rail, Direction::East, false, tries) == 2);
    CHECK(targetCell(g, tries[0]) == (BlockPos{1, 0, 0}));
    CHECK(targetCell(g, tries[1]) == (BlockPos{-1, 0, 0}));

    // Crouching, a different block, or a non-rail target: just the hit.
    CHECK(placementAttempts(g, onRail, rail, Direction::East, true, tries) == 1 && tries[0].face == Direction::Up);
    CHECK(placementAttempts(g, onRail, BlockState::wool(DyeColor::Red), Direction::East, false, tries) == 1);
    g.setBlockState({0, 0, 5}, BlockState::wool(DyeColor::Red));
    PlacementHit onWool{PlacementHit::Layer::Grid, {0.5, 1.0, 5.5}, Direction::Up, {0, 0, 5}};
    CHECK(placementAttempts(g, onWool, rail, Direction::East, false, tries) == 1);

    // Forward blocked: the second try (behind) is the one that validates.
    g.setBlockState({1, 0, 0}, BlockState::wool(DyeColor::Red));
    CHECK(placementAttempts(g, onRail, rail, Direction::East, false, tries) == 2);
    BlockPos cell;
    CHECK(validatePlacement(g, w, tries[0], rail, &cell) == PlaceResult::CellOccupied);
    CHECK(validatePlacement(g, w, tries[1], rail, &cell) == PlaceResult::Placed && cell == (BlockPos{-1, 0, 0}));

    // Propagation (Create's shaft helper): aiming anywhere on a run extends its end.
    BlockGrid h;
    for (int x = 0; x < 5; ++x) h.setBlockState({x, 0, 0}, rail);
    PlacementHit midRun{PlacementHit::Layer::Grid, {2.5, 0.0625, 0.5}, Direction::Up, {2, 0, 0}};
    CHECK(placementAttempts(h, midRun, rail, Direction::East, false, tries) == 2);
    CHECK(targetCell(h, tries[0]) == (BlockPos{5, 0, 0}));
    CHECK(targetCell(h, tries[1]) == (BlockPos{-1, 0, 0}));
    // Forward end blocked: extend the back end instead.
    h.setBlockState({5, 0, 0}, BlockState::wool(DyeColor::Red));
    CHECK(placementAttempts(h, midRun, rail, Direction::East, false, tries) == 2);
    CHECK(validatePlacement(h, w, tries[0], rail, &cell) == PlaceResult::CellOccupied);
    CHECK(validatePlacement(h, w, tries[1], rail, &cell) == PlaceResult::Placed && cell == (BlockPos{-1, 0, 0}));
    // The reach is capped: a run longer than the range has no free cell within it.
    BlockGrid r;
    for (int x = -40; x <= 40; ++x) r.setBlockState({x, 0, 0}, rail);
    PlacementHit onLong{PlacementHit::Layer::Grid, {0.5, 0.0625, 0.5}, Direction::Up, {0, 0, 0}};
    CHECK(placementAttempts(r, onLong, rail, Direction::East, false, tries) == 2);
    CHECK(targetCell(r, tries[0]) == (BlockPos{kRailPlacementRange, 0, 0}));
    CHECK(validatePlacement(r, w, tries[0], rail, &cell) == PlaceResult::CellOccupied);
    CHECK(validatePlacement(r, w, tries[1], rail, &cell) == PlaceResult::CellOccupied);
    // A custom range (steve_rail_range).
    CHECK(placementAttempts(r, onLong, rail, Direction::East, false, tries, RailSlope::Flat, 12) == 2);
    CHECK(targetCell(r, tries[0]) == (BlockPos{12, 0, 0}));
    CHECK(targetCell(r, tries[1]) == (BlockPos{-12, 0, 0}));
}

// ------------------------------------------------------------------------
// World simulation tests. The fake map is an infinite flat floor whose top
// surface is y = 0 (cells with y < 0 are solid brush).

static bool near(double a, double b, double eps = 1e-6) { return std::fabs(a - b) < eps; }

struct Enemy {
    AABB box;
    int team;
};

class FakeHooks : public WorldHooks, public PlacementWorld {
public:
    std::vector<Enemy> players;
    std::vector<Explosion> explosions;
    std::vector<WorldEvent> events;

    // WorldHooks
    bool worldSupportsFloor(const BlockPos& c) const override { return c.y == 0; }
    // Brush floor: everything below floorY is solid. Off-lattice floors (floorY
    // not a whole number) leave blocks on the bottom layer sunk into the brush.
    double floorY = 0.0;
    bool cellInsideWorldGeometry(const BlockPos& c) const override { return c.y < floorY; }
    double wallX = 1.0E9;  // optional brush wall: everything at x >= wallX is solid
    double worldCollide(Axis axis, const AABB& box, double d) const override {
        if (axis == Axis::Y && d < 0 && box.minY >= floorY - 1.0E-9) return std::max(d, floorY - box.minY);
        if (axis == Axis::X && d > 0 && box.maxX <= wallX) return std::min(d, wallX - box.maxX);
        return d;
    }
    Vec3d worldPushOut(const AABB& box, double maxDistance) const override {
        const double up = floorY - box.minY;
        return up > 0 && up <= maxDistance ? Vec3d{0, up, 0} : Vec3d{0, 0, 0};
    }
    Optional<WorldTraceHit> worldClip(const Vec3d& a, const Vec3d& b) const override {
        if (a.y >= floorY && b.y < floorY) {
            const double t = (a.y - floorY) / (a.y - b.y);
            return WorldTraceHit{a + (b - a) * t, Direction::Up};
        }
        return none;
    }
    Optional<PlayerTraceHit> playerClip(const Vec3d& a, const Vec3d& b, int) const override {
        for (size_t i = 0; i < players.size(); ++i) {
            double t;
            if (clipBox(players[i].box, a, b, t)) return PlayerTraceHit{static_cast<int>(i), a + (b - a) * t};
        }
        return none;
    }
    void onExplosion(const SteveWorld&, const Explosion& e) override { explosions.push_back(e); }
    void onEvent(const WorldEvent& e) override { events.push_back(e); }

    // PlacementWorld
    bool isPlayerInside(const AABB& b) const override {
        for (const Enemy& p : players)
            if (p.box.intersects(b)) return true;
        return false;
    }
    bool isNoBuildZone(const BlockPos&) const override { return false; }
    bool intersectsWorldGeometry(const AABB& b) const override { return b.minY < 0; }
    bool canAfford(BlockState) const override { return true; }
};

static const BlockOwner kRed{1, 2};  // player 1 on team 2
static const AABB kStandingAt0{0.2, 0.0, 0.2, 0.8, 1.8, 0.8};  // a player in cell (0,0,0)

static void place(SteveWorld& w, FakeHooks& h, const BlockPos& p, BlockState s, BlockOwner owner = kRed) {
    // Click the top of whatever is below.
    PlacementHit hit{PlacementHit::Layer::World, {p.x + 0.5, static_cast<double>(p.y), p.z + 0.5}, Direction::Up, {}};
    if (p.y > 0) hit = {PlacementHit::Layer::Grid, {p.x + 0.5, static_cast<double>(p.y), p.z + 0.5}, Direction::Up, p.below()};
    if (p.y > 0 && w.getBlockState(p.below()).isAir()) w.setBlock(p, s);  // floating: set directly
    else w.tryPlace(h, hit, s, owner);
}

static void runTicks(SteveWorld& w, int n) {
    for (int i = 0; i < n; ++i) w.tick();
}

static void testJavaRandom() {
    // Values printed by java.util.Random on JDK 17.
    JavaRandom r(0);
    CHECK(r.nextInt() == -1155484576);
    CHECK(r.nextInt(10) == 8);
    CHECK(r.nextInt(7) == 4);
    CHECK(r.nextInt(1 << 20) == 635799);
    CHECK(r.nextLong() == -6688467811848818630LL);
    CHECK(r.nextFloat() == 0.550437f);
    CHECK(near(r.nextDouble(), 0.11700660880722513, 1e-15));
    CHECK(r.nextBoolean() == true);
    CHECK(near(r.nextGaussian(), -1.5663059655859255, 1e-12));
    CHECK(near(r.nextGaussian(), -1.0782296385818608, 1e-12));
    JavaRandom q(-123456789LL);
    long long sum = 0;
    for (int i = 0; i < 1000; ++i) sum += q.nextInt(1000000007);
    CHECK(sum == 495969105243LL);
    CHECK(JavaRandom(42LL * 312871).nextInt(2) == 1);
}

static void testFlintAndSteelLightsTnt() {
    FakeHooks h;
    SteveWorld w(h, 1);
    place(w, h, {1, 0, 0}, BlockState::tnt());
    CHECK(!w.igniteTnt({5, 0, 0}, kRed));  // nothing there
    CHECK(w.igniteTnt({1, 0, 0}, kRed));
    CHECK(w.getBlockState({1, 0, 0}).isAir());
    CHECK(w.primedTnt().size() == 1);
    CHECK(w.primedTnt()[0].owner.playerId == kRed.playerId);
}

static void testTntAndExplosion() {
    FakeHooks h;
    SteveWorld w(h, 3);
    // A wall of wool, and a second TNT for chaining.
    for (int z = -2; z <= 2; ++z) place(w, h, {2, 0, z}, BlockState::wool(DyeColor::Blue));
    place(w, h, {-2, 0, 0}, BlockState::tnt());
    w.primeTnt({0, 0, 0}, kRed);
    const PrimedTnt first = w.primedTnt()[0];
    CHECK(first.fuse == 80);
    CHECK(near(first.delta.y, 0.2f));

    runTicks(w, 79);
    CHECK(w.primedTnt().size() == 1);
    // It hopped and landed on the floor.
    CHECK(w.primedTnt()[0].onGround);
    CHECK(near(w.primedTnt()[0].pos.y, 0.0));
    w.tick();  // fuse 0: boom
    CHECK(h.explosions.size() == 1);
    CHECK(h.explosions[0].owner.playerId == kRed.playerId);
    CHECK(w.getBlockState({2, 0, 0}).isAir());  // wool beside the blast is gone
    // The other TNT was caught and primed with a short fuse (10..29).
    CHECK(w.getBlockState({-2, 0, 0}).isAir());
    CHECK(w.primedTnt().size() == 1);
    CHECK(w.primedTnt()[0].fuse >= 10 && w.primedTnt()[0].fuse < 30);
    CHECK(w.primedTnt()[0].owner.playerId == kRed.playerId);
    runTicks(w, 30);
    CHECK(h.explosions.size() == 2);
    CHECK(w.primedTnt().empty());

    // Damage falloff: a player 3 blocks away with clear sight takes damage and is pushed away.
    for (int z = -2; z <= 2; ++z) w.removeBlock({2, 0, z});
    Explosion e;
    e.center = {0, 0.06, 0};
    e.radius = 4.0f;
    const ExplosionImpact near3 = w.explosionImpactOn(e, AABB{2.7, 0, -0.3, 3.3, 1.8, 0.3}, 1.62);
    CHECK(near3.affected && near3.damage > 1 && near3.knockback.x > 0);
    const ExplosionImpact far = w.explosionImpactOn(e, AABB{20, 0, 0, 20.6, 1.8, 0.6}, 1.62);
    CHECK(!far.affected);
    // A wool wall in between blocks line of sight (seen percent 0 -> 1 damage minimum).
    for (int y = 0; y < 3; ++y)
        for (int z = -2; z <= 2; ++z) w.setBlock({2, y, z}, BlockState::wool(DyeColor::Blue));
    const ExplosionImpact hidden = w.explosionImpactOn(e, AABB{2.7, 0, -0.3, 3.3, 1.8, 0.3}, 1.62);
    CHECK(hidden.affected && hidden.damage == 1.0f && near(hidden.knockback.x, 0.0));
}

static void testTntCannon() {
    FakeHooks h;
    SteveWorld w(h, 4);
    // Primed TNT right beside an explosion gets launched.
    PrimedTnt& t = w.primeTnt({3, 0, 0}, kRed, 200);
    t.delta = {0, 0, 0};
    w.explode({1.5, 0.5, 0.5}, 4.0f, kRed);
    CHECK(w.primedTnt()[0].delta.x > 0.3);
}

// Airblast pushes an enemy's primed TNT and hands it over; a teammate's is left alone.
static void testTntAirblast() {
    FakeHooks h;
    SteveWorld w(h, 4);
    const BlockOwner blue{2, 3};
    PrimedTnt& t = w.primeTnt({3, 0, 0}, kRed, 200);
    t.delta = {0, 0, 0};
    CHECK(w.airblastTnt({3, 0.5, 0.5}, 3.0, {1, 0, 0}, kRed) == 0);  // teammate's
    CHECK(w.airblastTnt({3, 0.5, 0.5}, 3.0, {1, 0, 0}, blue) == 1);
    CHECK(w.primedTnt()[0].delta.x > 0.5);
    CHECK(w.primedTnt()[0].owner.team == 3 && w.primedTnt()[0].visualTeam == 3);
}

// A cannon built on a brush floor that is off the block lattice, so the bottom
// layer of blocks sinks 0.3 blocks into the floor.
static void testTntCannonOnSunkFloor() {
    FakeHooks h;
    h.floorY = 0.3;
    SteveWorld w(h, 6);
    w.setBlock({0, 1, 0}, BlockState::tnt());  // stacked on the propellant
    // Primed TNT is lifted out of the brush instead of starting inside it.
    const int projectileId = w.primeTnt({1, 0, 0}, kRed, 200).id;
    CHECK(near(w.primedTnt()[0].pos.y, 0.3));
    w.primeTnt({0, 0, 0}, kRed, 20);
    runTicks(w, 20);  // the propellant goes off
    CHECK(h.explosions.size() == 1);
    // The explosion starts in a cell that overlaps the brush; it still reaches
    // and lights the TNT stacked above it.
    CHECK(w.getBlockState({0, 1, 0}).isAir());
    const PrimedTnt* projectile = nullptr;
    for (const PrimedTnt& t : w.primedTnt())
        if (t.id == projectileId) projectile = &t;
    CHECK(projectile != nullptr);
    if (projectile) {
        // Full Minecraft knockback: 1 block away, fully seen -> ~0.9 blocks/tick.
        CHECK(projectile->delta.x > 0.6);
        const double x0 = projectile->pos.x;
        runTicks(w, 5);
        for (const PrimedTnt& t : w.primedTnt())
            if (t.id == projectileId) CHECK(t.pos.x > x0 + 2.0);
    }
}

// The simplest cannon, measured in Minecraft 1.14.4: propellant and projectile
// side by side on a platform one block up, projectile lit 20 ticks after the
// propellant. The propellant blows the platform away and the projectile flies
// 5-6 blocks forward before its own fuse runs out.
static void testElevatedTntCannonRange() {
    FakeHooks h;
    SteveWorld w(h, 1234);
    for (int x = -1; x <= 1; ++x) w.setBlock({x, 0, 0}, BlockState::wool(DyeColor::White));
    w.setBlock({0, 1, 0}, BlockState::tnt());
    w.setBlock({1, 1, 0}, BlockState::tnt());
    CHECK(w.igniteTnt({0, 1, 0}, kRed));  // propellant, fuse 80
    runTicks(w, 20);
    CHECK(w.igniteTnt({1, 1, 0}, kRed));  // projectile, fuse 80
    const int projectileId = w.primedTnt().back().id;
    const double startX = w.primedTnt().back().pos.x;
    double lastX = startX;
    for (int tick = 0; tick < 100; ++tick) {
        w.tick();
        bool alive = false;
        for (const PrimedTnt& t : w.primedTnt())
            if (t.id == projectileId) {
                alive = true;
                lastX = t.pos.x;
            }
        if (!alive) break;
    }
    CHECK(h.explosions.size() == 2);  // both went off
    const double range = lastX - startX;
    CHECK(range > 5.0 && range < 7.0);  // currently ~6.4
}

static void testBlockDamage() {
    FakeHooks h;
    SteveWorld w(h, 5);
    place(w, h, {0, 0, 0}, BlockState::tnt());
    CHECK(w.healthOf({0, 0, 0}) == 25.0f);
    CHECK(!w.damageBlock({0, 0, 0}, 10, 3));
    CHECK(w.damageBlock({0, 0, 0}, 20, 3));  // enemy breaks it quietly by default
    CHECK(w.primedTnt().empty());

    w.healthConfig().enemyDamageIgnitesTnt = true;
    place(w, h, {0, 0, 0}, BlockState::tnt());
    CHECK(w.damageBlock({0, 0, 0}, 100, kRed.team));  // teammate: never lights it
    CHECK(w.primedTnt().empty());
    place(w, h, {0, 0, 0}, BlockState::tnt());
    CHECK(w.damageBlock({0, 0, 0}, 100, 3));
    CHECK(w.primedTnt().size() == 1);
}

static int countWool(const SteveWorld& w) {
    int n = 0;
    for (int x = -3; x <= 3; ++x)
        for (int z = -3; z <= 3; ++z)
            for (int y = 0; y < 3; ++y)
                if (w.getBlockState({x, y, z}).is(BlockType::Wool)) ++n;
    return n;
}

static void testFire() {
    FakeHooks h;
    SteveWorld w(h, 6);
    for (int x = -2; x <= 2; ++x)
        for (int z = -2; z <= 2; ++z) place(w, h, {x, 0, z}, BlockState::wool(DyeColor::White));
    const int before = countWool(w);
    CHECK(before == 25);
    CHECK(!w.ignite({0, 0, 0}));        // occupied
    CHECK(!w.ignite({0, -1, 0}));       // inside the floor
    CHECK(!w.ignite({10, 5, 10}));      // nothing to burn or stand on
    CHECK(w.ignite({0, 1, 0}));         // on top of wool
    CHECK(w.hasFire({0, 1, 0}));
    runTicks(w, 20 * 60);
    CHECK(countWool(w) < before);       // the wool burned
    const auto changes = w.takeFireChanges();
    CHECK(!changes.empty());

    // Airblast puts fires out; a block placed into a burning cell does too.
    w.ignite({5, 0, 5});
    CHECK(w.hasFire({5, 0, 5}));
    CHECK(w.extinguishInRadius({5.5, 0.5, 5.5}, 2.0) >= 1);
    CHECK(!w.hasFire({5, 0, 5}));
    w.ignite({7, 0, 7});
    place(w, h, {7, 0, 7}, BlockState::wool(DyeColor::White));
    CHECK(!w.hasFire({7, 0, 7}));

    // Flint and steel: team fire clings to the surface it was lit on, wherever that is.
    {
        FakeHooks h4;
        SteveWorld w4(h4, 9);
        w4.grid().setBlockState({10, 5, 10}, BlockState::rail(RailShape::NorthSouth));  // not flammable, no floor
        CHECK(!w4.ignite({11, 5, 10}));  // plain fire has nothing to stand on here
        const BlockOwner igniter{3, 2};
        CHECK(w4.igniteTeam({11, 5, 10}, Direction::West, igniter));
        CHECK(w4.hasFire({11, 5, 10}));
        CHECK(w4.fireOwner({11, 5, 10}).team == 2 && w4.fireOwner({11, 5, 10}).playerId == 3);
        const auto lit = w4.takeFireChanges();
        CHECK(lit.size() == 1 && lit[0].team == 2 && lit[0].attach == static_cast<int>(Direction::West));
        CHECK(w4.allFires().size() == 1);
        w4.removeBlock({10, 5, 10});  // its surface is gone
        runTicks(w4, 20 * 3);
        CHECK(!w4.hasFire({11, 5, 10}));
        CHECK(!w4.igniteTeam({11, 5, 10}, Direction::West, igniter) || !w4.hasFire({11, 5, 10}));
    }
    // Team fire spreads as team fire.
    {
        FakeHooks h5;
        SteveWorld w5(h5, 11);
        for (int x = -2; x <= 2; ++x)
            for (int z = -2; z <= 2; ++z) place(w5, h5, {x, 0, z}, BlockState::wool(DyeColor::White));
        CHECK(w5.igniteTeam({0, 1, 0}, Direction::Down, BlockOwner{4, 3}));
        bool spread = false;
        for (int i = 0; i < 20 * 60; ++i) {
            w5.tick();
            for (const BlockPos& c : w5.fireCells()) {
                CHECK(w5.fireOwner(c).team == 3);
                spread |= !(c == BlockPos{0, 1, 0});
            }
        }
        CHECK(spread);
    }

    // Fire next to TNT eventually burns it, and it goes off.
    FakeHooks h2;
    SteveWorld w2(h2, 7);
    place(w2, h2, {0, 0, 0}, BlockState::tnt());
    w2.ignite({1, 0, 0});
    bool primed = false;
    for (int i = 0; i < 20 * 120 && !primed; ++i) {
        w2.tick();
        primed = !w2.primedTnt().empty() || !h2.explosions.empty();
        if (!w2.hasFire({1, 0, 0}) && w2.getBlockState({0, 0, 0}).is(BlockType::Tnt)) w2.ignite({1, 0, 0});
    }
    CHECK(primed);
}

static void testRails() {
    FakeHooks h;
    SteveWorld w(h, 8);
    // Straight line east-west.
    place(w, h, {0, 0, 0}, BlockState::rail(RailShape::NorthSouth));
    place(w, h, {1, 0, 0}, BlockState::rail(RailShape::NorthSouth));
    CHECK(w.getBlockState({0, 0, 0}).railShape() == RailShape::EastWest);
    CHECK(w.getBlockState({1, 0, 0}).railShape() == RailShape::EastWest);
    // Turn south at the end: the end rail curves.
    place(w, h, {1, 0, 1}, BlockState::rail(RailShape::NorthSouth));
    CHECK(w.getBlockState({1, 0, 0}).railShape() == RailShape::SouthWest);
    CHECK(w.getBlockState({1, 0, 1}).railShape() == RailShape::NorthSouth);

    // Slope: a rail one block up to the north makes the lower rail ascend.
    FakeHooks h2;
    SteveWorld w2(h2, 9);
    place(w2, h2, {0, 0, 0}, BlockState::rail(RailShape::NorthSouth));
    place(w2, h2, {0, 0, -1}, BlockState::wool(DyeColor::Gray));
    place(w2, h2, {0, 1, -1}, BlockState::rail(RailShape::NorthSouth));
    CHECK(w2.getBlockState({0, 0, 0}).railShape() == RailShape::AscendingNorth);
    // Rails float: removing the block the slope leans on leaves both rails.
    w2.removeBlock({0, 0, -1});
    CHECK(w2.getBlockState({0, 1, -1}).is(BlockType::Rail));
    CHECK(w2.getBlockState({0, 0, 0}).railShape() == RailShape::AscendingNorth);
}

// Up-rails and down-rails: extend a run one block up or down; the rail logic makes the slope.
static void extendRun(SteveWorld& w, FakeHooks& h, const BlockPos& aim, Direction facing, RailSlope slope) {
    const BlockState rail = BlockState::rail(RailShape::NorthSouth);
    PlacementHit hit{PlacementHit::Layer::Grid, {aim.x + 0.5, aim.y + 0.0625, aim.z + 0.5}, Direction::Up, aim};
    PlacementHit tries[2];
    const int n = placementAttempts(w.grid(), hit, rail, facing, false, tries, slope, 16);  // the test runs are longer than the default 4-rail walk
    for (int i = 0; i < n; ++i)
        if (w.tryPlace(h, tries[i], rail, kRed) == PlaceResult::Placed) return;
}

static void testRailSlopes() {
    FakeHooks h;
    SteveWorld w(h, 13);
    const BlockState rail = BlockState::rail(RailShape::NorthSouth);
    w.setBlock({0, 2, 0}, rail);
    extendRun(w, h, {0, 2, 0}, Direction::East, RailSlope::Flat);   // (1,2,0)
    CHECK(w.getBlockState({1, 2, 0}).isRail());
    // Up twice from anywhere on the run: a two-block climb.
    extendRun(w, h, {0, 2, 0}, Direction::East, RailSlope::Up);     // (2,3,0)
    CHECK(w.getBlockState({2, 3, 0}).isRail());
    CHECK(w.getBlockState({1, 2, 0}).railShape() == RailShape::AscendingEast);
    extendRun(w, h, {0, 2, 0}, Direction::East, RailSlope::Up);     // (3,4,0)
    CHECK(w.getBlockState({3, 4, 0}).isRail());
    CHECK(w.getBlockState({2, 3, 0}).railShape() == RailShape::AscendingEast);
    // A level rail after the climb, aimed from the bottom: the walk follows the slope.
    extendRun(w, h, {0, 2, 0}, Direction::East, RailSlope::Flat);   // (4,4,0)
    CHECK(w.getBlockState({4, 4, 0}).railShape() == RailShape::EastWest);
    CHECK(w.getBlockState({3, 4, 0}).railShape() == RailShape::EastWest);
    // Down: the new lower rail slopes up toward the run.
    extendRun(w, h, {0, 2, 0}, Direction::East, RailSlope::Down);   // (5,3,0)
    CHECK(w.getBlockState({5, 3, 0}).railShape() == RailShape::AscendingWest);
    extendRun(w, h, {4, 4, 0}, Direction::East, RailSlope::Down);   // (6,2,0)
    CHECK(w.getBlockState({6, 2, 0}).railShape() == RailShape::AscendingWest);
    CHECK(w.getBlockState({5, 3, 0}).railShape() == RailShape::AscendingWest);
    // Facing back west from the top: the walk descends the slope to the run's west end.
    extendRun(w, h, {4, 4, 0}, Direction::West, RailSlope::Down);   // (-1,1,0)
    CHECK(w.getBlockState({-1, 1, 0}).railShape() == RailShape::AscendingEast);
    // Up, aimed at the end of a slope that is already climbing (its top rail removed): place at the top level.
    w.setBlock({6, 2, 0}, BlockState::air());
    PlacementHit hit{PlacementHit::Layer::Grid, {5.5, 3.0625, 0.5}, Direction::Up, {5, 3, 0}};
    PlacementHit tries[2];
    w.setBlock({5, 3, 0}, BlockState::rail(RailShape::AscendingEast));
    placementAttempts(w.grid(), hit, rail, Direction::East, false, tries, RailSlope::Up);
    CHECK(targetCell(w.grid(), tries[0]) == (BlockPos{6, 4, 0}));
}

static void testMinecart() {
    FakeHooks h;
    SteveWorld w(h, 10);
    for (int x = 0; x < 20; ++x) place(w, h, {x, 0, 0}, BlockState::rail(RailShape::NorthSouth));
    Minecart& cart = w.spawnMinecart({2.5, 0.0, 0.5});
    cart.delta = {1.0, 0, 0};
    w.tick();
    CHECK(cart.pos.x > 2.5);
    CHECK(near(cart.pos.z, 0.5));
    CHECK(near(cart.pos.y, 0.0625));  // on the rail surface (getPos)
    CHECK(cart.pos.x - 2.5 <= 0.9 + 1e-6);  // rail speed cap (kRailMaxSpeed)
    const double xBefore = cart.pos.x;
    cart.setSpeedCapOnRail(0.1f);
    w.tick();
    CHECK(cart.pos.x - xBefore <= 0.1 + 1e-6);

    // Without power it coasts to a stop (0.96 per tick unridden).
    runTicks(w, 200);
    CHECK(std::fabs(cart.delta.x) < 0.01);

    // Rails push a cart to a steady speed, like a slow powered rail.
    cart.setSpeedCapOnRail(1.2f);
    cart.setRailSpeed(0.4167);
    cart.delta = {0, 0, 0};
    cart.pos = {2.5, 0.0625, 0.5};
    runTicks(w, 12);
    CHECK(near(std::hypot(cart.delta.x, cart.delta.z), 0.4167));
    cart.setRailSpeed(0.0);

    // A rider pushing a stopped cart starts it.
    cart.hasRider = true;
    cart.riderInput = {0.2, 0, 0};
    const double x0 = cart.pos.x;
    runTicks(w, 5);
    CHECK(cart.pos.x > x0);

    // Off the end of the track it despawns.
    FakeHooks h2;
    SteveWorld w2(h2, 11);
    // (A lone rail is north-south, which would turn the cart onto the Z axis.)
    place(w2, h2, {0, 0, 0}, BlockState::rail(RailShape::NorthSouth));
    place(w2, h2, {1, 0, 0}, BlockState::rail(RailShape::NorthSouth));
    w2.spawnMinecart({0.5, 0.0, 0.5}).delta = {0.4, 0, 0};
    runTicks(w2, 3);
    CHECK(w2.minecarts().size() == 1);
    runTicks(w2, 10);
    CHECK(w2.minecarts().empty());

    // Map brushes don't stop a cart on the track; Steve's blocks still do.
    FakeHooks h3;
    SteveWorld w3(h3, 12);
    for (int x = 0; x < 6; ++x) place(w3, h3, {x, 0, 0}, BlockState::rail(RailShape::NorthSouth));
    h3.wallX = 2.0;  // a brush wall across the track
    Minecart& c3 = w3.spawnMinecart({0.5, 0.0, 0.5});
    c3.setRailSpeed(0.3);
    c3.delta = {0.3, 0, 0};
    runTicks(w3, 10);
    CHECK(c3.pos.x > 3.0);
    CHECK(w3.minecarts().size() == 1);
    // Other movers (primed TNT) still collide with the brush.
    const AABB beforeWall{0.0, 0.0, 0.0, 1.0, 1.0, 1.0};
    CHECK(near(w3.collide(beforeWall, {2.0, 0, 0}).x, 1.0));
    CHECK(near(w3.collide(beforeWall, {2.0, 0, 0}, false).x, 2.0));

    // getPosOffs for the model's orientation.
    Optional<Vec3d> ahead = Minecart::getPosOffs(w.grid(), 5.5, 0.0, 0.5, 0.3);
    CHECK(ahead && near(ahead->x, 5.8) && near(ahead->y, 0.0625));
}

static void testWeapons() {
    CHECK(bowPowerForTime(0) == 0.0f);
    // Steve's bow draws 1.5x faster: 4 ticks equals vanilla's 6 ticks (f = 0.3).
    CHECK(near(bowPowerForTime(4), (0.09 + 0.6) / 3.0, 1e-6));
    CHECK(bowPowerForTime(14) == 1.0f && bowPowerForTime(100) == 1.0f);
    CHECK(!bowCanFire(bowPowerForTime(0)));
    CHECK(bowIsCrit(1.0f) && near(bowVelocity(1.0f), 3.0));
    CHECK(crossbowChargeForTime(25) == 1.0f && near(crossbowChargeForTime(5), 0.2));

    JavaRandom r(1);
    // Level shot due south (yaw 0) with no inaccuracy goes +Z at full speed.
    Vec3d v = arrowLaunchVelocity(0, 0, 3.0f, 0.0f, 0.0f, {0, 0, 0}, true, r);
    CHECK(near(v.x, 0, 1e-6) && near(v.y, 0, 1e-6) && near(v.z, 3.0, 1e-6));
    // Multishot side arrows fan out symmetrically by 10 degrees.
    Vec3d left = arrowLaunchVelocity(0, 0, 3.0f, 0.0f, -10.0f, {0, 0, 0}, true, r);
    Vec3d right = arrowLaunchVelocity(0, 0, 3.0f, 0.0f, 10.0f, {0, 0, 0}, true, r);
    CHECK(near(left.x, -right.x, 1e-6) && std::fabs(left.x) > 0.4 && near(left.z, right.z, 1e-6));
    CHECK(near(std::atan2(std::fabs(left.x), left.z) * 180 / 3.14159265358979, 10.0, 1e-3));

    CHECK(arrowDamage(3.0, 2.0, false, r) == 6);
    const int crit = arrowDamage(3.0, 2.0, true, r);
    CHECK(crit >= 6 && crit <= 10);
    // Steve's bow uses vanilla damage: a full-draw arrow (speed 3) does 6; crit adds up to i/2+1.
    CHECK(arrowDamage(3.0, kBowArrowBaseDamage, false, r) == 6);
    const int bowCrit = arrowDamage(3.0, kBowArrowBaseDamage, true, r);
    CHECK(bowCrit >= 6 && bowCrit <= 10);

    // bowShoot: too short a draw fires nothing; a full draw (14 ticks at 1.5x) is a crit arrow with the buffed damage.
    JavaRandom br(7);
    CHECK(!bowShoot(0, 0.0f, 0.0f, Vec3d{0, 0, 0}, Vec3d{0, 0, 0}, true, 3, br).has_value());
    const Optional<ArrowState> shot = bowShoot(14, 0.0f, 0.0f, Vec3d{1, 2, 3}, Vec3d{0, 0, 0}, true, 3, br);
    CHECK(shot.has_value());
    if (shot) {
        CHECK(shot->crit && shot->ownerId == 3 && near(shot->baseDamage, kBowArrowBaseDamage));
        CHECK(near(shot->pos.x, 1.0) && near(shot->pos.y, 2.0) && near(shot->pos.z, 3.0));
        CHECK(shot->delta.z > 2.5 && near(shot->delta.z, 3.0, 0.3));  // due south at ~3 blocks/tick
    }

    CHECK(near(attackStrengthScale(12), 1.0) && attackStrengthScale(0) < 0.1f);
    MeleeState m;
    m.onGround = false;  // in the air counts, even when rising (fallDistance 0)
    CHECK(isMeleeJumpCrit(m));
    m.onGround = true;
    CHECK(!isMeleeJumpCrit(m));
    m.onGround = false;
    m.airSeconds = 0.1f;  // not in the air long enough yet
    CHECK(!isMeleeJumpCrit(m, 0.2f));
    m.airSeconds = 0.3f;
    CHECK(isMeleeJumpCrit(m, 0.2f));
    m.onGround = true;
    CHECK(isMeleeJumpCrit(m, -1.0f));  // negative: crits on the ground
    m.onGround = false;
    m.isPassenger = true;  // riding a minecart
    CHECK(!isMeleeJumpCrit(m));
    m.isPassenger = false;
    m.attackStrength = 0.5f;
    CHECK(!isMeleeJumpCrit(m));
}

static void testArrows() {
    FakeHooks h;
    SteveWorld w(h, 12);
    place(w, h, {5, 0, 0}, BlockState::wool(DyeColor::Red));
    place(w, h, {2, 0, 0}, BlockState::rail(RailShape::NorthSouth));
    ArrowState a;
    a.pos = {0.5, 0.03, 0.5};  // inside the rail's outline height: arrows use collision shapes
    a.delta = {3.0, 0.1, 0};
    ArrowTickResult res;
    for (int i = 0; i < 3 && res.kind == ArrowTickResult::Kind::Flying; ++i) res = w.tickArrow(a);
    CHECK(res.kind == ArrowTickResult::Kind::HitBlock);  // flew through the rail
    CHECK(res.block == (BlockPos{5, 0, 0}));
    CHECK(a.inGround);

    // Stuck in a wall: it stays put, with no re-hit, until that block goes.
    for (int i = 0; i < 40; ++i) CHECK(w.tickArrow(a).kind == ArrowTickResult::Kind::Flying);
    CHECK(a.inGround && !w.getBlockState({5, 0, 0}).isAir());
    w.removeBlock({5, 0, 0});
    w.tickArrow(a);
    CHECK(!a.inGround);

    // A burning arrow lights TNT.
    place(w, h, {5, 0, 3}, BlockState::tnt());
    ArrowState fire;
    fire.pos = {0.5, 0.5, 3.5};
    fire.delta = {3.0, 0, 0};
    fire.onFire = true;
    ArrowTickResult r2;
    for (int i = 0; i < 3 && r2.kind == ArrowTickResult::Kind::Flying; ++i) r2 = w.tickArrow(fire);
    CHECK(r2.kind == ArrowTickResult::Kind::HitBlock);
    CHECK(w.getBlockState({5, 0, 3}).isAir() && w.primedTnt().size() == 1);

    // Players take ceil(speed * 2) half-hearts.
    h.players.push_back({AABB{3, 0, 6, 4, 2, 7}, 3});
    ArrowState p;
    p.pos = {0.5, 1.0, 6.5};
    p.delta = {3.0, 0, 0};
    ArrowTickResult r3;
    for (int i = 0; i < 3 && r3.kind == ArrowTickResult::Kind::Flying; ++i) r3 = w.tickArrow(p);
    CHECK(r3.kind == ArrowTickResult::Kind::HitPlayer && r3.playerId == 0 && r3.damage == 6);

    // Gravity: an arrow in free flight drops.
    ArrowState g;
    g.pos = {0, 10, 50};
    g.delta = {1, 0, 0};
    w.tickArrow(g);
    CHECK(near(g.delta.y, -0.05, 1e-6) && near(g.delta.x, 0.99, 1e-6));
}

static void testPearlsAndFireballs() {
    FakeHooks h;
    SteveWorld w(h, 7);

    // Pearls: drag 0.99 and gravity 0.03, then stop at the first block.
    PearlState g;
    g.pos = {0, 10, 50};
    g.delta = {1, 0, 0};
    CHECK(w.tickPearl(g).kind == ProjectileTickResult::Kind::Flying);
    CHECK(near(g.delta.y, -0.03, 1e-6) && near(g.delta.x, 0.99, 1e-6) && near(g.pos.x, 1.0));
    place(w, h, {5, 0, 0}, BlockState::wool(DyeColor::Red));
    PearlState p;
    p.pos = {0.5, 0.5, 0.5};
    p.delta = {1.5, 0, 0};
    p.ownerId = 0;
    ProjectileTickResult r;
    for (int i = 0; i < 5 && r.kind == ProjectileTickResult::Kind::Flying; ++i) r = w.tickPearl(p);
    CHECK(r.kind == ProjectileTickResult::Kind::HitBlock && r.block == (BlockPos{5, 0, 0}) && near(r.location.x, 5.0));
    // Thrown straight ahead at 1.5 blocks/tick.
    const Vec3d v = pearlLaunchVelocity(0.0f, 0.0f, {0, 0, 0}, true, w.random());
    CHECK(near(v.z, 1.5, 0.1));

    // Fireballs: start at rest one block ahead and accelerate to ~1.9 blocks/tick with no drop.
    FireballState f = fireballLaunch(0.0f, 0.0f, {0, 20, 100}, 3, BlockOwner{3, 2});
    CHECK(near(f.pos.z, 101.0) && near(f.delta.z, 0.0) && near(f.power.z, 0.1));
    for (int i = 0; i < 200; ++i) w.tickFireball(f);
    CHECK(near(f.delta.z, 1.9, 0.01) && near(f.pos.y, 20.0, 1e-9));

    // A fireball hitting a block reports where, and the explosion breaks blocks without fire.
    place(w, h, {0, 0, 8}, BlockState::wool(DyeColor::Blue));
    FireballState b = fireballLaunch(0.0f, 0.0f, {0.5, 0.5, 4.5}, 3, BlockOwner{3, 2});
    b.delta = {0, 0, 1.0};
    ProjectileTickResult rb;
    for (int i = 0; i < 5 && rb.kind == ProjectileTickResult::Kind::Flying; ++i) rb = w.tickFireball(b);
    CHECK(rb.kind == ProjectileTickResult::Kind::HitBlock && rb.block == (BlockPos{0, 0, 8}));
    w.explodeFireball(b, rb.location);
    CHECK(w.getBlockState({0, 0, 8}).isAir() && w.fireCells().empty());

    // Players are hit for 6 half-hearts (the engine's playerClip skips the owner).
    h.players.push_back({AABB{3, 0, 12, 4, 2, 13}, 2});
    FireballState enemy = fireballLaunch(0.0f, -90.0f, {0.5, 1.0, 12.5}, 5, BlockOwner{5, 3});
    enemy.pos = {0.5, 1.0, 12.5};
    enemy.delta = {1.5, 0, 0};
    ProjectileTickResult re;
    for (int i = 0; i < 4 && re.kind == ProjectileTickResult::Kind::Flying; ++i) re = w.tickFireball(enemy);
    CHECK(re.kind == ProjectileTickResult::Kind::HitPlayer && re.playerId == 0 && re.damage == 6);

    // Reflection keeps the speed, turns it around and changes the owner.
    FireballState rf;
    rf.delta = {0, 0, 1.5};
    rf.ownerId = 1;
    fireballRedirect(rf, {0, 0, -2}, 9, BlockOwner{9, 3});
    CHECK(near(rf.delta.z, -1.5) && near(rf.power.z, -0.1) && rf.ownerId == 9 && rf.owner.team == 3);
}

static void testNetwork() {
    for (const BlockPos& p : {BlockPos{0, 0, 0}, BlockPos{-1, -1, -1}, BlockPos{30000000 - 1, 2047, -30000000},
                              BlockPos{12345, -300, -54321}}) {
        CHECK(net::unpackBlockPos(net::packBlockPos(p)) == p);
    }
    BlockGrid server, client;
    server.setBlockState({1, 2, 3}, BlockState::tnt());
    server.setBlockState({1, 2, 4}, BlockState::wool(DyeColor::Lime));
    server.setBlockState({-40, 0, 0}, BlockState::rail(RailShape::NorthEast));
    server.setBlockState({1, 2, 4}, BlockState::wool(DyeColor::Pink));  // last write wins
    const auto messages = net::encodeBlockChanges(server.takeChanges());
    CHECK(messages.size() == 2);  // two sections
    for (const auto& m : messages) CHECK(net::decodeMessage(m, client));
    CHECK(client.getBlockState({1, 2, 3}) == BlockState::tnt());
    CHECK(client.getBlockState({1, 2, 4}) == BlockState::wool(DyeColor::Pink));
    CHECK(client.getBlockState({-40, 0, 0}) == BlockState::rail(RailShape::NorthEast));

    BlockGrid joiner;
    CHECK(net::decodeMessage(net::encodeClear(), joiner));
    for (const BlockPos& s : server.nonEmptySections()) CHECK(net::decodeMessage(net::encodeSection(server, s), joiner));
    CHECK(joiner.getBlockState({1, 2, 4}) == BlockState::wool(DyeColor::Pink));
    CHECK(joiner.getBlockState({-40, 0, 0}) == BlockState::rail(RailShape::NorthEast));

    std::vector<FireChange> fires;
    CHECK(net::decodeMessage(net::encodeFireChanges({{{-5, 1, 7}, true, 2, 4}, {{2, 2, 2}, false}}), client, &fires));
    CHECK(fires.size() == 2 && fires[0].pos == (BlockPos{-5, 1, 7}) && fires[0].lit && fires[0].team == 2 && fires[0].attach == 4 && !fires[1].lit && fires[1].team == -1);

    std::vector<uint8_t> truncated = messages[0];
    truncated.pop_back();
    CHECK(!net::decodeMessage(truncated, client));
    CHECK(!net::decodeMessage({0x7F}, client));  // unknown type
    CHECK(!net::decodeMessage({}, client));      // empty
    // A truncated section leaves the existing grid untouched.
    std::vector<uint8_t> sync = net::encodeSection(server, BlockGrid::sectionOf({-40, 0, 0}));
    sync.resize(sync.size() - 3);
    CHECK(!net::decodeMessage(sync, joiner));
    CHECK(joiner.getBlockState({-40, 0, 0}) == BlockState::rail(RailShape::NorthEast));
}

static void testMeshing() {
    BlockGrid g;
    for (int x = 0; x < 3; ++x)
        for (int y = 0; y < 3; ++y)
            for (int z = 0; z < 3; ++z) g.setBlockState({x, y, z}, BlockState::wool(DyeColor::White));
    auto boxes = buildSectionCollision(g, {0, 0, 0});
    CHECK(boxes.size() == 1);
    CHECK(near(boxes[0].maxX, 3) && near(boxes[0].maxY, 3) && near(boxes[0].maxZ, 3));
    // A cube shows only its outer faces: 6 sides * 9 = 54 quads.
    CHECK(buildSectionMesh(g, {0, 0, 0}).size() == 54);

    // Rails don't collide.
    BlockGrid g2;
    g2.setBlockState({1, 0, 0}, BlockState::rail(RailShape::NorthSouth));
    CHECK(buildSectionCollision(g2, {0, 0, 0}).empty());
    const auto quads = buildSectionMesh(g2, {0, 0, 0});
    CHECK(quads.size() == 1);  // rail: 1 double-sided quad
    const Quad& rail = *std::find_if(quads.begin(), quads.end(), [](const Quad& q) { return q.texture == Texture::Rail; });
    CHECK(rail.cutout && rail.doubleSided && near(rail.v[0].y, 1.0 / 16.0));

    // Negative section and an L of wool merges into 2 boxes.
    BlockGrid g3;
    g3.setBlockState({-1, -1, -1}, BlockState::tnt());
    g3.setBlockState({-2, -1, -1}, BlockState::tnt());
    g3.setBlockState({-2, -1, -2}, BlockState::tnt());
    auto b3 = buildSectionCollision(g3, {-1, -1, -1});
    CHECK(b3.size() == 2);
    double volume = 0;
    for (const AABB& b : b3) volume += (b.maxX - b.minX) * (b.maxY - b.minY) * (b.maxZ - b.minZ);
    CHECK(near(volume, 3.0));

    // Slopes rise to 17/16 on the high side; ascending east is high at +X.
    std::vector<Quad> q;
    appendBlockQuads(nullptr, {0, 0, 0}, BlockState::rail(RailShape::AscendingEast), q);
    float highX = -1, lowX = 2;
    for (const MeshVertex& v : q[0].v) {
        if (near(v.y, 17.0 / 16.0)) highX = v.x;
        if (near(v.y, 1.0 / 16.0)) lowX = v.x;
    }
    CHECK(near(highX, 1.0) && near(lowX, 0.0));
    CHECK(faceShade(Direction::Up) == 1.0f && faceShade(Direction::Down) == 0.5f && faceShade(Direction::East) == 0.6f);
}

// crossbow.json's overrides: standby, pulling_0 / 1 (>= 0.58) / 2 (full charge) while drawn, arrow when loaded.
static void testCrossbowTexture() {
    CHECK(crossbowTexture(-1.0f, false) == Texture::ItemCrossbow);
    CHECK(crossbowTexture(0.0f, false) == Texture::ItemCrossbowPulling0);
    CHECK(crossbowTexture(15.0f, false) == Texture::ItemCrossbowPulling1);
    CHECK(crossbowTexture(25.0f, false) == Texture::ItemCrossbowPulling2);
    CHECK(crossbowTexture(-1.0f, true) == Texture::ItemCrossbowArrow);
    // bow.json: pull = ticks * 1.5 / 20; pulling_1 at 0.65 (8.67 ticks), pulling_2 at 0.9 (12 ticks).
    CHECK(bowTexture(-1.0f) == Texture::ItemBow);
    CHECK(bowTexture(8.0f) == Texture::ItemBowPulling0);
    CHECK(bowTexture(9.0f) == Texture::ItemBowPulling1);
    CHECK(bowTexture(12.0f) == Texture::ItemBowPulling2);
}

// HeldItemLayer + handheld.json's thirdperson_righthand: the sword's tip, worked out by hand (scale .85; Z 55 then
// Y -90 then X 0; translate (0, 4, .5)/16; into the hand (1/16, .125, -.625); Y 180; X -90).
static void testThirdPersonItem() {
    std::vector<Quad> quads;
    appendThirdPersonItemQuads(HeldItem::Sword, DyeColor::Red, quads);
    CHECK(!quads.empty());
    float best = 1e9f;
    for (const Quad& q : quads)
        for (const MeshVertex& v : q.v) {
            const float dx = v.x + 0.0625f, dy = v.y - 0.698f, dz = v.z + 0.967f;
            best = std::min(best, std::sqrt(dx * dx + dy * dy + dz * dz));
        }
    CHECK(best < 0.03f);  // the sprite is a slab: its faces sit about 0.027 either side

    // A player holding an item draws more quads, with the arm bent forward (ITEM pose).
    PlayerPose pose{};
    pose.position = Vec3d{0, 0, 0};
    std::vector<Quad> bare, armed;
    appendPlayerQuads(pose, bare);
    pose.holdsItem = true;
    pose.heldItem = HeldItem::Sword;
    appendPlayerQuads(pose, armed);
    CHECK(armed.size() > bare.size());
    // A swing (placing, mining, the sword) moves the right arm a long way and leaves the legs where they are.
    pose.swingProgress = 0.5f;
    std::vector<Quad> swung;
    appendPlayerQuads(pose, swung);
    CHECK(swung.size() == armed.size());
    auto moved = [&](int part) {
        float d = 0.0f;
        for (int q = part * 6; q < part * 6 + 6; ++q)
            for (int v = 0; v < 4; ++v)
                d = std::max(d, std::fabs(swung[q].v[v].z - armed[q].v[v].z) + std::fabs(swung[q].v[v].y - armed[q].v[v].y));
        return d;
    };
    CHECK(moved(2) > 0.3f && moved(4) < 1e-5f && moved(5) < 1e-5f);

    // A player's own skin: the second layer adds six boxes, leather armour adds the base and the overlay of
    // layer 1 (six boxes) and layer 2 (three), and slim arms are one pixel narrower each (0.9375 / 16 a pixel).
    auto width = [](const std::vector<Quad>& qs) {
        float lo = 1e9f, hi = -1e9f;
        for (const Quad& q : qs)
            for (const MeshVertex& v : q.v) { lo = std::min(lo, v.x); hi = std::max(hi, v.x); }
        return hi - lo;
    };
    PlayerPose skin{};
    skin.teamColor = DyeColor::Blue;
    skin.ageInTicks = 3.14159265f / 0.09f;  // the idle arm sway is zero here, so the arms hang straight
    std::vector<Quad> plain, layered, armored, slim;
    appendPlayerQuads(skin, plain);
    skin.skinOverlay = true;
    appendPlayerQuads(skin, layered);
    skin.leatherArmor = true;
    appendPlayerQuads(skin, armored);
    skin.slimArms = true;
    appendPlayerQuads(skin, slim);
    CHECK(plain.size() == 36 && layered.size() == 36 + 36 && armored.size() == 72 + (6 + 3) * 2 * 6);
    int base = 0, overlay = 0, layer2 = 0;
    for (const Quad& q : armored) {
        if (q.texture == Texture::ArmorLeather1 || q.texture == Texture::ArmorLeather2) {
            CHECK(q.color == DyeColor::Blue);  // dyed in the team's colour
            ++base;
        }
        if (q.texture == Texture::ArmorLeather1Overlay || q.texture == Texture::ArmorLeather2Overlay) {
            CHECK(q.color == DyeColor::White);  // the overlay is not dyed
            ++overlay;
        }
        if (q.texture == Texture::ArmorLeather2 || q.texture == Texture::ArmorLeather2Overlay) ++layer2;
    }
    CHECK(base == 54 && overlay == 54 && layer2 == 36);
    CHECK(std::fabs(width(plain) - 16 * 0.0625f * 0.9375f) < 1e-4f);
    // The armour (1.0 inflation) is wider than the skin, so measure the skin's own quads for the arms.
    std::vector<Quad> slimSkin, classicSkin;
    for (const Quad& q : armored) if (q.texture == Texture::Steve) classicSkin.push_back(q);
    for (const Quad& q : slim) if (q.texture == Texture::Steve) slimSkin.push_back(q);
    CHECK(std::fabs((width(classicSkin) - width(slimSkin)) - 2 * 0.0625f * 0.9375f) < 1e-4f);
}

static void testHud() {
    const auto bar = hud::layoutHotbar(427, 240, 2);
    CHECK(bar.barX == 213 - 91 && bar.barY == 218);
    CHECK(bar.selectorX == 213 - 92 + 40 && bar.slots[0].x == 213 - 88 && bar.slots[0].y == 221);
    CHECK(hud::itemCountForMetal(200, 8) == 25 && hud::itemCountForMetal(7, 8) == 0);

    // Reference screenshot: 1920x1080 at GUI scale 4 (480x270), level 4, digit advance 6.
    unsigned char adv[256];
    for (int i = 0; i < 256; ++i) adv[i] = 6;
    const auto xp = hud::layoutExpBar(480, 270, hud::textWidth("4", adv));
    CHECK(xp.barX == 149 && xp.barY == 241 && xp.levelX == 237 && xp.levelY == 235);
    CHECK(hud::textWidth("12", adv) == 12);
    CHECK(hud::itemNameAlpha(0) == 255 && hud::itemNameAlpha(30) == 255 && hud::itemNameAlpha(35) == 128 && hud::itemNameAlpha(40) == 0);
    const auto nm = hud::layoutItemName(480, 270, 100);
    CHECK(nm.x == 190 && nm.y == 211);

    // Attack indicator: just swung = empty bar, mid-recharge fills, charged shows the sword only on a target.
    const auto fresh = hud::layoutAttackIndicator(480, 270, 1.0f, true, false);
    CHECK(fresh.kind == hud::AttackIndicator::Kind::Charging && fresh.fill == 0 && fresh.x == 232 && fresh.y == 144);
    const auto mid = hud::layoutAttackIndicator(480, 270, 0.5f, true, false);
    CHECK(mid.kind == hud::AttackIndicator::Kind::Charging && mid.fill == 8);
    CHECK(hud::layoutAttackIndicator(480, 270, 0.0f, false, true).kind == hud::AttackIndicator::Kind::None);
    const auto ready = hud::layoutAttackIndicator(480, 270, 0.0f, true, true);
    CHECK(ready.kind == hud::AttackIndicator::Kind::Ready && ready.crit);
    CHECK(!hud::layoutAttackIndicator(480, 270, 0.0f, true, false).crit);
    // The server's crit needs strength > 0.9: the indicator's strength agrees at 11 ticks (not 10).
    CHECK(hud::swordStrength(1.0f / 12.0f) > 0.9f && hud::swordStrength(2.0f / 12.0f) < 0.9f);
    CHECK(near(hud::swordStrength(0.0f), 1.0) && near(hud::swordStrength(1.0f), 0.5 / 12.5));
    // Melee tools recharge by their attack speed: the sword's 1.6 is 12 ticks, the axe's 1.0 is 19.5, the hoe's 4.0 is 4.5.
    CHECK(near(hud::meleeRechargeTicks(kSword.attackSpeed), hud::kSwordRechargeTicks));
    CHECK(near(hud::meleeRechargeTicks(kDiamondAxe.attackSpeed), 19.5) && near(hud::meleeRechargeTicks(kNetheriteHoe.attackSpeed), 4.5));
    CHECK(near(hud::swordStrength(0.0f, 19.5f), 1.0) && near(hud::swordStrength(1.0f, 19.5f), 0.5 / 20.0));
    CHECK(kDiamondAxe.damage > kSword.damage && kDiamondPickaxe.damage < kSword.damage);
    // Mace: attack speed 0.6 is a 33-tick swing (32.8 with the +0.5).
    CHECK(near(hud::meleeRechargeTicks(kMace.attackSpeed), 20.0 / 0.6 - 0.5, 1e-4) && kMace.damage == 6.0f);
    // Mace smash bonus (MaceItem.getAttackDamageBonus): none up to 1.5 blocks, then 4 a block, 2 a block past 3, 1 past 8.
    CHECK(!maceCanSmash(1.5f) && maceCanSmash(1.6f) && maceSmashBonus(1.5f) == 0.0f);
    CHECK(near(maceSmashBonus(2.0f), 8.0) && near(maceSmashBonus(3.0f), 12.0) && near(maceSmashBonus(8.0f), 22.0) && near(maceSmashBonus(10.0f), 24.0));
    // Mace knockback: (3.5 - d) * 0.7, doubled past 5 blocks of fall, none beyond 3.5 blocks.
    CHECK(near(maceKnockback(0.0f, 2.0f), 2.45) && near(maceKnockback(0.0f, 6.0f), 4.9) && maceKnockback(4.0f, 2.0f) == 0.0f);
    // Wind knockback: full at the centre, half at the radius, none at twice the radius.
    CHECK(near(windKnockback(0.0f, kWindChargeRadius, kWindChargeKnockback), 1.22) && near(windKnockback(1.2f, 1.2f, 1.0f), 0.5) &&
          windKnockback(2.4f, 1.2f, 1.0f) == 0.0f && windKnockback(5.0f, 1.2f, 1.0f) == 0.0f);
    CHECK(near(windKnockback(0.0f, kWindBurstRadius, kWindBurstKnockback[0]), 1.2) && near(windKnockback(3.5f, kWindBurstRadius, 2.0f), 1.0));
    {
        // A wind charge flies at 1.5 blocks a tick (give or take its inaccuracy) and does not slow or fall.
        JavaRandom wr(5);
        FireballState wc = windChargeLaunch(0.0f, 0.0f, Vec3d{0, 0, 0}, Vec3d{0, 0, 0}, true, 3, BlockOwner{3, 1}, wr);
        const double speed = std::sqrt(wc.delta.x * wc.delta.x + wc.delta.y * wc.delta.y + wc.delta.z * wc.delta.z);
        CHECK(std::fabs(speed - 1.5) < 0.1 && wc.inertia == 1.0f && wc.power.x == 0.0 && wc.ownerId == 3);
    }

    const auto full = hud::fromTf2Health(150, 150);
    CHECK(full.health == 20 && full.absorption == 0);
    const auto over = hud::fromTf2Health(225, 150);
    CHECK(over.health == 20 && over.absorption == 10);
    const auto low = hud::fromTf2Health(1, 150);
    CHECK(low.health == 1);

    hud::HealthState st{full, 20, false, 100};
    auto icons = hud::layoutHealth(427, 240, st);
    CHECK(std::count_if(icons.begin(), icons.end(), [](const hud::HeartIcon& i) { return i.sprite == hud::HeartSprite::Container; }) == 10);
    CHECK(std::count_if(icons.begin(), icons.end(), [](const hud::HeartIcon& i) { return i.sprite == hud::HeartSprite::Full; }) == 10);

    st.current = over;  // 10 red + 5 golden hearts, golden on a second row
    icons = hud::layoutHealth(427, 240, st);
    CHECK(std::count_if(icons.begin(), icons.end(), [](const hud::HeartIcon& i) { return i.sprite == hud::HeartSprite::AbsorbFull; }) == 5);
    CHECK(std::count_if(icons.begin(), icons.end(), [](const hud::HeartIcon& i) { return i.sprite == hud::HeartSprite::Container; }) == 15);
    const auto golden = std::find_if(icons.begin(), icons.end(), [](const hud::HeartIcon& i) { return i.sprite == hud::HeartSprite::AbsorbFull; });
    CHECK(golden->y < 240 - 39 && golden->u == 160);
}

static void testEntityModels() {
    // Fire on a floor: 2 floor models (4 planes each) + 4 side directions x 4 models x 2 faces.
    BlockGrid g;
    std::vector<Quad> fire;
    appendFireQuads(g, {0, 0, 0}, true, fire);
    CHECK(fire.size() == 8 + 32);
    float top = 0;
    for (const Quad& q : fire)
        for (const MeshVertex& v : q.v) top = std::max(top, v.y);
    CHECK(top > 1.3f && top < 1.5f);  // fire models are 22.4px tall, tilted
    // Hanging beside wool with nothing below: only the side facing the wool.
    g.setBlockState({0, 0, -1}, BlockState::wool(DyeColor::White));
    fire.clear();
    appendFireQuads(g, {0, 0, 0}, false, fire);
    CHECK(fire.size() == 8);
    for (const Quad& q : fire) CHECK(q.texture == Texture::Fire0 || q.texture == Texture::Fire1);

    // TNTRenderer: no swell early, swells in the last 10 ticks, flashes every 5 ticks.
    const PrimedTntLook early = primedTntLook(80, 0.0f);
    CHECK(early.scale == 1.0f && near(early.flashAlpha, (1.0 - 81.0 / 100.0) * 0.8, 1e-5));
    CHECK(primedTntLook(75, 0.0f).flashAlpha == 0.0f);
    CHECK(near(primedTntLook(1, 0.0f).scale, 1.0 + 0.4096 * 0.3, 1e-5));
    std::vector<Quad> tnt;
    appendPrimedTntQuads({0.5, 0, 0.5}, 1.3f, tnt);
    CHECK(tnt.size() == 6);
    float lo = 10, hi = -10;
    for (const Quad& q : tnt)
        for (const MeshVertex& v : q.v) { lo = std::min(lo, v.y); hi = std::max(hi, v.y); }
    CHECK(near(lo, -0.15, 1e-5) && near(hi, 1.15, 1e-5));

    // Minecart: 6 boxes x 6 faces, sitting in the 0.06..0.69 band above its position.
    std::vector<Quad> cart;
    appendMinecartQuads(MinecartPose{{0.5, 0.0625, 0.5}, 0.0f, 0.0f}, cart);
    CHECK(cart.size() == 36);
    lo = 10; hi = -10;
    float xs = 10, xe = -10;
    for (const Quad& q : cart)
        for (const MeshVertex& v : q.v) {
            lo = std::min(lo, v.y); hi = std::max(hi, v.y);
            xs = std::min(xs, v.x); xe = std::max(xe, v.x);
        }
    CHECK(lo >= 0.0625f - 1e-4f && near(hi, 0.0625 + 0.6875, 1e-4));
    CHECK(near(xe - xs, 20.0 / 16.0, 1e-4));  // 20 px long along X at yaw 0
    // On a slope the pose tilts.
    BlockGrid rails;
    rails.setBlockState({0, 0, 0}, BlockState::rail(RailShape::AscendingEast));
    const MinecartPose slope = minecartPose(rails, {0.5, 0.5, 0.5}, 0, 0);
    CHECK(std::fabs(slope.pitch) > 20.0f);
}

static void testSpriteExtrusion() {
    // A 4x4 sprite with one opaque row: two faces plus 4 edge quads per... (1 row of 4 = 2 ends + 4 top + 4 bottom).
    std::vector<unsigned char> mask(16, 0);
    for (int i = 0; i < 4; ++i) mask[4 + i] = 1;
    HeldPose pose;
    std::vector<Quad> before;
    appendHeldItemQuads(HeldItem::Sword, DyeColor::Red, pose, before);
    setSpriteMask("sword", 4, 4, mask);
    std::vector<Quad> after;
    appendHeldItemQuads(HeldItem::Sword, DyeColor::Red, pose, after);
    CHECK(after.size() == before.size() + 10);
    // Every held item with a sprite mask file entry gets its edges, including the newer ones.
    for (HeldItem item : {HeldItem::DiamondAxe, HeldItem::DiamondPickaxe, HeldItem::NetheriteHoe, HeldItem::Mace, HeldItem::WindCharge}) {
        std::vector<Quad> flat, extruded;
        appendHeldItemQuads(item, DyeColor::Red, pose, flat);
        const char* names[] = {"diamond_axe", "diamond_pickaxe", "netherite_hoe", "mace", "wind_charge"};
        const char* name = names[static_cast<int>(item == HeldItem::DiamondAxe ? 0 : item == HeldItem::DiamondPickaxe ? 1 : item == HeldItem::NetheriteHoe ? 2 : item == HeldItem::Mace ? 3 : 4)];
        setSpriteMask(name, 4, 4, mask);
        appendHeldItemQuads(item, DyeColor::Red, pose, extruded);
        CHECK(extruded.size() == flat.size() + 10);
    }
}

static void testHeldChicken() {
    // The Spawn Egg Chicken is the chicken mob's own model, held like a block: it fits the unit box that block displays assume.
    HeldPose pose;
    std::vector<Quad> q;
    appendHeldItemQuads(HeldItem::SpawnEggChicken, DyeColor::Red, pose, q);
    CHECK(!q.empty());
    for (const Quad& quad : q) CHECK(quad.texture == Texture::Chicken);
    std::vector<Quad> flat;
    appendThirdPersonItemQuads(HeldItem::SpawnEggChicken, DyeColor::Red, flat);
    CHECK(flat.size() == q.size());
}

static void testWindChargeModel() {
    // Three boxes (the swirl's two and the core), 6 faces each, all drawn translucent with the wind charge texture.
    std::vector<Quad> a, b;
    appendWindChargeQuads(Vec3d{0, 0, 0}, 0.0f, a);
    appendWindChargeQuads(Vec3d{0, 0, 0}, 5.0f, b);
    CHECK(a.size() == 18 && b.size() == 18);
    CHECK(a[0].texture == Texture::WindCharge && !a[0].cutout);
    // It spins: five ticks on, a corner of the swirl has moved; and it stays around its centre.
    CHECK(a[0].v[0].x != b[0].v[0].x || a[0].v[0].z != b[0].v[0].z);
    for (const Quad& q : a)
        for (const MeshVertex& v : q.v) CHECK(std::fabs(v.x) <= 0.4f && std::fabs(v.y) <= 0.4f && std::fabs(v.z) <= 0.4f);
    // The texture scrolls by 0.03 a tick.
    CHECK(near(b[0].v[0].u - a[0].v[0].u, 0.15, 1e-3) || near(b[0].v[0].u - a[0].v[0].u, 0.15 - 1.0, 1e-3));
}

static void testWoolDamageAccumulates() {
    FakeHooks h;
    SteveWorld w(h, 3);
    place(w, h, {0, 0, 0}, BlockState::wool(DyeColor::Red));
    CHECK(near(w.maxHealthOf({0, 0, 0}), 100.0f));
    // Damage from any team accumulates and is remembered; it is not lost between hits.
    CHECK(!w.damageBlock({0, 0, 0}, 30.0f, 1));
    CHECK(!w.damageBlock({0, 0, 0}, 20.0f, 2));
    CHECK(near(w.damageFractionOf({0, 0, 0}), 0.5f));
    const auto changes = w.takeDamageChanges();
    CHECK(changes.size() == 2);
    CHECK(near(changes.back().second, 0.5f));
    CHECK(w.damagedBlocks().size() == 1);
    CHECK(w.damageBlock({0, 0, 0}, 50.0f, 1));
    CHECK(w.getBlockState({0, 0, 0}).isAir());
    const auto cleared = w.takeDamageChanges();
    CHECK(!cleared.empty() && cleared.back().second == 0.0f);
}


static void testCooldownOverlay() {
    // ItemRenderer: a box over the bottom of the slot, as tall as the cooldown left.
    const hud::CooldownRect full = hud::cooldownOverlay(10, 20, 1.0f);
    CHECK(full.x == 10 && full.y == 20 && full.w == 16 && full.h == 16);
    const hud::CooldownRect half = hud::cooldownOverlay(10, 20, 0.5f);
    CHECK(half.y == 28 && half.h == 8);
    const hud::CooldownRect sliver = hud::cooldownOverlay(10, 20, 0.01f);
    CHECK(sliver.y == 35 && sliver.h == 1);  // floor(15.84) and ceil(0.16)
    CHECK(hud::cooldownOverlay(10, 20, 0.0f).h == 0);
}

static void mobBounds(MobType type, const MobPose& pose, float& minY, float& maxY, size_t& n) {
    std::vector<Quad> quads;
    appendMobQuads(type, pose, quads);
    n = quads.size();
    minY = 1e9f; maxY = -1e9f;
    for (const Quad& q : quads) for (const MeshVertex& v : q.v) { minY = std::min(minY, v.y); maxY = std::max(maxY, v.y); }
}

static void testSkeletonCreeperVindicator() {
    // Damage with the held weapon: stone sword +4, iron axe +8; the wither skeleton's melee goal runs at 1.2.
    CHECK(mobStats(MobType::WitherSkeleton).attackDamage == 8 && mobStats(MobType::Vindicator).attackDamage == 13);
    CHECK(mobStats(MobType::WitherSkeleton).chaseModifier == 1.2f && mobStats(MobType::Zombie).chaseModifier == 1.0f);

    // RangedBowAttackGoal at Steve's bow speed: draw at once (attackTime starts at -1), loose after 7 ticks,
    // then 13 ticks before the next 7-tick draw: a shot a second.
    BowBrain bow;
    int shots[3] = {-1, -1, -1}, n = 0;
    bool strafed = false;
    for (int t = 0; t < 200 && n < 3; ++t) {
        const BowBrain::Result r = bow.tick(64.0, true, 0.9f, 0.9f);
        if (r.strafe) strafed = true;
        if (r.shoot) { CHECK(std::fabs(r.power - 1.0f) < 1e-6f); shots[n++] = t; }
    }
    CHECK(shots[0] == 7 && shots[1] == 27 && shots[2] == 47);
    BowBrain quickBow;  // a 6-tick interval: shots 13 ticks apart
    int qs[2] = {-1, -1}, qi = 0;
    for (int t = 0; t < 100 && qi < 2; ++t)
        if (quickBow.tick(64.0, true, 0.9f, 0.9f, 6).shoot) qs[qi++] = t;
    CHECK(qs[0] == 7 && qs[1] == 20);
    // Within 15 blocks and seen for 20 ticks, it stops and strafes instead of walking in.
    CHECK(strafed);
    BowBrain far;
    CHECK(far.tick(20.0 * 20.0, true, 0.9f, 0.9f).moveToTarget);
    // Out of sight it doesn't shoot.
    BowBrain blind;
    bool shotBlind = false;
    for (int t = 0; t < 100; ++t) if (blind.tick(64.0, false, 0.9f, 0.9f).shoot) shotBlind = true;
    CHECK(!shotBlind);
    CHECK(std::fabs(mobBowPowerForTime(2) - (0.09f + 0.6f) / 3.0f) < 1e-6f && mobBowPowerForTime(BowBrain::kDrawTicks) == 1.0f);
    // The arrow: 1.6 blocks a tick, aimed up a bit over distance.
    JavaRandom rnd(42);
    const Vec3d v = skeletonArrowVelocity(Vec3d{0, 65.64, 0}, Vec3d{10, 64, 0}, 1.8, rnd);
    CHECK(std::fabs(std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z) - 1.6) < 0.1 && v.x > 1.4 && v.y > 0.0);
    JavaRandom rnd2(7);
    const double dmg = skeletonArrowBaseDamage(1.0f, rnd2);
    CHECK(dmg > 1.0 && dmg < 3.5);

    // Creeper: lit within 3 blocks, explodes 30 ticks later.
    CreeperBrain creeper;
    int primedAt = -1, boomAt = -1;
    for (int t = 0; t < 60 && boomAt < 0; ++t) {
        const CreeperBrain::Result r = creeper.tick(true, 4.0, true);
        if (r.primed) primedAt = t;
        if (r.explode) boomAt = t;
        if (t == 5) CHECK(creeper.swelling);
    }
    CHECK(primedAt == 1 && boomAt == 30);
    CreeperBrain fast;
    int fastBoom = -1;
    for (int t = 0; t < 60 && fastBoom < 0; ++t)
        if (fast.tick(true, 4.0, true, 2).explode) fastBoom = t;
    CHECK(fastBoom == 15);
    // The target backs off past 7 blocks: the fuse runs back down to 0.
    CreeperBrain fizzle;
    for (int t = 0; t < 11; ++t) fizzle.tick(true, 4.0, true);
    CHECK(fizzle.swell == 10);
    for (int t = 0; t < 30; ++t) CHECK(!fizzle.tick(true, 64.0, true).explode);
    CHECK(fizzle.swell == 0 && !fizzle.swelling);
    // Swelling: it widens 40% and blinks white.
    float h = 0, vy = 0;
    creeperSwellScale(1.0f, h, vy);
    CHECK(h > 1.35f && vy > 1.05f);
    creeperSwellScale(0.0f, h, vy);
    CHECK(h == 1.0f && vy == 1.0f);
    CHECK(creeperFlashAlpha(0.15f) > 0.0f && creeperFlashAlpha(0.05f) == 0.0f);

    // Models on their feet at about their heights.
    MobPose pose;
    pose.position = Vec3d{0, 64, 0};
    float minY, maxY;
    size_t quads;
    mobBounds(MobType::Skeleton, pose, minY, maxY, quads);
    CHECK(quads > 42 && std::fabs(minY - 64.0f) < 0.15f && maxY > 65.9f && maxY < 66.2f);  // + the bow
    mobBounds(MobType::WitherSkeleton, pose, minY, maxY, quads);
    CHECK(quads > 42 && maxY > 66.3f && maxY < 66.7f);  // scaled 1.2
    mobBounds(MobType::Creeper, pose, minY, maxY, quads);
    CHECK(quads == 36 && std::fabs(minY - 64.0f) < 0.01f && maxY > 65.6f && maxY < 65.8f);
    pose.swelling = 1.0f;
    float swollenMin, swollenMax;
    mobBounds(MobType::Creeper, pose, swollenMin, swollenMax, quads);
    CHECK(swollenMax > maxY + 0.1f);
    pose.swelling = 0.15f;
    CHECK(mobWhiteOverlay(MobType::Creeper, pose) > 0.0f && mobWhiteOverlay(MobType::Zombie, pose) == 0.0f);
    pose.swelling = 0.0f;
    // Vindicator: arms folded (9 boxes) until it's aggressive (8 boxes plus the axe).
    mobBounds(MobType::Vindicator, pose, minY, maxY, quads);
    CHECK(quads == 54 && maxY > 65.8f && maxY < 66.0f);
    pose.aggressive = true;
    mobBounds(MobType::Vindicator, pose, minY, maxY, quads);
    CHECK(quads > 48 && quads != 54);
}

static void testEndermanMagmaCubePiglinBrute() {
    CHECK(mobStats(MobType::Enderman).maxHealth == 40 && mobStats(MobType::Enderman).attackDamage == 7);
    // Enderman.SPEED_MODIFIER_ATTACKING: 0.3 + 0.15 with a target; walking speed goes with its square.
    CHECK(std::fabs(mobStats(MobType::Enderman).targetSpeed - 0.45f) < 1e-6f);
    CHECK(std::fabs(mobGroundSpeed(0.45f, 1.0f) / mobGroundSpeed(0.3f, 1.0f) - 2.25f) < 1e-4f);
    CHECK(mobStats(MobType::PiglinBrute).maxHealth == 50 && mobStats(MobType::PiglinBrute).attackDamage == 13);
    // The large cube's row is size 4's attributes; each size down quarters the health.
    const MobStats& cube = mobStats(MobType::MagmaCube);
    CHECK(cube.maxHealth == magmaCubeMaxHealth(4) && cube.attackDamage == magmaCubeDamage(4) && cube.armor == magmaCubeArmor(4));
    CHECK(std::fabs(cube.movementSpeed - magmaCubeSpeed(4)) < 1e-6f && std::fabs(cube.width - magmaCubeWidth(4)) < 1e-6f);
    CHECK(magmaCubeMaxHealth(2) == 4 && magmaCubeMaxHealth(1) == 1 && magmaCubeDamage(1) == 3);
    // 2 to 4 halves (nextInt(3) is 0..2); a small cube leaves none.
    CHECK(magmaCubeSplitCount(4, 0) == 2 && magmaCubeSplitCount(2, 2) == 4 && magmaCubeSplitCount(1, 2) == 0);

    MobPose pose;
    pose.position = Vec3d{0, 64, 0};
    for (int size : {4, 2, 1}) {
        pose.cubeSize = size;
        std::vector<Quad> quads;
        appendMobQuads(MobType::MagmaCube, pose, quads);
        float lo = 1e9f, hi = -1e9f;
        for (const Quad& q : quads) for (const MeshVertex& v : q.v) { lo = std::min(lo, v.y); hi = std::max(hi, v.y); }
        // Nine boxes, resting on the ground and half a block per size tall.
        CHECK(quads.size() == 54 && std::fabs(lo - 64.0f) < 0.01f && std::fabs((hi - lo) - 0.5f * size) < 0.01f);
    }
    // The brute holds its axe always (head, snout, tusks, ears, body, limbs: 11 boxes plus the sprite).
    std::vector<Quad> idle, angry;
    appendMobQuads(MobType::PiglinBrute, pose, idle);
    pose.aggressive = true;
    appendMobQuads(MobType::PiglinBrute, pose, angry);
    CHECK(idle.size() > 66 && idle.size() == angry.size());
    // The enderman's head lifts 5 pixels when it screams.
    std::vector<Quad> calm, scream;
    pose.aggressive = false;
    appendMobQuads(MobType::Enderman, pose, calm);
    pose.aggressive = true;
    appendMobQuads(MobType::Enderman, pose, scream);
    float calmTop = -1e9f, screamTop = -1e9f;
    for (const Quad& q : calm) for (const MeshVertex& v : q.v) calmTop = std::max(calmTop, v.y);
    for (const Quad& q : scream) for (const MeshVertex& v : q.v) screamTop = std::max(screamTop, v.y);
    CHECK(calm.size() == 42 && std::fabs((screamTop - calmTop) - 5.0f / 16.0f) < 0.01f);
}

static void testGhastWither() {
    CHECK(mobFlies(MobType::Ghast) && mobFlies(MobType::Wither) && !mobFlies(MobType::Zombie));
    CHECK(mobStats(MobType::Wither).maxHealth == 300 && mobStats(MobType::Wither).armor == 4);

    // FireballAttackGoal: warn at 10, shoot at 20, then 40 ticks of rest: a shot every 60 ticks.
    GhastAttack attack;
    int warnAt = -1, shots[2] = {-1, -1}, n = 0;
    bool chargingSeen = false;
    for (int t = 1; t <= 90 && n < 2; ++t) {
        const GhastAttack::Result r = attack.tick(true, 100.0, true);
        if (r.warn && warnAt < 0) warnAt = t;
        if (r.shoot) shots[n++] = t;
        if (attack.charging()) chargingSeen = true;
    }
    CHECK(warnAt == 10 && shots[0] == 20 && shots[1] == 80 && chargingSeen);
    GhastAttack quick;
    int quickShots[2] = {-1, -1}, qn = 0;
    for (int t = 1; t <= 90 && qn < 2; ++t)
        if (quick.tick(true, 100.0, true, 2).shoot) quickShots[qn++] = t;
    CHECK(quickShots[0] == 10 && quickShots[1] == 40);  // doubled rate: every 30 ticks
    GhastAttack far;
    CHECK(!far.tick(true, 70.0 * 70.0, true).shoot && far.chargeTime == 0);

    // RandomFlyGoal + MoveHelperController: a spot within 16 blocks, pushed toward at 0.1 a nudge.
    GhastFlight flight;
    JavaRandom rnd(5);
    const Vec3d pos{0, 80, 0};
    const Vec3d impulse = flight.tick(pos, rnd, [](const Vec3d&, int) { return true; });
    CHECK(flight.moving && std::fabs(flight.wanted.x) <= 16.0 && std::fabs(flight.wanted.y - 80.0) <= 16.0);
    CHECK(std::fabs(std::sqrt(impulse.x * impulse.x + impulse.y * impulse.y + impulse.z * impulse.z) - 0.1) < 1e-9);
    GhastFlight blocked;
    blocked.tick(pos, rnd, [](const Vec3d&, int) { return false; });
    CHECK(!blocked.moving);
    // Its fireball starts 4 blocks ahead (facing south, yaw 0: +z) at 2.5 blocks up.
    Vec3d from, toward;
    ghastFireballAim(Vec3d{0, 64, 0}, 0.0f, Vec3d{0, 64, 20}, 1.8, from, toward);
    CHECK(std::fabs(from.z - 4.0) < 1e-6 && std::fabs(from.y - 66.5) < 1e-6 && toward.z > 15.0 && toward.y < 0.0);
    JavaRandom rnd2(9);
    const FireballState ball = mobFireballLaunch(from, toward, 7, BlockOwner{}, rnd2);
    CHECK(std::fabs(std::sqrt(ball.power.x * ball.power.x + ball.power.y * ball.power.y + ball.power.z * ball.power.z) - 0.1) < 1e-9);
    CHECK(ball.ownerId == 7 && ball.inertia == 0.95f);

    // Wither: invulnerable for 220 ticks healing 10 every 10, then the blast; skulls every 40 ticks after.
    WitherBrain wither;
    int blastAt = -1, firstShot = -1, secondShot = -1;
    float healed = 0;
    for (int t = 1; t <= 320; ++t) {
        const WitherBrain::Result r = wither.tick(true, 100.0, true);
        if (t <= 220) healed += r.heal;
        if (r.spawnBlast) blastAt = t;
        if (r.mainShot) { if (firstShot < 0) firstShot = t; else if (secondShot < 0) secondShot = t; }
    }
    CHECK(blastAt == 220 && healed == 220.0f && !wither.invulnerable());
    CHECK(firstShot == 261 && secondShot == 301);
    // Hurt: the blocks around it go 20 ticks later.
    wither.hurt();
    int destroyAt = -1;
    for (int t = 1; t <= 25; ++t) if (wither.tick(false, 0, false).destroyBlocks) destroyAt = t;
    CHECK(destroyAt == 20);
    // Side heads: a usable target is shot; no target means looking for one.
    JavaRandom rnd3(3);
    WitherBrain heads;
    heads.invulnerableTicks = 0;
    heads.tickCount = 100;
    CHECK(heads.headTick(0, true, true, rnd3).shoot && heads.nextHeadUpdate[0] >= 140);
    CHECK(heads.headTick(1, false, false, rnd3).pickTarget);
    // Steering: below its target it climbs; far off it closes in.
    const Vec3d v = witherSteer(Vec3d{0, 0, 0}, Vec3d{0, 64, 0}, true, Vec3d{10, 64, 0}, false);
    CHECK(v.y > 0.25 && v.x > 0.25);
    const Vec3d shielded = witherSteer(Vec3d{0, 0, 0}, Vec3d{0, 66, 0}, true, Vec3d{0, 64, 0}, true);
    CHECK(shielded.y == 0.0);
    CHECK(std::fabs(witherRotlerp(0.0f, 90.0f, 10.0f) - 10.0f) < 1e-6f && std::fabs(witherRotlerp(170.0f, -170.0f, 40.0f) - 190.0f) < 1e-4f);
    const Vec3d side = witherHeadPos(1, Vec3d{0, 64, 0}, 0.0f);
    CHECK(std::fabs(side.x - 1.3) < 1e-6 && std::fabs(side.y - 66.2) < 1e-6);

    // Models: the ghast is a 4.5-scale cube with nine tentacles hanging below its feet; the wither stands
    // about 3.5 blocks tall (2x scale), half that while it spawns, and its shield is drawn only when powered.
    MobPose pose;
    pose.position = Vec3d{0, 64, 0};
    std::vector<Quad> quads;
    appendMobQuads(MobType::Ghast, pose, quads);
    float minY = 1e9f, maxY = -1e9f;
    for (const Quad& q : quads) for (const MeshVertex& mv : q.v) { minY = std::min(minY, mv.y); maxY = std::max(maxY, mv.y); }
    CHECK(quads.size() == 60 && maxY > 67.9f && maxY < 68.2f && minY < 61.0f);
    quads.clear();
    appendMobQuads(MobType::Wither, pose, quads);
    maxY = -1e9f;
    for (const Quad& q : quads) for (const MeshVertex& mv : q.v) maxY = std::max(maxY, mv.y);
    CHECK(quads.size() == 54 && maxY > 66.9f && maxY < 68.0f);
    std::vector<Quad> overlay;
    appendMobOverlayQuads(MobType::Wither, pose, overlay);
    CHECK(overlay.empty());
    pose.powered = true;
    appendMobOverlayQuads(MobType::Wither, pose, overlay);
    CHECK(overlay.size() == 54 && overlay[0].texture == Texture::WitherArmor);
    pose.powered = false;
    pose.invulnerableTicks = 220.0f;
    quads.clear();
    appendMobQuads(MobType::Wither, pose, quads);
    float spawnMax = -1e9f;
    for (const Quad& q : quads) for (const MeshVertex& mv : q.v) spawnMax = std::max(spawnMax, mv.y);
    CHECK(spawnMax < maxY - 0.5f && quads[0].texture == Texture::WitherInvulnerable);
}

static void testChickenJockey() {
    // The chicken follows the egg mobs: the egg tables stay sized by Count.
    CHECK((int)MobType::Count == 11 && MobType::Chicken == MobType::Count && (int)MobType::Total == 12);
    CHECK(!std::strcmp(mobStats(MobType::Chicken).name, "chicken") && mobStats(MobType::Chicken).maxHealth == 4);

    MobPose pose;
    pose.position = Vec3d{0, 64, 0};
    auto bounds = [&](MobType type, float& lo, float& hi) {
        std::vector<Quad> quads;
        appendMobQuads(type, pose, quads);
        lo = 1e9f; hi = -1e9f;
        for (const Quad& q : quads) for (const MeshVertex& v : q.v) { lo = std::min(lo, v.y); hi = std::max(hi, v.y); }
        return quads.size();
    };
    // ChickenModel: eight boxes, standing on its feet; its head rises above its 0.7-block hitbox, to 15/16.
    float lo, hi;
    CHECK(bounds(MobType::Chicken, lo, hi) == 48 && std::fabs(lo - 64.0f) < 0.01f && hi > 64.85f && hi < 65.0f);

    // A baby zombie is about half an adult's height (its head is bigger than its body: BipedModel.young).
    float adultLo, adultHi, babyLo, babyHi;
    bounds(MobType::Zombie, adultLo, adultHi);
    pose.baby = true;
    CHECK(bounds(MobType::Zombie, babyLo, babyHi) == 42 && std::fabs(babyLo - 64.0f) < 0.01f);
    CHECK(babyHi - babyLo < 0.65f * (adultHi - adultLo) && babyHi - babyLo > 0.45f * (adultHi - adultLo));
    // Riding, its legs come up in front of it: the lowest point is above the feet.
    float seatedLo, seatedHi;
    pose.riding = true;
    bounds(MobType::Zombie, seatedLo, seatedHi);
    CHECK(seatedLo > babyLo + 0.2f);
}

static void testMobHeads() {
    MobHeadBox b[3];
    CHECK(mobHeadBoxes(MobType::Ghast, false, b) == 0 && mobHeadBoxes(MobType::Wither, false, b) == 3);
    CHECK(mobHeadBoxes(MobType::Zombie, false, b) == 1 && mobHeadBoxes(MobType::Chicken, false, b) == 0);
    // The head box tops out where the model does.
    MobPose pose;
    pose.position = Vec3d{0, 64, 0};
    for (MobType t : {MobType::Zombie, MobType::Skeleton, MobType::WitherSkeleton, MobType::Creeper, MobType::Vindicator, MobType::Enderman, MobType::PiglinBrute}) {
        std::vector<Quad> quads;
        appendMobQuads(t, pose, quads);
        float hi = -1e9f;
        for (const Quad& q : quads) for (const MeshVertex& v : q.v) hi = std::max(hi, v.y);
        mobHeadBoxes(t, false, b);
        CHECK(std::fabs((hi - 64.0f) - (b[0].up + b[0].halfUp)) < 0.1f);
    }
    pose.baby = true;
    {
        std::vector<Quad> quads;
        appendMobQuads(MobType::Zombie, pose, quads);
        float hi = -1e9f;
        for (const Quad& q : quads) for (const MeshVertex& v : q.v) hi = std::max(hi, v.y);
        mobHeadBoxes(MobType::Zombie, true, b);
        CHECK(std::fabs((hi - 64.0f) - (b[0].up + b[0].halfUp)) < 0.1f);
    }
    // A zombie facing +Z (yaw 0): its head is hit at 1.75 up, not at its feet or on its side.
    const Vec3d feet{10, 64, 10};
    CHECK(mobHeadHit(MobType::Zombie, false, feet, 0, Vec3d{10, 65.75, 10.2}, 0.05));
    CHECK(!mobHeadHit(MobType::Zombie, false, feet, 0, Vec3d{10, 64.5, 10.2}, 0.05));
    CHECK(!mobHeadHit(MobType::Zombie, false, feet, 0, Vec3d{10.6, 65.75, 10}, 0.05));
    // The same point is off to the side once it faces +X (yaw -90 turns +Z into +X).
    CHECK(mobHeadHit(MobType::Ravager, false, feet, 0, Vec3d{10, 65.56, 11.1}, 0.05));
    CHECK(mobHeadHit(MobType::Ravager, false, feet, -90, Vec3d{11.1, 65.56, 10}, 0.05));
    // A wither's outer heads, reaching past its 0.9-block hitbox.
    CHECK(mobHeadHit(MobType::Wither, false, feet, 0, Vec3d{11.1, 66.6, 10}, 0.05) && mobHeadHit(MobType::Wither, false, feet, 0, Vec3d{8.9, 66.6, 10}, 0.05));
    CHECK(mobHeadReach(MobType::Wither) > 1.4 && mobHeadReach(MobType::Zombie) < 0.3 && mobHeadReach(MobType::Ghast) == 0.0);
}

static void testRavager() {
    const MobStats& r = mobStats(MobType::Ravager);
    CHECK(r.maxHealth == 100 && r.attackDamage == 12 && r.width == 1.95f && r.height == 2.2f);
    // RavagerEntity.AttackGoal: (width - 0.1) in the reach, so a 3.8-block bite against a player.
    CHECK(std::fabs(mobMeleeReachSqr(MobType::Ravager, 0.6f) - (1.85 * 2 * 1.85 * 2 + 0.6)) < 1e-4);
    CHECK(mobMeleeReachSqr(MobType::Zombie, 0.6f) == meleeReachSqr(0.6f, 0.6f));
    // It speeds up to 0.35 with a target: about 5.4 blocks a second.
    CHECK(std::fabs(mobGroundSpeed(r.targetSpeed, 1.0f) * 20.0f - 5.4f) < 0.05f);
    // Knockback: 0.4 from the hit plus half of ATTACK_KNOCKBACK 1.5; a zombie has none of its own.
    CHECK(std::fabs(mobHitKnockback(MobType::Ravager) - 1.15f) < 1e-6f && std::fabs(mobHitKnockback(MobType::Zombie) - 0.4f) < 1e-6f);
    // strongKnockback falls off with the square of the distance.
    const Vec3d kb = ravagerStrongKnockback(2.0, 0.0);
    CHECK(std::fabs(kb.x - 2.0) < 1e-9 && kb.y == 0.2 && kb.z == 0.0);

    // A bite holds it still for 10 ticks.
    RavagerBrain brain;
    brain.bite();
    int still = 0;
    while (brain.immobile()) { brain.tick(); ++still; }
    CHECK(still == 10 && !brain.blind());
    // Blocked: a roll over 0.5 just knocks the blocker back; under, a 40-tick stun, then a roar whose
    // blast comes 10 ticks in, at tick 50.
    CHECK(!brain.blocked(0.7) && brain.stunnedTick == 0);
    CHECK(brain.blocked(0.2) && brain.blind());
    int roarAt = -1, t = 0;
    while (brain.immobile()) { ++t; if (brain.tick()) roarAt = t; }
    CHECK(roarAt == 50 && t == 60 && !brain.blind());

    // The model: twelve boxes standing on its feet, about 2.2 blocks tall to the top of its head.
    MobPose pose;
    pose.position = Vec3d{0, 64, 0};
    std::vector<Quad> quads;
    appendMobQuads(MobType::Ravager, pose, quads);
    CHECK(quads.size() == 72);
    float minY = 1e9f, maxY = -1e9f, minZ = 1e9f, maxZ = -1e9f;
    for (const Quad& q : quads)
        for (const MeshVertex& v : q.v) {
            minY = std::min(minY, v.y); maxY = std::max(maxY, v.y);
            minZ = std::min(minZ, v.z); maxZ = std::max(maxZ, v.z);
            CHECK(q.texture == Texture::Ravager);
        }
    CHECK(std::fabs(minY - 64.0f) < 0.01f);
    CHECK(maxY > 64.0f + 2.1f && maxY < 64.0f + 2.7f);
    // Facing south (yaw 0, +Z): the head sticks out further in front than the tail behind.
    CHECK(maxZ > -minZ);
    // A bite lunges the head forward.
    pose.attackTicks = 5.0f;
    std::vector<Quad> biting;
    appendMobQuads(MobType::Ravager, pose, biting);
    float bitingMaxZ = -1e9f;
    for (const Quad& q : biting) for (const MeshVertex& v : q.v) bitingMaxZ = std::max(bitingMaxZ, v.z);
    CHECK(bitingMaxZ > maxZ + 0.3f);
}

static void testMobs() {
    // Attributes (ZombieEntity.registerAttributes, EntityType.ZOMBIE).
    const MobStats& zombie = mobStats(MobType::Zombie);
    CHECK(zombie.maxHealth == 20 && zombie.attackDamage == 3 && zombie.movementSpeed == 0.23f);
    CHECK(zombie.width == 0.6f && zombie.height == 1.95f && zombie.followRange == 35);
    CHECK(mobStats(MobType::Ravager).maxHealth == 100 && mobStats(MobType::Ghast).renderScale == 4.5f);
    CHECK(mobStats(MobType::Skeleton).followRange == 16);  // MobEntity's default
    // LivingEntity.travel: a zombie walks about 2.33 blocks a second; ZombieAttackGoal's speed
    // modifier of 1 keeps it there, and a faster modifier speeds it up quadratically.
    CHECK(std::fabs(mobGroundSpeed(0.23f, 1.0f) * 20.0f - 2.33f) < 0.01f);
    CHECK(std::fabs(mobGroundSpeed(0.23f, 2.0f) - 4.0f * mobGroundSpeed(0.23f, 1.0f)) < 1e-5f);
    // Scaled like Steve's hearts: 160 TF2 health is 20 half-hearts.
    CHECK(mobTf2Scale(160) == 8.0f);
    CHECK(zombie.maxHealth * mobTf2Scale(160) == 160.0f && zombie.attackDamage * mobTf2Scale(160) == 24.0f);
    // MeleeAttackGoal.getAttackReachSqr.
    CHECK(std::fabs(meleeReachSqr(0.6f, 0.6f) - 2.04) < 1e-6);
    // CombatRules.getDamageAfterAbsorb: a zombie's 2 armor takes 8% off a small hit, less off a big one
    // (never below armor / 5).
    CHECK(std::fabs(damageAfterArmor(2.0f, 2.0f) - 2.0f * (1.0f - 1.0f / 25.0f)) < 1e-6f);
    CHECK(std::fabs(damageAfterArmor(10.0f, 2.0f) - 10.0f * (1.0f - 0.4f / 25.0f)) < 1e-5f);
    CHECK(damageAfterArmor(5.0f, 0.0f) == 5.0f);

    // MeleeAttackGoal: a hit, then one every 20 ticks while in reach.
    MeleeBrain brain;
    int hits = 0, firstHit = -1, secondHit = -1;
    bool sawRaised = false, raisedEarly = false;
    for (int t = 0; t < 41; ++t) {
        if (brain.tick(1.0, 2.04, true)) {
            if (hits == 0) firstHit = t; else if (hits == 1) secondHit = t;
            ++hits;
        }
        if (t < 4 && brain.aggressive) raisedEarly = true;
        if (brain.aggressive) sawRaised = true;
    }
    CHECK(firstHit == 0 && secondHit == 20 && hits == 3);
    // ZombieAttackGoal: arms go up from the fifth tick, and only in the second half of each cooldown.
    CHECK(!raisedEarly && sawRaised);
    MeleeBrain far;
    CHECK(!far.tick(9.0, 2.04, true));

    // LivingEntity.swing / updateSwingTime: six ticks through attackAnim.
    SwingState swing;
    swing.swing();
    swing.tick();
    CHECK(swing.attackAnim == 0.0f && swing.swinging);
    swing.tick();
    CHECK(std::fabs(swing.attackAnim - 1.0f / 6.0f) < 1e-6f);
    CHECK(std::fabs(swing.attackAnimAt(0.5f) - 0.5f / 6.0f) < 1e-6f);
    for (int i = 0; i < 5; ++i) swing.tick();
    CHECK(!swing.swinging && swing.attackAnim == 0.0f);

    // The zombie model: BipedModel's seven boxes (with the hat), standing on its feet.
    MobPose pose;
    pose.position = Vec3d{10, 64, -3};
    std::vector<Quad> quads;
    appendMobQuads(MobType::Zombie, pose, quads);
    CHECK(quads.size() == 42);
    float minY = 1e9f, maxY = -1e9f, minX = 1e9f, maxX = -1e9f;
    for (const Quad& q : quads)
        for (const MeshVertex& v : q.v) {
            minY = std::min(minY, v.y); maxY = std::max(maxY, v.y);
            minX = std::min(minX, v.x); maxX = std::max(maxX, v.x);
        }
    CHECK(std::fabs(minY - 64.001f) < 0.01f);
    CHECK(std::fabs(maxY - (64.0f + 1.501f + 0.53125f)) < 0.01f);  // head top plus the hat's 0.5px
    CHECK(quads[0].texture == Texture::Zombie && quads[0].color == DyeColor::Red && quads[0].doubleSided);
    // Arms held out in front: the hands reach well past the body toward +Z (yaw 0 faces south).
    float maxZ = -1e9f;
    for (const Quad& q : quads)
        for (const MeshVertex& v : q.v) maxZ = std::max(maxZ, v.z);
    CHECK(maxZ > -3.0f + 0.6f);
    // Toppled after dying: the body lies down.
    pose.deathTicks = 20.0f;
    quads.clear();
    appendMobQuads(MobType::Zombie, pose, quads);
    maxY = -1e9f;
    for (const Quad& q : quads)
        for (const MeshVertex& v : q.v) maxY = std::max(maxY, v.y);
    CHECK(maxY < 64.0f + 1.2f);
}

static void testBuildingBlocks() {
    const BlockState ice = BlockState::ice(), crimson = BlockState::planks(false), warped = BlockState::planks(true);
    const BlockState end = BlockState::endStone(), obs = BlockState::obsidian();
    CHECK(ice.is(BlockType::Ice) && end.is(BlockType::EndStone) && obs.is(BlockType::Obsidian));
    CHECK(crimson.is(BlockType::Planks) && warped.is(BlockType::Planks) && crimson != warped);
    CHECK(!crimson.isWarpedPlanks() && warped.isWarpedPlanks());
    CHECK(BlockState::kCount == 38 && obs.id() == BlockState::kCount - 1);
    CHECK(BlockState::fromId(32).is(BlockType::Ladder));  // the ladders still end where the new ids start
    // Team planks, like TNT.
    CHECK(stateForPlacement(BlockType::Planks, DyeColor::Red) == crimson);
    CHECK(stateForPlacement(BlockType::Planks, DyeColor::Blue) == warped);
    CHECK(stateForPlacement(BlockType::Ice, DyeColor::Red) == ice);
    // All four are full blocks; only the planks burn (as oak planks do).
    for (BlockState s : {ice, crimson, warped, end, obs}) {
        CHECK(s.isFullBlock() && s.canOcclude() && !s.collisionShape().isEmpty());
        CHECK(s.isFlammable() == s.is(BlockType::Planks));
    }
    CHECK(crimson.flameOdds() == 5 && crimson.burnOdds() == 20);
    // Health.
    FakeHooks h;
    SteveWorld w(h, 5);
    const BlockPos p{0, 0, 0};
    const BlockState states[] = {ice, crimson, warped, end, obs};
    const float hp[] = {25, 150, 150, 300, 1000};
    for (int i = 0; i < 5; ++i) {
        place(w, h, p, states[i]);
        CHECK(w.maxHealthOf(p) == hp[i]);
        CHECK(!w.damageBlock(p, hp[i] - 1, 1) && w.damageBlock(p, 1, 1));  // dies exactly at its HP
        CHECK(w.getBlockState(p).isAir());
    }
    // Mining: scaled with HP, like wool (5 ticks).
    CHECK(miningTicks(ice) == 2);
    CHECK(miningTicks(crimson) == 8);
    CHECK(miningTicks(end) == 15);
    CHECK(miningTicks(obs) >= 48 && miningTicks(obs) <= 49);
    // Palette round trip through a chunk section.
    ChunkSection section;
    section.setBlockState(1, 2, 3, obs);
    section.setBlockState(4, 5, 6, warped);
    CHECK(section.getBlockState(1, 2, 3) == obs && section.getBlockState(4, 5, 6) == warped);
}

int main() {
    testBuildingBlocks();
    testDirection();
    testBitArray();
    testChunkSection();
    testBlockGrid();
    testRaycast();
    testPlacement();
    testPlacementOffLattice();
    testLadders();
    testRailExtension();
    testMining();
    testJavaRandom();
    testFlintAndSteelLightsTnt();
    testTntAndExplosion();
    testTntCannon();
    testTntAirblast();
    testTntCannonOnSunkFloor();
    testElevatedTntCannonRange();
    testBlockDamage();
    testFire();
    testRails();
    testRailSlopes();
    testMinecart();
    testSpriteExtrusion();
    testWindChargeModel();
    testHeldChicken();
    testWoolDamageAccumulates();
    testWeapons();
    testArrows();
    testPearlsAndFireballs();
    testNetwork();
    testMeshing();
    testHud();
    testThirdPersonItem();
    testEntityModels();
    testMobs();
    testRavager();
    testSkeletonCreeperVindicator();
    testEndermanMagmaCubePiglinBrute();
    testGhastWither();
    testChickenJockey();
    testMobHeads();
    testCooldownOverlay();
    testCrossbowTexture();
    std::printf("%d/%d checks passed\n", g_checks - g_failures, g_checks);
    return g_failures == 0 ? 0 : 1;
}
