#include "steve/meshing.h"

#include <cmath>

namespace steve {

// ------------------------------------------------------------ collision ---

std::vector<AABB> buildSectionCollision(const BlockGrid& grid, const BlockPos& sectionPos) {
    std::vector<AABB> boxes;
    const ChunkSection* section = grid.section(sectionPos);
    if (!section) return boxes;

    // Greedy merge: grow each unclaimed solid cell along X, then Z, then Y.
    bool solid[16][16][16];
    bool used[16][16][16] = {};
    for (int y = 0; y < 16; ++y)
        for (int z = 0; z < 16; ++z)
            for (int x = 0; x < 16; ++x) solid[y][z][x] = section->getBlockState(x, y, z).isFullBlock();

    for (int y = 0; y < 16; ++y)
        for (int z = 0; z < 16; ++z)
            for (int x = 0; x < 16; ++x) {
                if (!solid[y][z][x] || used[y][z][x]) continue;
                int x1 = x;
                while (x1 + 1 < 16 && solid[y][z][x1 + 1] && !used[y][z][x1 + 1]) ++x1;
                int z1 = z;
                for (bool grow = true; grow && z1 + 1 < 16;) {
                    for (int i = x; i <= x1; ++i)
                        if (!solid[y][z1 + 1][i] || used[y][z1 + 1][i]) grow = false;
                    if (grow) ++z1;
                }
                int y1 = y;
                for (bool grow = true; grow && y1 + 1 < 16;) {
                    for (int k = z; k <= z1 && grow; ++k)
                        for (int i = x; i <= x1; ++i)
                            if (!solid[y1 + 1][k][i] || used[y1 + 1][k][i]) grow = false;
                    if (grow) ++y1;
                }
                for (int j = y; j <= y1; ++j)
                    for (int k = z; k <= z1; ++k)
                        for (int i = x; i <= x1; ++i) used[j][k][i] = true;
                const double ox = sectionPos.x * 16.0, oy = sectionPos.y * 16.0, oz = sectionPos.z * 16.0;
                boxes.push_back({ox + x, oy + y, oz + z, ox + x1 + 1, oy + y1 + 1, oz + z1 + 1});
            }
    return boxes;
}

// --------------------------------------------------------------- render ---

float faceShade(Direction d) {
    switch (d) {
        case Direction::Down: return 0.5f;
        case Direction::Up: return 1.0f;
        case Direction::North:
        case Direction::South: return 0.8f;
        case Direction::West:
        case Direction::East: return 0.6f;
    }
    return 1.0f;
}

bool shouldRenderFace(const BlockGrid& grid, const BlockPos& pos, Direction face) {
    // Only full cubes occlude, and they cover the whole face, so the
    // occlusion-shape comparison reduces to "is the neighbour a full cube".
    return !grid.getBlockState(pos.relative(face)).canOcclude();
}

namespace {

// One face of the box [a, b] (block-local units). Vertices are CCW from
// outside; UVs follow Minecraft's automatic face UVs (FaceBakery with no
// explicit uv): side faces u along the face, v = 1 - y; up u = x, v = z;
// down u = x, v = 1 - z.
std::array<MeshVertex, 4> boxFace(const Vec3d& a, const Vec3d& b, Direction d) {
    const float x0 = static_cast<float>(a.x), y0 = static_cast<float>(a.y), z0 = static_cast<float>(a.z);
    const float x1 = static_cast<float>(b.x), y1 = static_cast<float>(b.y), z1 = static_cast<float>(b.z);
    switch (d) {
        case Direction::Up:
            return {{{x0, y1, z1, x0, z1}, {x1, y1, z1, x1, z1}, {x1, y1, z0, x1, z0}, {x0, y1, z0, x0, z0}}};
        case Direction::Down:
            return {{{x0, y0, z0, x0, 1 - z0}, {x1, y0, z0, x1, 1 - z0}, {x1, y0, z1, x1, 1 - z1}, {x0, y0, z1, x0, 1 - z1}}};
        case Direction::North:  // -Z, viewed from north: +X is to the left
            return {{{x1, y0, z0, 1 - x1, 1 - y0}, {x0, y0, z0, 1 - x0, 1 - y0}, {x0, y1, z0, 1 - x0, 1 - y1}, {x1, y1, z0, 1 - x1, 1 - y1}}};
        case Direction::South:  // +Z
            return {{{x0, y0, z1, x0, 1 - y0}, {x1, y0, z1, x1, 1 - y0}, {x1, y1, z1, x1, 1 - y1}, {x0, y1, z1, x0, 1 - y1}}};
        case Direction::West:  // -X
            return {{{x0, y0, z0, z0, 1 - y0}, {x0, y0, z1, z1, 1 - y0}, {x0, y1, z1, z1, 1 - y1}, {x0, y1, z0, z0, 1 - y1}}};
        case Direction::East:  // +X
            return {{{x1, y0, z1, 1 - z1, 1 - y0}, {x1, y0, z0, 1 - z0, 1 - y0}, {x1, y1, z0, 1 - z0, 1 - y1}, {x1, y1, z1, 1 - z1, 1 - y1}}};
    }
    return {};
}

void offset(std::array<MeshVertex, 4>& v, const BlockPos& p) {
    for (auto& vert : v) {
        vert.x += static_cast<float>(p.x);
        vert.y += static_cast<float>(p.y);
        vert.z += static_cast<float>(p.z);
    }
}

// Blockstate "y" rotation (clockwise seen from above) about the block centre.
void rotateY(std::array<MeshVertex, 4>& v, int degrees) {
    for (int r = 0; r < (degrees / 90) % 4; ++r)
        for (auto& vert : v) {
            const float dx = vert.x - 0.5f, dz = vert.z - 0.5f;
            vert.x = 0.5f - dz;
            vert.z = 0.5f + dx;
        }
}

void appendBox(const BlockGrid* grid, const BlockPos& pos, const Vec3d& a, const Vec3d& b, Texture side, Texture top,
               Texture bottom, DyeColor color, bool cullDownOnly, std::vector<Quad>& out) {
    for (Direction d : kAllDirections) {
        const bool touchesCellFace = (d == Direction::Down && a.y == 0) || (d == Direction::Up && b.y == 1) ||
                                     (d == Direction::North && a.z == 0) || (d == Direction::South && b.z == 1) ||
                                     (d == Direction::West && a.x == 0) || (d == Direction::East && b.x == 1);
        // Faces flagged "cullface" in the model are skipped when hidden.
        const bool culls = cullDownOnly ? d == Direction::Down : touchesCellFace;
        if (grid && culls && !shouldRenderFace(*grid, pos, d)) continue;
        Quad q;
        q.v = boxFace(a, b, d);
        offset(q.v, pos);
        q.texture = d == Direction::Up ? top : d == Direction::Down ? bottom : side;
        q.color = color;
        q.face = d;
        q.shade = faceShade(d);
        q.cutout = false;
        q.doubleSided = false;
        q.block = pos;
        out.push_back(q);
    }
}

void appendRail(const BlockPos& pos, RailShape shape, std::vector<Quad>& out) {
    // blockstates/rail.json -> rail_flat / rail_curved / template_rail_raised_*.
    // Base models run north-south (or curve south-east); "y" rotates them.
    Texture tex = Texture::Rail;
    int yRot = 0;
    bool raised = false;  // high side north in the base model
    bool raisedSouth = false;
    switch (shape) {
        case RailShape::NorthSouth: break;
        case RailShape::EastWest: yRot = 90; break;
        case RailShape::AscendingNorth: raised = true; break;
        case RailShape::AscendingSouth: raised = raisedSouth = true; break;
        case RailShape::AscendingEast: raised = true; yRot = 90; break;
        case RailShape::AscendingWest: raised = raisedSouth = true; yRot = 90; break;
        case RailShape::SouthEast: tex = Texture::RailCorner; break;
        case RailShape::SouthWest: tex = Texture::RailCorner; yRot = 90; break;
        case RailShape::NorthWest: tex = Texture::RailCorner; yRot = 180; break;
        case RailShape::NorthEast: tex = Texture::RailCorner; yRot = 270; break;
    }
    // rail_flat: a plane at y = 1/16. Raised: the plane at y = 9/16 tilted
    // 45 degrees with rescale, i.e. from 1/16 at the low edge to 17/16 at the high edge.
    const float lo = 1.0f / 16.0f;
    float yNorth = lo, ySouth = lo;
    if (raised) {
        yNorth = raisedSouth ? lo : 1.0f + lo;
        ySouth = raisedSouth ? 1.0f + lo : lo;
    }
    Quad q;
    q.v = {{{0, ySouth, 1, 0, 1}, {1, ySouth, 1, 1, 1}, {1, yNorth, 0, 1, 0}, {0, yNorth, 0, 0, 0}}};
    rotateY(q.v, yRot);
    offset(q.v, pos);
    q.texture = tex;
    q.color = DyeColor::White;
    q.face = Direction::Up;
    q.shade = 1.0f;
    q.cutout = true;
    q.doubleSided = true;  // the model's "down" face shares this plane
    q.block = pos;
    out.push_back(q);
}

void appendLadder(const BlockPos& pos, Direction facing, std::vector<Quad>& out) {
    // blockstates/ladder.json -> block/ladder: one plane against the wall behind a north-facing ladder
    // (z = 15.2/16), shown from both sides; "y" turns it for the other facings.
    const float z = 15.2f / 16.0f;
    Quad q;
    q.v = {{{1, 0, z, 0, 1}, {0, 0, z, 1, 1}, {0, 1, z, 1, 0}, {1, 1, z, 0, 0}}};
    rotateY(q.v, facing == Direction::East ? 90 : facing == Direction::South ? 180 : facing == Direction::West ? 270 : 0);
    offset(q.v, pos);
    q.texture = Texture::Ladder;
    q.color = DyeColor::White;
    q.face = facing;
    q.shade = faceShade(facing);
    q.cutout = true;
    q.doubleSided = true;
    q.block = pos;
    out.push_back(q);
}

}  // namespace

void appendBlockQuads(const BlockGrid* grid, const BlockPos& pos, BlockState state, std::vector<Quad>& out) {
    switch (state.type()) {
        case BlockType::Air: return;
        case BlockType::Wool:
            appendBox(grid, pos, {0, 0, 0}, {1, 1, 1}, Texture::Wool, Texture::Wool, Texture::Wool, state.color(), false, out);
            return;
        case BlockType::Tnt:
            appendBox(grid, pos, {0, 0, 0}, {1, 1, 1}, Texture::TntSide, Texture::TntTop, Texture::TntBottom,
                      state.isBlueTnt() ? DyeColor::Blue : DyeColor::White, false, out);
            return;
        case BlockType::Ice:
        case BlockType::EndStone:
        case BlockType::Obsidian:
        case BlockType::Planks: {
            const Texture t = state.is(BlockType::Ice) ? Texture::Ice
                            : state.is(BlockType::EndStone) ? Texture::EndStone
                            : state.is(BlockType::Obsidian) ? Texture::Obsidian
                            : state.isWarpedPlanks() ? Texture::WarpedPlanks : Texture::CrimsonPlanks;
            appendBox(grid, pos, {0, 0, 0}, {1, 1, 1}, t, t, t, DyeColor::White, false, out);
            return;
        }
        case BlockType::Rail:
            appendRail(pos, state.railShape(), out);
            return;
        case BlockType::Ladder:
            appendLadder(pos, state.facing(), out);
            return;
    }
}

std::vector<Quad> buildSectionMesh(const BlockGrid& grid, const BlockPos& sectionPos) {
    std::vector<Quad> quads;
    const ChunkSection* section = grid.section(sectionPos);
    if (!section) return quads;
    for (int y = 0; y < 16; ++y)
        for (int z = 0; z < 16; ++z)
            for (int x = 0; x < 16; ++x) {
                const BlockState s = section->getBlockState(x, y, z);
                if (s.isAir()) continue;
                appendBlockQuads(&grid, {sectionPos.x * 16 + x, sectionPos.y * 16 + y, sectionPos.z * 16 + z}, s, quads);
            }
    return quads;
}

}  // namespace steve
