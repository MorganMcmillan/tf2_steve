mod assets;
mod export;
mod gui;
mod light;
mod materials;
mod props;
mod render;
mod sky;
mod vmf;
mod world;

use std::path::PathBuf;

const USAGE: &str = "\
map_exporter [save folder|.schem]   opens the window
map_exporter --world <save folder|.schem file> --min x,y,z --max x,y,z --out <mod folder> [options]

Exports the box between --min and --max (Minecraft block coordinates, inclusive) as
<out>/mapsrc/<name>.vmf, with its materials in <out>/materials/mc/.

Options:
  --name <map name>         default: the world folder's name
  --jar <client jar>        default: the Launcher's 26.3 jar
  --skybox-chunks <n>       chunks of terrain around the box in the 3D skybox (default 8, 0 for none)
  --keep-steve-blocks       keep wool, TNT, rails, ladders and fire as map geometry (default: left out)
  --time <ticks>            time of day: 0 sunrise, 6000 noon, 12000 sunset, 18000 midnight (default 6000)
  --moon-phase <0-7>        0 full moon, 4 new moon (default 0)
  --no-clouds               leave Minecraft's clouds out of the panorama
  --simplify-underground    under cover, make andesite, diorite, granite, tuff, gravel and ores plain stone (fewer brushes)
  --simplify-water          let water volumes run through lake and sea beds (about 1,200 fewer brushes, but hides stone and dirt faces around water)
  --no-sky-water            build the 3D skybox's water as props instead of TF2 water brushes
  --sun <pitch>,<yaw>       light the map from this sun angle (degrees up, compass yaw) instead of from --time
  --panorama <size>         2D skybox face size rendered from the terrain (default 1024, 0 for TF2's sky)
  --no-lights               don't turn glowing blocks (torches, lava, glowstone...) into light entities
  --cull-below <y>          below this height the background only keeps terrain open to the sky (default 48, -64 for none)
  --panorama-chunks <n>     chunks beyond the 3D skybox drawn into the panorama (default 16)";

fn parse3(s: &str) -> Result<[i32; 3], String> {
    let v: Vec<i32> = s.split(',').map(|c| c.trim().parse::<i32>()).collect::<Result<_, _>>().map_err(|e| format!("{s}: {e}"))?;
    v.try_into().map_err(|_| format!("{s}: expected x,y,z"))
}

/// Meshes the 9x9 chunks around spawn and prints the rate. `MESH_THREADS` sets the thread count.
fn bench_mesh(world: &std::path::Path) -> Result<(), String> {
    let threads = std::env::var("MESH_THREADS").ok().and_then(|v| v.parse().ok()).unwrap_or(1);
    let pool = render::spawn_pool(world, &assets::default_jar("26.3"), threads);
    let min_y = std::env::var("MESH_MIN_Y").ok().and_then(|v| v.parse().ok()).unwrap_or(-64);
    pool.cull.store(min_y, std::sync::atomic::Ordering::Relaxed);
    let start = std::time::Instant::now();
    for cz in -4..=4 {
        for cx in -4..=4 {
            pool.jobs.send(render::Job { chunk: (cx, cz), min_y }).map_err(|e| e.to_string())?;
        }
    }
    let mut quads = 0;
    for _ in 0..81 {
        let m = pool.done.recv().map_err(|e| e.to_string())?;
        quads += (m.mesh.solid.len() + m.mesh.translucent.len()) / 6;
    }
    let t = start.elapsed().as_secs_f64();
    println!("{threads} thread(s): 81 chunks, {quads} quads in {t:.2}s = {:.1} chunks/s", 81.0 / t);
    Ok(())
}

fn run() -> Result<(), String> {
    let argv: Vec<String> = std::env::args().skip(1).collect();
    // No arguments, or just a world folder: open the window.
    match argv.as_slice() {
        [] => return gui::run(None),
        [w] if !w.starts_with('-') => return gui::run(Some(PathBuf::from(w))),
        _ => {}
    }
    if let [flag, world] = argv.as_slice() {
        if flag == "--bench-mesh" {
            return bench_mesh(&PathBuf::from(world));
        }
    }
    let mut args = argv.into_iter();
    let (mut world, mut min, mut max, mut out, mut name, mut jar) = (None, None, None, None, None, None);
    let (mut skybox_chunks, mut strip, mut sun) = (8, true, (50.0, 135.0));
    let (mut panorama, mut panorama_chunks) = (1024u32, 16);
    let mut cull_below = 48;
    let mut emit_lights = true;
    let (mut time, mut moon_phase, mut clouds, mut sun_manual) = (6000.0f32, 0usize, true, false);
    let mut simplify_underground = false;
    let mut simplify_water = false;
    let mut sky_water = true;
    while let Some(a) = args.next() {
        let mut val = || args.next().ok_or(format!("{a} needs a value"));
        match a.as_str() {
            "--world" => world = Some(PathBuf::from(val()?)),
            "--min" => min = Some(parse3(&val()?)?),
            "--max" => max = Some(parse3(&val()?)?),
            "--out" => out = Some(PathBuf::from(val()?)),
            "--name" => name = Some(val()?),
            "--jar" => jar = Some(PathBuf::from(val()?)),
            "--skybox-chunks" => skybox_chunks = val()?.parse().map_err(|e| format!("--skybox-chunks: {e}"))?,
            "--keep-steve-blocks" => strip = false,
            "--sun" => {
                let v = val()?;
                let (p, y) = v.split_once(',').ok_or("--sun: expected pitch,yaw")?;
                sun_manual = true;
                sun = (p.trim().parse().map_err(|_| "--sun: bad pitch")?, y.trim().parse().map_err(|_| "--sun: bad yaw")?);
            }
            "--panorama" => {
                panorama = val()?.parse().map_err(|e| format!("--panorama: {e}"))?;
                if panorama != 0 && !panorama.is_power_of_two() {
                    return Err("--panorama must be a power of two".into());
                }
            }
            "--no-lights" => emit_lights = false,
            "--time" => time = val()?.parse().map_err(|e| format!("--time: {e}"))?,
            "--moon-phase" => moon_phase = val()?.parse().map_err(|e| format!("--moon-phase: {e}"))?,
            "--no-clouds" => clouds = false,
            "--simplify-underground" => simplify_underground = true,
            "--simplify-water" => simplify_water = true,
            "--no-sky-water" => sky_water = false,
            "--cull-below" => cull_below = val()?.parse().map_err(|e| format!("--cull-below: {e}"))?,
            "--panorama-chunks" => panorama_chunks = val()?.parse().map_err(|e| format!("--panorama-chunks: {e}"))?,
            "-h" | "--help" => {
                println!("{USAGE}");
                return Ok(());
            }
            other => return Err(format!("unknown argument {other}\n\n{USAGE}")),
        }
    }
    let (Some(world), Some(a), Some(b), Some(out)) = (world, min, max, out) else { return Err(USAGE.into()) };
    let name = name.unwrap_or_else(|| (if world.is_file() { world.file_stem() } else { world.file_name() }).map_or("minecraft".into(), |n| n.to_string_lossy().replace(' ', "_").to_lowercase()));
    let settings = export::Settings {
        world,
        jar: jar.unwrap_or_else(|| assets::default_jar("26.3")),
        out,
        name,
        a,
        b,
        skybox_chunks,
        strip_steve_blocks: strip,
        sun_pitch: sun.0,
        sun_yaw: sun.1,
        panorama,
        panorama_chunks,
        cull_below,
        emit_lights,
        time,
        moon_phase: moon_phase % 8,
        clouds,
        sun_manual,
        simplify_underground,
        simplify_water,
        sky_water,
    };
    let report = export::export(&settings, &|msg| eprintln!("{msg}..."))?;
    for (kind, at) in &report.steve_blocks {
        let action = if strip { "left out" } else { "kept as map geometry" };
        eprintln!("warning: {} {kind} block(s) the Crafter can place are in the box ({action}); first at {:?}", at.len(), at[0]);
    }
    for w in &report.warnings {
        eprintln!("warning: {w}");
    }
    println!(
        "{}: {} brushes, {} sides, {} materials",
        report.vmf_path.display(),
        report.brushes,
        report.sides,
        report.materials
    );
    Ok(())
}

fn main() {
    if let Err(e) = run() {
        eprintln!("error: {e}");
        std::process::exit(1);
    }
}
