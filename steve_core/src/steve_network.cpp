#include "steve/network.h"

#include <map>
#include <tuple>

namespace steve {
namespace net {

namespace {
constexpr int kXBits = 26, kZBits = 26, kYBits = 12;
constexpr int kZOffset = kYBits, kXOffset = kYBits + kZBits;
constexpr uint64_t kXMask = (uint64_t{1} << kXBits) - 1;
constexpr uint64_t kYMask = (uint64_t{1} << kYBits) - 1;
constexpr uint64_t kZMask = (uint64_t{1} << kZBits) - 1;

// Arithmetic shift of the field down to sign-extend it, like Java's >>.
int32_t extract(uint64_t packed, int offset, int bits) {
    const uint64_t shiftedUp = packed << (64 - offset - bits);
    return static_cast<int32_t>(static_cast<int64_t>(shiftedUp) >> (64 - bits));
}

bool validState(int32_t id) { return id >= 0 && id < BlockState::kCount; }

struct SectionLess {
    bool operator()(const BlockPos& a, const BlockPos& b) const { return std::tie(a.x, a.y, a.z) < std::tie(b.x, b.y, b.z); }
};
}  // namespace

int64_t packBlockPos(const BlockPos& p) {
    uint64_t v = 0;
    v |= (static_cast<uint64_t>(static_cast<int64_t>(p.x)) & kXMask) << kXOffset;
    v |= (static_cast<uint64_t>(static_cast<int64_t>(p.y)) & kYMask);
    v |= (static_cast<uint64_t>(static_cast<int64_t>(p.z)) & kZMask) << kZOffset;
    return static_cast<int64_t>(v);
}

BlockPos unpackBlockPos(int64_t packed) {
    const uint64_t v = static_cast<uint64_t>(packed);
    return {extract(v, kXOffset, kXBits), extract(v, 0, kYBits), extract(v, kZOffset, kZBits)};
}

std::vector<std::vector<uint8_t>> encodeBlockChanges(const std::vector<BlockChange>& changes) {
    // Last write per block wins; group by section.
    std::map<BlockPos, std::map<int, BlockState>, SectionLess> bySection;
    for (const BlockChange& c : changes) {
        const int local = (c.pos.y & 15) << 8 | (c.pos.z & 15) << 4 | (c.pos.x & 15);
        bySection[BlockGrid::sectionOf(c.pos)][local] = c.state;
    }
    std::vector<std::vector<uint8_t>> out;
    for (const auto& section : bySection) {
        ByteWriter w;
        const BlockPos& s = section.first;
        if (section.second.size() == 1) {
            // SChangeBlockPacket: position as a long, then the state id.
            const int local = section.second.begin()->first;
            const BlockPos pos{s.x * 16 + (local & 15), s.y * 16 + (local >> 8), s.z * 16 + ((local >> 4) & 15)};
            w.writeByte(static_cast<uint8_t>(MessageType::BlockChange));
            w.writeLong(static_cast<uint64_t>(packBlockPos(pos)));
            w.writeVarInt(section.second.begin()->second.id());
        } else {
            // SMultiBlockChangePacket: section, count, then (short local pos, state id).
            w.writeByte(static_cast<uint8_t>(MessageType::MultiBlockChange));
            w.writeVarInt(s.x);
            w.writeVarInt(s.y);
            w.writeVarInt(s.z);
            w.writeVarInt(static_cast<int32_t>(section.second.size()));
            for (const auto& entry : section.second) {
                w.writeByte(static_cast<uint8_t>(entry.first >> 8));
                w.writeByte(static_cast<uint8_t>(entry.first & 0xFF));
                w.writeVarInt(entry.second.id());
            }
        }
        out.push_back(w.bytes());
    }
    return out;
}

std::vector<uint8_t> encodeClear() { return {static_cast<uint8_t>(MessageType::Clear)}; }

std::vector<uint8_t> encodeSection(const BlockGrid& grid, const BlockPos& sectionPos) {
    ByteWriter w;
    w.writeByte(static_cast<uint8_t>(MessageType::Section));
    if (!grid.writeSection(sectionPos, w)) return {};
    return w.bytes();
}

std::vector<uint8_t> encodeFireChanges(const std::vector<FireChange>& changes) {
    ByteWriter w;
    w.writeByte(static_cast<uint8_t>(MessageType::FireChange));
    w.writeVarInt(static_cast<int32_t>(changes.size()));
    for (const FireChange& c : changes) {
        w.writeLong(static_cast<uint64_t>(packBlockPos(c.pos)));
        w.writeByte(c.lit ? 1 : 0);
        w.writeByte(static_cast<uint8_t>(c.team + 1));
        w.writeByte(static_cast<uint8_t>(c.attach + 1));
    }
    return w.bytes();
}

bool decodeMessage(const std::vector<uint8_t>& message, BlockGrid& grid, std::vector<FireChange>* fireOut) {
    ByteReader r(message);
    const uint8_t type = r.readByte();
    if (r.failed()) return false;
    switch (static_cast<MessageType>(type)) {
        case MessageType::BlockChange: {
            const BlockPos pos = unpackBlockPos(static_cast<int64_t>(r.readLong()));
            const int32_t id = r.readVarInt();
            if (r.failed() || !validState(id)) return false;
            grid.setBlockState(pos, BlockState::fromId(static_cast<BlockState::Id>(id)));
            break;
        }
        case MessageType::MultiBlockChange: {
            const int32_t sx = r.readVarInt(), sy = r.readVarInt(), sz = r.readVarInt();
            const int32_t n = r.readVarInt();
            if (r.failed() || n < 0 || n > 4096) return false;
            for (int32_t i = 0; i < n; ++i) {
                const int hi = r.readByte(), lo = r.readByte();
                const int32_t id = r.readVarInt();
                if (r.failed() || !validState(id)) return false;
                const int local = (hi << 8 | lo) & 0xFFF;
                const BlockPos pos{sx * 16 + (local & 15), sy * 16 + (local >> 8), sz * 16 + ((local >> 4) & 15)};
                grid.setBlockState(pos, BlockState::fromId(static_cast<BlockState::Id>(id)));
            }
            break;
        }
        case MessageType::Section:
            if (!grid.readSection(r)) return false;
            break;
        case MessageType::Clear:
            grid.clear();
            break;
        case MessageType::FireChange: {
            const int32_t n = r.readVarInt();
            if (r.failed() || n < 0 || static_cast<size_t>(n) > message.size()) return false;
            for (int32_t i = 0; i < n; ++i) {
                const BlockPos pos = unpackBlockPos(static_cast<int64_t>(r.readLong()));
                const bool lit = r.readByte() != 0;
                const int team = static_cast<int>(r.readByte()) - 1;
                const int attach = static_cast<int>(r.readByte()) - 1;
                if (r.failed()) return false;
                if (fireOut) fireOut->push_back({pos, lit, team, attach});
            }
            break;
        }
        default:
            return false;
    }
    return r.atEnd();
}

}  // namespace net
}  // namespace steve
