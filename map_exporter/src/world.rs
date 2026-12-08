//! Reads block states from a Minecraft 26.3 world.
//! Format from decompiled-26.3: RegionFile, RegionFileVersion, SerializableChunkData, PalettedContainer, Strategy.

use serde::Deserialize;
use std::collections::{BTreeMap, HashMap};
use std::fs::File;
use std::io::{self, Read, Seek, SeekFrom};
use std::path::{Path, PathBuf};

pub type StateId = u16;
/// Air, cave_air and void_air all map here.
pub const AIR: StateId = 0;

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub enum SectionInfo {
    Air,
    Uniform(StateId),
    Mixed,
}

#[derive(Clone, Debug, PartialEq, Eq, Hash, PartialOrd, Ord)]
pub struct BlockState {
    /// Without the "minecraft:" namespace.
    pub name: String,
    pub props: BTreeMap<String, String>,
}

impl BlockState {
    pub fn prop(&self, key: &str) -> Option<&str> {
        self.props.get(key).map(String::as_str)
    }
}

enum Section {
    Uniform(StateId),
    Packed(Box<[StateId; 4096]>),
}

#[derive(Default)]
struct Chunk {
    sections: HashMap<i32, Section>,
}

pub struct World {
    /// None for a schematic: all its chunks are already in `chunks`.
    region_dir: Option<PathBuf>,
    pub states: Vec<BlockState>,
    state_ids: HashMap<BlockState, StateId>,
    /// None = not generated (or not fully generated): reads as air.
    chunks: HashMap<(i32, i32), Option<Chunk>>,
}

impl World {
    fn empty(region_dir: Option<PathBuf>) -> World {
        let air = BlockState { name: "air".into(), props: BTreeMap::new() };
        World { region_dir, states: vec![air.clone()], state_ids: HashMap::from([(air, AIR)]), chunks: HashMap::new() }
    }

    /// `world` is the save folder (the one holding level.dat), or a Sponge .schem file.
    pub fn open(world: &Path) -> io::Result<World> {
        if world.is_file() {
            return World::from_schematic(&std::fs::read(world)?);
        }
        // 26.3 keeps each dimension under dimensions/<namespace>/<path> (DimensionType.getStorageFolder).
        let candidates = [world.join("dimensions/minecraft/overworld/region"), world.join("region")];
        let region_dir = candidates
            .iter()
            .find(|p| p.is_dir())
            .cloned()
            .ok_or_else(|| io::Error::new(io::ErrorKind::NotFound, format!("no Overworld region folder in {}", world.display())))?;
        Ok(World::empty(Some(region_dir)))
    }

    /// A gzipped Sponge schematic (v2 or v3) as the whole world: its min corner at 0,0,0, air everywhere else.
    fn from_schematic(gz: &[u8]) -> io::Result<World> {
        let mut bytes = Vec::new();
        flate2::read::GzDecoder::new(gz).read_to_end(&mut bytes)?;
        let parse = |e: fastnbt::error::Error| bad(format!("not a Sponge schematic: {e}"));
        let s = match fastnbt::from_bytes::<SchemV3Root>(&bytes) {
            Ok(r) => r.schematic,
            Err(_) => fastnbt::from_bytes::<Schem>(&bytes).map_err(parse)?,
        };
        let (palette, data) = match (s.blocks, s.palette, s.block_data) {
            (Some(b), _, _) => (b.palette, b.data),
            (None, Some(p), Some(d)) => (p, d),
            _ => return Err(bad("schematic has no block palette or data")),
        };
        let (w, h, l) = (s.width as u16 as i32, s.height as u16 as i32, s.length as u16 as i32);
        let mut world = World::empty(None);
        let mut ids = vec![AIR; palette.values().map(|&i| i as usize + 1).max().unwrap_or(0)];
        // Panes, bars and fences written without connection properties (mcschematic does this) would stand as lone posts.
        let mut bare = vec![false; ids.len()];
        for (key, i) in palette {
            bare[i as usize] = connects(&key) && !key.contains("north=");
            // "minecraft:oak_stairs[facing=east,half=bottom]"
            let (name, props) = key.split_once('[').map_or((key.as_str(), ""), |(n, p)| (n, p.trim_end_matches(']')));
            let props = props.split(',').filter_map(|kv| kv.split_once('=')).map(|(k, v)| (k.to_string(), v.to_string())).collect();
            *ids.get_mut(i as usize).ok_or_else(|| bad("negative palette index"))? = world.intern(name, props);
        }
        let mut posts = Vec::new();
        let mut bytes = data.iter().map(|&b| b as u8);
        for idx in 0..w * h * l {
            // Varints, LEB128.
            let (mut v, mut shift) = (0usize, 0);
            loop {
                let b = bytes.next().ok_or_else(|| bad("schematic block data truncated"))?;
                v |= ((b & 0x7F) as usize) << shift;
                shift += 7;
                if b & 0x80 == 0 {
                    break;
                }
            }
            let id = *ids.get(v).ok_or_else(|| bad(format!("palette index {v} out of range")))?;
            if id == AIR {
                continue;
            }
            let (x, z, y) = (idx % w, idx / w % l, idx / (w * l));
            world.put(x, y, z, id);
            if bare[v] {
                posts.push([x, y, z]);
            }
        }
        // shortcut: any solid-looking neighbour counts as something to connect to (doors, stairs, slabs too); use the block shapes if that looks wrong.
        for [x, y, z] in posts {
            let id = world.get(x, y, z);
            let me = world.states[id as usize].clone();
            let mut props = me.props.clone();
            for (key, dx, dz) in [("north", 0, -1), ("south", 0, 1), ("west", -1, 0), ("east", 1, 0)] {
                let nid = world.get(x + dx, y, z + dz);
                let n = &world.states[nid as usize].name;
                let on = n != "air" && !matches!(n.as_str(), "water" | "lava") && (!connects(n) || n.ends_with("_pane") == me.name.ends_with("_pane") && n.ends_with("_fence") == me.name.ends_with("_fence"));
                props.insert(key.into(), on.to_string());
            }
            let id = world.intern(&me.name, props);
            world.put(x, y, z, id);
        }
        Ok(world)
    }

