//! The exporter's window: a 3D view of the world to mark the playable box in, and the export settings.

use crate::assets::default_jar;
use crate::export::{self, steve_block, Report, Settings};
use crate::render::{self, Renderer};
use crate::world::{World, AIR};
use eframe::egui::{self, Color32, Pos2, Rect, Sense, Stroke};
use eframe::wgpu;
use glam::{Mat4, Vec3, Vec4};
use serde::{Deserialize, Serialize};
use std::collections::{BTreeMap, HashSet};
use std::path::{Path, PathBuf};
use std::sync::mpsc::{channel, Receiver};

/// What is kept in <world>/tf2_export.json between sessions.
#[derive(Serialize, Deserialize, Clone)]
#[serde(default)]
struct Saved {
    a: Option<[i32; 3]>,
    b: Option<[i32; 3]>,
    name: String,
    out: String,
    skybox_chunks: i32,
    strip_steve_blocks: bool,
    emit_lights: bool,
    sun_pitch: f64,
    sun_yaw: f64,
    sun_manual: bool,
    time: f32,
    moon_phase: usize,
    clouds: bool,
    simplify_underground: bool,
    sky_water: bool,
    panorama: u32,
    panorama_chunks: i32,
    /// Terrain below this height isn't drawn, so caves under it don't clutter the view.
    cull_below: i32,
    camera: [f32; 3],
    yaw: f32,
    pitch: f32,
}

impl Default for Saved {
    fn default() -> Saved {
        Saved {
            a: None,
            b: None,
            name: "minecraft".into(),
            out: String::new(),
            skybox_chunks: 8,
            strip_steve_blocks: true,
            emit_lights: true,
            sun_pitch: 50.0,
            sun_yaw: 135.0,
            sun_manual: false,
            time: 6000.0,
            moon_phase: 0,
            clouds: true,
            simplify_underground: false,
            sky_water: true,
            panorama: 1024,
            panorama_chunks: 16,
            cull_below: 48,
            camera: [0.5, 90.0, 0.5],
            yaw: 0.0,
            pitch: -0.7,
        }
    }
}

const MOON_NAMES: [&str; 8] = ["Full moon", "Waning gibbous", "Third quarter", "Waning crescent", "New moon", "Waxing crescent", "First quarter", "Waxing gibbous"];

/// The mesher threads plus which chunks have been asked for.
struct Mesher {
    pool: render::Pool,
    requested: HashSet<(i32, i32)>,
}

impl Mesher {
    fn start(world_dir: &Path, jar: &Path) -> Mesher {
        // Leave a couple of cores for the window and the OS.
        let threads = std::thread::available_parallelism().map_or(2, |n| n.get().saturating_sub(2).max(1));
        Mesher { pool: render::spawn_pool(world_dir, jar, threads), requested: HashSet::new() }
    }
}

enum ExportMsg {
    Progress(String),
    Done(Result<Report, String>),
}

/// Where the settings live: in a save folder, or beside a schematic file.
fn saved_path(world: &Path) -> PathBuf {
    if world.is_file() { world.with_extension("tf2_export.json") } else { world.join("tf2_export.json") }
}

pub struct App {
    world_dir: String,
    jar: PathBuf,
    saved: Saved,
    /// The GUI's own copy for picking blocks and checking the box.
    world: Option<World>,
    mesher: Option<Mesher>,
    renderer: Option<Renderer>,
    texture: Option<(egui::TextureId, [u32; 2])>,
    view_chunks: i32,
    /// Typed into the teleport fields.
    teleport: [i32; 3],
    /// The culling height the meshes were built with; the slider only applies on release.
    applied_cull: i32,
    next_corner: usize,
    steve: BTreeMap<&'static str, Vec<[i32; 3]>>,
    checked_box: Option<([i32; 3], [i32; 3])>,
    export: Option<Receiver<ExportMsg>>,
    status: String,
    report: Option<Report>,
}

