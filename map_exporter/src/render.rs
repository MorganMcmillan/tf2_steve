//! A small wgpu block renderer: chunk meshes over a texture atlas, drawn into an offscreen
//! color + depth target. The GUI shows that target; the panorama reads it back.

use crate::assets::{Assets, Kind, Layer, Shape, BLOCK, DEFAULT_UV, DIRS, UP};
use crate::materials::{self, composite};
use crate::world::{SectionInfo, StateId, World};
use bytemuck::{Pod, Zeroable};
use eframe::wgpu;
use glam::{Mat4, Vec3};
use image::RgbaImage;
use std::collections::HashMap;
use std::sync::{Arc, Mutex};

const TILE: u32 = 16;
const ATLAS: u32 = 2048;
const TILES_PER_ROW: u32 = ATLAS / TILE;
const DEPTH: wgpu::TextureFormat = wgpu::TextureFormat::Depth32Float;
pub const COLOR: wgpu::TextureFormat = wgpu::TextureFormat::Rgba8Unorm;
/// Minecraft's overworld sky colour at noon.
pub const SKY: [f32; 3] = [0x78 as f32 / 255.0, 0xA7 as f32 / 255.0, 1.0];

#[repr(C)]
#[derive(Clone, Copy, Pod, Zeroable, Debug)]
pub struct Vertex {
    pub pos: [f32; 3],
    pub uv: [f32; 2],
    pub shade: f32,
}

#[derive(Default)]
pub struct MeshData {
    /// Opaque and cut-out faces, then translucent ones (drawn after, without depth writes).
    pub solid: Vec<Vertex>,
    pub translucent: Vec<Vertex>,
}

/// Minecraft's directional face shading (down, up, north, south, west, east).
const SHADE: [f32; 6] = [0.5, 1.0, 0.8, 0.8, 0.6, 0.6];

/// Texture tiles by material, filled as meshes need them; the renderer uploads `pending`.
#[derive(Default)]
pub struct Atlas {
    tiles: HashMap<Vec<Layer>, (u32, bool)>,
    pub pending: Vec<(u32, RgbaImage)>,
}

impl Atlas {
    /// Tile index and whether the texture is translucent.
    fn tile(&mut self, assets: &mut Assets, layers: &[Layer]) -> (u32, bool) {
        if let Some(t) = self.tiles.get(layers) {
            return *t;
        }
        let n = self.tiles.len() as u32;
        let n = n.min(TILES_PER_ROW * TILES_PER_ROW - 1); // shortcut: a full atlas reuses its last tile; 16k textures is far more than vanilla has
        let img = composite(assets, layers);
        let img = if img.dimensions() != (TILE, TILE) { image::imageops::resize(&img, TILE, TILE, image::imageops::FilterType::Nearest) } else { img };
        let translucent = materials::alpha_class(&img) == crate::assets::Alpha::Translucent;
        self.pending.push((n, img));
        self.tiles.insert(layers.to_vec(), (n, translucent));
        (n, translucent)
    }
}

