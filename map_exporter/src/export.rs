//! Builds the VMF: the playable box as brushes on the Crafter's grid, a 1/16 3D skybox of the
//! terrain around it, water, lava and stair/slab ramps.

use crate::assets::{Assets, Kind, Layer, Shape, BLOCK, DEFAULT_UV, DIRS, UP};
use crate::light;
use crate::materials::{self, Materials, Shader, NODRAW, PLAYERCLIP, SKYBOX, TRIGGER, WATER};
use crate::props::{self, Quad};
use crate::vmf::{dot, Entity, Side, Solid, Vmf, V3};
use crate::world::{BlockState, StateId, World, AIR};
use std::collections::{BTreeMap, HashMap, HashSet};
use std::path::PathBuf;

/// MAX_COORD_INTEGER in worldsize.h.
const MAX_COORD: i64 = 16384;
/// bspfile.h limits.
const MAX_BRUSHES: usize = 8192;
const MAX_BRUSHSIDES: usize = 65536;
const MAX_TEXDATA: usize = 2048;
/// Boxes at least this many blocks on every side stay world brushes (they block vis); smaller ones are func_detail.
const OCCLUDER: i32 = 4;
/// The 3D skybox's scale (sky_camera "scale").
const SKY_SCALE: i64 = 16;

#[derive(Clone, Debug)]
pub struct Settings {
    pub world: PathBuf,
    pub jar: PathBuf,
    /// Mod or game folder: the VMF goes in mapsrc/, materials in materials/.
    pub out: PathBuf,
    pub name: String,
    /// Playable box corners, Minecraft block coordinates, inclusive, any order.
    pub a: [i32; 3],
    pub b: [i32; 3],
    /// Chunks of terrain around the box in the 3D skybox; 0 for none.
    pub skybox_chunks: i32,
    pub strip_steve_blocks: bool,
    /// light_environment: degrees below the horizon and compass yaw.
    pub sun_pitch: f64,
    pub sun_yaw: f64,
    /// Panorama face size in pixels (a power of two); 0 keeps TF2's sky_tf2_04.
    pub panorama: u32,
    /// Chunks of terrain beyond the 3D skybox drawn into the panorama.
    pub panorama_chunks: i32,
    /// In the background (3D skybox and panorama), terrain below this height is drawn only where it is open to the sky.
    pub cull_below: i32,
    /// Minecraft's glowing blocks (torches, lava, glowstone...) become Source `light` entities.
    pub emit_lights: bool,
    /// Time of day in ticks (6000 is noon, 18000 midnight), which sets the sky and the sun's light.
    pub time: f32,
    /// 0 full moon, then waning to 4 new moon and waxing back.
    pub moon_phase: usize,
    pub clouds: bool,
    /// Use `sun_pitch`/`sun_yaw` for the light instead of the time of day.
    pub sun_manual: bool,
    /// Under cover (caves, hillsides), turn andesite, diorite, granite, tuff, gravel and ores into stone (deepslate
    /// ones into deepslate): fewer, bigger brushes for the price of plainer cave walls.
    pub simplify_underground: bool,
    /// Deep water volumes run through the lake and sea beds (fewer, bigger brushes). Opt-in only: in the compiled map it
    /// hides about half the stone and dirt faces around water.
    pub simplify_water: bool,
    /// The 3D skybox's water is TF2 water brushes at 1/16 scale instead of prop quads. They count against VBSP's
    /// brush limit, so the over-budget fallback turns this off first.
    pub sky_water: bool,
}

#[derive(Default, Debug)]
pub struct Report {
    /// Blocks the Crafter can place, by type, with their positions.
    pub steve_blocks: BTreeMap<&'static str, Vec<[i32; 3]>>,
    pub brushes: usize,
    pub sides: usize,
    pub materials: usize,
    pub warnings: Vec<String>,
    pub vmf_path: PathBuf,
}

/// The blocks steve_core's BlockType can place (wool, TNT, rail, ladder) plus fire from flint and steel.
pub fn steve_block(name: &str) -> Option<&'static str> {
    if name.ends_with("_wool") {
        return Some("wool");
    }
    match name {
        "tnt" => Some("tnt"),
        "rail" => Some("rail"),
        "ladder" => Some("ladder"),
        "fire" => Some("fire"),
        _ => None,
    }
}

/// A box of block states loaded from the world.
struct Grid {
    min: [i32; 3],
    size: [i32; 3],
    cells: Vec<StateId>,
}

impl Grid {
    fn load(world: &mut World, min: [i32; 3], max: [i32; 3]) -> Grid {
        let size = [0, 1, 2].map(|i| max[i] - min[i] + 1);
        let mut cells = Vec::with_capacity((size[0] * size[1] * size[2]) as usize);
        for y in min[1]..=max[1] {
            for z in min[2]..=max[2] {
                for x in min[0]..=max[0] {
                    cells.push(world.get(x, y, z));
                }
            }
        }
        Grid { min, size, cells }
    }

    /// Index of a position relative to `min`.
    fn idx(&self, p: [i32; 3]) -> Option<usize> {
        if (0..3).all(|i| p[i] >= 0 && p[i] < self.size[i]) {
            Some(((p[1] * self.size[2] + p[2]) * self.size[0] + p[0]) as usize)
        } else {
            None
        }
    }

    fn get(&self, p: [i32; 3]) -> Option<StateId> {
        self.idx(p).map(|i| self.cells[i])
    }
}

fn add(p: [i32; 3], d: [i32; 3]) -> [i32; 3] {
    [p[0] + d[0], p[1] + d[1], p[2] + d[2]]
}

/// Minecraft block-unit space (48 per block, i64) to Source: (x, -z, y), shifted by whole blocks, scaled.
#[derive(Clone, Copy)]
struct Xform {
    origin: [i64; 3],
    div: f64,
    add: V3,
}

impl Xform {
    fn pt(&self, p: [i64; 3]) -> V3 {
        let d = [0, 1, 2].map(|i| (p[i] - self.origin[i]) as f64 / self.div);
        [d[0] + self.add[0], -d[2] + self.add[1], d[1] + self.add[2]]
    }
}

fn axis(v: [i32; 3]) -> V3 {
    [v[0] as f64, -(v[2] as f64), v[1] as f64]
}

#[derive(Clone, PartialEq, Eq, Hash, Debug)]
struct FaceMat {
    mat: String,
    u: [i32; 3],
    v: [i32; 3],
    width: u32,
}

fn nodraw_face(d: usize) -> FaceMat {
    tool_face(NODRAW, d)
}

fn tool_face(mat: &str, d: usize) -> FaceMat {
    FaceMat { mat: mat.into(), u: DEFAULT_UV[d].0, v: DEFAULT_UV[d].1, width: 16 }
}

fn side(x: &Xform, pts: [[i64; 3]; 3], f: &FaceMat) -> Side {
    Side {
        pts: pts.map(|p| x.pt(p)),
        material: f.mat.clone(),
        u: axis(f.u),
        v: axis(f.v),
        scale: BLOCK as f64 / x.div / f.width as f64,
    }
}

/// Axis-aligned box in block units; faces in Direction order.
fn box_solid(x: &Xform, min: [i64; 3], max: [i64; 3], faces: &[FaceMat; 6]) -> Solid {
    let mut sides = Vec::with_capacity(6);
    for (d, f) in faces.iter().enumerate() {
        let a = DIRS[d].iter().position(|c| *c != 0).unwrap();
        let fixed = if DIRS[d][a] > 0 { max[a] } else { min[a] };
        let (b, c) = ((a + 1) % 3, (a + 2) % 3);
        let mk = |bv: i64, cv: i64| {
            let mut p = [0i64; 3];
            p[a] = fixed;
            p[b] = bv;
            p[c] = cv;
            p
        };
        sides.push(side(x, [mk(min[b], min[c]), mk(max[b], min[c]), mk(min[b], max[c])], f));
    }
    let (a, b) = (x.pt(min), x.pt(max));
    Solid::new(sides, [0, 1, 2].map(|i| (a[i] + b[i]) / 2.0))
}