    fn put(&mut self, x: i32, y: i32, z: i32, id: StateId) {
        let chunk = self.chunks.entry((x >> 4, z >> 4)).or_insert_with(|| Some(Chunk::default())).as_mut().unwrap();
        let Section::Packed(cells) = chunk.sections.entry(y >> 4).or_insert_with(|| Section::Packed(Box::new([AIR; 4096]))) else { unreachable!() };
        cells[(((y & 15) << 8) | ((z & 15) << 4) | (x & 15)) as usize] = id;
    }

    /// Properties the state leaves out take the block's default (StateDefinition's codec does the same).
    pub fn intern(&mut self, name: &str, mut props: BTreeMap<String, String>) -> StateId {
        let name = name.strip_prefix("minecraft:").unwrap_or(name);
        if matches!(name, "air" | "cave_air" | "void_air") {
            return AIR;
        }
        if let Some(defaults) = block_defaults().get(name) {
            for (k, v) in defaults {
                props.entry(k.clone()).or_insert_with(|| v.clone());
            }
        }
        let state = BlockState { name: name.to_string(), props };
        if let Some(&id) = self.state_ids.get(&state) {
            return id;
        }
        let id = StateId::try_from(self.states.len()).expect("more than 65535 distinct block states");
        self.states.push(state.clone());
        self.state_ids.insert(state, id);
        id
    }

    /// Drops cached chunks north of chunk row `cz` (the panorama walks rows south and can't keep them all).
    pub fn forget_rows_before(&mut self, cz: i32) {
        if self.region_dir.is_none() {
            return; // a schematic's chunks can't be read again
        }
        self.chunks.retain(|k, _| k.1 >= cz);
    }

    /// What a 16-block-tall section holds, so callers can skip air and walk only the surface of solid rock.
    pub fn section_info(&mut self, cx: i32, sy: i32, cz: i32) -> SectionInfo {
        self.ensure_chunk((cx, cz));
        match self.chunks.get(&(cx, cz)) {
            Some(Some(chunk)) => match chunk.sections.get(&sy) {
                None | Some(Section::Uniform(AIR)) => SectionInfo::Air,
                Some(Section::Uniform(id)) => SectionInfo::Uniform(*id),
                Some(Section::Packed(_)) => SectionInfo::Mixed,
            },
            _ => SectionInfo::Air,
        }
    }

    /// The block at (x, y, z), loading its chunk if needed. Missing chunks read as air.
    pub fn get(&mut self, x: i32, y: i32, z: i32) -> StateId {
        let key = (x >> 4, z >> 4);
        self.ensure_chunk(key);
        let Some(Some(chunk)) = self.chunks.get(&key) else { return AIR };
        match chunk.sections.get(&(y >> 4)) {
            None => AIR,
            Some(Section::Uniform(id)) => *id,
            Some(Section::Packed(ids)) => ids[(((y & 15) << 8) | ((z & 15) << 4) | (x & 15)) as usize],
        }
    }

