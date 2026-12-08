//! Source materials (VTF + VMT) for the Minecraft textures a map uses.

use crate::assets::{Alpha, Assets, Layer};
use image::{imageops, Rgba, RgbaImage};
use std::collections::BTreeMap;
use std::io;
use std::path::Path;

pub const NODRAW: &str = "tools/toolsnodraw";
pub const SKYBOX: &str = "tools/toolsskybox";
pub const PLAYERCLIP: &str = "tools/toolsplayerclip";
pub const TRIGGER: &str = "tools/tooltrigger";
/// Our copy of TF2's water_2fort (tf2_misc_dir.vpk), written by `write_water`: same normal map, refraction
/// and animation, but fogged blue and opaque within about three blocks instead of eight, and with no $envmap (the map has no cubemaps, so
/// it would reflect the purple missing texture).
pub const WATER: &str = "mc/water";

pub fn write_water(out: &Path) -> std::io::Result<()> {
    let text = r#""Water"
{
	"%compilewater" 1
	"%tooltexture" "dev/tfwater_normal"
	"$abovewater" 1
	"$refracttexture" "_rt_WaterRefraction"
	"$refractamount" ".32"
	"$refractblur" "1"
	"$scale" "[1 1]"
	"$normalmap" "water/tfwater001_normal"
	"$surfaceprop" "water"
	"$bottommaterial" "water/water_2fort_beneath.vmt"
	"$bumpframe" "0"
	"$fogenable" 1
	"$fogcolor" "{30 60 130}"
	"$fogstart" "-48"
	"$fogend" "100"
	"$temp" "[0 0]"
	"$curr" 0.0
	"$curr2" 0.0
	"Proxies"
	{
		"AnimatedTexture"
		{
			"animatedtexturevar" "$normalmap"
			"animatedtextureframenumvar" "$bumpframe"
			"animatedtextureframerate" 30.00
		}
		"Sine"
		{
			"sineperiod" "24"
			"sinemin" -0.5
			"sinemax" 0.5
			"resultVar" "$curr"
		}
		"Sine"
		{
			"sineperiod" "16"
			"sinemin" 0.5
			"sinemax" -0.5
			"resultVar" "$curr2"
		}
		"Equals"
		{
			"srcVar1" "$curr2"
			"resultVar" "$temp[0]"
		}
		"Equals"
		{
			"srcVar1" "$curr"
			"resultVar" "$temp[1]"
		}
		"TextureTransform"
		{
			"translateVar" "$temp"
			"resultVar" "$bumptransform"
		}
		"WaterLOD"
		{
			"dummy" 0
		}
	}
}
"#;
    let path = out.join("materials/mc/water.vmt");
    std::fs::create_dir_all(path.parent().unwrap())?;
    std::fs::write(path, text)
}

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub enum Shader {
    Lit,
    /// Lava glows; skybox faces are pre-lit.
    Unlit,
}

struct MatDef {
    layers: Vec<Layer>,
    shader: Shader,
    /// Also used on a static prop: needs a VertexLitGeneric twin in mc_prop/.
    prop: bool,
}

#[derive(Default)]
pub struct Materials {
    used: BTreeMap<String, MatDef>,
}

fn hex(t: [u8; 3]) -> String {
    format!("_t{:02x}{:02x}{:02x}", t[0], t[1], t[2])
}

/// "block/grass_block_side" + overlay -> "mc/block/grass_block_side__grass_block_side_overlay_t91bd59".
pub fn material_name(layers: &[Layer], shader: Shader) -> String {
    let mut name = format!("mc/{}", layers[0].tex);
    for (i, l) in layers.iter().enumerate() {
        if i > 0 {
            name += "__";
            name += l.tex.rsplit('/').next().unwrap_or(&l.tex);
        }
        if let Some(t) = l.tint {
            name += &hex(t);
        }
    }
    if shader == Shader::Unlit {
        name += "_unlit";
    }
    name
}

impl Materials {
    /// Registers a face's material; returns its name and texture width in pixels.
    pub fn face(&mut self, assets: &mut Assets, layers: &[Layer], shader: Shader) -> (String, u32) {
        let name = material_name(layers, shader);
        let width = assets.texture(&layers[0].tex).map_or(16, |i| i.width().next_power_of_two());
        self.used.entry(name.clone()).or_insert_with(|| MatDef { layers: layers.to_vec(), shader, prop: false });
        (name, width)
    }

