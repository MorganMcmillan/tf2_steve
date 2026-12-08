//! Static prop models (SMD + QC, compiled with TF2's studiomdl) for geometry brushes can't afford:
//! the 3D skybox terrain and leaf canopies. VBSP allows only 8192 brushes; props have no such limit.

use crate::vmf::{cross, dot, sub, Entity, V3};
use std::collections::BTreeSet;
use std::fmt::Write as _;
use std::path::{Path, PathBuf};
use std::process::Command;

/// MAXSTUDIOSKINS in studio.h.
const MAX_MATERIALS: usize = 32;
/// Well under MAXSTUDIOVERTS (65536) even if no vertices weld.
const MAX_QUADS: usize = 12000;

pub struct Quad {
    /// Material name under materials/, e.g. "mc/block/stone".
    pub mat: String,
    /// Counter-clockwise seen from the front (3ds Max / SMD order), Source coordinates.
    pub pts: [V3; 4],
    /// Texture coordinates in texture repeats, v down (Source's convention).
    pub uv: [[f64; 2]; 4],
}

impl Quad {
    /// Orders the corners counter-clockwise as seen from `outward`.
    pub fn facing(mut self, outward: V3) -> Quad {
        let n = cross(sub(self.pts[1], self.pts[0]), sub(self.pts[2], self.pts[0]));
        if dot(n, outward) < 0.0 {
            self.pts.reverse();
            self.uv.reverse();
        }
        self
    }
}

/// The flat name a prop material gets under materials/mc_prop/.
pub fn prop_material(mat: &str) -> String {
    mat.replace('/', "_")
}

/// One compiled model: its source files and where it goes.
pub struct Model {
    pub name: String,
    pub origin: V3,
    pub quads: Vec<Quad>,
    /// Where VRAD samples the model's vertex lighting from (an info_lighting is placed there), if not at each vertex.
    pub lighting: Option<V3>,
}

/// Splits quads into models that fit studiomdl's limits, keeping each group's origin.
/// Translucent quads get models of their own: a model with any translucent material is drawn in the
/// translucent pass whole, sorted by view depth without writing depth, so terrain in the same model
/// could hide the water as the head turned.
pub fn split(name: &str, groups: Vec<(V3, Vec<Quad>)>, translucent: &mut dyn FnMut(&str) -> bool, lighting_z: Option<f64>) -> Vec<Model> {
    // A tile model is lit from the open air above its middle: sampled at each vertex, a corner touching a log or the
    // ground lands inside a brush and the whole merged quad goes black.
    let centre = |o: V3| lighting_z.map(|z| [o[0] + 16.0 * 48.0, o[1] - 16.0 * 48.0, z]);
    let mut models = vec![];
    for (origin, quads) in groups {
        let (clear, solid): (Vec<Quad>, Vec<Quad>) = quads.into_iter().partition(|q| translucent(&q.mat));
        for quads in [solid, clear] {
            let mut cur: Vec<Quad> = vec![];
            let mut mats = BTreeSet::new();
            for q in quads {
                if cur.len() >= MAX_QUADS || (!mats.contains(&q.mat) && mats.len() >= MAX_MATERIALS) {
                    models.push(Model { name: format!("{name}_{}", models.len()), origin, quads: std::mem::take(&mut cur), lighting: centre(origin) });
                    mats.clear();
                }
                mats.insert(q.mat.clone());
                cur.push(q);
            }
            if !cur.is_empty() {
                models.push(Model { name: format!("{name}_{}", models.len()), origin, quads: cur, lighting: centre(origin) });
            }
        }
    }
    models
}

/// studiomdl turns a $staticprop SMD 90 degrees about z (compiled x = -smd y, y = smd x;
/// measured from the hull of a compiled model), so the SMD gets the opposite turn.
fn unrotate(p: V3) -> V3 {
    [p[1], -p[0], p[2]]
}

fn smd(m: &Model) -> String {
    let mut s = String::from("version 1\nnodes\n0 \"root\" -1\nend\nskeleton\ntime 0\n0 0 0 0 0 0 0\nend\ntriangles\n");
    for q in &m.quads {
        let n = cross(sub(q.pts[1], q.pts[0]), sub(q.pts[2], q.pts[0]));
        let len = dot(n, n).sqrt().max(1e-9);
        let n = unrotate(n.map(|c| c / len));
        for tri in [[0, 1, 2], [0, 2, 3]] {
            let _ = writeln!(s, "{}", prop_material(&q.mat));
            for i in tri {
                let p = unrotate(sub(q.pts[i], m.origin));
                // SMD's v grows upward.
                let _ = writeln!(
                    s,
                    "0 {} {} {} {} {} {} {} {}",
                    p[0], p[1], p[2], n[0], n[1], n[2], q.uv[i][0], 1.0 - q.uv[i][1]
                );
            }
        }
    }
    s + "end\n"
}

