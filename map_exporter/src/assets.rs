//! Block shapes and textures from the Minecraft 26.3 client jar.
//! Model rules from decompiled-26.3: Variant, BlockModelRotation, Quadrant, OctahedralGroup,
//! FaceBakery.defaultFaceUV, KeyValueCondition, BlockColors, ColorMapColorUtil.

use crate::world::BlockState;
use image::RgbaImage;
use serde_json::{Map, Value};
use std::collections::HashMap;
use std::fs::File;
use std::io::Read;
use std::path::{Path, PathBuf};

/// Hammer units per block, as STEVE_BLOCK_HU in steve_shared.h.
pub const BLOCK: i32 = 48;

/// Minecraft's Direction order.
pub const DIRS: [[i32; 3]; 6] = [[0, -1, 0], [0, 1, 0], [0, 0, -1], [0, 0, 1], [-1, 0, 0], [1, 0, 0]];
pub const DIR_NAMES: [&str; 6] = ["down", "up", "north", "south", "west", "east"];
pub const UP: usize = 1;

pub fn dir_index(v: [i32; 3]) -> usize {
    DIRS.iter().position(|d| *d == v).expect("not an axis direction")
}

/// Texture axes per face in model space, from FaceBakery.defaultFaceUV: u and v grow along these.
pub const DEFAULT_UV: [([i32; 3], [i32; 3]); 6] = [
    ([1, 0, 0], [0, 0, -1]),  // down
    ([1, 0, 0], [0, 0, 1]),   // up
    ([-1, 0, 0], [0, -1, 0]), // north
    ([1, 0, 0], [0, -1, 0]),  // south
    ([0, 0, 1], [0, -1, 0]),  // west
    ([0, 0, -1], [0, -1, 0]), // east
];

#[derive(Clone, Debug, PartialEq, Eq, Hash, PartialOrd, Ord)]
pub struct Layer {
    /// Texture path without namespace, e.g. "block/stone".
    pub tex: String,
    pub tint: Option<[u8; 3]>,
}

#[derive(Clone, Debug, PartialEq, Eq, Hash)]
pub struct Face {
    /// Bottom layer first (grass_block's tinted overlay sits on its side texture).
    pub layers: Vec<Layer>,
    pub u: [i32; 3],
    pub v: [i32; 3],
    pub cull: Option<usize>,
}