/// Meshes the blocks of chunk (cx, cz). `skip(x, z)` drops columns (the playable box and skybox
/// when rendering the panorama).
pub fn mesh_chunk(
    world: &mut World,
    shapes: &mut Vec<Arc<Shape>>,
    assets: &mut Assets,
    atlas: &Mutex<Atlas>,
    cx: i32,
    cz: i32,
    min_y: i32,
    skip: &dyn Fn(i32, i32) -> bool,
) -> MeshData {
    let mut out = MeshData::default();
    let water = [Layer { tex: "block/water_still".into(), tint: Some([0x3F, 0x76, 0xE4]) }];
    let lava = [Layer { tex: "block/lava_still".into(), tint: None }];
    // Per section: air is skipped, and solid rock only has faces on its outer layer.
    // Where terrain was cut at `min_y`, one layer of stone (deepslate below y=0) is left as a floor.
    let floor_id = if min_y > -64 {
        let (name, props) = if min_y >= 0 { ("stone", Default::default()) } else { ("deepslate", [("axis".to_string(), "y".to_string())].into()) };
        world.intern(name, props)
    } else {
        0
    };
    let sections: Vec<(i32, SectionInfo)> = (-4..20).map(|sy| (sy, world.section_info(cx, sy, cz))).collect();
    for x in cx * 16..cx * 16 + 16 {
        for z in cz * 16..cz * 16 + 16 {
            if skip(x, z) {
                continue;
            }
            // Below `min_y` only terrain open to the sky is drawn; anything under an opaque block is a cave.
            let covered_top = if min_y > -64 { top_opaque(world, shapes, assets, &sections, x, z) } else { i32::MIN };
            for &(sy, info) in &sections {
                if sy * 16 + 15 < min_y - 1 && sy * 16 + 15 < covered_top {
                    continue;
                }
                let has_floor = min_y > -64 && covered_top >= min_y && (sy * 16..sy * 16 + 16).contains(&(min_y - 1));
                let solid_rock = match info {
                    SectionInfo::Air if has_floor => false,
                    SectionInfo::Air => continue,
                    SectionInfo::Uniform(id) => shape(world, shapes, assets, id).opaque,
                    SectionInfo::Mixed => false,
                };
                let edge_column = x & 15 == 0 || x & 15 == 15 || z & 15 == 0 || z & 15 == 15;
                for y in sy * 16..sy * 16 + 16 {
                    let floor = has_floor && y == min_y - 1;
                    if y < min_y && y < covered_top && !floor {
                        continue;
                    }
                    if solid_rock && !floor && !edge_column && y & 15 != 0 && y & 15 != 15 {
                        continue;
                    }
                    let id = if floor { floor_id } else { world.get(x, y, z) };
                    if id == 0 {
                        continue;
                    }
                    let sh = shape(world, shapes, assets, id);
                let neighbour = |world: &mut World, shapes: &mut Vec<Arc<Shape>>, assets: &mut Assets, d: usize| {
                    let n = world.get(x + DIRS[d][0], y + DIRS[d][1], z + DIRS[d][2]);
                    let s = shape(world, shapes, assets, n);
                    (s.opaque, s.kind, s.waterlogged)
                };
                let base = [x, y, z].map(|c| c as f32);
                for e in &sh.elems {
                    for (d, f) in e.faces.iter().enumerate() {
                        let Some(f) = f else { continue };
                        if f.cull.is_some_and(|c| neighbour(world, shapes, assets, c).0) {
                            continue;
                        }
                        let (tile, translucent) = atlas.lock().unwrap().tile(assets, &f.layers);
                        let dst = if translucent { &mut out.translucent } else { &mut out.solid };
                        face(dst, base, e.from, e.to, d, f.u, f.v, tile);
                    }
                }
                let fluid = if sh.kind == Kind::Water || sh.waterlogged {
                    Some((&water[..], Kind::Water))
                } else if sh.kind == Kind::Lava {
                    Some((&lava[..], Kind::Lava))
                } else {
                    None
                };
                if let Some((layers, kind)) = fluid {
                    let (above_opaque, above_kind, above_wet) = neighbour(world, shapes, assets, UP);
                    let same = above_kind == kind || (kind == Kind::Water && above_wet);
                    if !same && !above_opaque {
                        let (tile, translucent) = atlas.lock().unwrap().tile(assets, layers);
                        let dst = if translucent { &mut out.translucent } else { &mut out.solid };
                        let top = BLOCK - BLOCK / 9; // a source block is 8/9 of a block high (FlowingFluid.getOwnHeight)
                        face(dst, base, [0, 0, 0], [BLOCK, top, BLOCK], UP, DEFAULT_UV[UP].0, DEFAULT_UV[UP].1, tile);
                    }
                }
                }
            }
        }
    }
    out
}

