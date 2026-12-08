//! Light from Minecraft's emitting blocks: how much each block state emits (block_light.json, made
//! by gen_block_light.py from the game's own code), what colour, and how neighbours merge into
//! few Source `light` entities.

use crate::assets::{Assets, Shape};
use crate::world::BlockState;
use serde::Deserialize;
use std::collections::{BTreeMap, HashMap};
use std::sync::OnceLock;

#[derive(Deserialize)]
struct Entry {
    props: BTreeMap<String, String>,
    level: u8,
}

fn table() -> &'static HashMap<String, Vec<Entry>> {
    static T: OnceLock<HashMap<String, Vec<Entry>>> = OnceLock::new();
    T.get_or_init(|| serde_json::from_str(include_str!("../block_light.json")).expect("block_light.json"))
}

/// Light level 0-15 the state emits. An entry applies when the state has all its properties.
pub fn emission(state: &BlockState) -> u8 {
    table().get(&state.name).and_then(|entries| entries.iter().find(|e| e.props.iter().all(|(k, v)| state.prop(k) == Some(v.as_str())))).map_or(0, |e| e.level)
}

/// The glow colour of a block: the mean of the brightest quarter of its texture's opaque pixels
/// (the flame of a torch, not its stick), scaled so the strongest channel is 255.
pub fn colour(assets: &mut Assets, state: &BlockState, shape: &Shape) -> [u8; 3] {
    // Plants and torches lost their rotated model elements, so fall back to the texture named like the block.
    let from_model = shape.elems.iter().flat_map(|e| e.faces.iter().flatten()).find_map(|f| f.layers.first()).map(|l| l.tex.clone());
    let named = [state.name.clone(), state.name.replace("wall_", ""), format!("{}_top", state.name), format!("{}_still", state.name)].map(|n| format!("block/{n}"));
    let img = from_model.into_iter().chain(named).find_map(|t| assets.texture(&t).cloned());
    // Soul fire's texture is a pale teal; the game shows it blue, and so should the light.
    if state.name.contains("soul") {
        return [70, 130, 255];
    }
    let Some(img) = img else { return [255, 200, 140] };
    let mut px: Vec<[u8; 3]> = img.pixels().filter(|p| p[3] > 128).map(|p| [p[0], p[1], p[2]]).collect();
    if px.is_empty() {
        return [255, 200, 140];
    }
    let lum = |p: &[u8; 3]| p[0] as u32 * 3 + p[1] as u32 * 6 + p[2] as u32;
    px.sort_by_key(|p| std::cmp::Reverse(lum(p)));
    px.truncate((px.len() / 4).max(1));
    let mean: [f64; 3] = [0, 1, 2].map(|c| px.iter().map(|p| p[c] as f64).sum::<f64>() / px.len() as f64);
    let top = mean.iter().cloned().fold(1.0, f64::max);
    mean.map(|c| (c * 255.0 / top).round() as u8)
}

/// A light before merging: where it sits (a cell in open space), its level and colour.
#[derive(Clone, Copy, Debug)]
pub struct Emitter {
    pub at: [i32; 3],
    pub level: u8,
    pub colour: [u8; 3],
}

#[derive(Debug)]
pub struct Cluster {
    pub members: Vec<[i32; 3]>,
    pub level: u8,
    pub colour: [u8; 3],
}

impl Cluster {
    pub fn centroid(&self) -> [f64; 3] {
        let n = self.members.len() as f64;
        [0, 1, 2].map(|c| self.members.iter().map(|m| m[c] as f64).sum::<f64>() / n)
    }
}

/// Blocks within this many of a cluster's centre join it: brighter lights reach and merge farther.
fn radius(level: u8) -> f64 {
    (level as f64 / 4.0).max(2.0)
}

fn close(a: [u8; 3], b: [u8; 3]) -> bool {
    (0..3).map(|c| (a[c] as i32 - b[c] as i32).abs()).sum::<i32>() <= 60
}