impl App {
    pub fn new(world: Option<PathBuf>) -> App {
        let mut app = App {
            world_dir: String::new(),
            jar: default_jar("26.3"),
            saved: Saved::default(),
            world: None,
            mesher: None,
            renderer: None,
            texture: None,
            view_chunks: 8,
            teleport: [0, 90, 0],
            applied_cull: 48,
            next_corner: 0,
            steve: BTreeMap::new(),
            checked_box: None,
            export: None,
            status: String::new(),
            report: None,
        };
        if let Some(w) = world {
            app.open(w);
        }
        app
    }

    fn open(&mut self, dir: PathBuf) {
        match World::open(&dir) {
            Ok(w) => {
                self.saved = std::fs::read(saved_path(&dir))
                    .ok()
                    .and_then(|b| serde_json::from_slice(&b).ok())
                    .unwrap_or_else(|| Saved {
                        name: (if dir.is_file() { dir.file_stem() } else { dir.file_name() }).map_or("minecraft".into(), |n| n.to_string_lossy().replace(' ', "_").to_lowercase()),
                        // A schematic has no caves to hide.
                        cull_below: if dir.is_file() { -64 } else { 48 },
                        ..Saved::default()
                    });
                // MAP_EXPORTER_CAMERA="x,y,z,yaw,pitch" (radians) places the view, for screenshots.
                if let Some(v) = std::env::var("MAP_EXPORTER_CAMERA").ok().map(|s| s.split(',').filter_map(|c| c.trim().parse::<f32>().ok()).collect::<Vec<_>>()) {
                    if v.len() == 5 {
                        self.saved.camera = [v[0], v[1], v[2]];
                        self.saved.yaw = v[3];
                        self.saved.pitch = v[4];
                    }
                }
                self.world = Some(w);
                self.applied_cull = self.saved.cull_below;
                let mesher = Mesher::start(&dir, &self.jar);
                mesher.pool.cull.store(self.applied_cull, std::sync::atomic::Ordering::Relaxed);
                self.mesher = Some(mesher);
                if let Some(r) = &mut self.renderer {
                    r.meshes.clear();
                }
                self.checked_box = None;
                self.world_dir = dir.display().to_string();
                self.status = format!("Opened {}", dir.display());
            }
            Err(e) => self.status = e.to_string(),
        }
    }

    fn save(&self) {
        if !self.world_dir.is_empty() {
            if let Ok(json) = serde_json::to_vec_pretty(&self.saved) {
                let _ = std::fs::write(saved_path(Path::new(&self.world_dir)), json);
            }
        }
    }

    fn the_box(&self) -> Option<([i32; 3], [i32; 3])> {
        let (a, b) = (self.saved.a?, self.saved.b?);
        Some(([0, 1, 2].map(|i| a[i].min(b[i])), [0, 1, 2].map(|i| a[i].max(b[i]))))
    }

    fn forward(&self) -> Vec3 {
        let (y, p) = (self.saved.yaw, self.saved.pitch);
        Vec3::new(y.sin() * p.cos(), p.sin(), -y.cos() * p.cos())
    }

    fn view_proj(&self, aspect: f32) -> Mat4 {
        let eye = Vec3::from(self.saved.camera);
        render::projection(70f32.to_radians(), aspect, 0.1, (self.view_chunks * 16 + 64) as f32) * render::look_to(eye, self.forward(), Vec3::Y)
    }

    /// Counts the Crafter's blocks in the box whenever the box changes.
    fn check_box(&mut self) {
        let Some(bx) = self.the_box() else { return };
        if self.checked_box == Some(bx) {
            return;
        }
        self.checked_box = Some(bx);
        self.steve.clear();
        let Some(world) = &mut self.world else { return };
        let (lo, hi) = bx;
        if (0..3).map(|i| (hi[i] - lo[i] + 1) as i64).product::<i64>() > 8_000_000 {
            return; // too big to scan interactively; the export still reports them
        }
        for y in lo[1]..=hi[1] {
            for z in lo[2]..=hi[2] {
                for x in lo[0]..=hi[0] {
                    let id = world.get(x, y, z);
                    if id != AIR {
                        if let Some(kind) = steve_block(&world.states[id as usize].name) {
                            self.steve.entry(kind).or_default().push([x, y, z]);
                        }
                    }
                }
            }
        }
    }