/// Playerclip wedge filling `min..max`, rising from the bottom to the top toward horizontal direction `dir`.
fn wedge_solid(x: &Xform, min: [i64; 3], max: [i64; 3], dir: usize) -> Solid {
    let a = if DIRS[dir][0] != 0 { 0 } else { 2 };
    let b = 2 - a;
    let (high, low) = if DIRS[dir][a] > 0 { (max[a], min[a]) } else { (min[a], max[a]) };
    let mk = |av: i64, bv: i64, y: i64| {
        let mut p = [0i64; 3];
        p[a] = av;
        p[b] = bv;
        p[1] = y;
        p
    };
    let (lo, hi) = (min[1], max[1]);
    let bl0 = mk(low, min[b], lo);
    let bl1 = mk(low, max[b], lo);
    let bh0 = mk(high, min[b], lo);
    let bh1 = mk(high, max[b], lo);
    let th0 = mk(high, min[b], hi);
    let th1 = mk(high, max[b], hi);
    let unit = |i: usize| {
        let mut v = [0; 3];
        v[i] = 1;
        v
    };
    let face = |u: [i32; 3], v: [i32; 3]| FaceMat { mat: PLAYERCLIP.into(), u, v, width: 16 };
    let down = [0, -1, 0];
    let sides = vec![
        side(x, [bl0, bl1, bh0], &face(unit(a), unit(b))),
        side(x, [bh0, bh1, th0], &face(unit(b), down)),
        side(x, [bl0, bl1, th0], &face(unit(b), down)),
        side(x, [bl0, bh0, th0], &face(unit(a), down)),
        side(x, [bl1, bh1, th1], &face(unit(a), down)),
    ];
    let pts = [bl0, bl1, bh0, bh1, th0, th1].map(|p| x.pt(p));
    let inside = [0, 1, 2].map(|i| pts.iter().map(|p| p[i]).sum::<f64>() / 6.0);
    Solid::new(sides, inside)
}

/// Prop quads grouped by 32x32-block tile: (model origin, quads).
type Tiles = BTreeMap<(i32, i32), (V3, Vec<Quad>)>;
const TILE: i32 = 32;

/// A merged box's shown faces as prop quads, filed under the tile holding its corner.
fn box_quads(tiles: &mut Tiles, r: &Region, x: &Xform, lo: [i32; 3], hi: [i32; 3], faces: &[FaceMat; 6], mats: &mut Materials) {
    let abs = add(lo, r.grid.min);
    let key = (abs[0].div_euclid(TILE), abs[2].div_euclid(TILE));
    let corner = [key.0 * TILE, r.grid.min[1], key.1 * TILE].map(|c| c as i64 * BLOCK as i64);
    let tile = tiles.entry(key).or_insert_with(|| (x.pt(corner), vec![]));
    let (min, max) = (cell_units(r, lo), cell_units(r, hi));
    let tex_repeat = BLOCK as f64 / x.div;
    for (d, f) in faces.iter().enumerate() {
        if f.mat == NODRAW {
            continue;
        }
        mats.mark_prop(&f.mat);
        let a = DIRS[d].iter().position(|c| *c != 0).unwrap();
        let (b, c) = ((a + 1) % 3, (a + 2) % 3);
        let fixed = if DIRS[d][a] > 0 { max[a] } else { min[a] };
        let pts = [(min[b], min[c]), (max[b], min[c]), (max[b], max[c]), (min[b], max[c])].map(|(bv, cv)| {
            let mut p = [0i64; 3];
            p[a] = fixed;
            p[b] = bv;
            p[c] = cv;
            x.pt(p)
        });
        let uv = pts.map(|p| [dot(p, axis(f.u)) / tex_repeat, dot(p, axis(f.v)) / tex_repeat]);
        tile.1.push(Quad { mat: f.mat.clone(), pts, uv }.facing(axis(DIRS[d])));
    }
}

/// Greedy box merge over a key grid (0 = empty): grows along x, then z, then y.
/// Returns (min, max exclusive, key) in grid coordinates.
fn greedy(size: [i32; 3], key: &[u32]) -> Vec<([i32; 3], [i32; 3], u32)> {
    let at = |x: i32, y: i32, z: i32| ((y * size[2] + z) * size[0] + x) as usize;
    let mut used = vec![false; key.len()];
    let mut out = vec![];
    for y in 0..size[1] {
        for z in 0..size[2] {
            for x in 0..size[0] {
                let k = key[at(x, y, z)];
                if k == 0 || used[at(x, y, z)] {
                    continue;
                }
                let free = |x: i32, y: i32, z: i32, used: &Vec<bool>| key[at(x, y, z)] == k && !used[at(x, y, z)];
                let mut x1 = x + 1;
                while x1 < size[0] && free(x1, y, z, &used) {
                    x1 += 1;
                }
                let mut z1 = z + 1;
                while z1 < size[2] && (x..x1).all(|xx| free(xx, y, z1, &used)) {
                    z1 += 1;
                }
                let mut y1 = y + 1;
                while y1 < size[1] && (z..z1).all(|zz| (x..x1).all(|xx| free(xx, y1, zz, &used))) {
                    y1 += 1;
                }
                for yy in y..y1 {
                    for zz in z..z1 {
                        for xx in x..x1 {
                            used[at(xx, yy, zz)] = true;
                        }
                    }
                }
                out.push(([x, y, z], [x1, y1, z1], k));
            }
        }
    }
    out
}

/// Cells on the `d` face of a merged box (grid coordinates).
fn face_cells(min: [i32; 3], max: [i32; 3], d: usize) -> impl Iterator<Item = [i32; 3]> {
    let a = DIRS[d].iter().position(|c| *c != 0).unwrap();
    let fixed = if DIRS[d][a] > 0 { max[a] - 1 } else { min[a] };
    let (mut lo, mut hi) = (min, max);
    lo[a] = fixed;
    hi[a] = fixed + 1;
    (lo[1]..hi[1]).flat_map(move |y| (lo[2]..hi[2]).flat_map(move |z| (lo[0]..hi[0]).map(move |x| [x, y, z])))
}

/// Grid of Minecraft cells with their shapes, plus key interning for the greedy merge.
struct Region<'a> {
    grid: Grid,
    shapes: &'a [Shape],
    states: &'a [BlockState],
}

impl Region<'_> {
    fn shape(&self, p: [i32; 3]) -> Option<&Shape> {
        self.grid.get(p).map(|id| &self.shapes[id as usize])
    }
    fn state(&self, p: [i32; 3]) -> Option<&BlockState> {
        self.grid.get(p).map(|id| &self.states[id as usize])
    }
    fn water(&self, p: [i32; 3]) -> bool {
        self.shape(p).is_some_and(|s| s.kind == Kind::Water || s.waterlogged)
    }
    fn lava(&self, p: [i32; 3]) -> bool {
        self.shape(p).is_some_and(|s| s.kind == Kind::Lava)
    }
    /// Shapes in Minecraft collide where they have elements; plants were dropped with their rotated elements.
    fn air_like(&self, p: [i32; 3]) -> bool {
        self.shape(p).is_some_and(|s| s.elems.is_empty())
    }
    fn bottom_slab(&self, p: [i32; 3]) -> bool {
        self.state(p).is_some_and(|s| s.name.ends_with("_slab") && s.prop("type") == Some("bottom"))
    }
    /// Collision reaching the top of the cell, so its top is a floor.
    fn top_solid(&self, p: [i32; 3]) -> bool {
        let (Some(sh), Some(st)) = (self.shape(p), self.state(p)) else { return false };
        sh.full
            || (st.name.ends_with("_slab") && matches!(st.prop("type"), Some("top" | "double")))
            || (st.name.ends_with("_stairs") && st.prop("half") == Some("top"))
    }
}

/// VBSP stops at 8192 brushes; over this, the export is redone with `simplify_underground`.
const BRUSH_BUDGET: usize = 8150;

pub fn export(s: &Settings, progress: &dyn Fn(&str)) -> Result<Report, String> {
    // The map without the skybox's water brushes; they take whatever brush budget is left.
    let mut s = s.clone();
    let mut base = export_once(&s, progress, 0)?;
    let mut note = None;
    if base.brushes > BRUSH_BUDGET && !s.simplify_underground {
        progress(&format!("{} brushes is too many for VBSP; redoing with plain stone underground", base.brushes));
        s.simplify_underground = true;
        let r2 = export_once(&s, progress, 0)?;
        note = Some(format!("{} brushes at full detail; used simplify-underground ({} brushes)", base.brushes, r2.brushes));
        base = r2;
    }
    let mut r = base;
    if s.sky_water && r.brushes < BRUSH_BUDGET {
        progress("Adding TF2 water to the 3D skybox");
        let spare = BRUSH_BUDGET - r.brushes;
        let full = export_once(&s, progress, spare)?;
        if full.brushes > r.brushes {
            r = full;
            r.warnings.push("the skybox's largest water patches are TF2 water; the rest, to stay under the brush limit, are props".to_string());
        }
    }
    r.warnings.extend(note);
    if r.brushes > 8192 {
        r.warnings.push("still over VBSP's 8192 brush limit: export a smaller box".into());
    }
    Ok(r)
}