/// Greedy merge: an emitter joins the first cluster of the same level and similar colour whose
/// centre is within the level's radius (Chebyshev), else starts a new one.
pub fn cluster(emitters: &[Emitter]) -> Vec<Cluster> {
    let mut out: Vec<Cluster> = vec![];
    let mut by_level: HashMap<u8, Vec<usize>> = HashMap::new();
    for e in emitters {
        let r = radius(e.level);
        let hit = by_level.get(&e.level).and_then(|ids| {
            ids.iter().copied().find(|&i| {
                let c = out[i].centroid();
                close(out[i].colour, e.colour) && (0..3).all(|k| (c[k] - e.at[k] as f64).abs() <= r)
            })
        });
        match hit {
            Some(i) => out[i].members.push(e.at),
            None => {
                by_level.entry(e.level).or_default().push(out.len());
                out.push(Cluster { members: vec![e.at], level: e.level, colour: e.colour });
            }
        }
    }
    out
}

/// `_light` brightness: proportional to the level, growing slowly with how many blocks merged.
pub fn brightness(level: u8, members: usize) -> u32 {
    let boost = (1.0 + 0.5 * (members as f64).log2()).min(2.5);
    (25.0 * level as f64 * boost).round() as u32
}

/// (fifty percent, zero percent) distances in Hammer units: Minecraft's light fades to nothing
/// `level` blocks away, and a merged cluster also reaches as far as its members spread.
pub fn distances(level: u8, spread_blocks: f64) -> (f64, f64) {
    let zero = (level as f64 + spread_blocks) * crate::assets::BLOCK as f64;
    (zero * 0.4, zero)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn state(name: &str, props: &[(&str, &str)]) -> BlockState {
        BlockState { name: name.into(), props: props.iter().map(|(k, v)| (k.to_string(), v.to_string())).collect() }
    }

    #[test]
    fn levels_come_from_the_game() {
        assert_eq!(emission(&state("torch", &[])), 14);
        assert_eq!(emission(&state("glowstone", &[])), 15);
        assert_eq!(emission(&state("stone", &[])), 0);
        // Only a lit furnace glows, and a candle's light grows with its count.
        assert_eq!(emission(&state("furnace", &[("lit", "true"), ("facing", "north")])), 13);
        assert_eq!(emission(&state("furnace", &[("lit", "false"), ("facing", "north")])), 0);
        assert_eq!(emission(&state("candle", &[("candles", "3"), ("lit", "true"), ("waterlogged", "false")])), 9);
        assert_eq!(emission(&state("candle", &[("candles", "3"), ("lit", "false"), ("waterlogged", "false")])), 0);
    }

    #[test]
    fn neighbours_merge_and_distant_lights_do_not() {
        let e = |x, level| Emitter { at: [x, 0, 0], level, colour: [255, 200, 100] };
        let c = cluster(&[e(0, 15), e(1, 15), e(2, 15), e(40, 15), e(1, 7)]);
        assert_eq!(c.iter().map(|c| c.members.len()).collect::<Vec<_>>(), vec![3, 1, 1]);
        // A different colour stays apart.
        let other = Emitter { at: [0, 1, 0], level: 15, colour: [80, 170, 255] };
        assert_eq!(cluster(&[e(0, 15), other]).len(), 2);
    }

    #[test]
    fn colours_come_from_textures() {
        let mut assets = Assets::open(&crate::assets::default_jar("26.3")).unwrap();
        let mut c = |name: &str, props: &[(&str, &str)]| {
            let st = state(name, props);
            let sh = assets.shape(&st);
            colour(&mut assets, &st, &sh)
        };
        let torch = c("torch", &[]);
        assert!(torch[0] == 255 && torch[2] < torch[1], "torch is warm: {torch:?}");
        let soul = c("soul_torch", &[]);
        assert!(soul[2] > soul[0], "soul fire is cool: {soul:?}");
        let lava = c("lava", &[("level", "0")]);
        assert!(lava[0] == 255 && lava[2] < 100, "lava is orange, not the default: {lava:?}");
    }

    #[test]
    fn brightness_scales_with_level() {
        assert!(brightness(15, 1) > brightness(7, 1));
        assert_eq!(brightness(15, 64), (25.0 * 15.0 * 2.5_f64).round() as u32);
    }
}
