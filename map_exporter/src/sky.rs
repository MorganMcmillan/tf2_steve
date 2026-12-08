//! The Overworld's sky at a given time of day, sampled from the game's own data: the `day` timeline
//! and the Overworld dimension's base values, both read from the client jar.

use glam::Vec3;
use image::{Rgba, RgbaImage};
use serde_json::Value;
use std::io::Read;
use std::path::Path;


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

const MOON_PHASES: [&str; 8] = ["full_moon", "waning_gibbous", "third_quarter", "waning_crescent", "new_moon", "waxing_crescent", "first_quarter", "waxing_gibbous"];

fn png(jar: &Path, name: &str) -> Result<RgbaImage, String> {
    let mut zip = zip::ZipArchive::new(std::fs::File::open(jar).map_err(|e| e.to_string())?).map_err(|e| e.to_string())?;
    let mut bytes = vec![];
    zip.by_name(name).map_err(|e| format!("{name}: {e}"))?.read_to_end(&mut bytes).map_err(|e| e.to_string())?;
    Ok(image::load_from_memory(&bytes).map_err(|e| format!("{name}: {e}"))?.to_rgba8())
}

/// java.util.Random, which the game's star field is seeded with.
struct JavaRandom(u64);
impl JavaRandom {
    fn new(seed: u64) -> Self {
        JavaRandom((seed ^ 0x5DEECE66D) & ((1 << 48) - 1))
    }
    fn next(&mut self, bits: u32) -> u64 {
        self.0 = (self.0.wrapping_mul(0x5DEECE66D).wrapping_add(0xB)) & ((1 << 48) - 1);
        self.0 >> (48 - bits)
    }
    fn float(&mut self) -> f32 {
        self.next(24) as f32 / (1 << 24) as f32
    }
    fn double(&mut self) -> f64 {
        ((self.next(26) << 27) + self.next(27)) as f64 / (1u64 << 53) as f64
    }
}

/// The sky as the game draws it, ready to be sampled along any direction.
pub struct SkyArt {
    pub state: SkyState,
    sun: RgbaImage,
    moon: RgbaImage,
    clouds: Option<RgbaImage>,
    /// (unit direction, half-size in radians) of each star, before the star field's rotation.
    stars: Vec<(Vec3, f32)>,
    /// Eye position in Minecraft coordinates, for the clouds' parallax.
    eye: Vec3,
}

/// A `light_environment`'s settings.
#[derive(Debug, PartialEq)]
pub struct LightEnv {
    /// Source angles: pitch (negative = shining down) and yaw, degrees.
    pub pitch: f32,
    pub yaw: f32,
    pub colour: [u8; 3],
    pub brightness: u32,
    pub ambient: [u8; 3],
    pub ambient_brightness: u32,
}

impl SkyState {
    /// The light the sky casts: the sun by day, the moon by night, dimmed and tinted the way the game's
    /// `sky_light_*` tracks tint daylight, and warmed toward the sunrise colour near the horizon.
    pub fn light(&self) -> LightEnv {
        let elevation = |a: f32| 90.0 - a.to_radians().cos().acos().to_degrees();
        let (sun, moon) = (elevation(self.sun_angle), elevation(self.moon_angle));
        let by_day = sun >= 0.0 || sun >= moon;
        let (angle, e) = if by_day { (self.sun_angle, sun) } else { (self.moon_angle, moon) };
        let mut c = if by_day { [255.0, 244.0, 224.0] } else { [200.0, 215.0, 255.0] };
        if by_day {
            let (rgb, a) = (self.sunrise, self.sunrise[3]);
            c = [0, 1, 2].map(|i| c[i] + (rgb[i] * 255.0 - c[i]) * a);
        }
        let tint = |c: [f32; 3]| [0, 1, 2].map(|i| (c[i] * self.sky_light[i]).round().clamp(0.0, 255.0) as u8);
        // A sun near the horizon is weaker and, as in the game, never fully dark: the factor floors at night.
        let ramp = if by_day { (e / 30.0).clamp(0.25, 1.0) } else { 0.6 };
        let factor = self.sky_light_factor;
        let (s, _) = angle.to_radians().sin_cos();
        LightEnv {
            // Never quite overhead: a straight-down sun lights only up-facing faces, and VRAD's sun sampling is
            // at its worst there. Capped, side faces facing the sun get light too.
            pitch: -e.clamp(3.0, 70.0),
            yaw: off_axis(if s > 0.0 { 0.0 } else { 180.0 }),
            colour: tint(c),
            brightness: (300.0 * factor * ramp).round() as u32,
            ambient: tint([200.0, 215.0, 235.0]),
            // Minecraft shades side faces at about 0.6-0.8 of the top; with the sun overhead they get only this.
            ambient_brightness: (220.0 * factor.max(0.4)).round() as u32,
        }
    }
}

