// RailState, AbstractRailBlock and RailBlock (1.14.4): how rails pick their
// shape from their neighbours. RailBlock is the plain rail: it can curve
// (isStraight == false) and make slopes.
#include <vector>

#include "steve/world.h"

namespace steve {

class RailState {
public:
    RailState(SteveWorld& level, const BlockPos& pos, BlockState state) : level_(level), pos_(pos), state_(state) {
        updateConnections(state.railShape());
    }

    // RailState.place(powered, alwaysPlace)
    RailState& place(bool powered, bool alwaysPlace) {
        const BlockPos n = pos_.relative(Direction::North), s = pos_.relative(Direction::South);
        const BlockPos w = pos_.relative(Direction::West), e = pos_.relative(Direction::East);
        const bool fN = hasNeighborRail(n), fS = hasNeighborRail(s), fW = hasNeighborRail(w), fE = hasNeighborRail(e);
        Optional<RailShape> shape;
        if ((fN || fS) && !fW && !fE) shape = RailShape::NorthSouth;
        if ((fW || fE) && !fN && !fS) shape = RailShape::EastWest;
        if (kCanCurve) {
            if (fS && fE && !fN && !fW) shape = RailShape::SouthEast;
            if (fS && fW && !fN && !fE) shape = RailShape::SouthWest;
            if (fN && fW && !fS && !fE) shape = RailShape::NorthWest;
            if (fN && fE && !fS && !fW) shape = RailShape::NorthEast;
        }
        if (!shape) {
            if (fN || fS) shape = RailShape::NorthSouth;
            if (fW || fE) shape = RailShape::EastWest;
            if (kCanCurve) {
                if (powered) {
                    if (fS && fE) shape = RailShape::SouthEast;
                    if (fW && fS) shape = RailShape::SouthWest;
                    if (fE && fN) shape = RailShape::NorthEast;
                    if (fN && fW) shape = RailShape::NorthWest;
                } else {
                    if (fN && fW) shape = RailShape::NorthWest;
                    if (fE && fN) shape = RailShape::NorthEast;
                    if (fW && fS) shape = RailShape::SouthWest;
                    if (fS && fE) shape = RailShape::SouthEast;
                }
            }
        }
        shape = applySlopes(shape, n, s, w, e);
        const RailShape finalShape = shape ? *shape : RailShape::NorthSouth;

        updateConnections(finalShape);
        state_ = BlockState::rail(finalShape);
        if (alwaysPlace || level_.getBlockState(pos_) != state_) {
            level_.setBlock(pos_, state_, SteveWorld::kDefaultFlags);
            for (size_t i = 0; i < connections_.size(); ++i) {
                RailState* other = nullptr;
                RailState found(level_, pos_, state_);
                if (getRail(connections_[i], found)) other = &found;
                if (other) {
                    other->removeSoftConnections();
                    if (other->canConnectTo(*this)) other->connectTo(*this);
                }
            }
        }
        return *this;
    }

    BlockState state() const { return state_; }

    int countPotentialConnections() const {
        int i = 0;
        for (Direction d : {Direction::North, Direction::East, Direction::South, Direction::West}) {
            if (hasRail(pos_.relative(d))) ++i;
        }
        return i;
    }

private:
    static constexpr bool kCanCurve = true;      // RailBlock: isStraight == false
    static constexpr bool kCanMakeSlopes = true;

    bool isRailAt(const BlockPos& p) const { return level_.getBlockState(p).isRail(); }

    Optional<RailShape> applySlopes(Optional<RailShape> shape, const BlockPos& n, const BlockPos& s,
                                    const BlockPos& w, const BlockPos& e) const {
        if (shape && *shape == RailShape::NorthSouth && kCanMakeSlopes) {
            if (isRailAt(n.above())) shape = RailShape::AscendingNorth;
            if (isRailAt(s.above())) shape = RailShape::AscendingSouth;
        }
        if (shape && *shape == RailShape::EastWest && kCanMakeSlopes) {
            if (isRailAt(e.above())) shape = RailShape::AscendingEast;
            if (isRailAt(w.above())) shape = RailShape::AscendingWest;
        }
        return shape;
    }