    pub fn mark_prop(&mut self, name: &str) {
        if let Some(d) = self.used.get_mut(name) {
            d.prop = true;
        }
    }

    /// Whether a registered material's texture has partial alpha.
    pub fn translucent(&self, assets: &mut Assets, name: &str) -> bool {
        self.used.get(name).is_some_and(|d| alpha_class(&composite(assets, &d.layers)) == Alpha::Translucent)
    }

    pub fn len(&self) -> usize {
        self.used.len()
    }

    pub fn write(&self, assets: &mut Assets, out: &Path) -> io::Result<()> {
        for (name, def) in &self.used {
            let img = composite(assets, &def.layers);
            let class = alpha_class(&img);
            write_vtf(&out.join(format!("materials/{name}.vtf")), &img, false, true)?;
            let mut params = vec![("$basetexture", name.clone())];
            match class {
                Alpha::Opaque => {}
                Alpha::Cutout => params.push(("$alphatest", "1".into())),
                Alpha::Translucent => params.push(("$translucent", "1".into())),
            }
            if class != Alpha::Opaque {
                params.push(("$nocull", "1".into()));
            }
            let shader = if def.shader == Shader::Unlit { "UnlitGeneric" } else { "LightmappedGeneric" };
            write_vmt(&out.join(format!("materials/{name}.vmt")), shader, &params)?;
            if def.prop {
                let shader = if def.shader == Shader::Unlit { "UnlitGeneric" } else { "VertexLitGeneric" };
                let flat = crate::props::prop_material(name);
                write_vmt(&out.join(format!("materials/mc_prop/{flat}.vmt")), shader, &params)?;
            }
        }
        Ok(())
    }
}

/// Layers alpha-blended bottom to top, each multiplied by its tint.
pub fn composite(assets: &mut Assets, layers: &[Layer]) -> RgbaImage {
    let mut out: Option<RgbaImage> = None;
    for l in layers {
        let Some(src) = assets.texture(&l.tex).cloned() else { continue };
        let mut src = pow2(src);
        if let Some(t) = l.tint {
            for p in src.pixels_mut() {
                for c in 0..3 {
                    p[c] = (p[c] as u32 * t[c] as u32 / 255) as u8;
                }
            }
        }
        match &mut out {
            None => out = Some(src),
            Some(base) => {
                let src = if src.dimensions() != base.dimensions() {
                    imageops::resize(&src, base.width(), base.height(), imageops::FilterType::Nearest)
                } else {
                    src
                };
                imageops::overlay(base, &src, 0, 0);
            }
        }
    }
    // A missing texture shows up as magenta, like Minecraft's.
    out.unwrap_or_else(|| RgbaImage::from_pixel(16, 16, Rgba([255, 0, 255, 255])))
}

fn pow2(img: RgbaImage) -> RgbaImage {
    let (w, h) = (img.width().next_power_of_two(), img.height().next_power_of_two());
    if (w, h) == img.dimensions() { img } else { imageops::resize(&img, w, h, imageops::FilterType::Nearest) }
}

pub fn alpha_class(img: &RgbaImage) -> Alpha {
    let mut class = Alpha::Opaque;
    for p in img.pixels() {
        match p[3] {
            255 => {}
            0 => class = Alpha::Cutout,
            _ => return Alpha::Translucent,
        }
    }
    class
}

const VTF_FLAG_POINTSAMPLE: u32 = 0x0001;
const VTF_FLAG_CLAMPS: u32 = 0x0004;
const VTF_FLAG_CLAMPT: u32 = 0x0008;
const VTF_FLAG_NOMIP: u32 = 0x0100;
const VTF_FLAG_NOLOD: u32 = 0x0200;
const VTF_FLAG_EIGHTBITALPHA: u32 = 0x2000;
const IMAGE_FORMAT_BGRA8888: u32 = 12;