/// A sun yaw that isn't a multiple of 90 degrees. VRAD's ray test misses hits exactly on brush edges, and a sun ray with a
/// zero x or y component runs exactly along the seams between our block-aligned brushes, slipping through whole roofs.
pub fn off_axis(yaw: f32) -> f32 {
    if yaw.rem_euclid(90.0) == 0.0 { yaw + 7.0 } else { yaw }
}

/// Minecraft (x east, y up, z south) direction of a body at `angle` degrees on the sun's arc.
fn arc(angle: f32) -> (Vec3, Vec3, Vec3) {
    let (s, c) = angle.to_radians().sin_cos();
    // Direction, then the quad's local x and z axes (see SkyRenderer.renderSunMoonAndStars).
    (Vec3::new(-s, c, 0.0), Vec3::Z, Vec3::new(-c, -s, 0.0))
}

impl SkyArt {
    /// `moon_phase` 0..8 in the game's order (full moon first). `eye` is where the panorama is seen from.
    pub fn new(jar: &Path, state: SkyState, moon_phase: usize, clouds: bool, eye: Vec3) -> Result<SkyArt, String> {
        let mut rng = JavaRandom::new(10842);
        let mut stars = vec![];
        for _ in 0..1500 {
            let v = Vec3::new(rng.float() * 2.0 - 1.0, rng.float() * 2.0 - 1.0, rng.float() * 2.0 - 1.0);
            let size = 0.15 + rng.float() * 0.1;
            let l = v.length_squared();
            if l > 0.010000001 && l < 1.0 {
                rng.double(); // the star's roll, which a point doesn't need
                stars.push((v.normalize(), size / 100.0));
            }
        }
        let base = "assets/minecraft/textures/environment/";
        Ok(SkyArt {
            sun: png(jar, &format!("{base}celestial/sun.png"))?,
            moon: png(jar, &format!("{base}celestial/moon/{}.png", MOON_PHASES[moon_phase % 8]))?,
            clouds: if clouds { Some(png(jar, &format!("{base}clouds.png"))?) } else { None },
            stars,
            state,
            eye,
        })
    }

    /// The sky colour (before terrain) along unit direction `d` (Minecraft axes).
    pub fn colour(&self, d: Vec3) -> [f32; 3] {
        let st = &self.state;
        // Nothing below the horizon is seen through the map's ground; keep it quiet rather than show the sun there.
        if d.y < 0.0 {
            return [st.fog[0], st.fog[1], st.fog[2]];
        }
        let t = (d.y / 0.45).clamp(0.0, 1.0);
        let t = t * t * (3.0 - 2.0 * t);
        let mut c = [0, 1, 2].map(|i| st.fog[i] + (st.sky[i] - st.fog[i]) * t);
        let over = |c: &mut [f32; 3], rgb: [f32; 3], a: f32| (0..3).for_each(|i| c[i] += (rgb[i] - c[i]) * a.clamp(0.0, 1.0));

        if st.sunrise[3] > 0.001 {
            over(&mut c, [st.sunrise[0], st.sunrise[1], st.sunrise[2]], st.sunrise[3] * self.glow(d));
        }
        if st.star_brightness > 0.0 {
            let a = rotate_arc_inv(d, st.star_angle);
            if self.stars.iter().any(|(p, r)| p.dot(a) > 1.0 - r * r) {
                over(&mut c, [1.0; 3], st.star_brightness * 2.0);
            }
        }
        for (angle, img, half, add) in [(st.sun_angle, &self.sun, 30.0, true), (st.moon_angle, &self.moon, 20.0, true)] {
            let (n, ux, uz) = arc(angle);
            let k = d.dot(n);
            if k > 0.1 {
                let hit = d * (100.0 / k) - n * 100.0;
                let (lx, lz) = (hit.dot(ux) / half, hit.dot(uz) / half);
                if lx.abs() < 1.0 && lz.abs() < 1.0 {
                    let p = img.get_pixel(
                        (((1.0 - lx) / 2.0 * img.width() as f32) as u32).min(img.width() - 1),
                        (((1.0 - lz) / 2.0 * img.height() as f32) as u32).min(img.height() - 1),
                    );
                    let a = p[3] as f32 / 255.0;
                    for i in 0..3 {
                        c[i] = if add { c[i] + p[i] as f32 / 255.0 * a } else { c[i] };
                    }
                }
            }
        }
        if let Some(clouds) = &self.clouds {
            if let Some((rgb, a)) = self.cloud(clouds, d) {
                over(&mut c, rgb, a);
            }
        }
        c
    }

