//! The Overworld's sky at a given time of day, sampled from the game's own data: the `day` timeline
//! and the Overworld dimension's base values, both read from the client jar.

use serde_json::Value;
use std::io::Read;
use std::path::Path;

pub const PERIOD: f32 = 24000.0;

/// Everything the sky render and the lighting need. Colours are RGBA in 0..1; angles in degrees.
#[derive(Clone, Debug)]
pub struct SkyState {
    pub sky: [f32; 4],
    pub fog: [f32; 4],
    pub cloud: [f32; 4],
    pub sunrise: [f32; 4],
    pub sky_light: [f32; 4],
    pub sky_light_factor: f32,
    pub sun_angle: f32,
    pub moon_angle: f32,
    pub star_angle: f32,
    pub star_brightness: f32,
    pub cloud_height: f32,
}

fn json(jar: &Path, name: &str) -> Result<Value, String> {
    let mut zip = zip::ZipArchive::new(std::fs::File::open(jar).map_err(|e| format!("{}: {e}", jar.display()))?).map_err(|e| e.to_string())?;
    let mut text = String::new();
    zip.by_name(name).map_err(|e| format!("{name}: {e}"))?.read_to_string(&mut text).map_err(|e| e.to_string())?;
    serde_json::from_str(&text).map_err(|e| format!("{name}: {e}"))
}

fn argb(v: &Value) -> [f32; 4] {
    let s = v.as_str().unwrap_or("#ffffff").trim_start_matches('#');
    let n = u32::from_str_radix(s, 16).unwrap_or(0xffffff);
    let (a, c) = if s.len() == 8 { ((n >> 24) as f32, n) } else { (255.0, n) };
    [(c >> 16 & 255) as f32 / 255.0, (c >> 8 & 255) as f32 / 255.0, (c & 255) as f32 / 255.0, a / 255.0]
}

/// Solves the easing curve y(x) of a cubic bezier through (0,0), (x1,y1), (x2,y2), (1,1).
fn bezier(p: [f32; 4], x: f32) -> f32 {
    let at = |t: f32, a: f32, b: f32| 3.0 * (1.0 - t) * (1.0 - t) * t * a + 3.0 * (1.0 - t) * t * t * b + t * t * t;
    let (mut lo, mut hi) = (0.0, 1.0);
    for _ in 0..40 {
        let m = (lo + hi) / 2.0;
        if at(m, p[0], p[2]) < x { lo = m } else { hi = m }
    }
    at((lo + hi) / 2.0, p[1], p[3])
}

/// One timeline track at `tick`, treating the keyframes as a loop of `period` ticks.
/// Values are channel vectors: 1 for a number, 4 for a colour.
fn sample(track: &Value, period: f32, tick: f32) -> Vec<f32> {
    let value = |v: &Value| if v.is_string() { argb(v).to_vec() } else { vec![v.as_f64().unwrap_or(0.0) as f32] };
    let mut keys: Vec<(f32, Vec<f32>)> = track["keyframes"].as_array().unwrap().iter().map(|k| (k["ticks"].as_f64().unwrap() as f32, value(&k["value"]))).collect();
    keys.sort_by(|a, b| a.0.total_cmp(&b.0)); // stable: equal ticks keep file order
    let t = tick.rem_euclid(period);
    let i = keys.iter().rposition(|k| k.0 <= t);
    let ((t0, v0), (t1, v1)) = match i {
        Some(i) if i + 1 < keys.len() => (keys[i].clone(), keys[i + 1].clone()),
        Some(i) => (keys[i].clone(), (keys[0].0 + period, keys[0].1.clone())),
        None => ((keys.last().unwrap().0 - period, keys.last().unwrap().1.clone()), keys[0].clone()),
    };
    let f = if t1 > t0 { (t - t0) / (t1 - t0) } else { 0.0 };
    let f = match &track["ease"] {
        Value::String(s) if s == "constant" => 0.0,
        Value::Object(o) => {
            let p: Vec<f32> = o["cubic_bezier"].as_array().unwrap().iter().map(|x| x.as_f64().unwrap() as f32).collect();
            bezier([p[0], p[1], p[2], p[3]], f)
        }
        _ => f,
    };
    v0.iter().zip(&v1).map(|(a, b)| a + (b - a) * f).collect()
}