/// Height of the highest opaque block in a column, or i32::MIN if there is none.
fn top_opaque(world: &mut World, shapes: &mut Vec<Arc<Shape>>, assets: &mut Assets, sections: &[(i32, SectionInfo)], x: i32, z: i32) -> i32 {
    for &(sy, info) in sections.iter().rev() {
        match info {
            SectionInfo::Air => {}
            SectionInfo::Uniform(id) => {
                if shape(world, shapes, assets, id).opaque {
                    return sy * 16 + 15;
                }
            }
            SectionInfo::Mixed => {
                for y in (sy * 16..sy * 16 + 16).rev() {
                    let id = world.get(x, y, z);
                    if id != 0 && shape(world, shapes, assets, id).opaque {
                        return y;
                    }
                }
            }
        }
    }
    i32::MIN
}

pub struct Job {
    pub chunk: (i32, i32),
    pub min_y: i32,
}

pub struct Meshed {
    pub chunk: (i32, i32),
    pub min_y: i32,
    pub mesh: MeshData,
    /// Atlas tiles that exist now and may not have been sent yet.
    pub tiles: Vec<(u32, RgbaImage)>,
}

/// Worker threads that mesh chunks. Each has its own World and Assets (they cache and aren't
/// shareable), and they share one Atlas so a texture has the same tile number in every mesh.
pub struct Pool {
    /// The culling height jobs must carry; workers drop queued jobs that carry another one.
    pub cull: Arc<std::sync::atomic::AtomicI32>,
    pub jobs: std::sync::mpsc::Sender<Job>,
    pub done: std::sync::mpsc::Receiver<Meshed>,
}

pub fn spawn_pool(world_dir: &std::path::Path, jar: &std::path::Path, threads: usize) -> Pool {
    let (jobs, rx) = std::sync::mpsc::channel::<Job>();
    let (tx, done) = std::sync::mpsc::channel::<Meshed>();
    let rx = Arc::new(Mutex::new(rx));
    let atlas = Arc::new(Mutex::new(Atlas::default()));
    let cull = Arc::new(std::sync::atomic::AtomicI32::new(-64));
    for _ in 0..threads.max(1) {
        let (rx, tx, atlas, cull) = (rx.clone(), tx.clone(), atlas.clone(), cull.clone());
        let (world_dir, jar) = (world_dir.to_path_buf(), jar.to_path_buf());
        std::thread::spawn(move || {
            let (world, assets) = (World::open(&world_dir), Assets::open(&jar));
            let (Ok(mut world), Ok(mut assets)) = (world, assets) else {
                eprintln!("mesher: couldn't open the world or the jar");
                return;
            };
            let mut shapes = vec![];
            loop {
                let Ok(job) = rx.lock().unwrap().recv() else { return };
                if job.min_y != cull.load(std::sync::atomic::Ordering::Relaxed) {
                    continue;
                }
                let mesh = mesh_chunk(&mut world, &mut shapes, &mut assets, &atlas, job.chunk.0, job.chunk.1, job.min_y, &|_, _| false);
                let tiles = std::mem::take(&mut atlas.lock().unwrap().pending);
                if tx.send(Meshed { chunk: job.chunk, min_y: job.min_y, mesh, tiles }).is_err() {
                    return;
                }
            }
        });
    }
    Pool { cull, jobs, done }
}

fn shape(world: &World, shapes: &mut Vec<Arc<Shape>>, assets: &mut Assets, id: StateId) -> Arc<Shape> {
    while shapes.len() <= id as usize {
        let st = &world.states[shapes.len()];
        shapes.push(Arc::new(assets.shape(st)));
    }
    shapes[id as usize].clone()
}