#[derive(Clone, Debug)]
pub struct Elem {
    /// Hammer units inside the block, 0..=48, Minecraft axes.
    pub from: [i32; 3],
    pub to: [i32; 3],
    pub faces: [Option<Face>; 6],
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Kind {
    Air,
    Water,
    Lava,
    Block,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Alpha {
    Opaque,
    Cutout,
    Translucent,
}

#[derive(Clone, Debug)]
pub struct Shape {
    pub kind: Kind,
    pub waterlogged: bool,
    /// Unrotated elements only. shortcut: rotated elements (crossed plants, some decorations) are dropped; upgrade to props later.
    pub elems: Vec<Elem>,
    /// One 16x16x16 element with all six faces.
    pub full: bool,
    /// `full` and every face opaque: hides its neighbours' faces and seals the map.
    pub opaque: bool,
}

impl Shape {
    fn air() -> Shape {
        Shape { kind: Kind::Air, waterlogged: false, elems: vec![], full: false, opaque: false }
    }
}

pub struct Assets {
    jar: zip::ZipArchive<File>,
    json: HashMap<String, Option<Value>>,
    textures: HashMap<String, Option<RgbaImage>>,
    grass: [u8; 3],
    foliage: [u8; 3],
}

/// The client jar the Launcher downloaded (same place as tools/extract_minecraft_assets.py looks).
pub fn default_jar(version: &str) -> PathBuf {
    let mc = if cfg!(windows) {
        PathBuf::from(std::env::var("APPDATA").unwrap_or_default()).join(".minecraft")
    } else if cfg!(target_os = "macos") {
        PathBuf::from(std::env::var("HOME").unwrap_or_default()).join("Library/Application Support/minecraft")
    } else {
        PathBuf::from(std::env::var("HOME").unwrap_or_default()).join(".minecraft")
    };
    mc.join("versions").join(version).join(format!("{version}.jar"))
}

impl Assets {
    pub fn open(jar: &Path) -> Result<Assets, String> {
        let file = File::open(jar).map_err(|e| format!("{}: {e}", jar.display()))?;
        let jar = zip::ZipArchive::new(file).map_err(|e| format!("{}: {e}", jar.display()))?;
        let mut a = Assets { jar, json: HashMap::new(), textures: HashMap::new(), grass: [255; 3], foliage: [255; 3] };
        // Fixed plains biome (temperature 0.8, downfall 0.4). shortcut: no per-biome tint; upgrade by reading biomes per column.
        a.grass = a.colormap("colormap/grass").unwrap_or([0x91, 0xBD, 0x59]);
        a.foliage = a.colormap("colormap/foliage").unwrap_or([0x77, 0xAB, 0x2F]);
        Ok(a)
    }

    fn read(&mut self, path: &str) -> Option<Vec<u8>> {
        let mut f = self.jar.by_name(path).ok()?;
        let mut buf = Vec::new();
        f.read_to_end(&mut buf).ok()?;
        Some(buf)
    }

    fn json(&mut self, path: &str) -> Option<Value> {
        if !self.json.contains_key(path) {
            let v = self.read(path).and_then(|b| serde_json::from_slice(&b).ok());
            self.json.insert(path.to_string(), v);
        }
        self.json[path].clone()
    }

    /// The first animation frame of a texture ("block/stone"), cropped square.
    pub fn texture(&mut self, tex: &str) -> Option<&RgbaImage> {
        if !self.textures.contains_key(tex) {
            let img = self
                .read(&format!("assets/minecraft/textures/{tex}.png"))
                .and_then(|b| image::load_from_memory(&b).ok())
                .map(|i| {
                    let i = i.to_rgba8();
                    let w = i.width();
                    if i.height() > w { image::imageops::crop_imm(&i, 0, 0, w, w).to_image() } else { i }
                });
            self.textures.insert(tex.to_string(), img);
        }
        self.textures[tex].as_ref()
    }

    pub fn alpha(&mut self, tex: &str) -> Alpha {
        self.texture(tex).map_or(Alpha::Opaque, crate::materials::alpha_class)
    }

    fn colormap(&mut self, tex: &str) -> Option<[u8; 3]> {
        let (temp, mut rain) = (0.8f64, 0.4f64);
        rain *= temp;
        let x = ((1.0 - temp) * 255.0) as u32;
        let y = ((1.0 - rain) * 255.0) as u32;
        let img = self.texture(tex)?;
        let p = img.get_pixel_checked(x, y)?;
        Some([p[0], p[1], p[2]])
    }

    fn tint_for(&self, block: &str) -> Option<[u8; 3]> {
        let rgb = |c: u32| Some([(c >> 16) as u8, (c >> 8) as u8, c as u8]);
        match block {
            "grass_block" | "short_grass" | "tall_grass" | "fern" | "large_fern" | "bush" | "potted_fern" | "sugar_cane"
            | "pink_petals" | "wildflowers" => Some(self.grass),
            "oak_leaves" | "jungle_leaves" | "acacia_leaves" | "dark_oak_leaves" | "vine" | "mangrove_leaves" => Some(self.foliage),
            "spruce_leaves" => rgb(0x619961),
            "birch_leaves" => rgb(0x80A755),
            "lily_pad" => rgb(0x71C35C),
            "water" | "bubble_column" | "water_cauldron" => rgb(0x3F76E4),
            _ => None,
        }
    }

    pub fn shape(&mut self, state: &BlockState) -> Shape {
        let waterlogged = state.prop("waterlogged") == Some("true")
            || matches!(state.name.as_str(), "bubble_column" | "kelp" | "kelp_plant" | "seagrass" | "tall_seagrass");
        match state.name.as_str() {
            "air" => return Shape::air(),
            "water" => return Shape { kind: Kind::Water, ..Shape::air() },
            "lava" => return Shape { kind: Kind::Lava, ..Shape::air() },
            _ => {}
        }
        let mut elems: Vec<Elem> = Vec::new();
        for (model, rot, uvlock) in self.models_for(state) {
            for e in self.model_elements(&model, &state.name) {
                let e = rotate_elem(e, rot, uvlock);
                // Same box as an earlier element: composite its faces on top (grass_block's overlay).
                if let Some(base) = elems.iter_mut().find(|b| b.from == e.from && b.to == e.to) {
                    for (bf, ef) in base.faces.iter_mut().zip(e.faces) {
                        match (bf.as_mut(), ef) {
                            (Some(b), Some(f)) => b.layers.extend(f.layers),
                            (None, Some(f)) => *bf = Some(f),
                            _ => {}
                        }
                    }
                } else {
                    elems.push(e);
                }
            }
        }
        let full = elems.len() == 1 && elems[0].from == [0; 3] && elems[0].to == [BLOCK; 3] && elems[0].faces.iter().all(Option::is_some);
        let opaque = full
            && elems[0].faces.clone().iter().flatten().all(|f| self.alpha(&f.layers[0].tex) == Alpha::Opaque);
        Shape { kind: if elems.is_empty() { Kind::Air } else { Kind::Block }, waterlogged, elems, full, opaque }
    }

    /// (model id, [x, y, z] quarter turns, uvlock) for each model the state uses.
    fn models_for(&mut self, state: &BlockState) -> Vec<(String, [i32; 3], bool)> {
        let Some(def) = self.json(&format!("assets/minecraft/blockstates/{}.json", state.name)) else { return vec![] };
        let pick = |v: &Value| -> Option<(String, [i32; 3], bool)> {
            let v = if let Some(a) = v.as_array() { a.first()? } else { v }; // weighted list: the first
            let q = |k: &str| (v.get(k).and_then(Value::as_i64).unwrap_or(0) / 90) as i32;
            Some((v.get("model")?.as_str()?.to_string(), [q("x"), q("y"), q("z")], v.get("uvlock").and_then(Value::as_bool).unwrap_or(false)))
        };
        if let Some(variants) = def.get("variants").and_then(Value::as_object) {
            for (key, v) in variants {
                let matches = key.is_empty()
                    || key.split(',').all(|kv| kv.split_once('=').is_some_and(|(k, want)| state.prop(k) == Some(want)));
                if matches {
                    return pick(v).into_iter().collect();
                }
            }
            return vec![];
        }
        let mut out = vec![];
        for part in def.get("multipart").and_then(Value::as_array).into_iter().flatten() {
            if part.get("when").map_or(true, |w| condition(w, state)) {
                out.extend(part.get("apply").and_then(pick));
            }
        }
        out
    }

    /// The model's elements with textures resolved, before blockstate rotation.
    fn model_elements(&mut self, model: &str, block: &str) -> Vec<Elem> {
        let mut chain = vec![];
        let mut id = model.to_string();
        while chain.len() < 16 {
            let path = id.strip_prefix("minecraft:").unwrap_or(&id).to_string();
            let Some(m) = self.json(&format!("assets/minecraft/models/{path}.json")) else { break };
            let parent = m.get("parent").and_then(Value::as_str).map(str::to_string);
            chain.push(m);
            match parent {
                Some(p) => id = p,
                None => break,
            }
        }
        let mut textures: Map<String, Value> = Map::new();
        for m in chain.iter().rev() {
            if let Some(t) = m.get("textures").and_then(Value::as_object) {
                textures.extend(t.clone());
            }
        }
        let Some(elements) = chain.iter().find_map(|m| m.get("elements").and_then(Value::as_array)) else { return vec![] };
        let tint = self.tint_for(block);
        let mut out = vec![];
        for e in elements {
            if is_rotated(e) {
                continue;
            }
            let pos = |k: &str| -> Option<[i32; 3]> {
                let a = e.get(k)?.as_array()?;
                Some([0, 1, 2].map(|i| (a.get(i).and_then(Value::as_f64).unwrap_or(0.0) * 3.0).round() as i32))
            };
            let (Some(from), Some(to)) = (pos("from"), pos("to")) else { continue };
            let mut faces: [Option<Face>; 6] = Default::default();
            for (d, name) in DIR_NAMES.iter().enumerate() {
                let Some(f) = e.get("faces").and_then(|fs| fs.get(name)) else { continue };
                let Some(tex) = f.get("texture").and_then(Value::as_str).and_then(|t| resolve_texture(t, &textures)) else { continue };
                let tinted = f.get("tintindex").and_then(Value::as_i64).is_some_and(|i| i >= 0);
                let cull = f.get("cullface").and_then(Value::as_str).and_then(|c| DIR_NAMES.iter().position(|n| *n == c));
                let (u, v) = DEFAULT_UV[d];
                faces[d] = Some(Face { layers: vec![Layer { tex, tint: if tinted { tint } else { None } }], u, v, cull });
            }
            out.push(Elem { from, to, faces });
        }
        out
    }
}

fn is_rotated(e: &Value) -> bool {
    let Some(r) = e.get("rotation") else { return false };
    ["angle", "x", "y", "z"].iter().any(|k| r.get(k).and_then(Value::as_f64).is_some_and(|a| a != 0.0))
}

fn resolve_texture(t: &str, textures: &Map<String, Value>) -> Option<String> {
    let mut t = t.to_string();
    for _ in 0..16 {
        match t.strip_prefix('#') {
            // 26.x lets a texture be {"sprite": ..., "force_translucent": ...} (glass, ice).
            Some(key) => {
                let v = textures.get(key)?;
                t = v.as_str().or_else(|| v.get("sprite")?.as_str())?.to_string()
            }
            None => return Some(t.strip_prefix("minecraft:").unwrap_or(&t).to_string()),
        }
    }
    None
}

/// KeyValueCondition / CombinedCondition.
fn condition(w: &Value, state: &BlockState) -> bool {
    let Some(obj) = w.as_object() else { return false };
    if let Some(list) = obj.get("OR").and_then(Value::as_array) {
        return list.iter().any(|c| condition(c, state));
    }
    if let Some(list) = obj.get("AND").and_then(Value::as_array) {
        return list.iter().all(|c| condition(c, state));
    }
    obj.iter().all(|(k, v)| {
        let want = match v {
            Value::String(s) => s.clone(),
            other => other.to_string(),
        };
        let have = state.prop(k).unwrap_or("");
        want.split('|').any(|term| match term.strip_prefix('!') {
            Some(t) => have != t,
            None => have == term,
        })
    })
}

/// One BLOCK_ROT_*_90 quarter turn about each axis (OctahedralGroup ROT_90_*_NEG).
fn rot_x(v: [i32; 3]) -> [i32; 3] {
    [v[0], v[2], -v[1]]
}
fn rot_y(v: [i32; 3]) -> [i32; 3] {
    [-v[2], v[1], v[0]]
}
fn rot_z(v: [i32; 3]) -> [i32; 3] {
    [v[1], -v[0], v[2]]
}

/// Quadrant.fromXYZAngles: x first, then y, then z.
pub fn rotate(mut v: [i32; 3], q: [i32; 3]) -> [i32; 3] {
    for _ in 0..q[0].rem_euclid(4) {
        v = rot_x(v);
    }
    for _ in 0..q[1].rem_euclid(4) {
        v = rot_y(v);
    }
    for _ in 0..q[2].rem_euclid(4) {
        v = rot_z(v);
    }
    v
}

fn rotate_elem(e: Elem, q: [i32; 3], uvlock: bool) -> Elem {
    if q == [0; 3] {
        return e;
    }
    let h = BLOCK / 2;
    // Rotate about the block centre in doubled coordinates so the centre is an integer.
    let corner = |p: [i32; 3]| {
        let r = rotate(p.map(|c| 2 * c - 2 * h), q);
        r.map(|c| (c + 2 * h) / 2)
    };
    let (a, b) = (corner(e.from), corner(e.to));
    let mut faces: [Option<Face>; 6] = Default::default();
    for (d, f) in e.faces.into_iter().enumerate() {
        let Some(mut f) = f else { continue };
        let nd = dir_index(rotate(DIRS[d], q));
        if uvlock {
            (f.u, f.v) = DEFAULT_UV[nd];
        } else {
            f.u = rotate(f.u, q);
            f.v = rotate(f.v, q);
        }
        f.cull = f.cull.map(|c| dir_index(rotate(DIRS[c], q)));
        faces[nd] = Some(f);
    }
    Elem { from: [0, 1, 2].map(|i| a[i].min(b[i])), to: [0, 1, 2].map(|i| a[i].max(b[i])), faces }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::collections::BTreeMap;

    fn st(name: &str, props: &[(&str, &str)]) -> BlockState {
        BlockState { name: name.into(), props: props.iter().map(|(k, v)| (k.to_string(), v.to_string())).collect::<BTreeMap<_, _>>() }
    }

    #[test]
    fn quarter_turns() {
        // y=90 turns a north-facing model east; x=90 turns its top to the north.
        assert_eq!(rotate([0, 0, -1], [0, 1, 0]), [1, 0, 0]);
        assert_eq!(rotate([0, 1, 0], [1, 0, 0]), [0, 0, -1]);
        assert_eq!(rotate([0, 1, 0], [1, 1, 0]), [1, 0, 0]);
    }

    #[test]
    fn multipart_terms() {
        let s = st("x", &[("north", "true"), ("east", "low")]);
        assert!(condition(&serde_json::json!({"north": "true"}), &s));
        assert!(condition(&serde_json::json!({"east": "low|tall"}), &s));
        assert!(!condition(&serde_json::json!({"east": "!low"}), &s));
        assert!(condition(&serde_json::json!({"OR": [{"north": "false"}, {"east": "low"}]}), &s));
    }

    fn jar() -> Option<Assets> {
        let p = default_jar("26.3");
        p.exists().then(|| Assets::open(&p).unwrap())
    }

    /// Needs the 26.3 client jar; skipped without it.
    #[test]
    fn real_models() {
        let Some(mut a) = jar() else { return };
        let stone = a.shape(&st("stone", &[]));
        assert!(stone.full && stone.opaque);
        assert_eq!(stone.elems[0].faces[UP].as_ref().unwrap().layers[0].tex, "block/stone");

        // A log lying along x shows its end texture east and west.
        let log = a.shape(&st("oak_log", &[("axis", "x")]));
        let tex = |d: usize| log.elems[0].faces[d].as_ref().unwrap().layers[0].tex.clone();
        assert_eq!(tex(5), "block/oak_log_top");
        assert_eq!(tex(4), "block/oak_log_top");
        assert_eq!(tex(UP), "block/oak_log");

        // Grass: tinted overlay composited onto the side.
        let grass = a.shape(&st("grass_block", &[("snowy", "false")]));
        let side = grass.elems[0].faces[2].as_ref().unwrap();
        assert_eq!(side.layers.len(), 2);
        assert!(side.layers[1].tint.is_some());

        // Bottom stairs facing east: the high half is on the east side.
        let stairs = a.shape(&st("oak_stairs", &[("facing", "east"), ("half", "bottom"), ("shape", "straight"), ("waterlogged", "false")]));
        assert!(stairs.elems.iter().any(|e| e.from == [24, 24, 0] && e.to == [48, 48, 48]));

        let leaves = a.shape(&st("oak_leaves", &[("distance", "1"), ("persistent", "false"), ("waterlogged", "false")]));
        assert!(leaves.full && !leaves.opaque);
        assert_eq!(a.shape(&st("water", &[("level", "0")])).kind, Kind::Water);
    }

    #[test]
    fn glass_is_a_full_block_that_hides_nothing() {
        let Some(mut a) = jar() else { return };
        for name in ["glass", "tinted_glass", "white_stained_glass", "ice"] {
            let g = a.shape(&st(name, &[]));
            assert!(g.full && !g.opaque, "{name}: full {} opaque {}", g.full, g.opaque);
        }
    }
}