    /// The first non-air, non-fluid block along a ray (Amanatides-Woo voxel walk).
    fn pick(&mut self, origin: Vec3, dir: Vec3) -> Option<[i32; 3]> {
        let world = self.world.as_mut()?;
        let mut cell = origin.floor().as_ivec3();
        let step = dir.signum().as_ivec3();
        let t_delta = Vec3::new(1.0 / dir.x.abs(), 1.0 / dir.y.abs(), 1.0 / dir.z.abs());
        let next = |o: f32, c: i32, s: i32, d: f32| if s > 0 { (c as f32 + 1.0 - o) / d.abs() } else { (o - c as f32) / d.abs() };
        let mut t_max = Vec3::new(next(origin.x, cell.x, step.x, dir.x), next(origin.y, cell.y, step.y, dir.y), next(origin.z, cell.z, step.z, dir.z));
        for _ in 0..1024 {
            let id = world.get(cell.x, cell.y, cell.z);
            if id != AIR && !matches!(world.states[id as usize].name.as_str(), "water" | "lava") {
                return Some(cell.into());
            }
            if t_max.x < t_max.y && t_max.x < t_max.z {
                cell.x += step.x;
                t_max.x += t_delta.x;
            } else if t_max.y < t_max.z {
                cell.y += step.y;
                t_max.y += t_delta.y;
            } else {
                cell.z += step.z;
                t_max.z += t_delta.z;
            }
        }
        None
    }