    /// Strength (0..1) of the sunrise/sunset fan along `d`: 1 at the fan's centre on the horizon.
    fn glow(&self, d: Vec3) -> f32 {
        let a = self.state.sun_angle;
        let side = if a.to_radians().sin() < 0.0 { 1.0 } else { -1.0 };
        let alpha = self.state.sunrise[3];
        let centre = Vec3::new(100.0 * side, 0.0, 0.0);
        // Ring: x = side*-120c.. mirrors SkyRenderer.renderSunriseAndSunset (alpha scales the fan's height).
        let ring = |i: usize| {
            let t = i as f32 * std::f32::consts::TAU / 16.0;
            let (s, c) = t.sin_cos();
            Vec3::new(side * -120.0 * c, 40.0 * c * alpha, 120.0 * s)
        };
        let mut best = 0.0f32;
        for i in 0..16 {
            let (b, c) = (ring(i), ring(i + 1));
            // Möller–Trumbore from the origin along d.
            let (e1, e2) = (b - centre, c - centre);
            let p = d.cross(e2);
            let det = e1.dot(p);
            if det.abs() < 1e-6 {
                continue;
            }
            let s = -centre;
            let u = s.dot(p) / det;
            let q = s.cross(e1);
            let v = d.dot(q) / det;
            let dist = e2.dot(q) / det;
            if u >= 0.0 && v >= 0.0 && u + v <= 1.0 && dist > 0.0 {
                best = best.max(1.0 - u - v);
            }
        }
        best
    }

    /// Cloud colour and opacity seen along `d`, from a layer of 12-block cells 4 thick.
    fn cloud(&self, img: &RgbaImage, d: Vec3) -> Option<([f32; 3], f32)> {
        let bottom = self.state.cloud_height;
        let top = bottom + 4.0;
        // The face we look at: the underside from below, the top from above.
        let (plane, shade) = if self.eye.y < bottom {
            (bottom, 0.7)
        } else if self.eye.y > top {
            (top, 1.0)
        } else {
            return None;
        };
        if d.y.abs() < 1e-4 {
            return None;
        }
        let t = (plane - self.eye.y) / d.y;
        if t <= 0.0 {
            return None;
        }
        let (x, z) = (self.eye.x + d.x * t, self.eye.z + d.z * t);
        let dist = (d.x * d.x + d.z * d.z).sqrt() * t;
        let (w, h) = (img.width() as i64, img.height() as i64);
        let p: Rgba<u8> = *img.get_pixel(((x / 12.0).floor() as i64).rem_euclid(w) as u32, ((z / 12.0).floor() as i64).rem_euclid(h) as u32);
        if p[3] == 0 {
            return None;
        }
        // Thin out with distance so the layer melts into the haze instead of ending at a line.
        let f = ((dist - 1500.0) / 2500.0).clamp(0.0, 1.0);
        let c = self.state.cloud;
        let a = c[3] * 0.8 * (1.0 - f);
        let fog = self.state.fog;
        Some(([0, 1, 2].map(|i| c[i] * shade + (fog[i] - c[i] * shade) * f), a))
    }