/// One face of an element box (block units 0..48) as two triangles.
#[allow(clippy::too_many_arguments)]
fn face(out: &mut Vec<Vertex>, base: [f32; 3], from: [i32; 3], to: [i32; 3], d: usize, u: [i32; 3], v: [i32; 3], tile: u32) {
    let a = DIRS[d].iter().position(|c| *c != 0).unwrap();
    let (b, c) = ((a + 1) % 3, (a + 2) % 3);
    let fixed = if DIRS[d][a] > 0 { to[a] } else { from[a] };
    let corners = [(from[b], from[c]), (to[b], from[c]), (to[b], to[c]), (from[b], to[c])].map(|(bv, cv)| {
        let mut p = [0i32; 3];
        p[a] = fixed;
        p[b] = bv;
        p[c] = cv;
        p
    });
    let dotp = |p: [i32; 3], ax: [i32; 3]| (p[0] * ax[0] + p[1] * ax[1] + p[2] * ax[2]) as f32 / BLOCK as f32;
    // Texture coordinates projected along the face's axes, shifted into this one tile.
    let (s0, t0) = corners.iter().fold((f32::MAX, f32::MAX), |(s, t), p| (s.min(dotp(*p, u)), t.min(dotp(*p, v))));
    let (s0, t0) = (s0.floor(), t0.floor());
    let (tx, ty) = ((tile % TILES_PER_ROW) as f32, (tile / TILES_PER_ROW) as f32);
    let scale = TILE as f32 / ATLAS as f32;
    let vert = |p: [i32; 3]| Vertex {
        pos: [0, 1, 2].map(|i| base[i] + p[i] as f32 / BLOCK as f32),
        uv: [(tx + (dotp(p, u) - s0).clamp(0.0, 1.0)) * scale, (ty + (dotp(p, v) - t0).clamp(0.0, 1.0)) * scale],
        shade: SHADE[d],
    };
    let vs = corners.map(vert);
    // Counter-clockwise from outside: check against the face normal.
    let e1 = Vec3::from(vs[1].pos) - Vec3::from(vs[0].pos);
    let e2 = Vec3::from(vs[2].pos) - Vec3::from(vs[0].pos);
    let n = Vec3::new(DIRS[d][0] as f32, DIRS[d][1] as f32, DIRS[d][2] as f32);
    let order = if e1.cross(e2).dot(n) >= 0.0 { [0, 1, 2, 0, 2, 3] } else { [0, 2, 1, 0, 3, 2] };
    out.extend(order.map(|i| vs[i]));
}

pub struct Mesh {
    solid: (wgpu::Buffer, u32),
    translucent: (wgpu::Buffer, u32),
}

#[repr(C)]
#[derive(Clone, Copy, Pod, Zeroable)]
struct Uniforms {
    view_proj: [[f32; 4]; 4],
    eye: [f32; 4],
    /// rgb + fog end distance in blocks.
    fog: [f32; 4],
}

pub struct Renderer {
    solid_pipeline: wgpu::RenderPipeline,
    translucent_pipeline: wgpu::RenderPipeline,
    bind: wgpu::BindGroup,
    uniforms: wgpu::Buffer,
    atlas: wgpu::Texture,
    pub meshes: HashMap<(i32, i32), Mesh>,
    target: Option<(wgpu::Texture, wgpu::TextureView, wgpu::Texture, wgpu::TextureView, [u32; 2])>,
    /// Distance fog colour, and the background's alpha (0 lets a sky be composited underneath).
    pub fog: [f32; 3],
    pub clear_alpha: f64,
}

const SHADER: &str = r#"
struct U { view_proj: mat4x4<f32>, eye: vec4<f32>, fog: vec4<f32> };
@group(0) @binding(0) var<uniform> u: U;
@group(0) @binding(1) var atlas: texture_2d<f32>;
@group(0) @binding(2) var samp: sampler;
struct V { @builtin(position) pos: vec4<f32>, @location(0) uv: vec2<f32>, @location(1) shade: f32, @location(2) dist: f32 };
@vertex fn vs(@location(0) pos: vec3<f32>, @location(1) uv: vec2<f32>, @location(2) shade: f32) -> V {
    var o: V;
    o.pos = u.view_proj * vec4<f32>(pos, 1.0);
    o.uv = uv;
    o.shade = shade;
    o.dist = distance(pos.xz, u.eye.xz);
    return o;
}
@fragment fn fs(i: V) -> @location(0) vec4<f32> {
    let c = textureSample(atlas, samp, i.uv);
    if (c.a < 0.1) { discard; }
    let lit = c.rgb * i.shade;
    let f = smoothstep(u.fog.w * 0.6, u.fog.w, i.dist);
    return vec4<f32>(mix(lit, u.fog.rgb, f), c.a);
}
"#;