    fn ensure_chunk(&mut self, key: (i32, i32)) {
        if !self.chunks.contains_key(&key) {
            let chunk = match self.load_chunk(key.0, key.1) {
                Ok(c) => c,
                Err(e) => {
                    eprintln!("warning: chunk {},{} unreadable, treated as empty: {e}", key.0, key.1);
                    None
                }
            };
            self.chunks.insert(key, chunk);
        }
    }

    fn load_chunk(&mut self, cx: i32, cz: i32) -> io::Result<Option<Chunk>> {
        let Some(dir) = &self.region_dir else { return Ok(None) };
        let Some(bytes) = read_chunk_nbt(dir, cx, cz)? else { return Ok(None) };
        let nbt: ChunkNbt = fastnbt::from_bytes(&bytes).map_err(|e| io::Error::new(io::ErrorKind::InvalidData, e.to_string()))?;
        // Proto-chunks at the edge of generation are missing features and surface blocks.
        if nbt.status.as_deref().map_or(true, |s| s.trim_start_matches("minecraft:") != "full") {
            return Ok(None);
        }
        let mut chunk = Chunk::default();
        for s in nbt.sections {
            let Some(bs) = s.block_states else { continue };
            let palette: Vec<StateId> = bs
                .palette
                .into_iter()
                .map(|p| match p {
                    StateNbt::Default(name) | StateNbt::Wrapped { name } => self.intern(&name, BTreeMap::new()),
                    StateNbt::Full { name, props } => self.intern(&name, props),
                })
                .collect();
            let section = if palette.len() == 1 {
                Section::Uniform(palette[0])
            } else {
                let data = bs.data.ok_or_else(|| bad("section has a palette but no data"))?;
                let idx = unpack_indices(palette.len(), &data).map_err(bad)?;
                let mut ids = Box::new([AIR; 4096]);
                for (o, i) in ids.iter_mut().zip(idx) {
                    *o = palette[i as usize];
                }
                Section::Packed(ids)
            };
            chunk.sections.insert(s.y as i32, section);
        }
        Ok(Some(chunk))
    }
}

#[derive(Deserialize)]
struct SchemV3Root {
    #[serde(rename = "Schematic")]
    schematic: Schem,
}

/// Sponge v2 keeps Palette/BlockData at the top; v3 nests them under Blocks as Palette/Data.
#[derive(Deserialize)]
struct Schem {
    #[serde(rename = "Width")]
    width: i16,
    #[serde(rename = "Height")]
    height: i16,
    #[serde(rename = "Length")]
    length: i16,
    #[serde(rename = "Blocks")]
    blocks: Option<SchemBlocks>,
    #[serde(rename = "Palette")]
    palette: Option<HashMap<String, i32>>,
    #[serde(rename = "BlockData")]
    block_data: Option<fastnbt::ByteArray>,
}

#[derive(Deserialize)]
struct SchemBlocks {
    #[serde(rename = "Palette")]
    palette: HashMap<String, i32>,
    #[serde(rename = "Data")]
    data: fastnbt::ByteArray,
}

/// Blocks whose north/south/east/west properties the game derives from their neighbours.
fn connects(name: &str) -> bool {
    let n = name.strip_prefix("minecraft:").unwrap_or(name).split('[').next().unwrap();
    n.ends_with("_pane") || n == "iron_bars" || n.ends_with("_fence") || n == "glass_pane"
}

fn bad(msg: impl ToString) -> io::Error {
    io::Error::new(io::ErrorKind::InvalidData, msg.to_string())
}

#[derive(Deserialize)]
struct ChunkNbt {
    #[serde(rename = "Status")]
    status: Option<String>,
    #[serde(default)]
    sections: Vec<SectionNbt>,
}

#[derive(Deserialize)]
struct SectionNbt {
    #[serde(rename = "Y")]
    y: i8,
    block_states: Option<PalettedNbt>,
}

#[derive(Deserialize)]
struct PalettedNbt {
    palette: Vec<StateNbt>,
    data: Option<fastnbt::LongArray>,
}