/// `sky_water_brushes`: how many of the skybox's water patches may be TF2 water brushes (the largest go first).
fn export_once(s: &Settings, progress: &dyn Fn(&str), sky_water_brushes: usize) -> Result<Report, String> {
    let min = [0, 1, 2].map(|i| s.a[i].min(s.b[i]));
    let max = [0, 1, 2].map(|i| s.a[i].max(s.b[i]));
    let mut report = Report::default();

    // Whole-block origin at the box's centre so cell (x, y, z) lands on the Crafter's grid.
    let o = [0, 1, 2].map(|i| (min[i] + max[i] + 1).div_euclid(2));
    let origin = o.map(|c| c as i64 * BLOCK as i64);
    for i in 0..3 {
        let lo = (min[i] - 1 - o[i]) as i64 * BLOCK as i64;
        let hi = (max[i] + 2 - o[i]) as i64 * BLOCK as i64;
        if lo < -MAX_COORD || hi > MAX_COORD {
            return Err(format!(
                "the playable box is too big: {} blocks along {}; Source maps are at most {} blocks across",
                max[i] - min[i] + 1,
                ["x", "y", "z"][i],
                2 * MAX_COORD / BLOCK as i64 - 2
            ));
        }
    }

    progress("Reading the world");
    let mut world = World::open(&s.world).map_err(|e| e.to_string())?;
    let mut assets = Assets::open(&s.jar)?;
    let mut main = Grid::load(&mut world, min, max);

    let water_id = world.intern("water", BTreeMap::from([("level".to_string(), "0".to_string())]));
    for (i, id) in main.cells.iter_mut().enumerate() {
        let st = &world.states[*id as usize];
        if let Some(kind) = steve_block(&st.name) {
            let i = i as i32;
            let p = [i % main.size[0], i / (main.size[0] * main.size[2]), (i / main.size[0]) % main.size[2]];
            report.steve_blocks.entry(kind).or_default().push(add(p, min));
            if s.strip_steve_blocks {
                *id = if st.prop("waterlogged") == Some("true") { water_id } else { AIR };
            }
        }
    }

    if s.simplify_underground {
        let stone = world.intern("stone", BTreeMap::new());
        let deepslate = world.intern("deepslate", BTreeMap::from([("axis".to_string(), "y".to_string())]));
        let plain = |name: &str| -> Option<StateId> {
            let n = name.strip_prefix("deepslate_").unwrap_or(name);
            let common = matches!(n, "andesite" | "diorite" | "granite" | "tuff" | "gravel") || n.ends_with("_ore");
            common.then(|| if name.starts_with("deepslate_") { deepslate } else { stone })
        };
        for z in 0..main.size[2] {
            for x in 0..main.size[0] {
                let mut covered = false;
                for y in (0..main.size[1]).rev() {
                    let i = main.idx([x, y, z]).unwrap();
                    let name = &world.states[main.cells[i] as usize].name;
                    if covered {
                        if let Some(id) = plain(name) {
                            main.cells[i] = id;
                        }
                    }
                    covered |= name.ends_with("stone") || name.contains("dirt") || name.contains("grass_block") || name == "deepslate" || name.contains("log") || name.contains("planks");
                }
            }
        }
    }

    let sky = (s.skybox_chunks > 0).then(|| {
        progress("Reading the skybox terrain");
        let r = s.skybox_chunks * 16;
        Grid::load(&mut world, [min[0] - r, (min[1] - 16).max(-64), min[2] - r], [max[0] + r, 319, max[2] + r])
    });

    progress("Building brushes");
    let stone = world.intern("stone", BTreeMap::new());
    let shapes: Vec<Shape> = world.states.iter().map(|st| assets.shape(st)).collect();
    // Caves no one can reach from the surface are never seen: fill them so they cost no brushes.
    // shortcut: a box whose whole top layer is solid (an underground map) comes out empty; flood from a marker then.
    let open = reachable_from_top(&main, |p| shapes[main.get(p).unwrap() as usize].opaque);
    for (id, open) in main.cells.iter_mut().zip(open) {
        if !open && !shapes[*id as usize].opaque {
            *id = stone;
        }
    }
    let mut mats = Materials::default();
    let mut vmf = Vmf::default();
    let mut detail = Entity::new("func_detail", &[]);

    let x_main = Xform { origin, div: 1.0, add: [0.0; 3] };
    let main = Region { grid: main, shapes: &shapes, states: &world.states };
    let mut leaf_tiles = Tiles::new();
    build_cubes(&main, &x_main, &mut assets, &mut mats, &mut vmf.world, &mut detail.solids, &mut leaf_tiles);
    let mut prop_groups = vec![("leaves", leaf_tiles)];
    build_partials(&main, &x_main, &mut assets, &mut mats, &mut detail.solids);
    build_fluids(&main, &x_main, &mut assets, &mut mats, &mut vmf, s.simplify_water);
    build_ramps(&main, &x_main, &mut detail.solids);
    let light_warning = if s.emit_lights {
        progress("Placing lights");
        let (lights, warning) = build_lights(&main, &x_main, &mut assets);
        vmf.entities.extend(lights);
        warning
    } else {
        None
    };
    let spawns = build_spawns(&main, &x_main);
    if spawns.is_empty() {
        report.warnings.push("no flat open ground near the box's centre for player spawns: add info_player_teamspawn in Hammer".into());
    }
    vmf.entities.extend(spawns);
    let (lo, hi) = (min.map(|c| c as i64 * BLOCK as i64), max.map(|c| (c + 1) as i64 * BLOCK as i64));
    shell(&x_main, lo, hi, BLOCK as i64, &mut vmf.world);

    if let Some(grid) = sky {
        let sky_min_y = grid.min[1];
        let sky_max = add(grid.min, add(grid.size, [-1; 3]));
        // The miniature sits at the bottom of the map; its copy of the map origin is the sky_camera.
        let ground = (o[1] - sky_min_y) as f64 * BLOCK as f64 / SKY_SCALE as f64;
        let sky_origin = [0.0, 0.0, -(MAX_COORD as f64) + 256.0 + ground];
        let x_sky = Xform { origin, div: SKY_SCALE as f64, add: sky_origin };
        let top = x_sky.pt([0, (sky_max[1] + 1) as i64 * BLOCK as i64, 0])[2] + 16.0;
        let main_bottom = x_main.pt([0, (min[1] - 1) as i64 * BLOCK as i64, 0])[2];
        if top + 64.0 > main_bottom {
            return Err("the 3D skybox would overlap the playable box: make the box shorter or move it up".into());
        }
        let region = Region { grid, shapes: &shapes, states: &world.states };
        let mut sky_tiles = Tiles::new();
        build_sky(&region, (min, max), s.cull_below, &x_sky, &mut assets, &mut mats, &mut sky_tiles, (sky_water_brushes > 0).then_some((&mut vmf.world, sky_water_brushes)));
        prop_groups.push(("sky", sky_tiles));
        let (lo, hi) = (
            region.grid.min.map(|c| c as i64 * BLOCK as i64),
            sky_max.map(|c| (c + 1) as i64 * BLOCK as i64),
        );
        shell(&x_sky, lo, hi, BLOCK as i64, &mut vmf.world);
        vmf.entities.push(Entity::new(
            "sky_camera",
            &[("origin", fmt3(sky_origin)), ("scale", SKY_SCALE.to_string()), ("angles", "0 0 0".into()), ("fogenable", "0".into())],
        ));
    }

    if !detail.solids.is_empty() {
        vmf.entities.push(detail);
    }
    let env = crate::sky::SkyState::at(&s.jar, s.time)?.light();
    let light_z = x_main.pt([0, max[1] as i64 * BLOCK as i64, 0])[2];
    vmf.entities.push(Entity::new(
        "light_environment",
        &[
            ("origin", fmt3([0.0, 0.0, light_z])),
            ("angles", format!("0 {} 0", if s.sun_manual { crate::sky::off_axis(s.sun_yaw as f32) } else { env.yaw })),
            ("pitch", format!("{}", if s.sun_manual { -(s.sun_pitch as f32).min(89.0) } else { env.pitch })),
            // Averages each luxel over a few jittered rays, so a ray that still slips between brushes isn't full sun.
            ("SunSpreadAngle", "3".into()),
            ("_light", format!("{} {} {} {}", env.colour[0], env.colour[1], env.colour[2], env.brightness)),
            ("_ambient", format!("{} {} {} {}", env.ambient[0], env.ambient[1], env.ambient[2], env.ambient_brightness)),
        ],
    ));
    vmf.world_kv = vec![
        ("skyname".into(), if s.panorama > 0 { format!("{}_mc", s.name) } else { "sky_tf2_04".into() }),
        ("maxpropscreenwidth".into(), "-1".into()),
        ("detailvbsp".into(), "detail.vbsp".into()),
        ("detailmaterial".into(), "detail/detailsprites".into()),
        ("comment".into(), format!("Exported from Minecraft; map origin is block {} {} {}", o[0], o[1], o[2])),
    ];

    if s.panorama > 0 {
        progress("Rendering the panorama");
        let near = if s.skybox_chunks > 0 { s.skybox_chunks * 16 } else { 0 };
        render_panorama(s, &mut world, &mut assets, (min, max), near, o)?;
    }

    progress("Compiling props");
    let mut models = vec![];
    for (kind, tiles) in prop_groups {
        // Leaves sit in the playable box, so they can be lit from its open top; the skybox miniature is lit as is.
        // Over the middle of the tile, kept a block inside the box (a tile can stick out past its edge).
        let (a, c) = (x_main.pt(min.map(|v| v as i64 * BLOCK as i64)), x_main.pt(max.map(|v| (v + 1) as i64 * BLOCK as i64)));
        let top = x_main.pt([0, max[1] as i64 * BLOCK as i64, 0])[2];
        let inside = |o: V3| {
            let (cx, cy) = (o[0] + 16.0 * BLOCK as f64, o[1] - 16.0 * BLOCK as f64);
            let b = BLOCK as f64;
            [cx.clamp(a[0].min(c[0]) + b, a[0].max(c[0]) - b), cy.clamp(a[1].min(c[1]) + b, a[1].max(c[1]) - b), top]
        };
        let lighting_z: Option<&dyn Fn(V3) -> V3> = (kind == "leaves").then_some(&inside);
        let mut cache: BTreeMap<String, bool> = BTreeMap::new();
        let mut translucent = |m: &str| *cache.entry(m.to_string()).or_insert_with(|| mats.translucent(&mut assets, m));
        models.extend(props::split(&format!("{}_{kind}", s.name), tiles.into_values().collect(), &mut translucent, lighting_z));
    }
    let (prop_ents, prop_warning) = props::write(&s.out, &s.name, &models).map_err(|e| e.to_string())?;
    vmf.entities.extend(prop_ents);
    report.warnings.extend(prop_warning);
    report.warnings.extend(light_warning);

    progress("Writing materials");
    mats.write(&mut assets, &s.out).map_err(|e| e.to_string())?;
    materials::write_water(&s.out).map_err(|e| e.to_string())?;
    let vmf_path = s.out.join("mapsrc").join(format!("{}.vmf", s.name));
    std::fs::create_dir_all(vmf_path.parent().unwrap()).map_err(|e| e.to_string())?;
    std::fs::write(&vmf_path, vmf.to_text()).map_err(|e| e.to_string())?;

    report.brushes = vmf.brush_count();
    report.sides = vmf.side_count();
    report.materials = mats.len();
    report.vmf_path = vmf_path;
    if report.brushes > MAX_BRUSHES {
        report.warnings.push(format!("{} brushes: VBSP's limit is {MAX_BRUSHES}. Shrink the box or the skybox radius.", report.brushes));
    }
    if report.sides > MAX_BRUSHSIDES {
        report.warnings.push(format!("{} brush sides: VBSP's limit is {MAX_BRUSHSIDES}.", report.sides));
    }
    if report.materials > MAX_TEXDATA {
        report.warnings.push(format!("{} materials: VBSP's limit is {MAX_TEXDATA}.", report.materials));
    }
    Ok(report)
}