    /// One 90-degree cube face. `fwd`, `right` and `up` are Source axes, as in `render::SKY_FACES`.
    pub fn face(&self, fwd: [f32; 3], right: [f32; 3], up: [f32; 3], size: u32) -> RgbaImage {
        let to_mc = |v: [f32; 3]| Vec3::new(v[0], v[2], -v[1]);
        let (f, r, u) = (to_mc(fwd), to_mc(right), to_mc(up));
        let mut img = RgbaImage::new(size, size);
        for y in 0..size {
            for x in 0..size {
                let a = 2.0 * (x as f32 + 0.5) / size as f32 - 1.0;
                let b = 1.0 - 2.0 * (y as f32 + 0.5) / size as f32;
                let c = self.colour((f + r * a + u * b).normalize());
                img.put_pixel(x, y, Rgba([c[0], c[1], c[2], 1.0].map(|v| (v.clamp(0.0, 1.0) * 255.0).round() as u8)));
            }
        }
        img
    }
}

/// A labelled test face for checking the cube's orientation in game: each face a colour, a white bar on its
/// top edge, black bottom, red left and green right, so a rotated or mirrored face shows at once.
pub fn test_face(index: usize, size: u32) -> RgbaImage {
    let bg = [[220, 40, 40], [230, 200, 40], [40, 190, 60], [40, 200, 220], [50, 70, 230], [200, 60, 200]][index];
    RgbaImage::from_fn(size, size, |x, y| {
        let e = size / 8;
        // top white, bottom black, left red, right green
        let c = if y < e { [255, 255, 255] } else if y >= size - e { [0, 0, 0] } else if x < e { [255, 0, 0] } else if x >= size - e { [0, 255, 0] } else { bg };
        Rgba([c[0], c[1], c[2], 255])
    })
}

fn rotate_arc_inv(v: Vec3, angle: f32) -> Vec3 {
    // Inverse of rotate_arc, to bring a view direction into the star field's frame.
    let v = Vec3::new(v.z, v.y, -v.x);
    let (s, c) = angle.to_radians().sin_cos();
    Vec3::new(v.x, v.y * c + v.z * s, -v.y * s + v.z * c)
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

    fn art(t: f32, phase: usize) -> SkyArt {
        let jar = crate::assets::default_jar("26.3");
        SkyArt::new(&jar, SkyState::at(&jar, t).unwrap(), phase, true, Vec3::new(0.0, 64.0, 0.0)).unwrap()
    }

    #[test]
    fn the_sun_is_overhead_at_noon_and_the_moon_at_midnight() {
        let day = art(6000.0, 0);
        assert!(day.colour(Vec3::Y).iter().all(|c| *c > 0.9), "{:?}", day.colour(Vec3::Y));
        let night = art(18000.0, 0);
        let moon = night.colour(Vec3::Y);
        assert!(moon.iter().any(|c| *c > 0.3), "{moon:?}");
        let new = art(18000.0, 4).colour(Vec3::Y);
        assert!(new.iter().all(|c| *c < 0.2), "{new:?}");
    }

    /// Writes the six faces of a sky to $SKY_PREVIEW/<name>_<face>.png; run with --ignored.
    #[test]
    #[ignore]
    fn preview() {
        let dir = std::env::var("SKY_PREVIEW").unwrap();
        let tick: f32 = std::env::var("SKY_TICK").ok().and_then(|v| v.parse().ok()).unwrap_or(0.0);
        let a = art(tick, 0);
        for (name, f, r, u) in crate::render::SKY_FACES {
            a.face(f, r, u, 256).save(format!("{dir}/{tick}_{name}.png")).unwrap();
        }
    }

    #[test]
    fn light_follows_the_sun_by_day_and_the_moon_by_night() {
        let noon = at(6000.0).light();
        assert!(noon.pitch == -70.0 && noon.brightness == 300 && noon.colour == [255, 244, 224], "{noon:?}");
        let night = at(18000.0).light();
        assert!(night.pitch == -70.0 && night.brightness < 150 && night.colour[2] > night.colour[0], "{night:?}");
        // Sunrise: the sun is in the east (+x), so light travels west.
        assert_eq!(at(0.0).light().yaw, 187.0);
        assert_eq!(at(12000.0).light().yaw, 7.0);
    }

    #[test]
    fn time_wraps() {
        assert_eq!(hex(at(30000.0).sky), hex(at(6000.0).sky));
    }
}