/// Uncompressed BGRA8888 VTF 7.2, one mip level: the format of write_vtf in
/// tools/extract_minecraft_assets.py. Point-sampled for pixel art, filtered for skybox faces.
pub fn write_vtf(path: &Path, img: &RgbaImage, clamp: bool, point_sample: bool) -> io::Result<()> {
    let (w, h) = img.dimensions();
    assert!(w.is_power_of_two() && h.is_power_of_two(), "{}: {w}x{h} is not a power of two", path.display());
    let mut flags = VTF_FLAG_NOMIP | VTF_FLAG_NOLOD;
    if point_sample {
        flags |= VTF_FLAG_POINTSAMPLE;
    }
    if clamp {
        flags |= VTF_FLAG_CLAMPS | VTF_FLAG_CLAMPT;
    }
    if img.pixels().any(|p| p[3] < 255) {
        flags |= VTF_FLAG_EIGHTBITALPHA;
    }
    let n = (w * h) as f64;
    let mut reflect = [0f64; 3];
    for p in img.pixels() {
        for c in 0..3 {
            reflect[c] += p[c] as f64;
        }
    }
    let reflect = reflect.map(|s| ((s / n) / 255.0).powf(2.2) as f32);

    let mut b = Vec::with_capacity(80 + (w * h * 4) as usize);
    b.extend_from_slice(b"VTF\0");
    for v in [7u32, 2, 80] {
        b.extend_from_slice(&v.to_le_bytes());
    }
    b.extend_from_slice(&(w as u16).to_le_bytes());
    b.extend_from_slice(&(h as u16).to_le_bytes());
    b.extend_from_slice(&flags.to_le_bytes());
    b.extend_from_slice(&1u16.to_le_bytes()); // frames
    b.extend_from_slice(&0u16.to_le_bytes()); // first frame
    b.extend_from_slice(&[0; 4]);
    for r in reflect {
        b.extend_from_slice(&r.to_le_bytes());
    }
    b.extend_from_slice(&[0; 4]);
    b.extend_from_slice(&1f32.to_le_bytes()); // bumpmap scale
    b.extend_from_slice(&IMAGE_FORMAT_BGRA8888.to_le_bytes());
    b.push(1); // mip count
    b.extend_from_slice(&0xFFFF_FFFFu32.to_le_bytes()); // no low-res thumbnail
    b.extend_from_slice(&[0, 0]);
    b.extend_from_slice(&1u16.to_le_bytes()); // depth
    b.resize(80, 0);
    for p in img.pixels() {
        b.extend_from_slice(&[p[2], p[1], p[0], p[3]]);
    }
    if let Some(dir) = path.parent() {
        std::fs::create_dir_all(dir)?;
    }
    std::fs::write(path, b)
}

pub fn write_vmt(path: &Path, shader: &str, params: &[(&str, String)]) -> io::Result<()> {
    let mut s = format!("\"{shader}\"\n{{\n");
    for (k, v) in params {
        s += &format!("\t\"{k}\" \"{v}\"\n");
    }
    s += "}\n";
    if let Some(dir) = path.parent() {
        std::fs::create_dir_all(dir)?;
    }
    std::fs::write(path, s)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn vtf_header() {
        let dir = std::env::temp_dir().join("map_exporter_vtf_test");
        let p = dir.join("t.vtf");
        write_vtf(&p, &RgbaImage::from_pixel(16, 16, Rgba([10, 20, 30, 255])), false, true).unwrap();
        let b = std::fs::read(&p).unwrap();
        assert_eq!(b.len(), 80 + 16 * 16 * 4);
        assert_eq!(&b[..4], b"VTF\0");
        assert_eq!(u32::from_le_bytes(b[12..16].try_into().unwrap()), 80);
        assert_eq!(u32::from_le_bytes(b[52..56].try_into().unwrap()), IMAGE_FORMAT_BGRA8888);
        assert_eq!(b[56], 1);
        assert_eq!(&b[80..84], &[30, 20, 10, 255]);
        std::fs::remove_dir_all(dir).ok();
    }

    #[test]
    fn names() {
        let l = |t: &str, tint| Layer { tex: t.into(), tint };
        assert_eq!(material_name(&[l("block/stone", None)], Shader::Lit), "mc/block/stone");
        assert_eq!(
            material_name(&[l("block/grass_block_side", None), l("block/grass_block_side_overlay", Some([0x91, 0xbd, 0x59]))], Shader::Lit),
            "mc/block/grass_block_side__grass_block_side_overlay_t91bd59"
        );
    }
}
