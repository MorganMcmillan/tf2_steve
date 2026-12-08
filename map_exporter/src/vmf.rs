//! Hammer VMF text output.

use std::fmt::Write as _;

pub type V3 = [f64; 3];

pub struct Side {
    /// Three points on the plane, any order: `Solid::new` orients them.
    pub pts: [V3; 3],
    pub material: String,
    pub u: V3,
    pub v: V3,
    /// Hammer units per texel.
    pub scale: f64,
}

pub struct Solid {
    pub sides: Vec<Side>,
}

impl Solid {
    /// Orients every side so its plane normal points away from `inside`.
    pub fn new(mut sides: Vec<Side>, inside: V3) -> Solid {
        for s in &mut sides {
            let [a, b, c] = s.pts;
            if dot(normal(a, b, c), sub(a, inside)) < 0.0 {
                s.pts = [a, c, b];
            }
        }
        Solid { sides }
    }
}

pub fn sub(a: V3, b: V3) -> V3 {
    [a[0] - b[0], a[1] - b[1], a[2] - b[2]]
}
pub fn dot(a: V3, b: V3) -> f64 {
    a[0] * b[0] + a[1] * b[1] + a[2] * b[2]
}
pub fn cross(a: V3, b: V3) -> V3 {
    [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]
}
/// The outward normal VBSP derives from plane points (CMapFile::PlaneFromPoints), unnormalized.
pub fn normal(a: V3, b: V3, c: V3) -> V3 {
    cross(sub(a, b), sub(c, b))
}

pub struct Entity {
    pub kv: Vec<(String, String)>,
    pub solids: Vec<Solid>,
}

impl Entity {
    pub fn new(class: &str, kv: &[(&str, String)]) -> Entity {
        let mut all = vec![("classname".to_string(), class.to_string())];
        all.extend(kv.iter().map(|(k, v)| (k.to_string(), v.clone())));
        Entity { kv: all, solids: vec![] }
    }
}

#[derive(Default)]
pub struct Vmf {
    pub world_kv: Vec<(String, String)>,
    pub world: Vec<Solid>,
    pub entities: Vec<Entity>,
}

fn num(x: f64) -> String {
    let r = x.round();
    if (x - r).abs() < 1e-6 { format!("{}", r as i64) } else { format!("{x}") }
}

fn pt(p: V3) -> String {
    format!("({} {} {})", num(p[0]), num(p[1]), num(p[2]))
}

impl Vmf {
    pub fn brush_count(&self) -> usize {
        self.world.len() + self.entities.iter().map(|e| e.solids.len()).sum::<usize>()
    }

    pub fn side_count(&self) -> usize {
        self.world.iter().chain(self.entities.iter().flat_map(|e| &e.solids)).map(|s| s.sides.len()).sum()
    }

    pub fn to_text(&self) -> String {
        let mut id = 0u64;
        let mut next = || {
            id += 1;
            id
        };
        let mut o = String::new();
        o += "versioninfo\n{\n\t\"editorversion\" \"400\"\n\t\"editorbuild\" \"8864\"\n\t\"mapversion\" \"1\"\n\t\"formatversion\" \"100\"\n\t\"prefab\" \"0\"\n}\n";
        o += "visgroups\n{\n}\nviewsettings\n{\n\t\"bSnapToGrid\" \"1\"\n\t\"bShowGrid\" \"1\"\n\t\"nGridSpacing\" \"48\"\n}\n";
        let solid = |o: &mut String, s: &Solid, next: &mut dyn FnMut() -> u64, indent: &str| {
            let _ = writeln!(o, "{indent}solid\n{indent}{{\n{indent}\t\"id\" \"{}\"", next());
            for side in &s.sides {
                let [a, b, c] = side.pts;
                let _ = write!(
                    o,
                    "{indent}\tside\n{indent}\t{{\n{indent}\t\t\"id\" \"{}\"\n{indent}\t\t\"plane\" \"{} {} {}\"\n{indent}\t\t\"material\" \"{}\"\n\
                     {indent}\t\t\"uaxis\" \"[{} {} {} 0] {}\"\n{indent}\t\t\"vaxis\" \"[{} {} {} 0] {}\"\n\
                     {indent}\t\t\"rotation\" \"0\"\n{indent}\t\t\"lightmapscale\" \"16\"\n{indent}\t\t\"smoothing_groups\" \"0\"\n{indent}\t}}\n",
                    next(),
                    pt(a),
                    pt(b),
                    pt(c),
                    side.material.to_uppercase(),
                    num(side.u[0]),
                    num(side.u[1]),
                    num(side.u[2]),
                    side.scale,
                    num(side.v[0]),
                    num(side.v[1]),
                    num(side.v[2]),
                    side.scale
                );
            }
            let _ = writeln!(o, "{indent}}}");
        };
        let _ = writeln!(o, "world\n{{\n\t\"id\" \"{}\"\n\t\"mapversion\" \"1\"\n\t\"classname\" \"worldspawn\"", next());
        for (k, v) in &self.world_kv {
            let _ = writeln!(o, "\t\"{k}\" \"{v}\"");
        }
        for s in &self.world {
            solid(&mut o, s, &mut next, "\t");
        }
        o += "}\n";
        for e in &self.entities {
            let _ = writeln!(o, "entity\n{{\n\t\"id\" \"{}\"", next());
            for (k, v) in &e.kv {
                let _ = writeln!(o, "\t\"{k}\" \"{v}\"");
            }
            for s in &e.solids {
                solid(&mut o, s, &mut next, "\t");
            }
            o += "}\n";
        }
        o += "cameras\n{\n\t\"activecamera\" \"-1\"\n}\n";
        o
    }
}