/// BlockState.CODEC: a bare block name for its default state, else {id, properties}.
/// In a palette mixing both, NBT's single-type lists wrap the bare names as {"": name}.
/// Name/Properties is the pre-26 spelling, for chunks the game hasn't upgraded yet.
#[derive(Deserialize)]
#[serde(untagged)]
enum StateNbt {
    Default(String),
    Wrapped {
        #[serde(rename = "")]
        name: String,
    },
    Full {
        #[serde(rename = "id", alias = "Name")]
        name: String,
        #[serde(rename = "properties", alias = "Properties", default)]
        props: BTreeMap<String, String>,
    },
}

/// Default properties per block, from gen_block_defaults.py.
fn block_defaults() -> &'static HashMap<String, BTreeMap<String, String>> {
    static D: std::sync::OnceLock<HashMap<String, BTreeMap<String, String>>> = std::sync::OnceLock::new();
    D.get_or_init(|| serde_json::from_str(include_str!("../block_defaults.json")).expect("block_defaults.json"))
}

/// Bits per entry on disk: Strategy.createForBlockStates via getConfigurationForPaletteSize.
fn bits_on_disk(palette_len: usize) -> u32 {
    if palette_len <= 1 {
        0
    } else {
        (usize::BITS - (palette_len - 1).leading_zeros()).max(4)
    }
}

/// SimpleBitStorage: values never straddle longs; low bits first.
fn unpack_indices(palette_len: usize, data: &[i64]) -> Result<Vec<u16>, String> {
    let bits = bits_on_disk(palette_len);
    let per_long = (64 / bits) as usize;
    let need = 4096usize.div_ceil(per_long);
    if data.len() != need {
        return Err(format!("expected {need} longs for {bits} bits, got {}", data.len()));
    }
    let mask = (1u64 << bits) - 1;
    (0..4096)
        .map(|i| {
            let v = (data[i / per_long] as u64 >> ((i % per_long) as u32 * bits)) & mask;
            if (v as usize) < palette_len { Ok(v as u16) } else { Err(format!("palette index {v} out of {palette_len}")) }
        })
        .collect()
}

/// The decompressed NBT of chunk (cx, cz), or None if it was never saved.
fn read_chunk_nbt(region_dir: &Path, cx: i32, cz: i32) -> io::Result<Option<Vec<u8>>> {
    let path = region_dir.join(format!("r.{}.{}.mca", cx >> 5, cz >> 5));
    let mut f = match File::open(&path) {
        Ok(f) => f,
        Err(e) if e.kind() == io::ErrorKind::NotFound => return Ok(None),
        Err(e) => return Err(e),
    };
    let mut word = [0u8; 4];
    f.seek(SeekFrom::Start((((cx & 31) + (cz & 31) * 32) * 4) as u64))?;
    f.read_exact(&mut word)?;
    let offset = u32::from_be_bytes(word);
    if offset == 0 {
        return Ok(None);
    }
    let (sector, count) = ((offset >> 8) as u64, (offset & 0xFF) as usize);
    f.seek(SeekFrom::Start(sector * 4096))?;
    let mut buf = vec![0u8; count * 4096];
    let n = f.read(&mut buf)?;
    buf.truncate(n);
    if buf.len() < 5 {
        return Err(bad("chunk header truncated"));
    }
    let length = u32::from_be_bytes(buf[0..4].try_into().unwrap()) as usize;
    if length == 0 {
        return Ok(None);
    }
    let version = buf[4];
    let stream: Vec<u8> = if version & 0x80 != 0 {
        std::fs::read(region_dir.join(format!("c.{cx}.{cz}.mcc")))?
    } else {
        buf.get(5..4 + length).ok_or_else(|| bad("chunk stream truncated"))?.to_vec()
    };
    decompress(version & 0x7F, &stream).map(Some)
}

fn decompress(version: u8, data: &[u8]) -> io::Result<Vec<u8>> {
    let mut out = Vec::new();
    match version {
        1 => {
            flate2::read::GzDecoder::new(data).read_to_end(&mut out)?;
        }
        2 => {
            flate2::read::ZlibDecoder::new(data).read_to_end(&mut out)?;
        }
        3 => out = data.to_vec(),
        4 => out = lz4_block_stream(data)?,
        v => return Err(bad(format!("unsupported chunk compression {v}"))),
    }
    Ok(out)
}