    fn panel(&mut self, ui: &mut egui::Ui) {
        ui.heading("Minecraft world");
        ui.horizontal(|ui| {
            ui.text_edit_singleline(&mut self.world_dir);
            if ui.button("Browse…").clicked() {
                if let Some(dir) = rfd::FileDialog::new().set_title("Minecraft save folder").pick_folder() {
                    self.open(dir);
                }
            }
            if ui.button("Schematic…").clicked() {
                if let Some(file) = rfd::FileDialog::new().set_title("Sponge schematic").add_filter("Schematic", &["schem"]).pick_file() {
                    self.open(file);
                }
            }
        });
        if self.world.is_none() {
            if ui.button("Open").clicked() {
                self.open(PathBuf::from(self.world_dir.clone()));
            }
            ui.label(&self.status);
            return;
        }
        ui.add(egui::Slider::new(&mut self.view_chunks, 2..=24).text("view distance (chunks)"));
        let slider = ui.add(egui::Slider::new(&mut self.saved.cull_below, -64..=320).text("cave culling: hide below y"));
        if (slider.drag_stopped() || (slider.changed() && !slider.dragged())) && self.saved.cull_below != self.applied_cull {
            self.applied_cull = self.saved.cull_below;
            if let Some(r) = &mut self.renderer {
                r.meshes.clear();
            }
            if let Some(m) = &mut self.mesher {
                m.pool.cull.store(self.applied_cull, std::sync::atomic::Ordering::Relaxed);
                m.requested.clear();
            }
            self.save();
        }
        ui.horizontal(|ui| {
            ui.label("Teleport to");
            for v in &mut self.teleport {
                ui.add(egui::DragValue::new(v));
            }
            if ui.button("Go").clicked() {
                let [x, y, z] = self.teleport;
                self.saved.camera = [x as f32 + 0.5, y as f32, z as f32 + 0.5];
                self.save();
            }
            if ui.button("Here").on_hover_text("Copy the camera's position into the fields").clicked() {
                self.teleport = self.saved.camera.map(|c| c.floor() as i32);
            }
        });
        ui.separator();

        ui.heading("Playable box");
        ui.label("Click blocks in the view to set corner A, then B. Right-drag to look, WASD to fly, Space/Shift up and down, Ctrl to go faster.");
        let mut changed = false;
        for (label, corner) in [("A", &mut self.saved.a), ("B", &mut self.saved.b)] {
            ui.horizontal(|ui| {
                ui.label(label);
                match corner {
                    Some(c) => {
                        for v in c.iter_mut() {
                            changed |= ui.add(egui::DragValue::new(v)).changed();
                        }
                    }
                    None => {
                        ui.label("not set");
                    }
                }
            });
        }
        if let Some((lo, hi)) = self.the_box() {
            let size = [0, 1, 2].map(|i| hi[i] - lo[i] + 1);
            ui.label(format!("{} × {} × {} blocks", size[0], size[1], size[2]));
        }
        ui.separator();

        ui.heading("Export");
        egui::Grid::new("settings").num_columns(2).show(ui, |ui| {
            ui.label("Map name");
            changed |= ui.text_edit_singleline(&mut self.saved.name).changed();
            ui.end_row();
            ui.label("Output folder");
            ui.horizontal(|ui| {
                changed |= ui.text_edit_singleline(&mut self.saved.out).changed();
                if ui.button("…").clicked() {
                    if let Some(dir) = rfd::FileDialog::new().set_title("Mod or game folder (holds gameinfo.txt)").pick_folder() {
                        self.saved.out = dir.display().to_string();
                        changed = true;
                    }
                }
            });
            ui.end_row();
            ui.label("3D skybox");
            changed |= ui.add(egui::Slider::new(&mut self.saved.skybox_chunks, 0..=16).suffix(" chunks")).changed();
            ui.end_row();
            ui.label("Panorama");
            egui::ComboBox::from_id_salt("pano").selected_text(if self.saved.panorama == 0 { "off".to_string() } else { format!("{} px", self.saved.panorama) }).show_ui(ui, |ui| {
                for v in [0, 512, 1024, 2048] {
                    changed |= ui.selectable_value(&mut self.saved.panorama, v, if v == 0 { "off".to_string() } else { format!("{v} px") }).changed();
                }
            });
            ui.end_row();
            ui.label("Panorama reach");
            changed |= ui.add(egui::Slider::new(&mut self.saved.panorama_chunks, 4..=32).suffix(" chunks")).changed();
            ui.end_row();
            ui.label("Time of day");
            changed |= ui.add(egui::Slider::new(&mut self.saved.time, 0.0..=24000.0).step_by(100.0).custom_formatter(|t, _| {
                let h = ((t / 1000.0 + 6.0) % 24.0) as u32; // tick 0 is 6:00
                format!("{h}:{:02} ({t:.0})", ((t % 1000.0) * 0.06) as u32)
            })).changed();
            ui.end_row();
            ui.label("Moon phase");
            egui::ComboBox::from_id_salt("moon").selected_text(MOON_NAMES[self.saved.moon_phase % 8]).show_ui(ui, |ui| {
                for (i, n) in MOON_NAMES.iter().enumerate() {
                    changed |= ui.selectable_value(&mut self.saved.moon_phase, i, *n).changed();
                }
            });
            ui.end_row();
            ui.label("Sun light");
            ui.horizontal(|ui| {
                changed |= ui.checkbox(&mut self.saved.sun_manual, "manual").changed();
                if self.saved.sun_manual {
                    changed |= ui.add(egui::DragValue::new(&mut self.saved.sun_pitch).range(5.0..=90.0).suffix("° up")).changed();
                    changed |= ui.add(egui::DragValue::new(&mut self.saved.sun_yaw).range(0.0..=360.0).suffix("° yaw")).changed();
                }
            });
            ui.end_row();
        });
        changed |= ui.checkbox(&mut self.saved.strip_steve_blocks, "Leave out blocks the Crafter can place").changed();
        changed |= ui.checkbox(&mut self.saved.emit_lights, "Glowing blocks emit light").changed();
        changed |= ui.checkbox(&mut self.saved.clouds, "Clouds in the panorama").changed();
        changed |= ui.checkbox(&mut self.saved.simplify_underground, "Plain stone under cover (fewer brushes)").changed();
        changed |= ui.checkbox(&mut self.saved.sky_water, "TF2 water in the 3D skybox (uses brushes)").changed();

        self.check_box();
        if !self.steve.is_empty() {
            let verb = if self.saved.strip_steve_blocks { "will be left out" } else { "will be static map geometry" };
            ui.colored_label(Color32::from_rgb(230, 170, 40), format!("⚠ The box holds blocks the Crafter can place; they {verb}:"));
            let mut fly = None;
            for (kind, at) in &self.steve {
                ui.horizontal(|ui| {
                    ui.label(format!("{} × {kind}", at.len()));
                    if ui.small_button("Fly to nearest").clicked() {
                        let cam = Vec3::from(self.saved.camera);
                        fly = at.iter().min_by_key(|p| (Vec3::from(p.map(|c| c as f32)) - cam).length_squared() as i64).copied();
                    }
                });
            }
            if let Some(p) = fly {
                self.saved.camera = [p[0] as f32 + 0.5, p[1] as f32 + 3.0, p[2] as f32 + 4.5];
                self.saved.yaw = 0.0;
                self.saved.pitch = -0.6;
            }
        }

        let busy = self.export.is_some();
        let ready = self.the_box().is_some() && !self.saved.out.is_empty() && !self.saved.name.is_empty();
        if ui.add_enabled(ready && !busy, egui::Button::new("Export")).clicked() {
            self.start_export();
        }
        if !ready {
            ui.label("Set both corners, a map name and an output folder to export.");
        }
        ui.label(&self.status);
        if let Some(r) = &self.report {
            ui.label(format!("{}\n{} brushes, {} sides, {} materials", r.vmf_path.display(), r.brushes, r.sides, r.materials));
            for w in &r.warnings {
                ui.colored_label(Color32::from_rgb(230, 90, 60), w);
            }
        }
        if changed {
            self.save();
        }
    }