/// TF2's folder: $TF2_DIR, else Steam's default library.
/// shortcut: other Steam libraries aren't searched; set TF2_DIR for those.
pub fn tf2_dir() -> Option<PathBuf> {
    std::env::var_os("TF2_DIR")
        .map(PathBuf::from)
        .into_iter()
        .chain([PathBuf::from(r"C:\Program Files (x86)\Steam\steamapps\common\Team Fortress 2")])
        .find(|p| p.join("bin/studiomdl.exe").exists())
}

/// Writes modelsrc/<map>/*.smd|qc under `out` and compiles them when `out` has a gameinfo.txt.
/// Returns prop_static entities and any warning.
pub fn write(out: &Path, map: &str, models: &[Model]) -> std::io::Result<(Vec<Entity>, Option<String>)> {
    let src = out.join("modelsrc").join(map);
    std::fs::create_dir_all(&src)?;
    let mut qcs = vec![];
    let mut ents = vec![];
    for m in models {
        std::fs::write(src.join(format!("{}.smd", m.name)), smd(m))?;
        let qc = src.join(format!("{}.qc", m.name));
        std::fs::write(
            &qc,
            format!(
                "$modelname \"mc/{map}/{n}.mdl\"\n$staticprop\n$body body \"{n}.smd\"\n$cdmaterials \"mc_prop\"\n$surfaceprop \"default\"\n$sequence idle \"{n}.smd\"\n",
                n = m.name
            ),
        )?;
        qcs.push(qc);
        let o = m.origin;
        let mut kv = vec![
            ("model", format!("models/mc/{map}/{}.mdl", m.name)),
            ("origin", format!("{} {} {}", o[0], o[1], o[2])),
            ("angles", "0 0 0".into()),
            ("solid", "0".into()),
            ("disableshadows", "1".into()),
            ("fademindist", "-1".into()),
        ];
        if let Some(l) = m.lighting {
            let target = format!("{}_light", m.name);
            ents.push(Entity::new("info_lighting", &[("targetname", target.clone()), ("origin", format!("{} {} {}", l[0], l[1], l[2]))]));
            kv.push(("lightingorigin", target));
        }
        ents.push(Entity::new("prop_static", &kv));
    }
    let warn = if !out.join("gameinfo.txt").exists() {
        Some(format!("{} has no gameinfo.txt, so the props weren't compiled: run studiomdl on {}", out.display(), src.display()))
    } else if let Some(tf2) = tf2_dir() {
        let threads = std::thread::available_parallelism().map_or(4, |n| n.get());
        let failed: Vec<String> = std::thread::scope(|scope| {
            let jobs: Vec<_> = qcs
                .chunks(qcs.len().div_ceil(threads).max(1))
                .map(|chunk| {
                    let exe = tf2.join("bin/studiomdl.exe");
                    scope.spawn(move || {
                        chunk
                            .iter()
                            .filter(|qc| {
                                !Command::new(&exe).args(["-nop4", "-game"]).arg(out).arg(qc).output().is_ok_and(|o| o.status.success())
                            })
                            .map(|qc| qc.display().to_string())
                            .collect::<Vec<_>>()
                    })
                })
                .collect();
            jobs.into_iter().flat_map(|j| j.join().unwrap()).collect()
        });
        (!failed.is_empty()).then(|| format!("studiomdl failed on {}", failed.join(", ")))
    } else {
        Some("TF2's studiomdl.exe wasn't found (set TF2_DIR), so the props weren't compiled".into())
    };
    Ok((ents, warn))
}

#[cfg(test)]
mod tests {
    use super::*;

    fn quad(mat: &str) -> Quad {
        Quad { mat: mat.into(), pts: [[0.0; 3]; 4], uv: [[0.0; 2]; 4] }
    }

    #[test]
    fn splits_at_material_limit() {
        let quads = (0..40).map(|i| quad(&format!("m{i}"))).collect();
        let models = split("sky", vec![([0.0; 3], quads)], &mut |_| false, None);
        assert_eq!(models.iter().map(|m| m.quads.len()).collect::<Vec<_>>(), vec![32, 8]);
    }

    #[test]
    fn faces_outward() {
        let q = Quad { mat: "m".into(), pts: [[0.0, 0.0, 0.0], [0.0, 1.0, 0.0], [1.0, 1.0, 0.0], [1.0, 0.0, 0.0]], uv: [[0.0; 2]; 4] }
            .facing([0.0, 0.0, 1.0]);
        let n = cross(sub(q.pts[1], q.pts[0]), sub(q.pts[2], q.pts[0]));
        assert!(n[2] > 0.0);
    }
}