/// Renders the terrain beyond `near` blocks around the box from the box's centre into the six
/// faces of the map's 2D skybox, materials/skybox/<name>_mc*.
fn render_panorama(s: &Settings, world: &mut World, assets: &mut Assets, (min, max): ([i32; 3], [i32; 3]), near: i32, o: [i32; 3]) -> Result<(), String> {
    use crate::render::{self, Atlas, Renderer};
    let (device, queue) = render::headless()?;
    let mut renderer = Renderer::new(&device);
    let atlas = std::sync::Mutex::new(Atlas::default());
    let mut shapes = vec![];
    let far = near + s.panorama_chunks * 16;
    let inside = |x: i32, z: i32, r: i32| x >= min[0] - r && x <= max[0] + r && z >= min[2] - r && z <= max[2] + r;
    let skip = |x: i32, z: i32| inside(x, z, near);
    let (c0, c1) = ([min[0] - far, min[2] - far].map(|c| c.div_euclid(16)), [max[0] + far, max[2] + far].map(|c| c.div_euclid(16)));
    for cz in c0[1]..=c1[1] {
        for cx in c0[0]..=c1[0] {
            // A chunk wholly inside the near region has nothing to draw.
            if skip(cx * 16, cz * 16) && skip(cx * 16 + 15, cz * 16 + 15) {
                continue;
            }
            let mesh = render::mesh_chunk(world, &mut shapes, assets, &atlas, cx, cz, s.cull_below, &skip);
            renderer.upload(&device, &queue, &mut atlas.lock().unwrap().pending, (cx, cz), &mesh);
        }
        world.forget_rows_before(cz - 1);
    }
    let eye = glam::Vec3::new(o[0] as f32 + 0.5, o[1] as f32 + 0.5, o[2] as f32 + 0.5);
    // The sky is drawn on the CPU and the terrain (on a transparent background) is laid over it.
    let sky = crate::sky::SkyArt::new(&s.jar, crate::sky::SkyState::at(&s.jar, s.time)?, s.moon_phase, s.clouds, eye)?;
    renderer.fog = [sky.state.fog[0], sky.state.fog[1], sky.state.fog[2]];
    renderer.clear_alpha = 0.0;
    let fog_end = (far + (max[0] - min[0]).max(max[2] - min[2]) / 2) as f32;
    for (face, (suffix, f, r, u)) in render::SKY_FACES.into_iter().enumerate() {
        let vp = render::face_view_proj(eye, render::source_to_mc(f), render::source_to_mc(u), fog_end * 2.0);
        let mut enc = device.create_command_encoder(&Default::default());
        renderer.draw(&device, &queue, &mut enc, [s.panorama; 2], vp, eye, fog_end);
        queue.submit([enc.finish()]);
        let mut img = sky.face(f, r, u, s.panorama);
        if std::env::var_os("SKY_TEST").is_some() {
            img = crate::sky::test_face(face, s.panorama);
        }
        for (p, t) in img.pixels_mut().zip(renderer.read_back(&device, &queue).pixels()) {
            let a = t[3] as f32 / 255.0;
            for i in 0..3 {
                p[i] = (t[i] as f32 * a + p[i] as f32 * (1.0 - a)).round() as u8;
            }
        }
        let name = format!("skybox/{}_mc{suffix}", s.name);
        materials::write_vtf(&s.out.join(format!("materials/{name}.vtf")), &img, true, false).map_err(|e| e.to_string())?;
        materials::write_vmt(
            &s.out.join(format!("materials/{name}.vmt")),
            "UnlitGeneric",
            &[("$basetexture", name.clone()), ("$nofog", "1".into()), ("$ignorez", "1".into())],
        )
        .map_err(|e| e.to_string())?;
    }
    Ok(())
}

/// Eight team spawns (four each) on open ground nearest the box's centre, plus an `info_player_start`.
/// A spawn needs a solid top with two free blocks above; leaves are props without collision, so
/// they and fluids don't count.
fn build_spawns(r: &Region, x: &Xform) -> Vec<Entity> {
    let centre = [r.grid.size[0] / 2, 0, r.grid.size[2] / 2];
    let mut columns: Vec<[i32; 2]> = (0..r.grid.size[2]).flat_map(|z| (0..r.grid.size[0]).map(move |x| [x, z])).collect();
    columns.sort_by_key(|c| (c[0] - centre[0]).pow(2) + (c[1] - centre[2]).pow(2));
    let ground = |c: &[i32; 2]| -> Option<i32> {
        let top = (0..r.grid.size[1]).rev().find(|&y| r.shape([c[0], y, c[1]]).is_some_and(|s| !s.elems.is_empty() || matches!(s.kind, Kind::Water | Kind::Lava) || s.waterlogged))?;
        let p = [c[0], top, c[1]];
        let leaves = r.state(p).is_some_and(|s| s.name.ends_with("_leaves"));
        let free = |dy: i32| {
            let q = add(p, [0, dy, 0]);
            r.grid.get(q).is_none() || (r.air_like(q) && !r.water(q) && !r.lava(q))
        };
        (r.top_solid(p) && !leaves && !r.water(p) && free(1) && free(2)).then_some(top)
    };
    let mut chosen: Vec<[i32; 3]> = vec![];
    for c in &columns {
        if (c[0] - centre[0]).pow(2) + (c[1] - centre[2]).pow(2) > 24 * 24 || chosen.len() == 8 {
            break;
        }
        // Spread them out so players don't stand in each other.
        if chosen.iter().any(|p| (p[0] - c[0]).abs() < 2 && (p[2] - c[1]).abs() < 2) {
            continue;
        }
        if let Some(y) = ground(c) {
            chosen.push([c[0], y, c[1]]);
        }
    }
    let mut ents = vec![];
    for (i, p) in chosen.iter().enumerate() {
        let a = add(*p, r.grid.min);
        let pos = x.pt([a[0] as i64 * BLOCK as i64 + BLOCK as i64 / 2, (a[1] + 1) as i64 * BLOCK as i64 + 4, a[2] as i64 * BLOCK as i64 + BLOCK as i64 / 2]);
        let team = if i % 2 == 0 { 2 } else { 3 };
        ents.push(Entity::new(
            "info_player_teamspawn",
            &[("origin", fmt3(pos)), ("angles", "0 0 0".into()), ("TeamNum", team.to_string()), ("StartDisabled", "0".into())],
        ));
        if i == 0 {
            ents.push(Entity::new("info_player_start", &[("origin", fmt3(pos)), ("angles", "0 0 0".into())]));
        }
    }
    ents
}