/// A track's value combined with the dimension's base value through the track's modifier.
fn attribute(tl: &Value, name: &str, base: Option<Vec<f32>>, period: f32, tick: f32) -> Vec<f32> {
    let Some(track) = tl["tracks"].get(name) else { return base.unwrap_or_default() };
    let v = sample(track, period, tick);
    let Some(base) = base else { return v };
    match track["modifier"].as_str() {
        Some("multiply") => v.iter().zip(&base).map(|(a, b)| a * b).collect(),
        Some("maximum") => v.iter().zip(&base).map(|(a, b)| a.max(*b)).collect(),
        _ => v,
    }
}

impl SkyState {
    pub fn at(jar: &Path, tick: f32) -> Result<SkyState, String> {
        let day = json(jar, "data/minecraft/timeline/day.json")?;
        let dim = json(jar, "data/minecraft/dimension_type/overworld.json")?;
        let base = &dim["attributes"];
        let period = day["period_ticks"].as_f64().unwrap_or(24000.0) as f32;
        let col = |name: &str, key: &str| {
            let b = base.get(key).map(|v| argb(v).to_vec());
            let v = attribute(&day, name, b, period, tick);
            [v[0], v[1], v[2], *v.get(3).unwrap_or(&1.0)]
        };
        let num = |name: &str, b: f32| attribute(&day, name, Some(vec![b]), period, tick)[0];
        let sunrise = attribute(&day, "minecraft:visual/sunrise_sunset_color", None, period, tick);
        Ok(SkyState {
            sky: col("minecraft:visual/sky_color", "minecraft:visual/sky_color"),
            fog: col("minecraft:visual/fog_color", "minecraft:visual/fog_color"),
            cloud: col("minecraft:visual/cloud_color", "minecraft:visual/cloud_color"),
            sunrise: [sunrise[0], sunrise[1], sunrise[2], sunrise[3]],
            sky_light: col("minecraft:visual/sky_light_color", "none"),
            sky_light_factor: num("minecraft:visual/sky_light_factor", 1.0),
            sun_angle: num("minecraft:visual/sun_angle", 0.0),
            moon_angle: num("minecraft:visual/moon_angle", 0.0),
            star_angle: num("minecraft:visual/star_angle", 0.0),
            star_brightness: num("minecraft:visual/star_brightness", 0.0),
            cloud_height: base["minecraft:visual/cloud_height"].as_f64().unwrap_or(192.33) as f32,
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn at(t: f32) -> SkyState {
        SkyState::at(&crate::assets::default_jar("26.3"), t).unwrap()
    }
    fn hex(c: [f32; 4]) -> [u8; 3] {
        [c[0], c[1], c[2]].map(|x| (x * 255.0).round() as u8)
    }

    #[test]
    fn noon_is_the_dimension_colours_with_the_sun_overhead() {
        let s = at(6000.0);
        assert_eq!(hex(s.sky), [0x78, 0xa7, 0xff]);
        assert_eq!(hex(s.fog), [0xc0, 0xd8, 0xff]);
        assert!(s.sun_angle < 0.01 || s.sun_angle > 359.99, "{}", s.sun_angle);
        assert!((s.moon_angle - 180.0).abs() < 0.01);
        assert_eq!(s.star_brightness, 0.0);
    }

    #[test]
    fn midnight_is_dark_with_stars_and_the_moon_overhead() {
        let s = at(18000.0);
        assert_eq!(hex(s.sky), [0, 0, 0]);
        assert!((s.sun_angle - 180.0).abs() < 0.01);
        assert!(s.moon_angle < 0.01 || s.moon_angle > 359.99);
        assert_eq!(s.star_brightness, 0.5);
        assert!((s.sky_light_factor - 0.24).abs() < 1e-4);
    }

    #[test]
    fn sunrise_has_the_sun_near_the_horizon_and_a_glow() {
        let s = at(0.0);
        assert!((s.sun_angle - 270.0).abs() < 15.0, "{}", s.sun_angle);
        assert!(s.sunrise[3] > 0.1);
        let noon = at(6000.0);
        assert!(noon.sunrise[3] < 0.01);
    }

    #[test]
    fn time_wraps() {
        assert_eq!(hex(at(30000.0).sky), hex(at(6000.0).sky));
    }
}