impl Renderer {
    pub fn new(device: &wgpu::Device) -> Renderer {
        let atlas = device.create_texture(&wgpu::TextureDescriptor {
            label: Some("atlas"),
            size: wgpu::Extent3d { width: ATLAS, height: ATLAS, depth_or_array_layers: 1 },
            mip_level_count: 1,
            sample_count: 1,
            dimension: wgpu::TextureDimension::D2,
            format: wgpu::TextureFormat::Rgba8Unorm,
            usage: wgpu::TextureUsages::TEXTURE_BINDING | wgpu::TextureUsages::COPY_DST,
            view_formats: &[],
        });
        let sampler = device.create_sampler(&wgpu::SamplerDescriptor::default()); // nearest: pixel art
        let uniforms = device.create_buffer(&wgpu::BufferDescriptor {
            label: Some("uniforms"),
            size: std::mem::size_of::<Uniforms>() as u64,
            usage: wgpu::BufferUsages::UNIFORM | wgpu::BufferUsages::COPY_DST,
            mapped_at_creation: false,
        });
        let layout = device.create_bind_group_layout(&wgpu::BindGroupLayoutDescriptor {
            label: None,
            entries: &[
                wgpu::BindGroupLayoutEntry {
                    binding: 0,
                    visibility: wgpu::ShaderStages::VERTEX_FRAGMENT,
                    ty: wgpu::BindingType::Buffer { ty: wgpu::BufferBindingType::Uniform, has_dynamic_offset: false, min_binding_size: None },
                    count: None,
                },
                wgpu::BindGroupLayoutEntry {
                    binding: 1,
                    visibility: wgpu::ShaderStages::FRAGMENT,
                    ty: wgpu::BindingType::Texture {
                        sample_type: wgpu::TextureSampleType::Float { filterable: true },
                        view_dimension: wgpu::TextureViewDimension::D2,
                        multisampled: false,
                    },
                    count: None,
                },
                wgpu::BindGroupLayoutEntry {
                    binding: 2,
                    visibility: wgpu::ShaderStages::FRAGMENT,
                    ty: wgpu::BindingType::Sampler(wgpu::SamplerBindingType::Filtering),
                    count: None,
                },
            ],
        });
        let bind = device.create_bind_group(&wgpu::BindGroupDescriptor {
            label: None,
            layout: &layout,
            entries: &[
                wgpu::BindGroupEntry { binding: 0, resource: uniforms.as_entire_binding() },
                wgpu::BindGroupEntry { binding: 1, resource: wgpu::BindingResource::TextureView(&atlas.create_view(&Default::default())) },
                wgpu::BindGroupEntry { binding: 2, resource: wgpu::BindingResource::Sampler(&sampler) },
            ],
        });
        let module = device.create_shader_module(wgpu::ShaderModuleDescriptor { label: None, source: wgpu::ShaderSource::Wgsl(SHADER.into()) });
        let pl = device.create_pipeline_layout(&wgpu::PipelineLayoutDescriptor { label: None, bind_group_layouts: &[Some(&layout)], immediate_size: 0 });
        let pipeline = |translucent: bool| {
            device.create_render_pipeline(&wgpu::RenderPipelineDescriptor {
                label: None,
                layout: Some(&pl),
                vertex: wgpu::VertexState {
                    module: &module,
                    entry_point: Some("vs"),
                    compilation_options: Default::default(),
                    buffers: &[Some(wgpu::VertexBufferLayout {
                        array_stride: std::mem::size_of::<Vertex>() as u64,
                        step_mode: wgpu::VertexStepMode::Vertex,
                        attributes: &wgpu::vertex_attr_array![0 => Float32x3, 1 => Float32x2, 2 => Float32],
                    })],
                },
                fragment: Some(wgpu::FragmentState {
                    module: &module,
                    entry_point: Some("fs"),
                    compilation_options: Default::default(),
                    targets: &[Some(wgpu::ColorTargetState {
                        format: COLOR,
                        blend: translucent.then_some(wgpu::BlendState::ALPHA_BLENDING),
                        write_mask: wgpu::ColorWrites::ALL,
                    })],
                }),
                primitive: wgpu::PrimitiveState { cull_mode: Some(wgpu::Face::Back), ..Default::default() },
                depth_stencil: Some(wgpu::DepthStencilState {
                    format: DEPTH,
                    depth_write_enabled: Some(!translucent),
                    depth_compare: Some(wgpu::CompareFunction::Less),
                    stencil: Default::default(),
                    bias: Default::default(),
                }),
                multisample: Default::default(),
                multiview_mask: None,
                cache: None,
            })
        };
        Renderer {
            solid_pipeline: pipeline(false),
            translucent_pipeline: pipeline(true),
            bind,
            uniforms,
            atlas,
            meshes: HashMap::new(),
            target: None,
            fog: SKY,
            clear_alpha: 1.0,
        }
    }