/// Source `light` entities for the box's glowing blocks, merged so a glowstone wall or a lava lake
/// doesn't become thousands of them. Returns a warning when there are enough to slow VRAD.
fn build_lights(r: &Region, x: &Xform, assets: &mut Assets) -> (Vec<Entity>, Option<String>) {
    let mut colours: HashMap<StateId, [u8; 3]> = HashMap::new();
    let mut found = vec![];
    for (i, &id) in r.grid.cells.iter().enumerate() {
        if id == AIR {
            continue;
        }
        let state = &r.states[id as usize];
        let level = light::emission(state);
        if level == 0 {
            continue;
        }
        let p = grid_pos(&r.grid, i);
        let sh = &r.shapes[id as usize];
        // Only the surface of a mass of emitters shines out of it.
        let buried = DIRS.iter().all(|d| r.grid.get(add(p, *d)).is_some_and(|n| r.shapes[n as usize].opaque || r.states[n as usize].name == state.name));
        if buried {
            continue;
        }
        // The light must sit in open space; inside a brush VRAD blocks it.
        let at = if !sh.opaque { Some(p) } else { [UP, 2, 3, 4, 5, 0].iter().map(|&d| add(p, DIRS[d])).find(|&n| r.shape(n).is_some_and(|s| !s.opaque)) };
        let Some(at) = at else { continue };
        let colour = *colours.entry(id).or_insert_with(|| light::colour(assets, state, sh));
        found.push(light::Emitter { at, level, colour });
    }
    let clusters = light::cluster(&found);
    let mut ents = vec![];
    for c in &clusters {
        let centre = c.centroid();
        let d2 = |m: &[i32; 3]| (0..3).map(|k| (m[k] as f64 - centre[k]).powi(2)).sum::<f64>();
        let cell = centre.map(|v| v.round() as i32);
        // A centre that landed in rock falls back to the member nearest it.
        let cell = if r.shape(cell).is_some_and(|s| !s.opaque) { cell } else { *c.members.iter().min_by(|a, b| d2(a).total_cmp(&d2(b))).unwrap() };
        let spread = c.members.iter().map(|m| (0..3).map(|k| (m[k] as f64 - centre[k]).abs()).fold(0.0, f64::max)).fold(0.0, f64::max);
        let (fifty, zero) = light::distances(c.level, spread);
        let a = add(cell, r.grid.min);
        let pos = x.pt([0, 1, 2].map(|k| a[k] as i64 * BLOCK as i64 + BLOCK as i64 / 2));
        let [cr, cg, cb] = c.colour;
        ents.push(Entity::new(
            "light",
            &[
                ("origin", fmt3(pos)),
                ("_light", format!("{cr} {cg} {cb} {}", light::brightness(c.level, c.members.len()))),
                ("_lightHDR", "-1 -1 -1 1".into()),
                ("_lightscaleHDR", "1".into()),
                ("_constant_attn", "0".into()),
                ("_linear_attn", "0".into()),
                ("_quadratic_attn", "1".into()),
                ("_fifty_percent_distance", format!("{fifty}")),
                ("_zero_percent_distance", format!("{zero}")),
            ],
        ));
    }
    let warning = (ents.len() > 1000).then(|| format!("{} lights: VRAD will be slow, and the limit is 8192. Leave some out or turn lights off.", ents.len()));
    (ents, warning)
}

fn fmt3(p: V3) -> String {
    format!("{} {} {}", p[0], p[1], p[2])
}

/// Hollow box of toolsskybox around `lo..hi` (block units), `t` thick, sealing the map.
fn shell(x: &Xform, lo: [i64; 3], hi: [i64; 3], t: i64, out: &mut Vec<Solid>) {
    let faces: [FaceMat; 6] = std::array::from_fn(|d| tool_face(SKYBOX, d));
    let (olo, ohi) = (lo.map(|c| c - t), hi.map(|c| c + t));
    for a in 0..3 {
        for high in [false, true] {
            let (mut mn, mut mx) = (olo, ohi);
            // Walls along later axes sit inside the earlier ones so corners are covered once.
            for b in 0..a {
                mn[b] = lo[b];
                mx[b] = hi[b];
            }
            if high {
                mn[a] = hi[a];
            } else {
                mx[a] = lo[a];
            }
            out.push(box_solid(x, mn, mx, &faces));
        }
    }
}

fn cube_faces(assets: &mut Assets, mats: &mut Materials, sh: &Shape, shader: Shader) -> [FaceMat; 6] {
    std::array::from_fn(|d| match &sh.elems[0].faces[d] {
        Some(f) => {
            let (mat, width) = mats.face(assets, &f.layers, shader);
            FaceMat { mat, u: f.u, v: f.v, width }
        }
        None => nodraw_face(d),
    })
}

/// Faces a cell shows: the material where it is exposed, None where hidden.
type Shown = [Option<u32>; 6];

/// Interns face materials so `Shown` stays small and comparable.
#[derive(Default)]
struct FaceIds {
    ids: HashMap<FaceMat, u32>,
    mats: Vec<FaceMat>,
}

impl FaceIds {
    fn id(&mut self, f: FaceMat) -> u32 {
        let n = self.mats.len() as u32;
        *self.ids.entry(f.clone()).or_insert_with(|| {
            self.mats.push(f);
            n
        })
    }
    fn faces(&self, shown: &Shown) -> [FaceMat; 6] {
        std::array::from_fn(|d| shown[d].map_or_else(|| nodraw_face(d), |m| self.mats[m as usize].clone()))
    }
}

const ALL_ORDERS: [[usize; 3]; 6] = [[0, 2, 1], [2, 0, 1], [0, 1, 2], [1, 0, 2], [2, 1, 0], [1, 2, 0]];

/// Greedy merge where cells constrain only the faces they show: hidden faces match anything, so a grass
/// top and the stone under it become one box. None = not merged.
fn greedy_shown(size: [i32; 3], cells: &[Option<Shown>]) -> Vec<([i32; 3], [i32; 3], Shown)> {
    greedy_shown_limit(size, cells, i32::MAX)
}

/// As `greedy_shown`, with no box longer than `limit` cells on any side. Tries each order of growing the
/// axes and keeps the one with the fewest boxes.
fn greedy_shown_limit(size: [i32; 3], cells: &[Option<Shown>], limit: i32) -> Vec<([i32; 3], [i32; 3], Shown)> {
    greedy_shown_overlap(size, cells, limit, false)
}

/// As `greedy_shown_limit`; with `overlap`, boxes may also take covered cells that show no face (for
/// volumes that may overlap, such as water and buried stone), which makes them bigger and fewer.
fn greedy_shown_overlap(size: [i32; 3], cells: &[Option<Shown>], limit: i32, overlap: bool) -> Vec<([i32; 3], [i32; 3], Shown)> {
    greedy_shown_extra(size, cells, limit, overlap, &[])
}

/// As `greedy_shown_overlap`; cells marked in `extra` (which show no face) need no box but boxes may run through them.
fn greedy_shown_extra(size: [i32; 3], cells: &[Option<Shown>], limit: i32, overlap: bool, extra: &[bool]) -> Vec<([i32; 3], [i32; 3], Shown)> {
    let mut best: Option<Vec<_>> = None;
    // Also scan from the other end of x and z (mirrored grid, mirrored back): another seed order, other boxes.
    for flip in 0..8 {
        let mirror = |p: [i32; 3]| [if flip & 1 != 0 { size[0] - 1 - p[0] } else { p[0] }, if flip & 4 != 0 { size[1] - 1 - p[1] } else { p[1] }, if flip & 2 != 0 { size[2] - 1 - p[2] } else { p[2] }];
        let swap = |mut f: Shown| {
            if flip & 1 != 0 {
                f.swap(4, 5);
            }
            if flip & 2 != 0 {
                f.swap(2, 3);
            }
            if flip & 4 != 0 {
                f.swap(0, 1);
            }
            f
        };
        let flipped: Vec<Option<Shown>>;
        let grid = if flip == 0 {
            cells
        } else {
            let mut v = vec![None; cells.len()];
            for y in 0..size[1] {
                for z in 0..size[2] {
                    for x in 0..size[0] {
                        let q = mirror([x, y, z]);
                        v[((q[1] * size[2] + q[2]) * size[0] + q[0]) as usize] = cells[((y * size[2] + z) * size[0] + x) as usize].map(swap);
                    }
                }
            }
            flipped = v;
            &flipped
        };
        let mut extra_flipped = extra.to_vec();
        if flip != 0 && !extra.is_empty() {
            for y in 0..size[1] {
                for z in 0..size[2] {
                    for x in 0..size[0] {
                        let q = mirror([x, y, z]);
                        extra_flipped[((q[1] * size[2] + q[2]) * size[0] + q[0]) as usize] = extra[((y * size[2] + z) * size[0] + x) as usize];
                    }
                }
            }
        }
        let extra_flipped = &extra_flipped[..];
        for order in ALL_ORDERS {
            let mut boxes = greedy_shown_order(size, grid, order, limit, overlap, extra_flipped);
            if best.as_ref().map_or(true, |b| boxes.len() < b.len()) {
                for (lo, hi, f) in boxes.iter_mut() {
                    for ax in 0..3 {
                        if (ax == 0 && flip & 1 != 0) || (ax == 1 && flip & 4 != 0) || (ax == 2 && flip & 2 != 0) {
                            (lo[ax], hi[ax]) = (size[ax] - hi[ax], size[ax] - lo[ax]);
                        }
                    }
                    *f = swap(*f);
                }
                best = Some(boxes);
            }
        }
    }
    best.unwrap()
}

