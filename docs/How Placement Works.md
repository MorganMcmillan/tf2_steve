# How a placement works

1. Trace: cast a ray from Steve's eye against both layers and get the hit point and surface normal.
2. Pick the cell: nudge the hit point a small amount along the normal and snap it to the lattice. This is the same as Minecraft's "adjacent cell on the face you're pointing at," except the face can belong to a brush instead of a block. If the ray hits one of Steve's own blocks, you get the next cell out, which gives you pillaring and bridging.
3. Validate the cell, cheapest check first:
    - the cell is empty in the grid
    - no player is inside it
    - it isn't in a no-build zone or outside the playable bounds
    - for a minecart rail only: the cell's box doesn't intersect world geometry (a box trace against the world)
    - Steve has enough metal and any cooldown or block-cap rules pass
4. Insert the block, then rebuild the affected chunk's collision and send the change to clients.

Minecart rails must never intersect TF2's geometry, so a track can't lead out of bounds. Other blocks may intersect it, because refusing them made blocks too hard to place in playtesting. A block aimed at a brush is still pushed out along the surface normal when it would sink more than half a cell into it.