    pub fn upload(&mut self, device: &wgpu::Device, queue: &wgpu::Queue, pending: &mut Vec<(u32, RgbaImage)>, key: (i32, i32), mesh: &MeshData) {
        self.upload_tiles(queue, pending);
        self.upload_mesh(device, key, mesh);
    }

    /// Texture tiles must reach the GPU even when the mesh that carried them is thrown away.
    pub fn upload_tiles(&mut self, queue: &wgpu::Queue, pending: &mut Vec<(u32, RgbaImage)>) {
        for (n, img) in pending.drain(..) {
            queue.write_texture(
                wgpu::TexelCopyTextureInfo {
                    texture: &self.atlas,
                    mip_level: 0,
                    origin: wgpu::Origin3d { x: (n % TILES_PER_ROW) * TILE, y: (n / TILES_PER_ROW) * TILE, z: 0 },
                    aspect: wgpu::TextureAspect::All,
                },
                img.as_raw(),
                wgpu::TexelCopyBufferLayout { offset: 0, bytes_per_row: Some(TILE * 4), rows_per_image: Some(TILE) },
                wgpu::Extent3d { width: TILE, height: TILE, depth_or_array_layers: 1 },
            );
        }
    }

    fn upload_mesh(&mut self, device: &wgpu::Device, key: (i32, i32), mesh: &MeshData) {
        let buf = |v: &[Vertex]| {
            use wgpu::util::DeviceExt;
            let b = device.create_buffer_init(&wgpu::util::BufferInitDescriptor {
                label: None,
                contents: if v.is_empty() { &[0u8; std::mem::size_of::<Vertex>()] } else { bytemuck::cast_slice(v) },
                usage: wgpu::BufferUsages::VERTEX,
            });
            (b, v.len() as u32)
        };
        self.meshes.insert(key, Mesh { solid: buf(&mesh.solid), translucent: buf(&mesh.translucent) });
    }

    fn ensure_target(&mut self, device: &wgpu::Device, size: [u32; 2]) {
        if self.target.as_ref().is_some_and(|t| t.4 == size) {
            return;
        }
        let tex = |format, usage| {
            device.create_texture(&wgpu::TextureDescriptor {
                label: None,
                size: wgpu::Extent3d { width: size[0], height: size[1], depth_or_array_layers: 1 },
                mip_level_count: 1,
                sample_count: 1,
                dimension: wgpu::TextureDimension::D2,
                format,
                usage,
                view_formats: &[],
            })
        };
        let color = tex(COLOR, wgpu::TextureUsages::RENDER_ATTACHMENT | wgpu::TextureUsages::TEXTURE_BINDING | wgpu::TextureUsages::COPY_SRC);
        let depth = tex(DEPTH, wgpu::TextureUsages::RENDER_ATTACHMENT);
        let (cv, dv) = (color.create_view(&Default::default()), depth.create_view(&Default::default()));
        self.target = Some((color, cv, depth, dv, size));
    }