/// `order` is the axes in the order a box grows along them (also the scan, fastest loop first).
fn greedy_shown_order(size: [i32; 3], cells: &[Option<Shown>], order: [usize; 3], limit: i32, overlap: bool, extra: &[bool]) -> Vec<([i32; 3], [i32; 3], Shown)> {
    let at = |p: [i32; 3]| ((p[1] * size[2] + p[2]) * size[0] + p[0]) as usize;
    let mut used = if extra.is_empty() { vec![false; cells.len()] } else { extra.to_vec() };
    let mut out = vec![];
    // The box's faces after adding every cell in the range, or None if one doesn't fit.
    let fits = |faces: Shown, lo: [i32; 3], hi: [i32; 3], used: &Vec<bool>| -> Option<Shown> {
        let mut f = faces;
        for y in lo[1]..hi[1] {
            for z in lo[2]..hi[2] {
                for x in lo[0]..hi[0] {
                    let j = at([x, y, z]);
                    let c = cells[j].filter(|c| !used[j] || (overlap && c.iter().all(Option::is_none)))?;
                    for d in 0..6 {
                        if let Some(m) = c[d] {
                            match f[d] {
                                Some(b) if b != m => return None,
                                _ => f[d] = Some(m),
                            }
                        }
                    }
                }
            }
        }
        Some(f)
    };
    let [a0, a1, a2] = order;
    for p2 in 0..size[a2] {
        for p1 in 0..size[a1] {
            for p0 in 0..size[a0] {
                let mut lo = [0; 3];
                (lo[a0], lo[a1], lo[a2]) = (p0, p1, p2);
                let i = at(lo);
                let Some(mut faces) = cells[i].filter(|_| !used[i]) else { continue };
                let mut hi = [lo[0] + 1, lo[1] + 1, lo[2] + 1];
                for a in order {
                    while hi[a] < size[a] && hi[a] - lo[a] < limit {
                        // The slab of cells one step beyond the box along `a`.
                        let (mut slab_lo, mut slab_hi) = (lo, hi);
                        slab_lo[a] = hi[a];
                        slab_hi[a] = hi[a] + 1;
                        let Some(f) = fits(faces, slab_lo, slab_hi, &used) else { break };
                        faces = f;
                        hi[a] += 1;
                    }
                }
                for y in lo[1]..hi[1] {
                    for z in lo[2]..hi[2] {
                        for x in lo[0]..hi[0] {
                            used[at([x, y, z])] = true;
                        }
                    }
                }
                out.push((lo, hi, faces));
            }
        }
    }
    out
}

/// Cells reachable from the grid's top layer without passing a `blocked` cell.
fn reachable_from_top(g: &Grid, blocked: impl Fn([i32; 3]) -> bool) -> Vec<bool> {
    let mut open = vec![false; g.cells.len()];
    let mut stack: Vec<[i32; 3]> = vec![];
    for z in 0..g.size[2] {
        for x in 0..g.size[0] {
            stack.push([x, g.size[1] - 1, z]);
        }
    }
    while let Some(p) = stack.pop() {
        let Some(i) = g.idx(p) else { continue };
        if open[i] || blocked(p) {
            continue;
        }
        open[i] = true;
        stack.extend(DIRS.iter().map(|d| add(p, *d)));
    }
    open
}

fn grid_pos(g: &Grid, i: usize) -> [i32; 3] {
    let i = i as i32;
    [i % g.size[0], i / (g.size[0] * g.size[2]), (i / g.size[0]) % g.size[2]]
}

/// Full cubes. Opaque ones merge into boxes (boxes that show nothing are dropped: the shell
/// already seals the map); big boxes are world brushes, the rest and glass go in `detail`. Leaves become props:
/// a forest's canopies would take thousands of brushes.
/// shortcut: leaf props have no collision; give them a $collisionmodel if players should stand on trees.
fn build_cubes(
    r: &Region,
    x: &Xform,
    assets: &mut Assets,
    mats: &mut Materials,
    world: &mut Vec<Solid>,
    detail: &mut Vec<Solid>,
    props: &mut Tiles,
) {
    let mut ids = FaceIds::default();
    let mut state_faces: HashMap<StateId, [u32; 6]> = HashMap::new();
    let opaque = |p: [i32; 3]| r.shape(p).map_or(true, |s| s.opaque); // outside: against the shell
    let mut shown: Vec<Option<Shown>> = vec![None; r.grid.cells.len()];
    for (i, &id) in r.grid.cells.iter().enumerate() {
        let sh = &r.shapes[id as usize];
        if !sh.full {
            continue;
        }
        let f = *state_faces.entry(id).or_insert_with(|| cube_faces(assets, mats, sh, if light::emission(&r.states[id as usize]) > 0 { Shader::Unlit } else { Shader::Lit }).map(|f| ids.id(f)));
        let p = grid_pos(&r.grid, i);
        if sh.opaque {
            shown[i] = Some(std::array::from_fn(|d| (!opaque(add(p, DIRS[d]))).then_some(f[d])));
        }
    }
    for (lo, hi, faces) in greedy_shown_overlap(r.grid.size, &shown, i32::MAX, true) {
        if faces.iter().any(Option::is_some) {
            let solid = box_solid(x, cell_units(r, lo), cell_units(r, hi), &ids.faces(&faces));
            // Only big boxes split visleaves; small ones as world brushes make VVIS take hours.
            let size = [0, 1, 2].map(|i| hi[i] - lo[i]);
            if size.iter().all(|&s| s >= OCCLUDER) { world.push(solid) } else { detail.push(solid) }
        }
    }
    // Glass and leaves, merged the same way; a canopy shows only its outside.
    let full = |p: [i32; 3]| r.shape(p).map_or(true, |s| s.full);
    for leaves in [false, true] {
        let cells: Vec<Option<Shown>> = r
            .grid
            .cells
            .iter()
            .enumerate()
            .map(|(i, &id)| {
                let sh = &r.shapes[id as usize];
                let is_leaves = r.states[id as usize].name.ends_with("_leaves");
                (sh.full && !sh.opaque && is_leaves == leaves).then(|| {
                    let p = grid_pos(&r.grid, i);
                    let f = state_faces[&id];
                    std::array::from_fn(|d| (!full(add(p, DIRS[d]))).then_some(f[d]))
                })
            })
            .collect();
        for (lo, hi, faces) in greedy_shown(r.grid.size, &cells) {
            if !faces.iter().any(Option::is_some) {
                continue;
            }
            if leaves {
                box_quads(props, r, x, lo, hi, &ids.faces(&faces), mats);
            } else {
                detail.push(box_solid(x, cell_units(r, lo), cell_units(r, hi), &ids.faces(&faces)));
            }
        }
    }
}

/// Grid position to block units.
fn cell_units(r: &Region, p: [i32; 3]) -> [i64; 3] {
    [0, 1, 2].map(|i| (r.grid.min[i] + p[i]) as i64 * BLOCK as i64)
}

/// One func_detail box per element of every non-cube block. Faces against an opaque cube are nodraw.
fn build_partials(r: &Region, x: &Xform, assets: &mut Assets, mats: &mut Materials, detail: &mut Vec<Solid>) {
    for i in 0..r.grid.cells.len() as i32 {
        let p = [i % r.grid.size[0], i / (r.grid.size[0] * r.grid.size[2]), (i / r.grid.size[0]) % r.grid.size[2]];
        let sh = &r.shapes[r.grid.cells[i as usize] as usize];
        if sh.full || sh.kind != Kind::Block {
            continue;
        }
        let base = cell_units(r, p);
        // Glowing blocks (torches, lanterns) are fullbright on every side, as in the game.
        let shader = if light::emission(r.state(p).unwrap()) > 0 { Shader::Unlit } else { Shader::Lit };
        for e in &sh.elems {
            if (0..3).any(|a| e.to[a] <= e.from[a]) {
                continue; // flat quads (rails, vines) have no volume
            }
            let faces: [FaceMat; 6] = std::array::from_fn(|d| match &e.faces[d] {
                // A full neighbour (glass and leaves too) draws its own face on this plane; ours would z-fight with it.
                Some(f) if !f.cull.is_some_and(|c| r.shape(add(p, DIRS[c])).map_or(true, |n| n.full)) => {
                    let (mat, width) = mats.face(assets, &f.layers, shader);
                    FaceMat { mat, u: f.u, v: f.v, width }
                }
                _ => nodraw_face(d),
            });
            let lo = [0, 1, 2].map(|a| base[a] + e.from[a] as i64);
            let hi = [0, 1, 2].map(|a| base[a] + e.to[a] as i64);
            detail.push(box_solid(x, lo, hi, &faces));
        }
    }
}