    fn start_export(&mut self) {
        let (Some((a, b)), Some(_)) = (self.the_box(), self.world.as_ref()) else { return };
        let s = &self.saved;
        let settings = Settings {
            world: PathBuf::from(&self.world_dir),
            jar: self.jar.clone(),
            out: PathBuf::from(&s.out),
            name: s.name.clone(),
            a,
            b,
            skybox_chunks: s.skybox_chunks,
            strip_steve_blocks: s.strip_steve_blocks,
            sun_pitch: s.sun_pitch,
            sun_yaw: s.sun_yaw,
            panorama: s.panorama,
            panorama_chunks: s.panorama_chunks,
            cull_below: s.cull_below,
            emit_lights: s.emit_lights,
            time: s.time,
            moon_phase: s.moon_phase % 8,
            clouds: s.clouds,
            sun_manual: s.sun_manual,
            simplify_underground: s.simplify_underground,
            simplify_water: false,
            sky_water: s.sky_water,
        };
        let (tx, rx) = channel();
        std::thread::spawn(move || {
            let progress = |m: &str| {
                let _ = tx.send(ExportMsg::Progress(m.to_string()));
            };
            let r = export::export(&settings, &progress);
            let _ = tx.send(ExportMsg::Done(r));
        });
        self.export = Some(rx);
        self.report = None;
        self.status = "Exporting…".into();
        self.save();
    }

    fn poll_export(&mut self) {
        let Some(rx) = &self.export else { return };
        while let Ok(m) = rx.try_recv() {
            match m {
                ExportMsg::Progress(p) => self.status = format!("{p}…"),
                ExportMsg::Done(r) => {
                    match r {
                        Ok(r) => {
                            self.status = "Exported.".into();
                            self.report = Some(r);
                        }
                        Err(e) => self.status = format!("Export failed: {e}"),
                    }
                    self.export = None;
                    return;
                }
            }
        }
    }