    /// The color target's view (valid until the size changes).
    pub fn color_view(&self) -> Option<&wgpu::TextureView> {
        self.target.as_ref().map(|t| &t.1)
    }

    /// Draws every mesh from `eye` with `view_proj` into the offscreen target.
    pub fn draw(&mut self, device: &wgpu::Device, queue: &wgpu::Queue, encoder: &mut wgpu::CommandEncoder, size: [u32; 2], view_proj: Mat4, eye: Vec3, fog_end: f32) {
        self.ensure_target(device, size);
        let u = Uniforms { view_proj: view_proj.to_cols_array_2d(), eye: eye.extend(1.0).into(), fog: [self.fog[0], self.fog[1], self.fog[2], fog_end] };
        queue.write_buffer(&self.uniforms, 0, bytemuck::bytes_of(&u));
        let (_, cv, _, dv, _) = self.target.as_ref().unwrap();
        let mut pass = encoder.begin_render_pass(&wgpu::RenderPassDescriptor {
            label: None,
            multiview_mask: None,
            color_attachments: &[Some(wgpu::RenderPassColorAttachment {
                view: cv,
                depth_slice: None,
                resolve_target: None,
                ops: wgpu::Operations {
                    load: wgpu::LoadOp::Clear(wgpu::Color { r: self.fog[0] as f64, g: self.fog[1] as f64, b: self.fog[2] as f64, a: self.clear_alpha }),
                    store: wgpu::StoreOp::Store,
                },
            })],
            depth_stencil_attachment: Some(wgpu::RenderPassDepthStencilAttachment {
                view: dv,
                depth_ops: Some(wgpu::Operations { load: wgpu::LoadOp::Clear(1.0), store: wgpu::StoreOp::Store }),
                stencil_ops: None,
            }),
            timestamp_writes: None,
            occlusion_query_set: None,
        });
        pass.set_bind_group(0, &self.bind, &[]);
        for (pipeline, pick) in [(&self.solid_pipeline, 0), (&self.translucent_pipeline, 1)] {
            pass.set_pipeline(pipeline);
            for m in self.meshes.values() {
                let (buf, n) = if pick == 0 { &m.solid } else { &m.translucent };
                if *n > 0 {
                    pass.set_vertex_buffer(0, buf.slice(..));
                    pass.draw(0..*n, 0..1);
                }
            }
        }
    }

    /// Copies the target into an image (blocking).
    pub fn read_back(&self, device: &wgpu::Device, queue: &wgpu::Queue) -> RgbaImage {
        let (color, _, _, _, [w, h]) = self.target.as_ref().expect("draw first");
        let row = (w * 4).div_ceil(256) * 256;
        let buf = device.create_buffer(&wgpu::BufferDescriptor {
            label: None,
            size: (row * h) as u64,
            usage: wgpu::BufferUsages::COPY_DST | wgpu::BufferUsages::MAP_READ,
            mapped_at_creation: false,
        });
        let mut enc = device.create_command_encoder(&Default::default());
        enc.copy_texture_to_buffer(
            color.as_image_copy(),
            wgpu::TexelCopyBufferInfo { buffer: &buf, layout: wgpu::TexelCopyBufferLayout { offset: 0, bytes_per_row: Some(row), rows_per_image: Some(*h) } },
            wgpu::Extent3d { width: *w, height: *h, depth_or_array_layers: 1 },
        );
        queue.submit([enc.finish()]);
        buf.slice(..).map_async(wgpu::MapMode::Read, |_| {});
        device.poll(wgpu::PollType::wait_indefinitely()).expect("GPU readback");
        let data = buf.slice(..).get_mapped_range().expect("mapped");
        let mut img = RgbaImage::new(*w, *h);
        for y in 0..*h {
            let src = &data[(y * row) as usize..(y * row + w * 4) as usize];
            img.as_mut()[(y * w * 4) as usize..((y + 1) * w * 4) as usize].copy_from_slice(src);
        }
        img
    }
}