/// Water as VBSP water volumes (water material on top, nodraw elsewhere); lava as a visible
/// func_illusionary plus a trigger_hurt that kills.
fn build_fluids(r: &Region, x: &Xform, assets: &mut Assets, mats: &mut Materials, vmf: &mut Vmf, simplify_water: bool) {
    let n = r.grid.cells.len();
    let pos = |i: usize| {
        let i = i as i32;
        [i % r.grid.size[0], i / (r.grid.size[0] * r.grid.size[2]), (i / r.grid.size[0]) % r.grid.size[2]]
    };
    // Water boxes cover water cells only: a volume running through the riverbed (func_detail cubes) hid the
    // bed's faces in game. Shown face id 0 marks a water surface.
    // The surface layer and the water under it are merged separately: a box mixing them would put a water
    // surface across the top of columns whose water continues upward.
    let is_surface = |p: [i32; 3]| {
        let up = add(p, DIRS[UP]);
        r.grid.get(up).is_some() && !r.water(up) && !r.shape(up).is_some_and(|s| s.opaque)
    };
    let layer = |surface: bool| -> Vec<Option<Shown>> {
        (0..n)
            .map(|i| {
                let p = pos(i);
                (r.water(p) && is_surface(p) == surface).then(|| {
                    let mut f: Shown = [None; 6];
                    f[UP] = surface.then_some(0);
                    f
                })
            })
            .collect()
    };
    let mut deep = layer(false);
    let extra: Vec<bool> = (0..n).map(|i| simplify_water && deep[i].is_none() && r.shape(pos(i)).is_some_and(|s| s.opaque)).collect();
    for i in 0..n {
        if extra[i] {
            deep[i] = Some([None; 6]);
        }
    }
    let boxes = greedy_shown(r.grid.size, &layer(true)).into_iter().chain(greedy_shown_extra(r.grid.size, &deep, i32::MAX, true, &extra));
    for (lo, hi, shown) in boxes {
        let faces: [FaceMat; 6] = std::array::from_fn(|d| if shown[d].is_some() { tool_face(WATER, d) } else { nodraw_face(d) });
        let mut top = cell_units(r, hi);
        // A source block's surface is 8/9 of a block high; sinking the water by that much also keeps it
        // from z-fighting with the tops of the blocks around it.
        if shown[UP].is_some() {
            top[1] -= BLOCK as i64 / 9;
        }
        vmf.world.push(box_solid(x, cell_units(r, lo), top, &faces));
    }

    let lava: Vec<u32> = (0..n).map(|i| r.lava(pos(i)) as u32).collect();
    let boxes = greedy(r.grid.size, &lava);
    if boxes.is_empty() {
        return;
    }
    let (mat, width) = mats.face(assets, &[Layer { tex: "block/lava_still".into(), tint: None }], Shader::Unlit);
    let mut visual = Entity::new("func_illusionary", &[("rendermode", "0".into())]);
    let mut hurt = Entity::new(
        "trigger_hurt",
        &[("damage", "10000".into()), ("damagecap", "20000".into()), ("damagetype", "8".into()), ("spawnflags", "1".into())],
    );
    let trig: [FaceMat; 6] = std::array::from_fn(|d| tool_face(TRIGGER, d));
    for (lo, hi, _) in boxes {
        let faces: [FaceMat; 6] = std::array::from_fn(|d| {
            let open = face_cells(lo, hi, d).any(|p| {
                let q = add(p, DIRS[d]);
                r.grid.get(q).is_some() && !r.lava(q) && !r.shape(q).is_some_and(|s| s.opaque)
            });
            if open { FaceMat { mat: mat.clone(), u: DEFAULT_UV[d].0, v: DEFAULT_UV[d].1, width } } else { nodraw_face(d) }
        });
        let (a, b) = (cell_units(r, lo), cell_units(r, hi));
        visual.solids.push(box_solid(x, a, b, &faces));
        hurt.solids.push(box_solid(x, a, b, &trig));
    }
    vmf.entities.push(visual);
    vmf.entities.push(hurt);
}

/// Playerclip ramps so TF2's 18-unit step can climb Minecraft's 24-unit half-blocks:
/// a wedge over each bottom stair along its facing, and a wedge in front of every half-block rise.
fn build_ramps(r: &Region, x: &Xform, out: &mut Vec<Solid>) {
    // (direction, bottom, top, cell): the wedge for each cell; runs along the slope's cross axis merge below.
    let mut wedges: Vec<(usize, i64, i64, [i32; 3])> = Vec::new();
    let half = BLOCK as i64 / 2;
    let horizontal = [2usize, 3, 4, 5];
    for i in 0..r.grid.cells.len() as i32 {
        let p = [i % r.grid.size[0], i / (r.grid.size[0] * r.grid.size[2]), (i / r.grid.size[0]) % r.grid.size[2]];
        let st = r.state(p).unwrap();
        if st.name.ends_with("_stairs") && st.prop("half") == Some("bottom") {
            if let Some(d) = st.prop("facing").and_then(|f| crate::assets::DIR_NAMES.iter().position(|n| *n == f)) {
                wedges.push((d, 0, BLOCK as i64, p));
            }
            continue;
        }
        let above = add(p, DIRS[UP]);
        // Floor at the bottom of an open cell, next to a bottom slab: ramp up onto the slab.
        if r.air_like(p) && r.top_solid(add(p, [0, -1, 0])) {
            for &d in &horizontal {
                let n = add(p, DIRS[d]);
                if r.bottom_slab(n) && r.air_like(add(n, DIRS[UP])) {
                    wedges.push((d, 0, half, p));
                }
            }
        }
        // On top of a bottom slab, next to a full-height block: ramp over the slab's upper half.
        if r.bottom_slab(p) && r.air_like(above) {
            for &d in &horizontal {
                let n = add(p, DIRS[d]);
                if r.top_solid(n) && r.air_like(add(n, DIRS[UP])) {
                    wedges.push((d, half, BLOCK as i64, p));
                }
            }
        }
    }
    // A wedge is a prism along the axis across its slope, so neighbours there join into one brush.
    let set: HashSet<_> = wedges.iter().copied().collect();
    for &(d, y0, y1, p) in &wedges {
        let cross = if d < 4 { 0 } else { 2 };
        let mut prev = p;
        prev[cross] -= 1;
        if set.contains(&(d, y0, y1, prev)) {
            continue;
        }
        let mut end = p;
        while set.contains(&(d, y0, y1, { let mut n = end; n[cross] += 1; n })) {
            end[cross] += 1;
        }
        let (a, b) = (cell_units(r, p), cell_units(r, end));
        out.push(wedge_solid(x, [a[0], a[1] + y0, a[2]], [b[0] + BLOCK as i64, a[1] + y1, b[2] + BLOCK as i64], d));
    }
}

/// Longest side of a box in the miniature. VBSP crashed on a prop with a 183-cell-long quad.
const SKY_BOX_LIMIT: i32 = 32;

