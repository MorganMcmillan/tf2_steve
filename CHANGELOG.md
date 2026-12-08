# Changelog

## v0.1.3

### Wither boss bars
Every live Wither now has a Minecraft-style boss bar, so you can see how hurt it is without aiming at it.

- **Where:** under the round timer, centred. The bars follow what the timer actually draws, so they clear the KOTH timer and the "waiting for players" label.
- **Who sees them:** every class, not only the Crafter. The Crafter's hotbar and hearts still show only for the Crafter.
- **Colour and name:** a bar is blue for a BLU Wither and red for a RED one, with the name "Wither (username)" above it, where the username is the Crafter who summoned it.
- **Order:** the enemy team's Withers are on top, then your team's. Within each group the Wither with the least health comes first.
- **Cap:** as in Minecraft, no new bar starts a third of the way down the screen, so a crowded screen shows only the first few (about three at 720p). When bars have to be left out, they are dropped from the bottom of the list, and your own Withers on your own team are kept ahead of everyone else's.
- **Always up to date:** Withers are now sent to every player whether or not they are in view, so a bar never shows stale health for a Wither across the map.
- **Setup:** the bars use Minecraft's `bars.png`, so re-run the asset import (`tools/extract_minecraft_assets.py`, or the importer's first-start window) to pick it up. Without it the bars won't draw.

### Also in this version
- **Headshots:** mobs now have head hitboxes. A headshot crits, and the Wither's outer heads can be hit.
- **Demos:** the block grid resyncs when demo recording starts, so a recording begins with the right blocks.

### For developers
- `+steve_autotest 15` spawns 10 enemy and 2 friendly Withers (with `god` and `buddha`) to check the bar cap and priority. Mode 10 now also spawns a friendly Wither.