/// Source's 2D skybox faces in its order, each as (suffix, forward, image right, image up) in
/// Source axes. From Quake's st_to_vec, whose face order (rt bk lf ft up dn) Source kept.
/// shortcut: orientation unverified in game; check each face's seams after the first export.
pub const SKY_FACES: [(&str, [f32; 3], [f32; 3], [f32; 3]); 6] = [
    ("rt", [1.0, 0.0, 0.0], [0.0, -1.0, 0.0], [0.0, 0.0, 1.0]),
    ("bk", [-1.0, 0.0, 0.0], [0.0, 1.0, 0.0], [0.0, 0.0, 1.0]),
    ("lf", [0.0, 1.0, 0.0], [1.0, 0.0, 0.0], [0.0, 0.0, 1.0]),
    ("ft", [0.0, -1.0, 0.0], [-1.0, 0.0, 0.0], [0.0, 0.0, 1.0]),
    ("up", [0.0, 0.0, 1.0], [0.0, -1.0, 0.0], [-1.0, 0.0, 0.0]),
    ("dn", [0.0, 0.0, -1.0], [0.0, -1.0, 0.0], [1.0, 0.0, 0.0]),
];

/// Source axes (x, y, z) to Minecraft's (x east, y up, z south): source = (x, -z, y).
pub fn source_to_mc(v: [f32; 3]) -> Vec3 {
    Vec3::new(v[0], v[2], -v[1])
}

/// Right-handed perspective with wgpu's 0..1 depth.
pub fn projection(fov: f32, aspect: f32, near: f32, far: f32) -> Mat4 {
    glam::camera::rh::proj::directx::perspective(fov, aspect, near, far)
}

pub fn look_to(eye: Vec3, dir: Vec3, up: Vec3) -> Mat4 {
    glam::camera::rh::view::look_to_mat4(eye, dir, up)
}

/// A 90-degree cube-face camera looking along `forward` with `up` as the image's top.
pub fn face_view_proj(eye: Vec3, forward: Vec3, up: Vec3, far: f32) -> Mat4 {
    projection(std::f32::consts::FRAC_PI_2, 1.0, 0.5, far) * look_to(eye, forward, up)
}

/// A headless device for the command-line panorama.
pub fn headless() -> Result<(wgpu::Device, wgpu::Queue), String> {
    let instance = wgpu::Instance::default();
    let adapter = pollster::block_on(instance.request_adapter(&wgpu::RequestAdapterOptions::default())).map_err(|e| format!("no GPU adapter: {e}"))?;
    pollster::block_on(adapter.request_device(&wgpu::DeviceDescriptor::default())).map_err(|e| format!("no GPU device: {e}"))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn sky_faces_are_right_handed() {
        for (name, f, r, u) in SKY_FACES {
            let (f, r, u) = (Vec3::from(f), Vec3::from(r), Vec3::from(u));
            assert_eq!(f.cross(u), r, "{name}");
        }
    }

    #[test]
    fn face_winding_points_out() {
        for d in 0..6 {
            let mut v = vec![];
            face(&mut v, [0.0; 3], [0; 3], [BLOCK; 3], d, DEFAULT_UV[d].0, DEFAULT_UV[d].1, 0);
            let (a, b, c) = (Vec3::from(v[0].pos), Vec3::from(v[1].pos), Vec3::from(v[2].pos));
            let n = Vec3::new(DIRS[d][0] as f32, DIRS[d][1] as f32, DIRS[d][2] as f32);
            assert!((b - a).cross(c - a).dot(n) > 0.0, "face {d}");
            assert!(v.iter().all(|x| x.uv[0] >= 0.0 && x.uv[0] <= TILE as f32 / ATLAS as f32));
        }
    }
}