/// The 1/16 miniature, as props: full cubes (glass and leaves as if solid) merged like the playable box,
/// plus water and lava surfaces. Columns inside the playable box are left out so the miniature
/// never shows through its walls.
fn build_sky(r: &Region, play: ([i32; 3], [i32; 3]), cull_below: i32, x: &Xform, assets: &mut Assets, mats: &mut Materials, out: &mut Tiles, water_brushes: Option<(&mut Vec<Solid>, usize)>) {
    let in_play = |p: [i32; 3]| {
        let a = add(p, r.grid.min);
        (play.0[0]..=play.1[0]).contains(&a[0]) && (play.0[2]..=play.1[2]).contains(&a[2])
    };
    // Below the culling height, air under a full block is a cave. Treating it as blocked keeps the sky
    // from flooding into tunnels, so only terrain open to the sky is built there.
    let mut covered = vec![false; r.grid.cells.len()];
    for z in 0..r.grid.size[2] {
        for x in 0..r.grid.size[0] {
            let mut under = false;
            for y in (0..r.grid.size[1]).rev() {
                let i = r.grid.idx([x, y, z]).unwrap();
                covered[i] = under;
                under |= r.shapes[r.grid.cells[i] as usize].full;
            }
        }
    }
    let cave = |p: [i32; 3]| r.grid.idx(p).is_some_and(|i| covered[i]) && add(p, r.grid.min)[1] < cull_below;
    let blocked = |p: [i32; 3]| r.shape(p).is_some_and(|s| s.full) || in_play(p) || cave(p);
    // Air reachable from the sky: caves underground are never seen, so their walls are not built.
    let open = reachable_from_top(&r.grid, blocked);
    // Outside the region counts as open, so the miniature's edge shows its cut face.
    // The playable box is a hole in the miniature, and the sky camera sits in it: the faces of the blocks
    // around the hole, which face it, must be built.
    let solid = |p: [i32; 3]| r.grid.idx(p).is_some_and(|i| !open[i]) && !in_play(p);
    let mut ids = FaceIds::default();
    let mut state_faces: HashMap<StateId, [u32; 6]> = HashMap::new();
    let water = mats.face(assets, &[Layer { tex: "block/water_still".into(), tint: Some([0x3F, 0x76, 0xE4]) }], Shader::Lit);
    let lava = mats.face(assets, &[Layer { tex: "block/lava_still".into(), tint: None }], Shader::Unlit);
    let top = |(mat, width): &(String, u32)| FaceMat { mat: mat.clone(), u: DEFAULT_UV[UP].0, v: DEFAULT_UV[UP].1, width: *width };
    let (water_id, lava_id) = (ids.id(top(&water)), ids.id(top(&lava)));
    let mut shown: Vec<Option<Shown>> = vec![None; r.grid.cells.len()];
    let mut fluid_key = vec![0u32; r.grid.cells.len()];
    for (i, &id) in r.grid.cells.iter().enumerate() {
        let p = grid_pos(&r.grid, i);
        if in_play(p) {
            continue;
        }
        let sh = &r.shapes[id as usize];
        if sh.full {
            let f = *state_faces.entry(id).or_insert_with(|| cube_faces(assets, mats, sh, Shader::Lit).map(|f| ids.id(f)));
            shown[i] = Some(std::array::from_fn(|d| (!solid(add(p, DIRS[d]))).then_some(f[d])));
        } else if sh.kind == Kind::Water || sh.waterlogged || sh.kind == Kind::Lava {
            let up = add(p, DIRS[UP]);
            if !r.water(up) && !r.lava(up) && !solid(up) {
                fluid_key[i] = if sh.kind == Kind::Lava { lava_id } else { water_id } + 1;
            }
        }
    }
    for (lo, hi, faces) in greedy_shown_limit(r.grid.size, &shown, SKY_BOX_LIMIT) {
        box_quads(out, r, x, lo, hi, &ids.faces(&faces), mats);
    }
    let mut patches = greedy(r.grid.size, &fluid_key);
    // The largest water patches become TF2 water brushes, as many as the budget allows.
    let mut brushes = 0;
    if let Some((world, limit)) = water_brushes {
        patches.sort_by_key(|(lo, hi, _)| std::cmp::Reverse((hi[0] - lo[0]) as i64 * (hi[2] - lo[2]) as i64));
        let faces: [FaceMat; 6] = std::array::from_fn(|d| if d == UP { tool_face(WATER, d) } else { nodraw_face(d) });
        for (lo, hi, k) in &patches {
            if brushes < limit && *k - 1 == water_id {
                world.push(box_solid(x, cell_units(r, *lo), cell_units(r, *hi), &faces));
                brushes += 1;
            }
        }
    }
    let mut taken = 0;
    for (lo, hi, k) in patches {
        if k - 1 == water_id && taken < brushes {
            taken += 1;
            continue;
        }
        let mut faces: Shown = [None; 6];
        faces[UP] = Some(k - 1);
        box_quads(out, r, x, lo, hi, &ids.faces(&faces), mats);
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::vmf::{dot, normal, sub};

    #[test]
    fn greedy_cube_is_one_box() {
        let size = [3, 3, 3];
        let boxes = greedy(size, &vec![7u32; 27]);
        assert_eq!(boxes, vec![([0, 0, 0], [3, 3, 3], 7)]);
        // An L shape needs two.
        let mut k = vec![1u32; 27];
        for z in 1..3 {
            for x in 1..3 {
                for y in 1..3 {
                    k[((y * 3 + z) * 3 + x) as usize] = 0;
                }
            }
        }
        assert_eq!(greedy(size, &k).iter().map(|b| (b.1[0] - b.0[0]) * (b.1[1] - b.0[1]) * (b.1[2] - b.0[2])).sum::<i32>(), 27 - 8);
    }

    #[test]
    fn hidden_faces_merge() {
        // A grass-topped column over stone: one box, grass on top, nothing else shown.
        let grass_top: Shown = [None, Some(1), None, None, None, None];
        let stone: Shown = [None; 6];
        let boxes = greedy_shown([1, 3, 1], &[Some(stone), Some(stone), Some(grass_top)]);
        assert_eq!(boxes, vec![([0, 0, 0], [1, 3, 1], grass_top)]);
        // Two different shown materials on the same side stay apart.
        let a: Shown = [None, Some(1), None, None, None, None];
        let b: Shown = [None, Some(2), None, None, None, None];
        assert_eq!(greedy_shown([2, 1, 1], &[Some(a), Some(b)]).len(), 2);
    }

    /// Every required cell lies in a box, and a box holds only cells whose shown faces match its own.
    #[test]
    fn greedy_covers_and_agrees() {
        let size = [5, 4, 6];
        let mut seed = 12345u32;
        let mut rnd = move |n: u32| {
            seed = seed.wrapping_mul(1664525).wrapping_add(1013904223);
            (seed >> 16) % n
        };
        for overlap in [false, true] {
            let cells: Vec<Option<Shown>> = (0..120)
                .map(|_| (rnd(4) != 0).then(|| std::array::from_fn(|_| (rnd(3) == 0).then(|| 1 + rnd(2)))))
                .collect();
            let boxes = greedy_shown_overlap(size, &cells, i32::MAX, overlap);
            let at = |p: [i32; 3]| ((p[1] * size[2] + p[2]) * size[0] + p[0]) as usize;
            let mut covered = vec![false; 120];
            for (lo, hi, f) in &boxes {
                for y in lo[1]..hi[1] {
                    for z in lo[2]..hi[2] {
                        for x in lo[0]..hi[0] {
                            let c = cells[at([x, y, z])].expect("box over an empty cell");
                            covered[at([x, y, z])] = true;
                            for d in 0..6 {
                                assert!(c[d].is_none() || c[d] == f[d], "face {d} of cell {x},{y},{z} differs from its box");
                            }
                        }
                    }
                }
            }
            for i in 0..120 {
                assert_eq!(cells[i].is_some(), covered[i]);
            }
        }
    }

    #[test]
    fn steve_blocks() {
        assert_eq!(steve_block("red_wool"), Some("wool"));
        assert_eq!(steve_block("rail"), Some("rail"));
        assert_eq!(steve_block("powered_rail"), None);
        assert_eq!(steve_block("white_carpet"), None);
        assert_eq!(steve_block("stone"), None);
    }

    fn all_points_inside(s: &Solid, pts: &[V3]) -> bool {
        s.sides.iter().all(|side| {
            let [a, b, c] = side.pts;
            let n = normal(a, b, c);
            pts.iter().all(|p| dot(n, sub(*p, a)) <= 1e-6)
        })
    }

    #[test]
    fn wedge_is_convex_and_walkable() {
        let x = Xform { origin: [48, 0, 0], div: 1.0, add: [0.0; 3] };
        for d in 2..6 {
            let w = wedge_solid(&x, [48, 0, 0], [96, 48, 48], d);
            assert_eq!(w.sides.len(), 5);
            let pts: Vec<V3> = w.sides.iter().flat_map(|s| s.pts).collect();
            assert!(all_points_inside(&w, &pts), "dir {d}");
            // Exactly one face slopes, at 45 degrees, facing up and away from the rise.
            let slopes: Vec<V3> = w
                .sides
                .iter()
                .map(|s| normal(s.pts[0], s.pts[1], s.pts[2]))
                .map(|n| {
                    let l = dot(n, n).sqrt();
                    n.map(|c| c / l)
                })
                .filter(|n| n[2] > 0.01 && n[2] < 0.99)
                .collect();
            assert_eq!(slopes.len(), 1);
            assert!(slopes[0][2] >= 0.7, "too steep to walk: {:?}", slopes[0]);
            let rise = axis(DIRS[d]);
            assert!(dot(slopes[0], rise) < 0.0);
        }
    }

    #[test]
    fn box_faces_point_out() {
        let x = Xform { origin: [0; 3], div: 1.0, add: [0.0; 3] };
        let faces: [FaceMat; 6] = std::array::from_fn(nodraw_face);
        let b = box_solid(&x, [0, 0, 0], [96, 48, 144], &faces);
        for (d, s) in b.sides.iter().enumerate() {
            let n = normal(s.pts[0], s.pts[1], s.pts[2]);
            assert!(dot(n, axis(DIRS[d])) > 0.0, "face {d}");
        }
    }

    #[test]
    fn whole_block_offset() {
        // Cell (5, 70, -3) relative to an origin block lands on a 48-unit lattice point.
        let o = [2i64, 64, -10].map(|c| c * BLOCK as i64);
        let x = Xform { origin: o, div: 1.0, add: [0.0; 3] };
        let p = x.pt([5 * 48, 70 * 48, -3 * 48]);
        assert!(p.iter().all(|c| c.rem_euclid(48.0) == 0.0));
        assert_eq!(p, [144.0, -336.0, 288.0]);
    }
}