    fn view(&mut self, ui: &mut egui::Ui, frame: &eframe::Frame) {
        let Some(rs) = frame.wgpu_render_state() else {
            ui.label("This view needs the wgpu renderer.");
            return;
        };
        let (rect, response) = ui.allocate_exact_size(ui.available_size(), Sense::click_and_drag());
        if self.world.is_none() {
            ui.painter().text(rect.center(), egui::Align2::CENTER_CENTER, "Open a Minecraft save folder", egui::FontId::proportional(20.0), Color32::GRAY);
            return;
        }
        let dt = ui.input(|i| i.stable_dt).min(0.1);
        self.fly(ui, &response, dt);

        let vp = self.view_proj(rect.width() / rect.height());
        let renderer = self.renderer.get_or_insert_with(|| Renderer::new(&rs.device));
        let mesher = self.mesher.as_mut().unwrap();
        // Take finished meshes, ask for missing ones nearest first, drop far ones.
        let cull = self.applied_cull;
        while let Ok(mut m) = mesher.pool.done.try_recv() {
            if m.min_y == cull {
                renderer.upload(&rs.device, &rs.queue, &mut m.tiles, m.chunk, &m.mesh);
            } else {
                // Meshed before the culling level changed; ask again.
                renderer.upload_tiles(&rs.queue, &mut m.tiles);
                mesher.requested.remove(&m.chunk);
            }
        }
        let cam = Vec3::from(self.saved.camera);
        let here = ((cam.x as i32).div_euclid(16), (cam.z as i32).div_euclid(16));
        let r = self.view_chunks;
        let mut want: Vec<(i32, i32)> = (-r..=r).flat_map(|dz| (-r..=r).map(move |dx| (here.0 + dx, here.1 + dz))).filter(|k| !mesher.requested.contains(k)).collect();
        want.sort_by_key(|k| (k.0 - here.0).pow(2) + (k.1 - here.1).pow(2));
        for k in want {
            mesher.requested.insert(k);
            let _ = mesher.pool.jobs.send(render::Job { chunk: k, min_y: cull });
        }
        let far = |k: &(i32, i32)| (k.0 - here.0).abs() > r + 2 || (k.1 - here.1).abs() > r + 2;
        renderer.meshes.retain(|k, _| !far(k));
        mesher.requested.retain(|k| !far(k));

        let ppp = ui.ctx().pixels_per_point();
        let size = [(rect.width() * ppp) as u32, (rect.height() * ppp) as u32].map(|c| c.max(1));
        let mut enc = rs.device.create_command_encoder(&Default::default());
        renderer.draw(&rs.device, &rs.queue, &mut enc, size, vp, cam, (r * 16) as f32);
        rs.queue.submit([enc.finish()]);
        let view = renderer.color_view().unwrap();
        let mut egui_renderer = rs.renderer.write();
        let id = match self.texture {
            Some((id, s)) if s == size => id,
            Some((id, _)) => {
                egui_renderer.update_egui_texture_from_wgpu_texture(&rs.device, view, wgpu::FilterMode::Linear, id);
                id
            }
            None => egui_renderer.register_native_texture(&rs.device, view, wgpu::FilterMode::Linear),
        };
        drop(egui_renderer);
        self.texture = Some((id, size));
        let painter = ui.painter_at(rect);
        painter.image(id, rect, Rect::from_min_max(Pos2::ZERO, Pos2::new(1.0, 1.0)), Color32::WHITE);

        // Wireframes: the playable box, and how far the 3D skybox reaches.
        if let Some((lo, hi)) = self.the_box() {
            let (lo, hi) = (Vec3::from(lo.map(|c| c as f32)), Vec3::from(hi.map(|c| c as f32 + 1.0)));
            draw_box(&painter, rect, vp, lo, hi, Color32::YELLOW);
            if self.saved.skybox_chunks > 0 {
                let e = Vec3::new(1.0, 0.0, 1.0) * (self.saved.skybox_chunks * 16) as f32;
                draw_box(&painter, rect, vp, lo - e, hi + e, Color32::from_rgb(90, 200, 255));
            }
        }
        for (i, c) in [self.saved.a, self.saved.b].iter().enumerate() {
            if let Some(c) = c {
                let p = Vec3::from(c.map(|v| v as f32));
                draw_box(&painter, rect, vp, p, p + Vec3::ONE, if i == self.next_corner { Color32::WHITE } else { Color32::from_rgb(255, 140, 0) });
            }
        }
        painter.text(
            rect.left_top() + egui::vec2(8.0, 8.0),
            egui::Align2::LEFT_TOP,
            format!("{:.0} {:.0} {:.0}  ·  next click sets corner {}  ·  {} chunks meshed", cam.x, cam.y, cam.z, ["A", "B"][self.next_corner], self.renderer.as_ref().map_or(0, |r| r.meshes.len())),
            egui::FontId::monospace(14.0),
            Color32::WHITE,
        );

        if response.clicked() {
            if let Some(pos) = response.interact_pointer_pos() {
                let ndc = Vec4::new((pos.x - rect.left()) / rect.width() * 2.0 - 1.0, 1.0 - (pos.y - rect.top()) / rect.height() * 2.0, 1.0, 1.0);
                let far = vp.inverse() * ndc;
                let dir = (far.truncate() / far.w - cam).normalize();
                if let Some(hit) = self.pick(cam, dir) {
                    if self.next_corner == 0 { self.saved.a = Some(hit) } else { self.saved.b = Some(hit) }
                    self.next_corner = 1 - self.next_corner;
                    self.save();
                }
            }
        }
        ui.ctx().request_repaint();
    }