    void updateConnections(RailShape shape) {
        connections_.clear();
        const BlockPos& p = pos_;
        const BlockPos n = p.relative(Direction::North), s = p.relative(Direction::South);
        const BlockPos w = p.relative(Direction::West), e = p.relative(Direction::East);
        switch (shape) {
            case RailShape::NorthSouth: connections_ = {n, s}; break;
            case RailShape::EastWest: connections_ = {w, e}; break;
            case RailShape::AscendingEast: connections_ = {w, e.above()}; break;
            case RailShape::AscendingWest: connections_ = {w.above(), e}; break;
            case RailShape::AscendingNorth: connections_ = {n.above(), s}; break;
            case RailShape::AscendingSouth: connections_ = {n, s.above()}; break;
            case RailShape::SouthEast: connections_ = {e, s}; break;
            case RailShape::SouthWest: connections_ = {w, s}; break;
            case RailShape::NorthWest: connections_ = {w, n}; break;
            case RailShape::NorthEast: connections_ = {e, n}; break;
        }
    }

    void removeSoftConnections() {
        for (size_t i = 0; i < connections_.size(); ++i) {
            RailState other(level_, pos_, state_);
            if (getRail(connections_[i], other) && other.connectsTo(*this)) {
                connections_[i] = other.pos_;
            } else {
                connections_.erase(connections_.begin() + static_cast<std::ptrdiff_t>(i));
                --i;
            }
        }
    }

    bool hasRail(const BlockPos& p) const { return isRailAt(p) || isRailAt(p.above()) || isRailAt(p.below()); }

    // RailState.getRail: a rail at p, or one block above/below it.
    bool getRail(const BlockPos& p, RailState& out) const {
        for (const BlockPos& q : {p, p.above(), p.below()}) {
            const BlockState s = level_.getBlockState(q);
            if (s.isRail()) {
                out.pos_ = q;
                out.state_ = s;
                out.updateConnections(s.railShape());
                return true;
            }
        }
        return false;
    }

    bool connectsTo(const RailState& other) const { return hasConnection(other.pos_); }

    bool hasConnection(const BlockPos& p) const {
        for (const BlockPos& c : connections_) {
            if (c.x == p.x && c.z == p.z) return true;
        }
        return false;
    }

    bool canConnectTo(const RailState& other) const { return connectsTo(other) || connections_.size() != 2; }

    void connectTo(const RailState& other) {
        connections_.push_back(other.pos_);
        const BlockPos n = pos_.relative(Direction::North), s = pos_.relative(Direction::South);
        const BlockPos w = pos_.relative(Direction::West), e = pos_.relative(Direction::East);
        const bool fN = hasConnection(n), fS = hasConnection(s), fW = hasConnection(w), fE = hasConnection(e);
        Optional<RailShape> shape;
        if (fN || fS) shape = RailShape::NorthSouth;
        if (fW || fE) shape = RailShape::EastWest;
        if (kCanCurve) {
            if (fS && fE && !fN && !fW) shape = RailShape::SouthEast;
            if (fS && fW && !fN && !fE) shape = RailShape::SouthWest;
            if (fN && fW && !fS && !fE) shape = RailShape::NorthWest;
            if (fN && fE && !fS && !fW) shape = RailShape::NorthEast;
        }
        shape = applySlopes(shape, n, s, w, e);
        state_ = BlockState::rail(shape ? *shape : RailShape::NorthSouth);
        level_.setBlock(pos_, state_, SteveWorld::kDefaultFlags);
    }

    bool hasNeighborRail(const BlockPos& p) {
        RailState other(level_, pos_, state_);
        if (!getRail(p, other)) return false;
        other.removeSoftConnections();
        return other.canConnectTo(*this);
    }

    SteveWorld& level_;
    BlockPos pos_;
    BlockState state_;
    std::vector<BlockPos> connections_;
};

BlockState SteveWorld::railUpdateDir(const BlockPos& pos, BlockState state, bool alwaysPlace) {
    // AbstractRailBlock.updateDir
    RailState rail(*this, pos, state);
    return rail.place(hasNeighborSignal(pos), alwaysPlace).state();
}

void SteveWorld::railNeighborChanged(const BlockPos& pos, BlockState state, BlockType source) {
    // AbstractRailBlock.neighborChanged pops a rail without support; Steve's
    // rails may float (see canSurvive), so only RailBlock.updateState is kept.
    // RailBlock.updateState: a signal source next to a 3-way junction re-picks the curve.
    const bool sourceIsSignal = source == BlockType::PressurePlate;
    if (sourceIsSignal && RailState(*this, pos, state).countPotentialConnections() == 3) {
        railUpdateDir(pos, state, false);
    }
}

}  // namespace steve
