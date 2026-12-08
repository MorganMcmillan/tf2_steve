mod assets;
mod export;
mod materials;
mod props;
mod vmf;
mod world;

use std::path::PathBuf;

const USAGE: &str = "\
map_exporter --world <save folder> --min x,y,z --max x,y,z --out <mod folder> [options]

Exports the box between --min and --max (Minecraft block coordinates, inclusive) as
<out>/mapsrc/<name>.vmf, with its materials in <out>/materials/mc/.

Options:
  --name <map name>         default: the world folder's name
  --jar <client jar>        default: the Launcher's 26.3 jar
  --skybox-chunks <n>       chunks of terrain around the box in the 3D skybox (default 8, 0 for none)
  --keep-steve-blocks       keep wool, TNT, rails, ladders and fire as map geometry (default: left out)
  --sun <pitch>,<yaw>       sun angle in degrees (default 50,135)
  --skyname <name>          2D skybox (default sky_tf2_04)";

fn parse3(s: &str) -> Result<[i32; 3], String> {
    let v: Vec<i32> = s.split(',').map(|c| c.trim().parse::<i32>()).collect::<Result<_, _>>().map_err(|e| format!("{s}: {e}"))?;
    v.try_into().map_err(|_| format!("{s}: expected x,y,z"))
}

fn run() -> Result<(), String> {
    let mut args = std::env::args().skip(1);
    let (mut world, mut min, mut max, mut out, mut name, mut jar) = (None, None, None, None, None, None);
    let (mut skybox_chunks, mut strip, mut sun, mut skyname) = (8, true, (50.0, 135.0), "sky_tf2_04".to_string());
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
                sun = (p.trim().parse().map_err(|_| "--sun: bad pitch")?, y.trim().parse().map_err(|_| "--sun: bad yaw")?);
            }
            "--skyname" => skyname = val()?,
            "-h" | "--help" => {
                println!("{USAGE}");
                return Ok(());
            }
            other => return Err(format!("unknown argument {other}\n\n{USAGE}")),
        }
    }
    let (Some(world), Some(a), Some(b), Some(out)) = (world, min, max, out) else { return Err(USAGE.into()) };
    let name = name.unwrap_or_else(|| world.file_name().map_or("minecraft".into(), |n| n.to_string_lossy().replace(' ', "_").to_lowercase()));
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
        skyname,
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