    fn fly(&mut self, ui: &egui::Ui, response: &egui::Response, dt: f32) {
        if response.dragged_by(egui::PointerButton::Secondary) {
            let d = response.drag_delta();
            self.saved.yaw += d.x * 0.005;
            self.saved.pitch = (self.saved.pitch - d.y * 0.005).clamp(-1.55, 1.55);
        }
        if !response.hovered() || ui.ctx().egui_wants_keyboard_input() {
            return;
        }
        let (fwd, right) = (self.forward(), Vec3::new(self.saved.yaw.cos(), 0.0, self.saved.yaw.sin()));
        let mut v = Vec3::ZERO;
        ui.input(|i| {
            let k = |key| if i.key_down(key) { 1.0 } else { 0.0 };
            v += fwd * (k(egui::Key::W) - k(egui::Key::S));
            v += right * (k(egui::Key::D) - k(egui::Key::A));
            v += Vec3::Y * (k(egui::Key::Space) - if i.modifiers.shift { 1.0 } else { 0.0 });
            if i.modifiers.ctrl {
                v *= 4.0;
            }
        });
        if v != Vec3::ZERO {
            self.saved.camera = (Vec3::from(self.saved.camera) + v * 20.0 * dt).into();
        }
    }
}

/// Projects a box's 12 edges into the view; edges behind the camera are skipped.
fn draw_box(painter: &egui::Painter, rect: Rect, vp: Mat4, lo: Vec3, hi: Vec3, color: Color32) {
    let corner = |i: usize| Vec3::new(if i & 1 == 0 { lo.x } else { hi.x }, if i & 2 == 0 { lo.y } else { hi.y }, if i & 4 == 0 { lo.z } else { hi.z });
    let screen = |p: Vec3| {
        let c = vp * p.extend(1.0);
        (c.w > 0.1).then(|| Pos2::new(rect.left() + (c.x / c.w * 0.5 + 0.5) * rect.width(), rect.top() + (0.5 - c.y / c.w * 0.5) * rect.height()))
    };
    for i in 0..8 {
        for bit in [1, 2, 4] {
            if i & bit == 0 {
                if let (Some(a), Some(b)) = (screen(corner(i)), screen(corner(i | bit))) {
                    painter.line_segment([a, b], Stroke::new(2.0, color));
                }
            }
        }
    }
}

impl eframe::App for App {
    fn ui(&mut self, ui: &mut egui::Ui, frame: &mut eframe::Frame) {
        self.poll_export();
        egui::Panel::left("settings").resizable(true).default_size(340.0).show(ui, |ui| {
            egui::ScrollArea::vertical().show(ui, |ui| self.panel(ui));
        });
        egui::CentralPanel::default().show(ui, |ui| self.view(ui, frame));
    }
}

pub fn run(world: Option<PathBuf>) -> Result<(), String> {
    let options = eframe::NativeOptions {
        renderer: eframe::Renderer::Wgpu,
        viewport: egui::ViewportBuilder::default().with_inner_size([1100.0, 650.0]).with_title("Minecraft → TF2 map exporter"),
        ..Default::default()
    };
    eframe::run_native("map_exporter", options, Box::new(move |_| Ok(Box::new(App::new(world))))).map_err(|e| e.to_string())
}