/// net.jpountz LZ4BlockInputStream: repeated "LZ4Block" + token + LE compressed len + LE raw len + checksum + payload.
fn lz4_block_stream(mut data: &[u8]) -> io::Result<Vec<u8>> {
    let mut out = Vec::new();
    while !data.is_empty() {
        if data.len() < 21 || &data[..8] != b"LZ4Block" {
            return Err(bad("bad LZ4Block header"));
        }
        let method = data[8] & 0xF0;
        let clen = u32::from_le_bytes(data[9..13].try_into().unwrap()) as usize;
        let rlen = u32::from_le_bytes(data[13..17].try_into().unwrap()) as usize;
        let payload = data.get(21..21 + clen).ok_or_else(|| bad("LZ4Block truncated"))?;
        match method {
            0x10 => out.extend_from_slice(payload),
            0x20 => out.extend(lz4_flex::block::decompress(payload, rlen).map_err(bad)?),
            m => return Err(bad(format!("unknown LZ4Block method {m:#x}"))),
        }
        data = &data[21 + clen..];
        if rlen == 0 {
            break; // end marker
        }
    }
    Ok(out)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn default_states() {
        let mut w = World::empty(None);
        let id = w.intern("minecraft:oak_stairs", BTreeMap::from([("facing".into(), "east".into())]));
        let st = &w.states[id as usize];
        assert_eq!(st.prop("facing"), Some("east"));
        assert_eq!(st.prop("half"), Some("bottom"));
    }

    #[test]
    fn schematic_v2() {
        use std::io::Write;
        // 130 palette entries so index 129 needs a two-byte varint; 2x1x2 blocks: [stone, air / 129, stairs].
        let root = fastnbt::nbt!({
            "Width": 2i16, "Height": 1i16, "Length": 2i16,
            "Palette": { "minecraft:air": 0, "minecraft:stone": 1, "minecraft:oak_stairs[facing=east]": 129 },
            "BlockData": fastnbt::ByteArray::new(vec![1, 0, 0x81u8 as i8, 0x01, 1]),
        });
        let mut gz = flate2::write::GzEncoder::new(Vec::new(), flate2::Compression::fast());
        gz.write_all(&fastnbt::to_bytes(&root).unwrap()).unwrap();
        let mut w = World::from_schematic(&gz.finish().unwrap()).unwrap();
        let (stone, air, stairs, stone2) = (w.get(0, 0, 0), w.get(1, 0, 0), w.get(0, 0, 1), w.get(1, 0, 1));
        assert_eq!(w.states[stone as usize].name, "stone");
        assert_eq!(air, AIR);
        assert_eq!(w.states[stairs as usize].prop("facing"), Some("east"));
        assert_eq!(stone2, stone);
        assert_eq!(w.get(50, 0, 0), AIR);
    }

    #[test]
    fn panes_connect() {
        use std::io::Write;
        // pane, pane, stone in a row along x.
        let root = fastnbt::nbt!({
            "Width": 3i16, "Height": 1i16, "Length": 1i16,
            "Palette": { "minecraft:glass_pane": 0, "minecraft:stone": 1 },
            "BlockData": fastnbt::ByteArray::new(vec![0, 0, 1]),
        });
        let mut gz = flate2::write::GzEncoder::new(Vec::new(), flate2::Compression::fast());
        gz.write_all(&fastnbt::to_bytes(&root).unwrap()).unwrap();
        let mut w = World::from_schematic(&gz.finish().unwrap()).unwrap();
        let first = w.get(0, 0, 0);
        let second = w.get(1, 0, 0);
        let (a, b) = (&w.states[first as usize], &w.states[second as usize]);
        assert_eq!((a.prop("east"), a.prop("west"), a.prop("north")), (Some("true"), Some("false"), Some("false")));
        assert_eq!((b.prop("east"), b.prop("west")), (Some("true"), Some("true")));
        assert_eq!(w.get(0, -1, 0), AIR);
    }

    #[test]
    fn bits() {
        assert_eq!([1, 2, 16, 17, 32, 33, 256, 257].map(bits_on_disk), [0, 4, 4, 5, 5, 6, 8, 9]);
    }

    #[test]
    fn unpack_4_bits() {
        // 16 values per long, entry 0 in the low nibble.
        let data = vec![0xFEDC_BA98_7654_3210u64 as i64; 256];
        let idx = unpack_indices(16, &data).unwrap();
        assert_eq!(&idx[..17], &[0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 0]);
    }

    #[test]
    fn unpack_5_bits_padding() {
        // 12 values per long; the top 4 bits are padding.
        let mut long = 0u64;
        for i in 0..12u64 {
            long |= (i + 5) << (i * 5);
        }
        let data = vec![long as i64; 342];
        let idx = unpack_indices(17, &data).unwrap();
        assert_eq!(idx[11], 16);
        assert_eq!(idx[12], 5);
        assert!(unpack_indices(17, &data[..341]).is_err());
    }
}
