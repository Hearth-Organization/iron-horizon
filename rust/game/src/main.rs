//! Iron Horizon on the Rust Hearth Engine: the first scene (Dec 7, 2026). The mountain line's real ground (the C++
//! game's heightmap and colour), its track laid along the ported sim's own spline, the forest from forest.bin (every
//! tree, drawn as copies on the graphics card), and our 4-8-8-4 with its tender and loaded covered hoppers, driven by
//! the ported sim (ih-sim: the boiler, air brakes, couplers, the easy driver) at 40 mph, under a winter sky, with a
//! chase camera and a steam plume. With `--bench` it measures the frame rate and saves a screenshot, then quits.
//!
//!     ironhorizon [--project DIR] [--windowed | --fullscreen] [--width W --height H] [--bench --frames N]
//!                 [--warmup N] [--cars N] [--no-trees] [--inspect FILE.fbx]

mod o3de;

use std::path::{Path, PathBuf};
use std::time::Instant;

use glam::{Mat3, Mat4, Quat, Vec2, Vec3};
use hearth_game::{Environment, Game, Model, MoreInstanced, MoreWater, ParticleEmitter, Settings, SunLight, Terrain, View};
use hearth_render::{Fog, Instanced, Material, MeshData, Renderer, Vertex};
use hearth_world::{Entity, Time, Transform, World};
use ih_sim::line_data::{test_line_points, test_line_sidings, test_line_spurs};
use ih_sim::railway::{Movement, Railway};
use ih_sim::signals::Aspect;
use ih_sim::track::TrackNetwork;
use ih_sim::steam::SteamSpec;
use ih_sim::track::{Track, TrackSpline};
use ih_sim::train::{covered_hopper, CarSpec, EasyDriver, Train, Weather};

const TITLE: &str = "Iron Horizon";
/// 40 mph
const CHASE_SPEED: f64 = 17.88;

#[derive(Clone, Debug)]
struct Args {
    project: PathBuf,
    width: u32,
    height: u32,
    fullscreen: bool,
    bench: bool,
    /// which test (the helper passes a name with --bench): chase (everything), or any of notrees, noshadows,
    /// neartrees, noground, notrack, rt (ray-traced shadows), s67 (67% resolution) joined with dashes
    variant: String,
    frames: u64,
    warmup: u64,
    cars: usize,
    cars_given: bool,
    trees: bool,
    inspect: Option<PathBuf>,
}

fn args() -> Args {
    // The program sits in <project>/rust/bin: the project (its Assets) is three folders up.
    let exe_project = std::env::current_exe().ok().and_then(|e| e.parent()?.parent()?.parent().map(Path::to_path_buf));
    let mut a = Args {
        project: std::env::var_os("IH_PROJECT").map(PathBuf::from).or(exe_project).unwrap_or_else(|| PathBuf::from(".")),
        width: 1920,
        height: 1080,
        fullscreen: false,
        bench: false,
        variant: "chase".into(),
        frames: 1800,
        warmup: 240,
        cars: 30,
        cars_given: false,
        trees: true,
        inspect: None,
    };
    let list: Vec<String> = std::env::args().skip(1).collect();
    let mut i = 0;
    let value = |i: usize| list.get(i + 1).cloned().unwrap_or_default();
    while i < list.len() {
        match list[i].as_str() {
            "--project" => {
                a.project = PathBuf::from(value(i));
                i += 1;
            }
            "--width" => {
                a.width = value(i).parse().unwrap_or(a.width);
                i += 1;
            }
            "--height" => {
                a.height = value(i).parse().unwrap_or(a.height);
                i += 1;
            }
            "--frames" => {
                a.frames = value(i).parse().unwrap_or(a.frames);
                i += 1;
            }
            "--warmup" => {
                a.warmup = value(i).parse().unwrap_or(a.warmup);
                i += 1;
            }
            "--cars" => {
                a.cars = value(i).parse().unwrap_or(a.cars);
                a.cars_given = true;
                i += 1;
            }
            "--inspect" => {
                a.inspect = Some(PathBuf::from(value(i)));
                i += 1;
            }
            // the helper's level and console port: not used yet
            "--level" | "--console-port" => i += 1,
            "--fullscreen" => a.fullscreen = true,
            "--windowed" => a.fullscreen = false,
            "--bench" => {
                a.bench = true;
                // the helper passes a name with it (which test): only the chase view so far
                if let Some(n) = list.get(i + 1).filter(|n| !n.starts_with("--")) {
                    a.variant = n.clone();
                    i += 1;
                }
            }
            "--no-trees" => a.trees = false,
            other => eprintln!("ironhorizon: \"{other}\" isn't something it takes (ignored)"),
        }
        i += 1;
    }
    a
}

/// Prints what a model file holds and where its meshes lie (no graphics card needed): for checking how the C++ game's
/// FBX files come in.
fn inspect(path: &Path) {
    let file = match hearth_assets::load(path) {
        Ok(f) => f,
        Err(e) => {
            eprintln!("{e}");
            std::process::exit(1);
        }
    };
    println!("{}: {} meshes, {} materials, {} pictures, {} nodes", path.display(), file.meshes.len(), file.materials.len(), file.images.len(), file.nodes.len());
    for n in &file.notes {
        println!("  note: {n}");
    }
    let mut todo: Vec<(usize, Mat4)> = file.roots.iter().map(|&r| (r, Mat4::IDENTITY)).collect();
    while let Some((n, parent)) = todo.pop() {
        let node = &file.nodes[n];
        let m = parent * Mat4::from_scale_rotation_translation(node.scale, node.rotation, node.translation);
        if let Some(k) = node.mesh {
            for (mesh, mat) in &file.meshes[k].parts {
                let (lo, hi) = bounds(mesh, m);
                println!("  node \"{}\" mesh \"{}\" ({} triangles, material {:?}): {:?} .. {:?}", node.name, file.meshes[k].name, mesh.indices.len() / 3, mat, lo, hi);
            }
        }
        todo.extend(node.children.iter().map(|&c| (c, m)));
    }
}

fn bounds(mesh: &MeshData, m: Mat4) -> (Vec3, Vec3) {
    mesh.vertices.iter().fold((Vec3::splat(f32::MAX), Vec3::splat(f32::MIN)), |(lo, hi), v| {
        let p = m.transform_point3(Vec3::from(v.pos));
        (lo.min(p), hi.max(p))
    })
}

fn main() {
    let a = args();
    if let Some(file) = &a.inspect {
        inspect(file);
        return;
    }
    let assets = a.project.join("Assets");
    if !assets.join("World").join("forest.bin").exists() {
        eprintln!("ironhorizon: no Iron Horizon project at {} (give --project, or set IH_PROJECT)", a.project.display());
        std::process::exit(1);
    }
    let mut game = Game::new(TITLE);
    game.update.add("iron horizon", step);
    if !a.bench || a.variant.split('-').any(|p| p == "play") {
        game.add_ui("driving", driving_panel);
    }
    // A resolution scale from the test's name ("s67": 67%); else full size.
    // (playing: 67%, the size that holds about 60 fps on the RTX 5070 with everything on)
    let scale = a.variant.split('-').find_map(|p| p.strip_prefix('s').and_then(|n| n.parse::<f32>().ok())).map(|n| n / 100.0).unwrap_or(if a.bench { 1.0 } else { 0.67 });
    let settings = Settings { width: a.width, height: a.height, fullscreen: a.fullscreen, vsync: !a.bench, sound: !a.bench || a.variant.split('-').any(|p| p == "play"), render_scale: scale, ..Settings::default() };
    let started = Instant::now();
    let result = hearth_game::run(game, settings, move |g, r, audio| {
        let mut notes = setup(&mut g.world, r, &a);
        if let Some(audio) = audio {
            notes.extend(sounds(&mut g.world, audio, &a.project));
        }
        for n in notes.iter().take(40) {
            eprintln!("note: {n}");
        }
        if notes.len() > 40 {
            eprintln!("note: ... and {} more", notes.len() - 40);
        }
        println!("IH: the scene was ready in {:.1} s", started.elapsed().as_secs_f32());
    });
    if let Err(e) = result {
        eprintln!("{e}");
        std::process::exit(1);
    }
}

/// Everything the game keeps between frames (a world resource).
struct State {
    line: TrackSpline,
    /// The line with its sidings and spurs, its blocks and signals, and each signal's lamps.
    net: TrackNetwork,
    railway: Railway,
    signals: Signals,
    signal_clock: f64,
    crossings: Crossings,
    /// Each town's middle (its depot), for the town view.
    town_centres: Vec<Vec3>,
    train: Train,
    driver: EasyDriver,
    sound: Option<Sounds>,
    /// the clock (hours, 0-24), the sun, and whether the street lights are on
    hour: f64,
    sun: Entity,
    lamps_lit: Option<bool>,
    daylight_base: Option<([f32; 3], [f32; 3])>,
    lamp_check: f64,
    sun_hour: Option<f64>,
    target: f64,
    /// driving it yourself (or the "play" test: the same, on autopilot)
    playing: bool,
    play: Play,
    /// each sim car's root entity
    cars: Vec<Entity>,
    /// Each car's wheels and trucks.
    moving: Vec<Vec<Moving>>,
    /// The view beside the engine's drivers instead of the chase.
    side: bool,
    /// A view into the trees beside the line (to see them up close).
    trees: bool,
    /// A view over the lake, and one from its south shore.
    lake: bool,
    shore: bool,
    /// A view beside the tender and the first hopper.
    cars_view: bool,
    /// A view of the next signal ahead, from the cab's height, and of the next milepost.
    signal_view: bool,
    milepost_view: bool,
    /// A view from the road at the next crossing ahead.
    crossing_view: bool,
    /// A view of the nearest station, and over the nearest town.
    station_view: bool,
    street_view: bool,
    from_above: bool,
    /// "atNNNN": from 85 ft right of the main line at NNNN m along, looking back at it
    at_view: Option<f64>,
    town_view: bool,
    /// the street corners in the towns (for the "street" view)
    corners: Vec<(Vec3, Vec3)>,
    camera: Entity,
    steam: Option<Entity>,
    bench: Option<Bench>,
    shots: PathBuf,
    last_report: f64,
    frames_since: u32,
}

/// Driving it yourself: the speed you've set (W/S or the arrows, 5 mph a press, held to keep going), the train
/// brake (Space), the autopilot that keeps to the posted speeds (A), and which camera (C).
struct Play {
    auto: bool,
    brake: f64,
    camera: u8,
    zones: Vec<ih_sim::line_plan::SpeedZone>,
    limit_mph: f64,
    /// the trackside camera's post (where along the line), moved on ahead once the train is by
    trackside: Option<f64>,
    time_scale: u32,
    /// the next signal ahead: where, and its aspect (0 clear, 1 approach, 2 stop)
    next_signal: Option<(f64, u8)>,
}

// (no cab view until there is a proper inside of the cab: the owner, Dec 3)
const CAMERAS: [&str; 4] = ["Chase", "Beside the drivers", "Trackside", "From above"];
const MPH: f64 = 0.44704;

struct Bench {
    warmup: u64,
    frames: u64,
    times: Vec<f32>,
    done: bool,
    quit_at: Option<u64>,
}

fn setup(w: &mut World, r: &mut Renderer, a: &Args) -> Vec<String> {
    // the sharp sun shadow out to 200 ft round the view, so the trees beside the line shade the snow
    r.near_shadow_radius = 60.0;
    // and a softer ring out to a quarter mile, so the hillsides across the valley have their trees' shade too
    r.mid_shadow_radius = 400.0;
    let mut notes = Vec::new();
    let assets = a.project.join("Assets");
    let mut pictures = o3de::Pictures::default();
    // the lake (the C++ game's Models/Water/Lake, which loads turned round like the roster's models: its surface
    // 8 ft below the datum, about 4 by 1.7 miles); the ground hides it wherever the land is above it. In winter
    // it's frozen over (the C++ game's weather ices it; here it's winter all the time for now): wind-swept grey-blue
    // ice (kept out of the weather's snow, or the lake is lost in the white); "openlake" shows the open water.
    let (lake_at, lake_size) = (Vec3::new(-8030.0, 5610.0, -2.5), [6820.0f32, 2700.0]);
    if a.variant.split('-').any(|p| p == "openlake") {
        w.insert_resource(MoreWater(vec![hearth_render::water::Water {
            center: lake_at,
            size: lake_size,
            color: [0.02, 0.05, 0.055],
            absorb: [0.45, 0.12, 0.08],
            roughness: 0.06,
            waves: 0.15,
            wave_length: 18.0,
            foam: 0.4,
            ..Default::default()
        }]));
    } else if let Ok(mesh) = r.add_mesh(&hearth_render::shapes::plane(1.0)) {
        let textures = assets.join("Textures");
        let bumps = pictures.get(r, &textures.join("snow_normal.png"), false);
        let ice = w.spawn_named("Lake ice", Transform { translation: lake_at + Vec3::Z * 0.05, rotation: Quat::IDENTITY, scale: Vec3::new(lake_size[0], lake_size[1], 1.0) });
        w.insert(ice, Model { mesh, material: Material { color: [0.5, 0.6, 0.68, 1.0], roughness: 0.18, normal_map: bumps, normal_strength: 0.35, uv_scale: 6.0, sheltered: true, ..Material::default() } });
    }
    // The map is about 12 miles across: plain f32 places are good to a few hundredths of an inch anywhere on it, so
    // the engine's floating origin (which moves the world under the camera) stays off until the train, the camera and
    // the forest's copies follow it.
    w.insert_resource(hearth_game::FloatingOrigin { on: false, ..Default::default() });

    // A clear winter afternoon: low sun, snow on what faces up, the air hazy down the valleys.
    if let Some(env) = w.resource_mut::<Environment>() {
        if let Some(sky) = env.sky.as_mut() {
            sky.physical = true;
            sky.clouds = 0.25;
        }
        env.exposure = 1.0;
        env.shadows = !a.variant.contains("noshadows");
        env.wind = [3.0, 1.5, 0.0];
        // the engine's ray-traced sun shadows are grainy (no denoiser yet) and slower: on only when asked ("rt")
        env.ray_tracing = a.variant.split('-').any(|p| p == "rt");
        env.weather.snow = 0.45;
        // the soft shading where things meet and the light bounced off the snow are worked out from a few scattered
        // samples a pixel: alone they're grainy. Blended over the last frames (temporal smoothing) they're smooth.
        env.post.temporal = !a.variant.split('-').any(|p| p == "notaa");
        env.fog = Some(Fog { color: [0.62, 0.68, 0.78], density: 0.00025, height_falloff: 0.0015, base_height: 0.0, max: 0.85, ..Fog::default() });
    }
    let sun = w.spawn_named("Sun", Transform { rotation: Quat::from_rotation_z(0.9) * Quat::from_rotation_x(-1.1), ..Transform::default() });
    w.insert(sun, SunLight { intensity: 5.0, ..SunLight::default() });

    println!("IH: test \"{}\"", a.variant);
    let net = TrackNetwork::new(test_line_points(), &test_line_sidings(), &test_line_spurs());
    if !a.variant.contains("noground") {
        notes.extend(ground(w, r, &a.project, &mut pictures, &net));
    }
    let line = TrackSpline::new(test_line_points(), 0.5);
    if !a.variant.contains("notrack") {
        notes.extend(track(w, r, &assets, &line, &mut pictures));
    }
    // the towns round the main line's depots (laid out now: the woods are cleared round each before they're planted)
    let ground_heights = GroundHeights::load(&a.project);
    let town_plan = towns_plan(&net, ground_heights.as_ref());
    if let Some(g) = ground_heights.as_ref() {
        notes.extend(walls(w, r, &assets, &net, g, &mut pictures));
    }
    if a.trees && !a.variant.contains("notrees") {
        notes.extend(forest(w, r, &assets, &mut pictures, a.variant.contains("neartrees"), &town_plan.clearings));
    }
    w.insert_resource(hearth_game::profile::Profile::default());
    // playing: the whole drive, from the yard at the bottom of the line (level: the main climbs at 2% from the
    // first mile, too steep to start a loaded train on), standing, to the end of the line. One engine's tonnage up
    // 11 miles of 2%: about 12 loaded hoppers (1,700 tons; 20 stall). So the drive's train is 24 with a helper
    // pushing on the rear, as mountain railroads ran them: she climbs at about 10 mph, the whole line in about
    // 1 h 25 min. --cars sets another train (a helper with more than 12).
    let playing = !a.bench || a.variant.split('-').any(|p| p == "play");
    let car_count = if playing && !a.cars_given { 24 } else { a.cars };
    let helper = playing && car_count > 12;
    let (mut train, cars, steam, moving) = consist(w, r, &assets, &line, car_count, helper, &mut notes, &mut pictures);
    if playing {
        let length: f64 = train.cars().iter().map(|c| c.spec.length).sum();
        train.place_at((length + 40.0).min(line.length()));
        train.set_speed(0.0);
    }
    let speed_plan = ih_sim::line_plan::test_line_plan(line.length(), &test_line_sidings());
    let zones = ih_sim::line_plan::posted_speeds(&line, &speed_plan, false);
    // the railway's blocks and signals (the C++ BuildSignals: a signal each way at every block boundary)
    let railway = Railway::new(&net, 2400.0);
    let signals = signals(w, r, &assets, &net, &railway, ground_heights.as_ref(), &mut notes, &mut pictures);
    signs(w, r, &assets, &net, ground_heights.as_ref(), &mut notes, &mut pictures);
    let crossings = crossings(w, r, &assets, &net, &mut notes, &mut pictures);
    stations(w, r, &assets, &net, &mut notes, &mut pictures);
    let corners = draw_towns(w, r, &assets, &town_plan, ground_heights.as_ref(), &mut notes, &mut pictures);

    let camera = w.spawn_named("Camera", Transform::default());
    w.insert(camera, View { far: 30000.0, near: 0.2, ..View::default() });
    let shots = a.project.join("rust").join("shots");
    w.insert_resource(State {
        line,
        net,
        railway,
        signals,
        signal_clock: 0.0,
        crossings,
        corners,
        town_centres: town_plan.world.towns.iter().map(|t| Vec3::new(t.x as f32, t.y as f32, ground_heights.as_ref().map(|g| g.at(t.x as f32, t.y as f32)).unwrap_or(0.0))).collect(),
        train,
        driver: EasyDriver::new(),
        sound: None,
        hour: a.variant.split('-').find_map(|p| match p { "dusk" => Some(16.9), "night" => Some(20.0), "dawn" => Some(7.2), _ => p.strip_prefix('h')?.parse().ok() }).unwrap_or(15.5),
        sun,
        lamps_lit: None,
        daylight_base: None,
        lamp_check: 0.0,
        sun_hour: None,
        target: if playing { 0.0 } else { CHASE_SPEED },
        playing,
        play: Play { auto: true, brake: 0.0, camera: 0, zones, limit_mph: 0.0, trackside: None, time_scale: 1, next_signal: None },
        cars,
        moving,
        side: a.variant.split('-').any(|p| p == "side"),
        trees: a.variant.split('-').any(|p| p == "intrees"),
        lake: a.variant.split('-').any(|p| p == "lake"),
        shore: a.variant.split('-').any(|p| p == "shore"),
        cars_view: a.variant.split('-').any(|p| p == "cars"),
        signal_view: a.variant.split('-').any(|p| p == "signal"),
        milepost_view: a.variant.split('-').any(|p| p == "milepost"),
        crossing_view: a.variant.split('-').any(|p| p == "crossing"),
        station_view: a.variant.split('-').any(|p| p == "station"),
        street_view: a.variant.split('-').any(|p| p == "street"),
        from_above: a.variant.split('-').any(|p| p == "above"),
        at_view: a.variant.split('-').find_map(|p| p.strip_prefix("at")?.parse().ok()),
        town_view: a.variant.split('-').any(|p| p == "town"),
        camera,
        steam,
        bench: a.bench.then(|| Bench { warmup: a.warmup.min(a.frames / 4), frames: a.frames.max(60), times: Vec::new(), done: false, quit_at: None }),
        shots,
        last_report: 0.0,
        frames_since: 0,
    });
    notes.extend(pictures.notes.drain(..));
    println!("IH: {} pictures on the graphics card", pictures.count());
    notes
}

// ------------------------------------------------------------------------------------------------------------ ground

/// The mountain line's heightmap (Assets/Terrain/mountainline, made by Tools/make_heightmap.py) as the engine's
/// terrain, wearing the C++ game's ground colour from afar.
/// The graded heights' file (the C++ game's heights, cut and filled for the railway: see grade). Its name changes
/// with the grading's rules, so a new rule makes a new file.
const GRADED: &str = "mountainline-graded-v6.png";

/// Grade the ground to what's built on it, as a railway's builders would (Dec 8, the owner: "100% real on everything,
/// building must be on the ground, same for roads tracks everywhere"): every depot on a level pad cut and filled
/// round it, and every track's formation an embankment where the ground falls away beside it (the ballast's foot
/// 4.9 m out, a 1 in 1.5 slope from there down to the ground). Bridges (the rails over 20 ft up) and tunnels are
/// left alone.
fn grade(img: &mut image::ImageBuffer<image::Luma<u16>, Vec<u16>>, min: [f32; 2], size: f32, lo: f32, hi: f32, net: &TrackNetwork, tunnels: &[[f64; 2]]) -> (usize, usize) {
    let (n, _) = img.dimensions();
    let n = n as i64;
    let to_px = |x: f32, y: f32| (((x - min[0]) / size) * (n - 1) as f32, (1.0 - (y - min[1]) / size) * (n - 1) as f32);
    let to_world = |i: i64, j: i64| (min[0] + i as f32 / (n - 1) as f32 * size, min[1] + (1.0 - j as f32 / (n - 1) as f32) * size);
    let get = |img: &image::ImageBuffer<image::Luma<u16>, Vec<u16>>, i: i64, j: i64| lo + img.get_pixel(i as u32, j as u32).0[0] as f32 / 65535.0 * (hi - lo);
    let enc = |h: f32| (((h - lo) / (hi - lo)).clamp(0.0, 1.0) * 65535.0).round() as u16;
    let original = img.clone();
    let ground_at = |x: f32, y: f32| {
        let (u, v) = to_px(x, y);
        let (i, j) = ((u.round() as i64).clamp(0, n - 1), (v.round() as i64).clamp(0, n - 1));
        get(&original, i, j)
    };
    let px = size / (n - 1) as f32;
    // the depots' pads: the building's footprint (12 to 56 ft back from the track, 86 ft along) and 6 ft round it
    // at a foot below the rail tops, blending back to the ground over 40 ft
    let main = net.main();
    let mut pads = 0;
    for st in ih_sim::world_data::stations().iter().filter(|st| st.line < 0 && st.building != 0) {
        let p = main.at(st.along.clamp(0.0, main.length()));
        let mut f = Vec2::new(p.forward.x as f32, p.forward.y as f32).normalize_or(Vec2::X);
        if st.side < 0 {
            f = -f;
        }
        let left = Vec2::new(-f.y, f.x);
        let origin = Vec2::new(p.position.x as f32, p.position.y as f32);
        let pad = p.position.z as f32 - 0.3;
        let (x0, x1, y0, y1) = (-13.06 - 2.0, 13.06 + 2.0, 5.94, 17.06 + 2.0);
        let blend = 12.0;
        let reach = 30.0 + blend;
        let (cu, cv) = to_px(origin.x, origin.y);
        let r = (reach / px).ceil() as i64;
        for j in (cv as i64 - r).max(0)..=(cv as i64 + r).min(n - 1) {
            for i in (cu as i64 - r).max(0)..=(cu as i64 + r).min(n - 1) {
                let (x, y) = to_world(i, j);
                let d = Vec2::new(x, y) - origin;
                let (lx, ly) = (d.dot(f), d.dot(left));
                let out = (x0 - lx).max(lx - x1).max(0.0).hypot((y0 - ly).max(ly - y1).max(0.0));
                if out >= blend || ly < 2.5 {
                    continue;
                }
                let k = 1.0 - out / blend;
                let k = k * k * (3.0 - 2.0 * k);
                let h = get(img, i, j);
                img.put_pixel(i as u32, j as u32, image::Luma([enc(h + (pad - h) * k)]));
            }
        }
        pads += 1;
    }
    // the embankments: only ever filling (the cuttings are graded already)
    let mut tracks: Vec<&TrackSpline> = vec![main];
    for i in 0..net.spur_count() {
        tracks.push(net.spur_track(i));
    }
    let mut filled = 0;
    // which track's embankment each point's fill is (a track never trims its own)
    // (kept only for the points touched, not the whole 4,096 x 4,096: a first run's memory)
    let mut owner: std::collections::HashMap<i64, i32> = std::collections::HashMap::new();
    // and the nearest track's bed under each point near the tracks: (distance, formation, track)
    let mut core: std::collections::HashMap<i64, (f32, f32, i32)> = std::collections::HashMap::new();
    for (ti, t) in tracks.iter().enumerate() {
        let mut s = 0.0;
        while s <= t.length() {
            let p = t.at(s);
            s += 2.0;
            let (x, y, rail) = (p.position.x as f32, p.position.y as f32, p.position.z as f32);
            let under = rail - ground_at(x, y);
            // the main line: everything but its bridges' spans and its tunnels is on the ground (a bridge's high
            // approaches are embankment); other tracks: up to 20 ft
            let on_main = ti == 0;
            let at = s - 2.0;
            let spanned = on_main && ih_sim::world_data::bridges().bridges.iter().any(|b| at > b.from + 1.0 && at < b.to - 1.0);
            let tunnel = on_main && tunnels.iter().any(|t| at > t[0] && at < t[1]);
            if spanned || tunnel || under < -0.5 || under > if on_main { 40.0 } else { 6.0 } {
                continue;
            }
            let formation = rail - 1.09;
            let reach = (4.9 + under.max(1.0) * 1.5f32 + 3.0).min(70.0);
            let (cu, cv) = to_px(x, y);
            let r = (reach / px).ceil() as i64;
            for j in (cv as i64 - r).max(0)..=(cv as i64 + r).min(n - 1) {
                for i in (cu as i64 - r).max(0)..=(cu as i64 + r).min(n - 1) {
                    let (wx, wy) = to_world(i, j);
                    let d = (wx - x).hypot(wy - y);
                    if d > reach {
                        continue;
                    }
                    let target = if d <= 4.9 { formation } else { formation - (d - 4.9) / 1.5 };
                    let c = core.entry(j * n + i).or_insert((f32::MAX, 0.0, -1));
                    if d <= 4.9 + px && d < c.0 {
                        *c = (d, formation, ti as i32);
                    }
                    let h = get(img, i, j);
                    if target > h + 0.01 {
                        img.put_pixel(i as u32, j as u32, image::Luma([enc(target)]));
                        owner.insert(j * n + i, ti as i32);
                        filled += 1;
                    }
                }
            }
        }
    }
    // and no fill over any track's own formation (where tracks at different heights pass near each other, one's
    // embankment mustn't bury the other): our fill is cut back to each track's prism, the natural ground kept
    for (ti, t) in tracks.iter().enumerate() {
        let mut s = 0.0;
        while s <= t.length() {
            let p = t.at(s);
            s += 2.0;
            let (x, y, rail) = (p.position.x as f32, p.position.y as f32, p.position.z as f32);
            // only tracks on the ground (a metro line's tunnel or a viaduct takes no ground of its own)
            if !(-0.5..=6.0).contains(&(rail - ground_at(x, y))) {
                continue;
            }
            let formation = rail - 1.09;
            let reach = 12.0;
            let (cu, cv) = to_px(x, y);
            let r = (reach / px).ceil() as i64;
            for j in (cv as i64 - r).max(0)..=(cv as i64 + r).min(n - 1) {
                for i in (cu as i64 - r).max(0)..=(cu as i64 + r).min(n - 1) {
                    let (wx, wy) = to_world(i, j);
                    let d = (wx - x).hypot(wy - y);
                    if d > reach {
                        continue;
                    }
                    let h = get(img, i, j);
                    let natural = get(&original, i, j);
                    let cap = formation + (d - 4.9).max(0.0) / 1.5;
                    let made_by = owner.get(&(j * n + i)).copied().unwrap_or(-1);
                    // a point holding up another track's shoulder keeps that bed unless it's under this track's own
                    // ballast (where a yard sits below a main on a grade there's a wall between them, not a missing
                    // shoulder: the ground's points are 15 ft apart)
                    let (_, cz, ct) = core.get(&(j * n + i)).copied().unwrap_or((f32::MAX, 0.0, -1));
                    let keep = if ct >= 0 && ct != ti as i32 && d > 4.4 { cz } else { f32::MIN };
                    let to = natural.max(cap).max(keep);
                    if made_by >= 0 && made_by != ti as i32 && h > to + 0.01 {
                        img.put_pixel(i as u32, j as u32, image::Luma([enc(to)]));
                    }
                }
            }
        }
    }
    // the crossings' roads: the ground cut or filled to each road's profile under its blacktop and shoulders (4 ft
    // each side), blending back over 30 ft, as a county grades a road (the C++ game's GroundPatch)
    {
        use ih_sim::world_data::{CROSSING_HEIGHTS, CROSSING_STEP};
        let base = img.clone();
        for c in ih_sim::world_data::crossings() {
            if c.station <= 0.0 || c.station >= main.length() {
                continue;
            }
            let p = main.at(c.station);
            let f = Vec2::new(p.forward.x as f32, p.forward.y as f32).normalize_or(Vec2::X);
            let nrm = Vec2::new(-f.y, f.x);
            let origin = Vec2::new(p.position.x as f32, p.position.y as f32);
            let road_z = |y: f32| {
                let k = ((y as f64 + c.length) / CROSSING_STEP).clamp(0.0, (CROSSING_HEIGHTS - 1) as f64);
                let i = (k as usize).min(CROSSING_HEIGHTS - 2);
                (c.profile[i] + (c.profile[i + 1] - c.profile[i]) * (k - i as f64)) as f32
            };
            let (flat, blend) = (c.width as f32 * 0.5 + 1.2, 9.0);
            let len = c.length as f32;
            let (cu, cv) = to_px(origin.x, origin.y);
            let r = ((len + blend) / px).ceil() as i64;
            for j in (cv as i64 - r).max(0)..=(cv as i64 + r).min(n - 1) {
                for i in (cu as i64 - r).max(0)..=(cu as i64 + r).min(n - 1) {
                    let (x, y) = to_world(i, j);
                    let d = Vec2::new(x, y) - origin;
                    let (along_track, across) = (d.dot(f), d.dot(nrm));
                    // the road runs along the track's normal; the part on the track (the panels) is the track's
                    if across.abs() < 2.16 || across.abs() > len {
                        continue;
                    }
                    let out = (along_track.abs() - flat).max(0.0);
                    if out >= blend {
                        continue;
                    }
                    let k = 1.0 - out / blend;
                    let k = k * k * (3.0 - 2.0 * k);
                    // and back to the ground at the road's far ends
                    let end = ((len - across.abs()) / blend).clamp(0.0, 1.0);
                    let k = k * end * end * (3.0 - 2.0 * end);
                    let h = get(&base, i, j);
                    let target = road_z(across) - 0.13;
                    img.put_pixel(i as u32, j as u32, image::Luma([enc(h + (target - h) * k)]));
                }
            }
        }
    }
    (pads, filled)
}

fn ground(w: &mut World, r: &mut Renderer, project: &Path, pictures: &mut o3de::Pictures, net: &TrackNetwork) -> Vec<String> {
    let mut notes = Vec::new();
    let dir = project.join("Assets").join("Terrain").join("mountainline");
    let meta: serde_json::Value = match std::fs::read_to_string(dir.join("terrain.json")).ok().and_then(|t| serde_json::from_str(&t).ok()) {
        Some(m) => m,
        None => return vec![format!("no {}: no ground", dir.join("terrain.json").display())],
    };
    let f = |v: &serde_json::Value| v.as_f64().unwrap_or(0.0) as f32;
    let (min, size) = ([f(&meta["min"][0]), f(&meta["min"][1])], f(&meta["size"][0]));
    let (lo, hi) = (f(&meta["height_min"]), f(&meta["height_max"]));
    // The engine reads 16-bit PNG heights; the C++ game's are a TIFF. Made once, kept beside the program.
    let cache = project.join("rust").join("cache");
    let png = cache.join("mountainline-height16.png");
    if !png.exists() {
        let _ = std::fs::create_dir_all(&cache);
        match image::open(dir.join("height_gsi16.tif")) {
            Ok(img) => {
                if let Err(e) = img.into_luma16().save(&png) {
                    notes.push(format!("the heights couldn't be saved as {}: {e}", png.display()));
                }
            }
            Err(e) => notes.push(format!("the heightmap couldn't be read: {e}")),
        }
    }
    // graded for the railway (see grade): made once per grading's rules, kept beside the program
    let graded = cache.join(GRADED);
    if !graded.exists() {
        match image::open(&png) {
            Ok(img) => {
                let mut img = img.into_luma16();
                let tunnels: Vec<[f64; 2]> = meta["tunnels"].as_array().into_iter().flatten().filter_map(|t| Some([t[0].as_f64()?, t[1].as_f64()?])).collect();
                let (pads, filled) = grade(&mut img, min, size, lo, hi, net, &tunnels);
                println!("IH: graded the ground: {pads} depot pads, {filled} points of embankment");
                if let Err(e) = img.save(&graded) {
                    notes.push(format!("the graded heights couldn't be saved: {e}"));
                }
            }
            Err(e) => notes.push(format!("the heights couldn't be read for grading: {e}")),
        }
    }
    let heights = if graded.exists() { &graded } else { &png };
    // every point of the heights (4,096 a side, 15 ft apart): the cuts and fills the C++ game graded for the track
    // and the roads are only a few points wide, and lost at half that
    let t = Terrain { size, spacing: size / 4096.0, height: hi - lo, heightmap: heights.to_string_lossy().into_owned(), rock_slope: 90.0, ..Terrain::default() };
    let e = w.spawn_named("Ground", Transform::at(Vec3::new(min[0] + size * 0.5, min[1] + size * 0.5, lo)));
    w.insert(e, t);
    notes.extend(hearth_game::terrain::build(w, r, project));
    // the C++ game's colour from afar (snow, rock, forest floor) over the whole map
    let chunks: Vec<Entity> = w.get::<hearth_world::Children>(e).map(|c| c.0.clone()).unwrap_or_default();
    {
        let first = chunks.first().copied();
        let t = first.and_then(|c| w.get::<Transform>(c).copied());
        let b = first.and_then(|c| w.get::<Model>(c)).and_then(|m| r.mesh_bounds(m.mesh));
        println!("IH-DEBUG ground: {} chunks; the first at {:?}, its mesh {:?}", chunks.len(), t.map(|t| t.translation), b);
    }
    // Winter: the snow's own picture and bumps laid on every 3 m of ground (the C++ game's summer colours from afar
    // lie under the snow cover anyway), so the snow near the track has grain and drifts instead of a flat white.
    let textures = project.join("Assets").join("Textures");
    let colour = pictures.get(r, &textures.join("snow_basecolor.png"), true);
    let bumps = pictures.get(r, &textures.join("snow_normal.png"), false);
    if colour.is_some() {
        for c in chunks {
            if let Some(m) = w.get_mut::<Model>(c) {
                m.material.texture = colour;
                m.material.normal_map = bumps;
                m.material.normal_strength = 1.4;
                m.material.uv_scale = 3.0;
                m.material.metal_rough_map = None;
                m.material.roughness = 0.9;
            }
        }
    }
    notes
}

// ----------------------------------------------------------------------------------------------------------- signals

/// Each signal's three lamps (green, yellow, red, top down; each a model's parts) and their materials.
struct Signals {
    lamps: Vec<[Vec<Entity>; 3]>,
    /// Each signal's place on the main line and way (eastbound false), in the same order.
    places: Vec<(f64, bool)>,
    dark: Material,
    lit: [Material; 3],
}

/// The same, keeping each part's own place in the model (turned round) so it can be moved later (gate arms).
fn place_parts(w: &mut World, r: &mut Renderer, path: &Path, material: Material, at: Mat4, notes: &mut Vec<String>) -> Vec<(Entity, Mat4)> {
    if w.resource::<hearth_game::ModelCache>().is_none() {
        w.insert_resource(hearth_game::ModelCache::default());
    }
    let parts = {
        let Some(cache) = w.resource_mut::<hearth_game::ModelCache>() else { return Vec::new() };
        match cache.get(r, path) {
            Ok((up, n)) => {
                notes.extend(n);
                up.flat_parts()
            }
            Err(e) => {
                notes.push(format!("{}: {e}", path.display()));
                return Vec::new();
            }
        }
    };
    let turn = Mat4::from_quat(Quat::from_rotation_z(std::f32::consts::PI));
    parts
        .into_iter()
        .map(|(model, local)| {
            let own = turn * local;
            let (scale, rotation, translation) = (at * own).to_scale_rotation_translation();
            let e = w.spawn_named("Lineside", Transform { translation, rotation, scale });
            w.insert(e, Model { mesh: model.mesh, material });
            (e, own)
        })
        .collect()
}

/// A model from Assets/Models (its parts, turned round as all our exported models load), placed at `at`.
fn place_model(w: &mut World, r: &mut Renderer, path: &Path, material: Material, at: Mat4, notes: &mut Vec<String>) -> Vec<Entity> {
    if w.resource::<hearth_game::ModelCache>().is_none() {
        w.insert_resource(hearth_game::ModelCache::default());
    }
    let parts = {
        let Some(cache) = w.resource_mut::<hearth_game::ModelCache>() else { return Vec::new() };
        match cache.get(r, path) {
            Ok((up, n)) => {
                notes.extend(n);
                up.flat_parts()
            }
            Err(e) => {
                notes.push(format!("{}: {e}", path.display()));
                return Vec::new();
            }
        }
    };
    let turn = Mat4::from_quat(Quat::from_rotation_z(std::f32::consts::PI));
    parts
        .into_iter()
        .map(|(model, local)| {
            let (scale, rotation, translation) = (at * turn * local).to_scale_rotation_translation();
            let e = w.spawn_named("Lineside", Transform { translation, rotation, scale });
            w.insert(e, Model { mesh: model.mesh, material });
            e
        })
        .collect()
}

/// The signals: at every block boundary one facing each way, on the engineer's right for that way (beside the
/// siding when there's one on that side), a mast with green, yellow and red lamps (C++ BuildSignals).
fn signals(w: &mut World, r: &mut Renderer, assets: &Path, net: &TrackNetwork, railway: &Railway, ground: Option<&GroundHeights>, notes: &mut Vec<String>, pictures: &mut o3de::Pictures) -> Signals {
    let mat = |pictures: &mut o3de::Pictures, r: &mut Renderer, name: &str| o3de::material(r, pictures, &assets.join("Materials").join(format!("{name}.material")));
    let mast_mat = mat(pictures, r, "SignalMast");
    let dark = mat(pictures, r, "SignalDark");
    let lit = [mat(pictures, r, "SignalGreen"), mat(pictures, r, "SignalYellow"), mat(pictures, r, "SignalRed")];
    let mast_path = assets.join("Models").join("Signals").join("SignalMast").join("SignalMast.fbx");
    let lamp_path = assets.join("Models").join("Signals").join("SignalLamp").join("SignalLamp.fbx");
    const LENS: [f32; 3] = [5.82, 5.52, 5.22];
    let mut out = Signals { lamps: Vec::new(), places: Vec::new(), dark, lit };
    for sig in railway.signals(&[]) {
        let p = net.main().at(sig.main);
        let mut forward = Vec3::new(p.forward.x as f32, p.forward.y as f32, 0.0).normalize_or(Vec3::X);
        if sig.westbound {
            forward = -forward;
        }
        let right = forward.cross(Vec3::Z).normalize_or(Vec3::Y);
        let mut outward = 3.4f32;
        if sig.zone_siding >= 0 {
            let offset = net.siding(sig.zone_siding as usize).offset;
            let siding_on_right = if sig.westbound { offset > 0.0 } else { offset < 0.0 };
            if siding_on_right {
                outward += offset.abs() as f32;
            }
        }
        let base = on_ground(ground, Vec3::new(p.position.x as f32, p.position.y as f32, p.position.z as f32) + right * outward);
        let frame = Mat4::from_cols(forward.extend(0.0), Vec3::Z.cross(forward).extend(0.0), Vec3::Z.extend(0.0), base.extend(1.0));
        place_model(w, r, &mast_path, mast_mat, frame, notes);
        let lamps = LENS.map(|h| place_model(w, r, &lamp_path, dark, frame * Mat4::from_translation(Vec3::Z * h), notes));
        out.lamps.push(lamps);
        out.places.push((sig.main, sig.westbound));
    }
    println!("IH: {} signals", out.lamps.len());
    out
}

/// The lineside signs (C++ PostSpeedBoards and the mileposts): a speed board where each limit starts, each way, on
/// the engineer's right (the limits from the track's class and its curves, ih-sim's posted_speeds); a milepost every
/// mile, its number on both faces.
/// A lineside post's foot, beside the track at rail height: on the ground there (the shoulder drops away from the
/// ballast, so at rail height a post stood in the air), or a little under the rails where the ground is far below or
/// above (on a bridge, against a wall).
fn on_ground(ground: Option<&GroundHeights>, at: Vec3) -> Vec3 {
    let rail = at.z;
    let z = match ground.map(|g| g.at(at.x, at.y)) {
        Some(g) if g > rail - 3.0 && g < rail + 0.5 => g - 0.05,
        _ => rail - 0.2,
    };
    Vec3::new(at.x, at.y, z)
}

fn signs(w: &mut World, r: &mut Renderer, assets: &Path, net: &TrackNetwork, ground: Option<&GroundHeights>, notes: &mut Vec<String>, pictures: &mut o3de::Pictures) {
    const METRES_PER_MILE: f64 = 1609.344;
    let main = net.main();
    let model = |name: &str| assets.join("Models").join("Signs").join(name).join(format!("{name}.fbx"));
    let mut mats: std::collections::HashMap<String, Material> = std::collections::HashMap::new();
    let mut mat = |r: &mut Renderer, pictures: &mut o3de::Pictures, name: &str| *mats.entry(name.to_string()).or_insert_with(|| o3de::material(r, pictures, &assets.join("Materials").join(format!("{name}.material"))));
    // standing on the way's right (outward > 0) or left, facing the trains coming that way
    let frame = |metres: f64, westbound: bool, outward: f32| {
        let p = main.at(metres.clamp(0.0, main.length()));
        let mut forward = Vec3::new(p.forward.x as f32, p.forward.y as f32, 0.0).normalize_or(Vec3::X);
        if westbound {
            forward = -forward;
        }
        let right = forward.cross(Vec3::Z).normalize_or(Vec3::Y);
        let at = on_ground(ground, Vec3::new(p.position.x as f32, p.position.y as f32, p.position.z as f32) + right * outward);
        Mat4::from_cols(forward.extend(0.0), Vec3::Z.cross(forward).extend(0.0), Vec3::Z.extend(0.0), at.extend(1.0))
    };
    let plan = ih_sim::line_plan::test_line_plan(main.length(), &test_line_sidings());
    let zones = ih_sim::line_plan::posted_speeds(main, &plan, false);
    let post = mat(r, pictures, "SignPost");
    let mut boards = 0;
    for pair in zones.windows(2) {
        for (westbound, mph) in [(false, pair[1].mph), (true, pair[0].mph)] {
            let at = frame(pair[0].to, westbound, 3.6);
            let face = mat(r, pictures, &format!("SpeedBoard{}", mph.round() as i32));
            place_model(w, r, &model("SpeedBoardPost"), post, at, notes);
            place_model(w, r, &model("SpeedBoard"), face, at, notes);
            boards += 1;
        }
    }
    let mut posts = 0;
    let end = main.length() / METRES_PER_MILE;
    for mile in 0..=(end as i32).min(25) {
        let face = mat(r, pictures, &format!("MilePost{mile}"));
        let m = mile as f64 * METRES_PER_MILE;
        place_model(w, r, &model("MilePostPost"), post, frame(m, false, 4.2), notes);
        place_model(w, r, &model("MilePost"), face, frame(m, false, 4.2), notes);
        place_model(w, r, &model("MilePost"), face, frame(m, true, -4.2), notes);
        posts += 1;
    }
    println!("IH: {boards} speed boards, {posts} mileposts");
}

// ------------------------------------------------------------------------------------------------------------- towns

/// The town buildings' models (Tools/make_town_buildings.py, through the C++ TownBuildingData.h): each with its zone,
/// size, footprint (in the lot's frame: x across, y back from the street; m) and parts, a part's material either a
/// name or "@<kind>" for the walls (from wall_kinds, picked per lot).
#[derive(serde::Deserialize)]
struct TownBuildings {
    wall_kinds: Vec<WallKind>,
    buildings: Vec<TownBuilding>,
}
#[derive(serde::Deserialize)]
struct WallKind {
    kind: String,
    materials: Vec<String>,
}
#[derive(serde::Deserialize)]
struct TownBuilding {
    zone: String,
    level: i32,
    #[serde(rename = "box")]
    footprint: [f32; 4],
    parts: Vec<TownPart>,
}
#[derive(serde::Deserialize)]
struct TownPart {
    model: String,
    material: String,
}

/// The towns as laid out: ih-sim's world (lots, streets) round the main line's depots, and the woods to clear round
/// each (x, y, radius).
struct TownPlan {
    world: ih_sim::economy::World,
    clearings: Vec<Vec3>,
}

/// The C++ Towns::Build, for the main line's towns (the city lines' towns come with those lines): every station on
/// the network, then each town site at its depot (the same towns every time, seed 1867); lots the ground or the
/// railway won't take are blocked; the woods cleared out to each town's streets.
fn towns_plan(net: &TrackNetwork, ground: Option<&GroundHeights>) -> TownPlan {
    use ih_sim::economy::{add_station, seed_town, World};
    let mut world = World { seed: 1867, ..World::default() };
    let main = net.main();
    let mut of = Vec::new();
    let mut at = Vec::new();
    for st in ih_sim::world_data::stations() {
        let p = (st.line < 0).then(|| main.at(st.along.clamp(0.0, main.length())).position);
        of.push(add_station(&mut world, &st.name, p.map(|p| p.x).unwrap_or(0.0), p.map(|p| p.y).unwrap_or(0.0)));
        at.push(p.map(|p| Vec3::new(p.x as f32, p.y as f32, 22.0)));
    }
    for a in 0..world.stations.len() {
        for b in 0..world.stations.len() {
            world.linked[a][b] = if a != b { 1 } else { 0 };
        }
    }
    for site in ih_sim::world_data::town_sites() {
        let k = site.station;
        if k < 0 || k as usize >= of.len() || at[k as usize].is_none() {
            continue;
        }
        seed_town(&mut world, &site.name, of[k as usize], site.angle, site.size, site.left, site.right, site.along);
    }
    // what's taken: the tracks (8 m samples) and each depot (22 m round)
    let mut track: Vec<[f32; 2]> = Vec::new();
    let mut s = 0.0;
    while s <= main.length() {
        let q = main.at(s).position;
        track.push([q.x as f32, q.y as f32]);
        s += 8.0;
    }
    for i in 0..net.spur_count() {
        let t = net.spur_track(i);
        let mut s = 0.0;
        while s <= t.length() {
            let q = t.at(s).position;
            track.push([q.x as f32, q.y as f32]);
            s += 8.0;
        }
    }
    let discs: Vec<Vec3> = at.iter().flatten().copied().collect();
    let taken = |x: f32, y: f32, r: f32| {
        let reach = r + 9.0;
        track.iter().any(|q| (q[0] - x).powi(2) + (q[1] - y).powi(2) < reach * reach) || discs.iter().any(|d| (d.x - x).hypot(d.y - y) < d.z + r)
    };
    for lot in &mut world.lots {
        if lot.blocked {
            continue;
        }
        let (c, sn) = (lot.angle.cos() as f32, lot.angle.sin() as f32);
        let (mut lo, mut hi) = (f32::MAX, f32::MIN);
        for u in [-0.45f32, 0.45] {
            for v in [-0.45f32, 0.45] {
                let x = lot.x as f32 + c * v * lot.depth as f32 - sn * u * lot.width as f32;
                let y = lot.y as f32 + sn * v * lot.depth as f32 + c * u * lot.width as f32;
                let z = ground.map(|g| g.at(x, y)).unwrap_or(0.0);
                lo = lo.min(z);
                hi = hi.max(z);
            }
        }
        if hi - lo > 6.0 || taken(lot.x as f32, lot.y as f32, 16.0) {
            lot.blocked = true;
        }
    }
    let clearings = world.towns.iter().map(|t| Vec3::new(t.x as f32, t.y as f32, (t.ring as f32 + 0.5) * 120.0 + 70.0)).collect();
    TownPlan { world, clearings }
}

/// A street's blacktop at `at`: its height in the middle (a few inches over the ground) and how it slopes across
/// (rise per metre to the left), following the ground at its two edges.
fn street_level(gz: &dyn Fn(f32, f32) -> f32, at: Vec3, left: Vec3, half: f32) -> (f32, f32) {
    let (l, r) = (at + left * half, at - left * half);
    let (zl, zr) = (gz(l.x, l.y), gz(r.x, r.y));
    ((gz(at.x, at.y).max((zl + zr) * 0.5)) + 0.12, (zl - zr) / (2.0 * half))
}

/// A US town's street lights: a galvanized steel pole 30 ft tall with a 8 ft mast arm and a cobra-head lamp over the
/// street, one at each corner (on the corner of the sidewalk) and every 150 ft between, on alternate sides. Made here
/// (the old game had none): a tapered pole, the arm and the head, one mesh for all of them.
#[allow(clippy::too_many_arguments)]
fn street_lights(w: &mut World, r: &mut Renderer, assets: &Path, plan: &TownPlan, gz: &dyn Fn(f32, f32) -> f32, corner_at: &dyn Fn([f64; 2]) -> Option<f32>, notes: &mut Vec<String>, pictures: &mut o3de::Pictures) -> Vec<Entity> {
    // the light, standing at the origin, its arm reaching along +x
    let mut pole = MeshData::default();
    let mut head = MeshData::default();
    let tube = |m: &mut MeshData, a: Vec3, b: Vec3, ra: f32, rb: f32, sides: usize| {
        let axis = (b - a).normalize();
        let side = if axis.z.abs() > 0.9 { Vec3::X } else { Vec3::Z };
        let u = axis.cross(side).normalize();
        let v = axis.cross(u);
        let first = m.vertices.len() as u32;
        for i in 0..=sides {
            let t = i as f32 / sides as f32 * std::f32::consts::TAU;
            let n = u * t.cos() + v * t.sin();
            for (c, rad, y) in [(a, ra, 0.0), (b, rb, 1.0)] {
                m.vertices.push(Vertex { pos: (c + n * rad).to_array(), normal: n.to_array(), uv: [i as f32 / sides as f32, y] });
            }
        }
        for i in 0..sides as u32 {
            let k = first + i * 2;
            m.indices.extend([k, k + 2, k + 1, k + 1, k + 2, k + 3]);
        }
    };
    let boxed = |m: &mut MeshData, lo: Vec3, hi: Vec3| {
        let faces: [(Vec3, [Vec3; 4]); 6] = [
            (Vec3::Z, [Vec3::new(lo.x, lo.y, hi.z), Vec3::new(hi.x, lo.y, hi.z), Vec3::new(hi.x, hi.y, hi.z), Vec3::new(lo.x, hi.y, hi.z)]),
            (-Vec3::Z, [Vec3::new(lo.x, hi.y, lo.z), Vec3::new(hi.x, hi.y, lo.z), Vec3::new(hi.x, lo.y, lo.z), Vec3::new(lo.x, lo.y, lo.z)]),
            (Vec3::X, [Vec3::new(hi.x, lo.y, lo.z), Vec3::new(hi.x, hi.y, lo.z), Vec3::new(hi.x, hi.y, hi.z), Vec3::new(hi.x, lo.y, hi.z)]),
            (-Vec3::X, [Vec3::new(lo.x, hi.y, lo.z), Vec3::new(lo.x, lo.y, lo.z), Vec3::new(lo.x, lo.y, hi.z), Vec3::new(lo.x, hi.y, hi.z)]),
            (Vec3::Y, [Vec3::new(hi.x, hi.y, lo.z), Vec3::new(lo.x, hi.y, lo.z), Vec3::new(lo.x, hi.y, hi.z), Vec3::new(hi.x, hi.y, hi.z)]),
            (-Vec3::Y, [Vec3::new(lo.x, lo.y, lo.z), Vec3::new(hi.x, lo.y, lo.z), Vec3::new(hi.x, lo.y, hi.z), Vec3::new(lo.x, lo.y, hi.z)]),
        ];
        for (n, q) in faces {
            let first = m.vertices.len() as u32;
            for (i, p) in q.iter().enumerate() {
                m.vertices.push(Vertex { pos: p.to_array(), normal: n.to_array(), uv: [(i == 1 || i == 2) as u8 as f32, (i >= 2) as u8 as f32] });
            }
            m.indices.extend([first, first + 1, first + 2, first, first + 2, first + 3]);
        }
    };
    let height = 9.1;
    tube(&mut pole, Vec3::new(0.0, 0.0, -0.3), Vec3::new(0.0, 0.0, height), 0.11, 0.065, 12);
    boxed(&mut pole, Vec3::new(-0.2, -0.2, -0.3), Vec3::new(0.2, 0.2, 0.25));
    // the arm: up and out over the street, rising a little
    tube(&mut pole, Vec3::new(0.0, 0.0, height - 0.5), Vec3::new(2.45, 0.0, height - 0.15), 0.045, 0.04, 8);
    tube(&mut pole, Vec3::new(0.0, 0.0, height - 1.1), Vec3::new(1.2, 0.0, height - 0.45), 0.025, 0.025, 6);
    // the cobra head: a long low hood, its lens underneath (lit from dusk to dawn)
    boxed(&mut head, Vec3::new(2.3, -0.22, height - 0.32), Vec3::new(3.05, 0.22, height - 0.08));
    let mut lens = MeshData::default();
    boxed(&mut lens, Vec3::new(2.4, -0.17, height - 0.38), Vec3::new(2.95, 0.17, height - 0.32));
    let steel = o3de::material(r, pictures, &assets.join("Materials").join("BridgeGalvanised.material"));
    let (pole_id, head_id, lens_id) = match (r.add_mesh(&pole), r.add_mesh(&head), r.add_mesh(&lens)) {
        (Ok(a), Ok(b), Ok(c)) => (a, b, c),
        (Err(e), _, _) | (_, Err(e), _) | (_, _, Err(e)) => {
            notes.push(format!("street lights: {e}"));
            return Vec::new();
        }
    };
    let dark = Material { color: [0.55, 0.56, 0.55, 1.0], metallic: 0.0, roughness: 0.3, ..Material::default() };
    let mut lenses = Vec::new();
    let mut poles: Vec<Vec3> = Vec::new();
    let mut glows: Vec<(Entity, Vec3)> = Vec::new();
    let mut count = 0;
    let mut place = |w: &mut World, at: Vec3, out: Vec3| {
        let z = gz(at.x, at.y);
        let turn = Quat::from_rotation_z(out.y.atan2(out.x));
        let e = w.spawn_named("StreetLight", Transform { translation: Vec3::new(at.x, at.y, z), rotation: turn, scale: Vec3::ONE });
        w.insert(e, Model { mesh: pole_id, material: steel });
        let h = w.spawn_named("StreetLightHead", Transform::default());
        w.insert(h, Model { mesh: head_id, material: steel });
        let _ = w.set_parent(h, Some(e));
        let l = w.spawn_named("StreetLightLens", Transform::default());
        w.insert(l, Model { mesh: lens_id, material: dark });
        let _ = w.set_parent(l, Some(e));
        lenses.push(l);
        // the light it throws (given its Lamp at dusk): a pool on the street under the head
        let glow = w.spawn_named("StreetLightGlow", Transform::at(Vec3::new(2.65, 0.0, height - 0.6)));
        let _ = w.set_parent(glow, Some(e));
        lenses.push(glow);
        glows.push((glow, Vec3::new(at.x, at.y, z) + turn * Vec3::new(2.65, 0.0, height - 0.6)));
        poles.push(at);
        count += 1;
    };
    for road in &plan.world.roads {
        if road.points.len() < 2 {
            continue;
        }
        let half = road.width as f32 * 0.5;
        let pts: Vec<Vec3> = road.points.iter().map(|p| Vec3::new(p[0] as f32, p[1] as f32, 0.0)).collect();
        let mut along = 0.0f32;
        let mut next = 22.0f32;
        let mut side = 1.0f32;
        for k in 0..pts.len() - 1 {
            let seg = pts[k + 1] - pts[k];
            let l = seg.length();
            if l < 0.1 {
                continue;
            }
            let dir = seg / l;
            let left = Vec3::new(-dir.y, dir.x, 0.0);
            // at a corner: on the corner of the sidewalk, reaching over the crossing
            if k == 0 && corner_at(road.points[0]).is_some() {
                place(w, pts[0] + dir * (half + 1.2) + left * (half + 1.0), -left);
            }
            while next < along + l {
                let t = next - along;
                // not in a crossing street
                let p = pts[k] + dir * t;
                let near_corner = road.points.iter().any(|q| corner_at(*q).is_some() && (Vec3::new(q[0] as f32, q[1] as f32, 0.0) - p).length() < half + 6.0);
                if !near_corner {
                    place(w, p + left * side * (half + 0.9), -left * side);
                    side = -side;
                }
                next += 45.7;
            }
            along += l;
        }
    }
    println!("IH: {count} street lights");
    w.insert_resource(GlowSpots(glows));
    street_trees(w, r, assets, plan, gz, corner_at, &poles, notes, pictures);
    lenses
}

/// Street trees: maples and red oaks (bare for winter) in the sidewalks' tree lawns, every 40 ft along both sides of
/// each street, clear of the corners (for the sight lines) and of the street lights. Young city trees, a bit over half
/// the forest's size; from our own tree generator (Assets/Models/Trees).
#[allow(clippy::too_many_arguments)]
fn street_trees(w: &mut World, r: &mut Renderer, assets: &Path, plan: &TownPlan, gz: &dyn Fn(f32, f32) -> f32, corner_at: &dyn Fn([f64; 2]) -> Option<f32>, poles: &[Vec3], notes: &mut Vec<String>, pictures: &mut o3de::Pictures) {
    let kinds = ["RedMaple", "SugarMaple", "RedOak"];
    let mut places: Vec<Vec<Mat4>> = vec![Vec::new(); kinds.len() * 3];
    let mut n = 0u32;
    for road in &plan.world.roads {
        if road.points.len() < 2 {
            continue;
        }
        let half = road.width as f32 * 0.5;
        let corners: Vec<Vec3> = road.points.iter().filter(|q| corner_at(**q).is_some()).map(|q| Vec3::new(q[0] as f32, q[1] as f32, 0.0)).collect();
        for k in 0..road.points.len() - 1 {
            let a = Vec3::new(road.points[k][0] as f32, road.points[k][1] as f32, 0.0);
            let b = Vec3::new(road.points[k + 1][0] as f32, road.points[k + 1][1] as f32, 0.0);
            let l = (b - a).length();
            if l < 1.0 {
                continue;
            }
            let dir = (b - a) / l;
            let left = Vec3::new(-dir.y, dir.x, 0.0);
            let mut t = 6.0;
            while t < l {
                for side in [-1.0f32, 1.0] {
                    let p = a + dir * t + left * side * (half + 1.6);
                    let clear = corners.iter().all(|c| (*c - (a + dir * t)).length() > half + 10.0) && poles.iter().all(|q| (Vec3::new(q.x, q.y, 0.0) - p).length() > 5.0);
                    if clear {
                        n = n.wrapping_mul(1_103_515_245).wrapping_add(12345);
                        let pick = (n >> 16) as usize % places.len();
                        let size = 0.5 + ((n >> 8) & 31) as f32 / 31.0 * 0.2;
                        let yaw = ((n >> 3) & 63) as f32 / 64.0 * std::f32::consts::TAU;
                        places[pick].push(Mat4::from_scale_rotation_translation(Vec3::splat(size), Quat::from_rotation_z(yaw), Vec3::new(p.x, p.y, gz(p.x, p.y) - 0.05)));
                    }
                }
                t += 12.2;
            }
        }
    }
    let mut sets = Vec::new();
    let mut copies = 0;
    for (kv, at) in places.iter().enumerate() {
        if at.is_empty() {
            continue;
        }
        let (kind, variant) = (kinds[kv / 3], kv % 3);
        for (part, material) in [("Foliage", format!("Foliage{kind}Winter")), ("Wood", format!("Bark{kind}"))] {
            let name = format!("{kind}{variant}_{part}");
            let path = assets.join("Models").join("Trees").join(&name).join(format!("{name}.fbx"));
            if !path.exists() {
                continue;
            }
            let mesh = match whole_mesh(&path, |n| !n.contains("_lod")).and_then(|m| r.add_mesh(&m)) {
                Ok(m) => m,
                Err(e) => {
                    notes.push(format!("street tree {name}: {e}"));
                    continue;
                }
            };
            let far = whole_mesh(&path, |n| n.ends_with("_lod2")).ok().filter(|m| !m.indices.is_empty()).and_then(|m| r.add_mesh(&m).ok());
            let mut mat = o3de::material(r, pictures, &assets.join("Materials").join("Trees").join(format!("{material}.material")));
            if part == "Wood" {
                mat.alpha_cutoff = 0.0;
                mat.color = [mat.color[0] * 0.72, mat.color[1] * 0.74, mat.color[2] * 0.8, mat.color[3]];
            } else {
                mat.sheltered = true;
                mat.color = [mat.color[0] * 0.72, mat.color[1] * 0.84, mat.color[2] * 0.66, mat.color[3]];
            }
            match r.add_instances(at) {
                Ok(set) => {
                    // full detail within 400 ft, the simplest level out to about a quarter mile
                    sets.push(Instanced { mesh, material: mat, set, max_distance: if far.is_some() { 120.0 } else { 450.0 }, min_distance: 0.0 });
                    if let Some(f) = far {
                        sets.push(Instanced { mesh: f, material: mat, set, max_distance: 450.0, min_distance: 120.0 });
                    }
                    copies += at.len();
                }
                Err(e) => notes.push(format!("street tree {name}: {e}")),
            }
        }
    }
    println!("IH: {} street trees", copies / 2);
    if let Some(m) = w.resource_mut::<MoreInstanced>() {
        m.0.extend(sets);
    } else {
        w.insert_resource(MoreInstanced(sets));
    }
}

/// The street lights' lenses (lit from dusk to dawn).
struct LampLenses(Vec<Entity>);

/// The street lights' light on the street: only those within 800 ft of the camera get a lamp (all 792 at once cost
/// about 10 fps over a town), looked at twice a second.
fn street_lamps_near(w: &mut World, eye: Vec3, lit: bool) {
    let glows: Vec<(Entity, Vec3)> = w.resource::<GlowSpots>().map(|g| g.0.clone()).unwrap_or_default();
    for (e, at) in glows {
        let near = lit && at.distance(eye) < 250.0;
        let has = w.get::<hearth_game::Lamp>(e).is_some();
        if near && !has {
            w.insert(e, hearth_game::Lamp { color: [1.0, 0.72, 0.42], intensity: 40.0, range: 24.0, cone: None, shadows: false, size: 0.4, length: 0.0, width: 0.0 });
        } else if !near && has {
            w.remove::<hearth_game::Lamp>(e);
        }
    }
}

/// Where each street light's glow hangs (its entity, its place).
struct GlowSpots(Vec<(Entity, Vec3)>);

/// The town windows lit after dark (their places in MoreInstanced).
struct NightWindows(Vec<usize>);

/// The time of day: the sun's height and bearing for a December day in the mountains (up about 7:15, 27 degrees up
/// at noon, down about 4:45), its light warmer and dimmer low down and gone at night, the picture brighter after dark
/// (eyes adjust), and the street lights on while the sun is under 4 degrees.
fn set_time(w: &mut World, sun: Entity, hour: f64, lamps_lit: &mut Option<bool>, base: &mut Option<([f32; 3], [f32; 3])>) {
    use std::f64::consts::PI;
    let (rise, set) = (7.25, 16.75);
    let day = (hour - rise) / (set - rise);
    let elevation = if (0.0..=1.0).contains(&day) { 27.0 * (PI * day).sin() } else {
        // under the horizon: down to about 60 degrees at midnight
        let night = ((hour - set).rem_euclid(24.0)) / (24.0 - (set - rise));
        -60.0 * (PI * night).sin()
    };
    let bearing = 0.9 + (hour - 15.5) * 0.25;
    let e = (elevation as f32).to_radians();
    if let Some(t) = w.get_mut::<Transform>(sun) {
        t.rotation = Quat::from_rotation_z(bearing as f32) * Quat::from_rotation_x(-(std::f32::consts::FRAC_PI_2 - e));
    }
    let up = ((elevation + 2.0) / 12.0).clamp(0.0, 1.0) as f32;
    if let Some(l) = w.get_mut::<SunLight>(sun) {
        l.intensity = 5.0 * up;
        let low = 1.0 - ((elevation as f32) / 20.0).clamp(0.0, 1.0);
        l.color = [1.0, 0.95 - 0.25 * low, 0.85 - 0.45 * low];
    }
    if let Some(env) = w.resource_mut::<Environment>() {
        // the sky's light and the haze dim with the day, to a moonlit night's
        let (ambient, fog) = *base.get_or_insert((env.ambient, env.fog.as_ref().map(|f| f.color).unwrap_or([0.6, 0.65, 0.75])));
        let light = (((elevation as f32) + 8.0) / 14.0).clamp(0.04, 1.0);
        env.ambient = ambient.map(|c| c * light);
        if let Some(f) = env.fog.as_mut() {
            f.color = [fog[0] * light * 0.8, fog[1] * light * 0.85, fog[2] * light];
        }
        // only once the sky itself has darkened (the sun well under the horizon): at sunset the sky is still bright
        env.exposure = 1.0 + 4.0 * (((-elevation - 3.0) / 12.0).clamp(0.0, 1.0) as f32);
    }
    let lit = elevation < 4.0;
    if *lamps_lit != Some(lit) {
        *lamps_lit = Some(lit);
        // the windows: a warm lamp-lit glow from inside
        let windows = w.resource::<NightWindows>().map(|n| n.0.clone()).unwrap_or_default();
        if let Some(more) = w.resource_mut::<MoreInstanced>() {
            for i in windows {
                if let Some(set) = more.0.get_mut(i) {
                    set.material.emissive = if lit { [1.6, 1.05, 0.5] } else { [0.0; 3] };
                }
            }
        }
        let lenses = w.resource::<LampLenses>().map(|l| l.0.clone()).unwrap_or_default();
        for e in lenses {
            if let Some(m) = w.get_mut::<Model>(e) {
                // high-pressure sodium: warm orange-white
                m.material.emissive = if lit { [6.0, 3.6, 1.5] } else { [0.0; 3] };
                m.material.color = if lit { [1.0, 0.85, 0.6, 1.0] } else { [0.55, 0.56, 0.55, 1.0] };
            } else if !lit {
                w.remove::<hearth_game::Lamp>(e);
            }
        }
    }
}

/// The streets' paint, laid on the blacktop as US towns paint theirs: a dashed yellow centre line on a 30 ft street
/// (10 ft dashes, 30 ft gaps), a double yellow one on an avenue, white edge lines a foot in from the curbs, and at every
/// corner a white stop bar across the near lane and a zebra crosswalk across the street, the lines stopping short of
/// the corner.
fn street_marks(w: &mut World, r: &mut Renderer, assets: &Path, plan: &TownPlan, ground: Option<&GroundHeights>, notes: &mut Vec<String>, pictures: &mut o3de::Pictures) -> Vec<(Vec3, Vec3)> {
    let gz = |x: f32, y: f32| ground.map(|g| g.at(x, y)).unwrap_or(0.0);
    let roads = &plan.world.roads;
    // the corners: where three or more street ends meet (a street's own bend counts two)
    let key = |p: [f64; 2]| ((p[0] / 2.0).round() as i64, (p[1] / 2.0).round() as i64);
    let mut meets: std::collections::HashMap<(i64, i64), (u32, [f64; 2], f32, Vec3)> = std::collections::HashMap::new();
    for road in roads {
        let last = road.points.len().saturating_sub(1);
        for (k, p) in road.points.iter().enumerate() {
            let other = road.points[if k == last { k.saturating_sub(1) } else { k + 1 }];
            let dir = Vec3::new((other[0] - p[0]) as f32, (other[1] - p[1]) as f32, 0.0).normalize_or(Vec3::X);
            let e = meets.entry(key(*p)).or_insert((0, *p, 0.0, dir));
            e.0 += if k == 0 || k == last { 1 } else { 2 };
            e.2 = e.2.max(road.width as f32);
            e.3 = dir;
        }
    }
    let corner_at = |p: [f64; 2]| {
        let (kx, ky) = key(p);
        let mut best: Option<f32> = None;
        for dx in -1..=1 {
            for dy in -1..=1 {
                if let Some(&(n, q, width, _)) = meets.get(&(kx + dx, ky + dy)) {
                    if n >= 3 && (q[0] - p[0]).hypot(q[1] - p[1]) < 2.5 {
                        best = Some(best.unwrap_or(0.0).max(width));
                    }
                }
            }
        }
        best
    };
    let corners = meets.values().filter(|m| m.0 >= 3).count();
    let mut white = MeshData::default();
    let mut yellow = MeshData::default();
    let origin = roads.first().and_then(|r| r.points.first()).map(|p| Vec3::new(p[0] as f32, p[1] as f32, 0.0)).unwrap_or(Vec3::ZERO);
    // a flat painted strip on the blacktop from along `a` to `b`, `across` from the middle, `wide` wide
    let strip = |mesh: &mut MeshData, path: &dyn Fn(f32) -> (Vec3, Vec3), a: f32, b: f32, across: f32, wide: f32| {
        if b - a < 0.05 {
            return;
        }
        let n = ((b - a) / 4.0).ceil().max(1.0) as usize;
        let first = mesh.vertices.len() as u32;
        for k in 0..=n {
            let t = a + (b - a) * k as f32 / n as f32;
            let (c, side) = path(t);
            for o in [across - wide * 0.5, across + wide * 0.5] {
                // on the banked blacktop, a hair over it
                let p = c + side * o + Vec3::Z * 0.006;
                mesh.vertices.push(Vertex { pos: (p - origin).to_array(), normal: [0.0, 0.0, 1.0], uv: [o, t * 0.25] });
            }
        }
        for k in 0..n as u32 {
            // facing up (the second of each pair is on the street's left)
            let i = first + k * 2;
            mesh.indices.extend([i, i + 3, i + 1, i, i + 2, i + 3]);
        }
    };
    for road in roads {
        if road.points.len() < 2 {
            continue;
        }
        let avenue = road.width > 12.0;
        let half = road.width as f32 * 0.5;
        // the road as a path: along -> (middle, left)
        let pts: Vec<Vec3> = road.points.iter().map(|p| Vec3::new(p[0] as f32, p[1] as f32, 0.0)).collect();
        let mut at = vec![0.0f32];
        for k in 1..pts.len() {
            at.push(at[k - 1] + (pts[k] - pts[k - 1]).length());
        }
        let total = *at.last().unwrap_or(&0.0);
        if total < 2.0 {
            continue;
        }
        let path = |t: f32| {
            let t = t.clamp(0.0, total);
            let k = at.iter().rposition(|&s| s <= t).unwrap_or(0).min(pts.len() - 2);
            let seg = (pts[k + 1] - pts[k]).length().max(1e-3);
            let dir = (pts[k + 1] - pts[k]) / seg;
            let c = pts[k] + dir * (t - at[k]);
            let left = Vec3::new(-dir.y, dir.x, 0.0);
            let (z, slope) = street_level(&gz, c, left, half);
            (Vec3::new(c.x, c.y, z), left + Vec3::Z * slope)
        };
        // the corners on this street: where along it, and how wide the street crossing it is
        let mut stops: Vec<(f32, f32)> = vec![];
        for (k, p) in road.points.iter().enumerate() {
            if let Some(cross) = corner_at(*p) {
                stops.push((at[k], cross));
            }
        }
        // the painted stretches: clear of each corner by half the crossing street, a 10 ft crosswalk and 4 ft
        let clear = |cross: f32| cross * 0.5 + 0.5 + 3.0 + 1.2;
        let mut runs: Vec<(f32, f32)> = vec![(0.0, total)];
        for &(s, cross) in &stops {
            let (lo, hi) = (s - clear(cross), s + clear(cross));
            runs = runs.into_iter().flat_map(|(a, b)| {
                let mut out = vec![];
                if lo > a {
                    out.push((a, lo.min(b)));
                }
                if hi < b {
                    out.push((hi.max(a), b));
                }
                out
            }).filter(|(a, b)| b > a).collect();
        }
        for &(a, b) in &runs {
            // the edge lines
            for side in [-1.0f32, 1.0] {
                strip(&mut white, &path, a, b, side * (half - 0.35), 0.12);
            }
            if avenue {
                strip(&mut yellow, &path, a, b, -0.12, 0.1);
                strip(&mut yellow, &path, a, b, 0.12, 0.1);
            } else {
                let mut t = a + 1.0;
                while t < b {
                    strip(&mut yellow, &path, t, (t + 3.05).min(b), 0.0, 0.1);
                    t += 12.2;
                }
            }
        }
        // each corner's crosswalk (bars along the street, 2 ft wide, 2 ft apart) and stop bar on the near lane
        for &(s, cross) in &stops {
            for dir in [-1.0f32, 1.0] {
                let inner = s + dir * (cross * 0.5 + 0.5);
                let outer = inner + dir * 3.0;
                if outer < 0.0 || outer > total {
                    continue;
                }
                let (a, b) = if dir > 0.0 { (inner, outer) } else { (outer, inner) };
                let mut o = -half + 0.6;
                while o + 0.6 <= half - 0.4 {
                    strip(&mut white, &path, a, b, o + 0.3, 0.6);
                    o += 1.2;
                }
                // the stop bar: on the lane coming to the corner (traffic keeps right)
                let bar = outer + dir * 0.9;
                let (a, b) = if dir > 0.0 { (bar, bar + 0.45) } else { (bar - 0.45, bar) };
                let lane = if dir > 0.0 { half * 0.5 } else { -half * 0.5 };
                strip(&mut white, &path, a, b, lane, half - 0.3);
            }
        }
    }
    for (mesh, name) in [(white, "RoadPaintWhite"), (yellow, "RoadPaintYellow")] {
        if mesh.indices.is_empty() {
            continue;
        }
        let mut m = o3de::material(r, pictures, &assets.join("Materials").join(format!("{name}.material")));
        m.sheltered = true;
        match r.add_mesh(&mesh) {
            Ok(id) => {
                let e = w.spawn_named(name, Transform::at(origin));
                w.insert(e, Model { mesh: id, material: m });
            }
            Err(e) => notes.push(format!("street paint: {e}")),
        }
    }
    println!("IH: street paint: {corners} corners");
    let lenses = street_lights(w, r, assets, plan, &gz, &corner_at, notes, pictures);
    if let Some(l) = w.resource_mut::<LampLenses>() {
        l.0 = lenses;
    } else {
        w.insert_resource(LampLenses(lenses));
    }
    meets.values().filter(|m| m.0 >= 3).map(|m| (Vec3::new(m.1[0] as f32, m.1[1] as f32, gz(m.1[0] as f32, m.1[1] as f32)), m.3)).collect()
}

/// The towns drawn (C++ Towns::Update, all at once): each lot's lawn tilted to the ground, its building stood on the
/// ground (a stone plinth under its low side) facing its street, and the streets (blacktop, curbs, sidewalks, an
/// avenue's lines) laid on the ground in 30 ft pieces. Each model's copies are one instanced set: the parts seen far
/// off (walls, roofs, glass) out to a mile, the rest to a third of one, the streets to 0.8 mile.
fn draw_towns(w: &mut World, r: &mut Renderer, assets: &Path, plan: &TownPlan, ground: Option<&GroundHeights>, notes: &mut Vec<String>, pictures: &mut o3de::Pictures) -> Vec<(Vec3, Vec3)> {
    let Ok(table) = serde_json::from_str::<TownBuildings>(include_str!("../data/town_buildings.json")) else {
        notes.push("the town buildings' table couldn't be read".into());
        return Vec::new();
    };
    let gz = |x: f32, y: f32| ground.map(|g| g.at(x, y)).unwrap_or(0.0);
    // every copy of every (model, material), then one set each
    let mut copies: std::collections::BTreeMap<(String, String), (Vec<Mat4>, f32)> = std::collections::BTreeMap::new();
    let mut put = |model: &str, material: &str, at: Mat4, reach: f32| {
        let e = copies.entry((model.to_string(), material.to_string())).or_insert((Vec::new(), reach));
        e.0.push(at);
    };
    let zone_name = |z: ih_sim::economy::Zone| format!("{z:?}");
    let mut buildings = 0;
    for lot in plan.world.lots.iter() {
        let theta = lot.angle as f32 + std::f32::consts::FRAC_PI_2;
        let (c, sn) = (theta.cos(), theta.sin());
        let world_at = |lx: f32, ly: f32| Vec3::new(lot.x as f32 + c * lx - sn * ly, lot.y as f32 + sn * lx + c * ly, 0.0);
        // the lawn (a grid lot takes its back yard too, to the middle of the block)
        {
            let back = if lot.road < 0 { 25.0 } else { 0.0 };
            let (hw, hd) = (lot.width as f32 * 0.5, (lot.depth as f32 + back) * 0.5);
            let shift = back * 0.5;
            let cx = [-hw, hw, hw, -hw];
            let cy = [-hd, -hd, hd, hd];
            let z: Vec<f32> = (0..4).map(|k| {
                let p = world_at(cx[k], cy[k] + shift);
                gz(p.x, p.y)
            }).collect();
            let zm = z.iter().sum::<f32>() * 0.25;
            let sx = ((z[1] + z[2]) - (z[0] + z[3])) * 0.5 / (2.0 * hw);
            let sy = ((z[2] + z[3]) - (z[0] + z[1])) * 0.5 / (2.0 * hd);
            let ax = Vec3::new(c, sn, sx);
            let ay = Vec3::new(-sn, c, sy);
            let up = ax.cross(ay).normalize_or(Vec3::Z);
            let mid = world_at(0.0, shift);
            let tm = frame_of(ax, up, Vec3::new(mid.x, mid.y, zm + 0.06)) * Mat4::from_scale(Vec3::new(2.0 * hw + 0.3, 2.0 * hd + 0.3, 1.0));
            put("Yard", "TownLawn", tm, 1700.0);
        }
        if lot.blocked || lot.level <= 0 {
            continue;
        }
        let fits: Vec<&TownBuilding> = table.buildings.iter().filter(|b| b.zone == zone_name(lot.zone) && b.level == lot.level).collect();
        if fits.is_empty() {
            continue;
        }
        let b = fits[(lot.style.max(0) as usize) % fits.len()];
        let wall = ((lot.style.max(0) / 7) % 8) as usize;
        let (mut lo, mut hi) = (f32::MAX, f32::MIN);
        for lx in [b.footprint[0], b.footprint[1]] {
            for ly in [b.footprint[2], b.footprint[3]] {
                let p = world_at(lx, ly);
                let z = gz(p.x, p.y);
                lo = lo.min(z);
                hi = hi.max(z);
            }
        }
        let z = (lo + hi) * 0.5;
        let tm = Mat4::from_rotation_translation(Quat::from_rotation_z(theta), Vec3::new(lot.x as f32, lot.y as f32, z));
        for part in &b.parts {
            let material = match part.material.strip_prefix('@') {
                Some(kind) => table.wall_kinds.iter().find(|k| k.kind == kind).map(|k| k.materials[wall % k.materials.len()].clone()).unwrap_or_default(),
                None => part.material.clone(),
            };
            let far = part.model.ends_with("Walls") || part.model.ends_with("Roof") || part.model.ends_with("Glass");
            // about two homes and shops in three have their lights on after dark: their windows in a set of their own
            let lit = (part.model.ends_with("Glass") || part.model.ends_with("ShopGlass")) && (buildings as u64).wrapping_mul(2_654_435_761) % 100 < 65;
            let material = if lit { format!("{material}#lit") } else { material };
            put(&part.model, &material, tm, if far { 1700.0 } else { 550.0 });
        }
        let drop = z - lo + 0.4;
        if drop > 0.5 {
            let mid = world_at((b.footprint[0] + b.footprint[1]) * 0.5, (b.footprint[2] + b.footprint[3]) * 0.5);
            let ptm = Mat4::from_scale_rotation_translation(Vec3::new(b.footprint[1] - b.footprint[0] + 0.1, b.footprint[3] - b.footprint[2] + 0.1, drop), Quat::from_rotation_z(theta), Vec3::new(mid.x, mid.y, z));
            put("Plinth", "StationStoneTrim", ptm, 1700.0);
        }
        buildings += 1;
    }
    // the streets
    let mut pieces = 0;
    for road in &plan.world.roads {
        let avenue = road.width > 12.0;
        let base = if avenue { "Street15" } else { "Street9" };
        for k in 0..road.points.len().saturating_sub(1) {
            let a = Vec3::new(road.points[k][0] as f32, road.points[k][1] as f32, 0.0);
            let b = Vec3::new(road.points[k + 1][0] as f32, road.points[k + 1][1] as f32, 0.0);
            let l = (b - a).length();
            if l < 1.0 {
                continue;
            }
            let n = ((l / 10.0).ceil() as i32).max(1);
            let dir = (b - a) / l;
            let left = Vec3::new(-dir.y, dir.x, 0.0);
            let half = road.width as f32 * 0.5;
            for i in 0..n {
                let mut p0 = a + dir * (l * i as f32 / n as f32);
                let mut p1 = a + dir * (l * (i + 1) as f32 / n as f32);
                // the blacktop banked to the ground across it (laid level across, a hillside came up through it)
                let (z0, s0) = street_level(&gz, p0, left, half);
                let (z1, s1) = street_level(&gz, p1, left, half);
                p0.z = z0;
                p1.z = z1;
                let along = (p1 - p0).normalize_or(dir);
                let up = along.cross(left + Vec3::Z * ((s0 + s1) * 0.5)).normalize_or(Vec3::Z);
                let tm = frame_of(along, up, p0 - along * 0.05) * Mat4::from_scale(Vec3::new(((p1 - p0).length() + 0.1) / 10.0, 1.0, 1.0));
                put(&format!("{base}Asphalt"), "TownStreet", tm, 1300.0);
                put(&format!("{base}Curb"), "StationStoneTrim", tm, 1300.0);
                put(&format!("{base}Walk"), "TownSidewalk", tm, 1300.0);
                pieces += 1;
            }
        }
    }
    // the sets: each model's parts (turned round as our models load), each a set of its copies
    if w.resource::<hearth_game::ModelCache>().is_none() {
        w.insert_resource(hearth_game::ModelCache::default());
    }
    let turn = Mat4::from_quat(Quat::from_rotation_z(std::f32::consts::PI));
    let mut mats: std::collections::HashMap<String, Material> = std::collections::HashMap::new();
    let mut sets = Vec::new();
    let mut lit_sets = Vec::new();
    for ((model, material), (places, reach)) in copies {
        let (material, lit) = match material.strip_suffix("#lit") {
            Some(m) => (m.to_string(), true),
            None => (material, false),
        };
        let path = assets.join("Models").join("Town").join(&model).join(format!("{model}.fbx"));
        let parts = {
            let Some(cache) = w.resource_mut::<hearth_game::ModelCache>() else { break };
            match cache.get(r, &path) {
                Ok((up, n)) => {
                    notes.extend(n);
                    up.flat_parts()
                }
                Err(e) => {
                    notes.push(format!("{}: {e}", path.display()));
                    continue;
                }
            }
        };
        let mut m = *mats.entry(material.clone()).or_insert_with(|| o3de::material(r, pictures, &assets.join("Materials").join(format!("{material}.material"))));
        // the streets and walks are kept clear of snow; lawns, roofs and the rest take the weather's
        if material == "TownStreet" || material == "TownSidewalk" || material == "RoadPaintYellow" {
            m.sheltered = true;
        }
        // fresh, dark blacktop under bright paint (the scan is a worn, sun-bleached grey)
        if material == "TownStreet" {
            m.color = [0.6, 0.6, 0.62, 1.0];
        }
        for (part, local) in parts {
            let own = turn * local;
            for chunk in places.chunks(hearth_render::instancing::MAX_COPIES) {
                let at: Vec<Mat4> = chunk.iter().map(|p| *p * own).collect();
                match r.add_instances(&at) {
                    Ok(set) => {
                        if lit {
                            lit_sets.push(sets.len());
                        }
                        sets.push(Instanced { mesh: part.mesh, material: m, set, max_distance: reach, min_distance: 0.0 })
                    }
                    Err(e) => notes.push(format!("{model}: {e}")),
                }
            }
        }
    }
    let n = sets.len();
    let before = w.resource::<MoreInstanced>().map(|m| m.0.len()).unwrap_or(0);
    w.insert_resource(NightWindows(lit_sets.into_iter().map(|i| before + i).collect()));
    match w.resource_mut::<MoreInstanced>() {
        Some(more) => more.0.extend(sets),
        None => w.insert_resource(MoreInstanced(sets)),
    }
    println!("IH: {} towns, {} lots, {buildings} buildings, {pieces} street pieces, {n} sets", plan.world.towns.len(), plan.world.lots.len());
    street_marks(w, r, assets, plan, ground, notes, pictures)
}

// ---------------------------------------------------------------------------------------------------------- stations

/// The main line's stations (C++ LayStations; the city lines' come with those lines): a low platform of pavers along
/// the track, in 30 ft pieces, and the depot behind it with its name board facing the track. In a station's frame x
/// runs along the line (turned round when it stands on the right), y to the left, z up from the rail tops.
fn stations(w: &mut World, r: &mut Renderer, assets: &Path, net: &TrackNetwork, notes: &mut Vec<String>, pictures: &mut o3de::Pictures) {
    let main = net.main();
    let model = |name: &str| assets.join("Models").join("Stations").join(name).join(format!("{name}.fbx"));
    let mut mats: std::collections::HashMap<String, Material> = std::collections::HashMap::new();
    let mut mat = |r: &mut Renderer, pictures: &mut o3de::Pictures, name: &str| *mats.entry(name.to_string()).or_insert_with(|| o3de::material(r, pictures, &assets.join("Materials").join(format!("{name}.material"))));
    let frame_on = |s: f64, back: bool| {
        let p = main.at(s.clamp(0.0, main.length()));
        let mut f = Vec3::new(p.forward.x as f32, p.forward.y as f32, 0.0).normalize_or(Vec3::X);
        if back {
            f = -f;
        }
        frame_of(f, Vec3::Z, Vec3::new(p.position.x as f32, p.position.y as f32, p.position.z as f32))
    };
    const HOUSE_PARTS: [&str; 14] = ["Stone", "StoneTrim", "Trim", "Brick", "Plaster", "WindowPaint", "GlassClear", "Wood", "Iron", "FloorWood", "Ceiling", "Light", "Slate", "Marble"];
    let mut count = 0;
    for st in ih_sim::world_data::stations().iter().filter(|st| st.line < 0) {
        let back = st.side < 0;
        let union = st.building != 0 && (st.kind == 3 || st.name.contains("Union Station"));
        let big = union && st.building == 1;
        let pieces = ((st.length / 10.0).round() as i32).max(2);
        let first = st.along - pieces as f64 * 5.0;
        let (pavers, coping, yellow) = (mat(r, pictures, "PlatformPavers"), mat(r, pictures, "PlatformCoping"), mat(r, pictures, "PlatformYellow"));
        for k in 0..pieces {
            let s = if back { first + (k + 1) as f64 * 10.0 } else { first + k as f64 * 10.0 };
            let tm = frame_on(s, back);
            place_model(w, r, &model("LowSlab"), pavers, tm, notes);
            place_model(w, r, &model("LowCurb"), coping, tm, notes);
            place_model(w, r, &model("LowEdge"), yellow, tm, notes);
        }
        if st.building != 0 {
            let mid = frame_on(st.along, back);
            let base = if big { "UnionStation" } else { "StationHouse" };
            for part in HOUSE_PARTS {
                if !big && part == "Marble" {
                    continue;
                }
                let m = mat(r, pictures, &format!("Station{part}"));
                place_model(w, r, &model(&format!("{base}{part}")), m, mid, notes);
            }
            // its name board on the awning's fascia, facing the track
            let sign = mid * Mat4::from_translation(Vec3::new(0.0, 0.0, 0.25 + 3.0));
            let board = mat(r, pictures, &format!("StationName_{}", st.board));
            let trim = mat(r, pictures, "StationTrim");
            place_model(w, r, &model("NameBoardHouse"), board, sign, notes);
            place_model(w, r, &model("NameBoardHouseBack"), trim, sign, notes);
        }
        count += 1;
    }
    println!("IH: {count} stations on the main line");
}

// --------------------------------------------------------------------------------------------------------- crossings

/// The ground's height anywhere on the map, from the same heights the terrain is built from (rust/cache's 16-bit
/// picture of the C++ game's heights): for laying things on it.
struct GroundHeights {
    img: image::ImageBuffer<image::Luma<u16>, Vec<u16>>,
    min: [f32; 2],
    size: f32,
    lo: f32,
    hi: f32,
}

impl GroundHeights {
    fn load(project: &Path) -> Option<GroundHeights> {
        let dir = project.join("Assets").join("Terrain").join("mountainline");
        let meta: serde_json::Value = serde_json::from_str(&std::fs::read_to_string(dir.join("terrain.json")).ok()?).ok()?;
        let f = |v: &serde_json::Value| v.as_f64().unwrap_or(0.0) as f32;
        let cache = project.join("rust").join("cache");
        let file = if cache.join(GRADED).exists() { cache.join(GRADED) } else { cache.join("mountainline-height16.png") };
        let img = image::open(file).ok()?.into_luma16();
        Some(GroundHeights { img, min: [f(&meta["min"][0]), f(&meta["min"][1])], size: f(&meta["size"][0]), lo: f(&meta["height_min"]), hi: f(&meta["height_max"]) })
    }

    /// Metres up at (x, y), smoothly between the picture's points (its row 0 is the map's high-y edge).
    fn at(&self, x: f32, y: f32) -> f32 {
        let (w, h) = self.img.dimensions();
        let u = ((x - self.min[0]) / self.size).clamp(0.0, 1.0) * (w - 1) as f32;
        let v = (1.0 - (y - self.min[1]) / self.size).clamp(0.0, 1.0) * (h - 1) as f32;
        let (i, j) = ((u as u32).min(w - 2), (v as u32).min(h - 2));
        let (fx, fy) = (u - i as f32, v - j as f32);
        let p = |a: u32, b: u32| self.img.get_pixel(a, b).0[0] as f32 / 65535.0;
        let t = p(i, j) * (1.0 - fx) * (1.0 - fy) + p(i + 1, j) * fx * (1.0 - fy) + p(i, j + 1) * (1.0 - fx) * fy + p(i + 1, j + 1) * fx * fy;
        self.lo + t * (self.hi - self.lo)
    }
}

/// Concrete retaining walls where the main line's ballast would hang over a drop (a yard or a team track below a main
/// on a grade, a bridge's approach): the ground's points are 15 ft apart, too far apart to hold a shoulder that steep.
/// A coped wall under each shoulder, from the ballast's toe down into the ground below.
fn walls(w: &mut World, r: &mut Renderer, assets: &Path, net: &TrackNetwork, g: &GroundHeights, pictures: &mut o3de::Pictures) -> Vec<String> {
    let main = net.main();
    let mat = o3de::material(r, pictures, &assets.join("Materials").join("BridgeConcrete.material"));
    let bridges = &ih_sim::world_data::bridges().bridges;
    let meta: Option<serde_json::Value> = std::fs::read_to_string(assets.join("Terrain").join("mountainline").join("terrain.json")).ok().and_then(|t| serde_json::from_str(&t).ok());
    let tunnels: Vec<[f64; 2]> = meta.as_ref().and_then(|m| m["tunnels"].as_array().cloned()).unwrap_or_default().iter().filter_map(|t| Some([t[0].as_f64()?, t[1].as_f64()?])).collect();
    let step = 2.0;
    let (inner, outer) = (3.9f32, 5.0f32);
    let mut total = 0.0;
    let mut meshes = 0;
    let mut notes = Vec::new();
    for side in [1.0f32, -1.0] {
        // the runs needing a wall: the ground 15 to 20 ft out more than 7 ft under the rail tops
        let at = |s: f64| {
            let p = main.at(s);
            let f = Vec2::new(p.forward.x as f32, p.forward.y as f32).normalize_or(Vec2::X);
            let out = Vec2::new(-f.y, f.x) * side;
            (Vec3::new(p.position.x as f32, p.position.y as f32, p.position.z as f32), out)
        };
        let needs = |s: f64| {
            if bridges.iter().any(|b| s > b.from - 1.0 && s < b.to + 1.0) || tunnels.iter().any(|t| s > t[0] && s < t[1]) {
                return false;
            }
            let (c, out) = at(s);
            let under = |d: f32| c.z - g.at(c.x + out.x * d, c.y + out.y * d);
            c.z - g.at(c.x, c.y) < 3.0 && under(4.4).max(under(6.0)) > 2.2
        };
        let mut runs: Vec<(f64, f64)> = vec![];
        let mut s = 0.0;
        while s < main.length() {
            if needs(s) {
                match runs.last_mut() {
                    Some(r) if s - r.1 <= 3.0 * step => r.1 = s,
                    _ => runs.push((s, s)),
                }
            }
            s += step;
        }
        for (a, b) in runs {
            let (a, b) = ((a - 4.0).max(0.0), (b + 4.0).min(main.length()));
            let mut mesh = MeshData::default();
            let n = ((b - a) / step).ceil().max(1.0) as usize;
            let mid = at((a + b) * 0.5).0;
            for k in 0..=n {
                let (c, out) = at(a + (b - a) * k as f64 / n as f64);
                let top = c.z - 1.85;
                let foot = |d: f32| g.at(c.x + out.x * d, c.y + out.y * d).min(top) - 0.6;
                let o3 = Vec3::new(out.x, out.y, 0.0);
                let p = |d: f32, z: f32| (Vec3::new(c.x, c.y, 0.0) + o3 * d + Vec3::Z * z - mid).to_array();
                let along = (k as f64 * step) as f32 * 0.25;
                // inner foot, inner top, outer top, outer foot (each corner twice: hard edges)
                let ring = [
                    (p(inner, foot(inner)), -o3, [along, 0.0]),
                    (p(inner, top), -o3, [along, 0.5]),
                    (p(inner, top), Vec3::Z, [along, 0.0]),
                    (p(outer, top), Vec3::Z, [along, 0.3]),
                    (p(outer, top), o3, [along, 0.0]),
                    (p(outer, foot(outer)), o3, [along, (top - foot(outer)) * 0.25]),
                ];
                for (pos, normal, uv) in ring {
                    mesh.vertices.push(Vertex { pos, normal: normal.to_array(), uv });
                }
            }
            for k in 0..n as u32 {
                let (i0, i1) = (k * 6, (k + 1) * 6);
                for f in [0u32, 2, 4] {
                    let (a0, a1, b0, b1) = (i0 + f, i0 + f + 1, i1 + f, i1 + f + 1);
                    // facing out on the right of the line, so flipped on its left
                    if side > 0.0 {
                        mesh.indices.extend([a0, b0, b1, a0, b1, a1]);
                    } else {
                        mesh.indices.extend([a0, b1, b0, a0, a1, b1]);
                    }
                }
            }
            match r.add_mesh(&mesh) {
                Ok(id) => {
                    let e = w.spawn_named("RetainingWall", Transform::at(mid));
                    w.insert(e, Model { mesh: id, material: mat });
                    meshes += 1;
                    total += b - a;
                }
                Err(err) => notes.push(format!("wall: {err}")),
            }
        }
    }
    println!("IH: {meshes} retaining walls, {total:.0} m");
    notes
}

/// A crossing's live parts: where it is, how far out a train starts its warning, its lamps (left and right of each
/// approach, flashing in turn) and its gate arms (each part, the hub it turns on and its stretch).
struct CrossingView {
    station: f64,
    warn: f64,
    lamps: [Vec<Entity>; 2],
    arms: Vec<(Vec<(Entity, Mat4)>, Mat4, Mat4)>,
    /// How far down the arms are (0 up, 1 across the road).
    down: f32,
}

struct Crossings {
    views: Vec<CrossingView>,
    dark: Material,
    lit: Material,
}

/// A rotation from a forward and an up (C++ Frame): x forward, z as near `up` as it can be, y to the left.
fn frame_of(forward: Vec3, up: Vec3, at: Vec3) -> Mat4 {
    let x = forward.normalize_or(Vec3::X);
    let y = up.cross(x).normalize_or(Vec3::Y);
    let z = x.cross(y);
    Mat4::from_cols(x.extend(0.0), y.extend(0.0), z.extend(0.0), at.extend(1.0))
}

/// The county road crossings (C++ LayCrossings): the crossing's concrete panels, the road's blacktop, lines and
/// gravel shoulders out both ways along its profile, and the protection its kind calls for on each approach, on the
/// road's right (crossbucks; flashing lights; lights and a gate; a cantilever and a gate), and a whistle post a quarter
/// mile out each way. In a crossing's frame x runs with the track, y along the road (to the track's left), z up.
fn crossings(w: &mut World, r: &mut Renderer, assets: &Path, net: &TrackNetwork, notes: &mut Vec<String>, pictures: &mut o3de::Pictures) -> Crossings {
    use ih_sim::world_data::{CROSSING_HEIGHTS, CROSSING_STEP};
    let main = net.main();
    let model = |name: &str| assets.join("Models").join("Crossings").join(name).join(format!("{name}.fbx"));
    let sign = |name: &str| assets.join("Models").join("Signs").join(name).join(format!("{name}.fbx"));
    let mut mats: std::collections::HashMap<String, Material> = std::collections::HashMap::new();
    let mut mat = |r: &mut Renderer, pictures: &mut o3de::Pictures, name: &str| *mats.entry(name.to_string()).or_insert_with(|| o3de::material(r, pictures, &assets.join("Materials").join(format!("{name}.material"))));
    let dark = mat(r, pictures, "CrossingLampDark");
    let lit = mat(r, pictures, "CrossingLampLit");
    let plan = ih_sim::line_plan::test_line_plan(main.length(), &test_line_sidings());
    let zones = ih_sim::line_plan::posted_speeds(main, &plan, false);
    let ground = GroundHeights::load(assets.parent().unwrap_or(assets));
    let mut views = Vec::new();
    for c in ih_sim::world_data::crossings() {
        if c.station <= 0.0 || c.station >= main.length() {
            continue;
        }
        let p = main.at(c.station);
        let f = Vec3::new(p.forward.x as f32, p.forward.y as f32, 0.0).normalize_or(Vec3::X);
        let n = Vec3::Z.cross(f).normalize_or(Vec3::Y);
        let origin = Vec3::new(p.position.x as f32, p.position.y as f32, p.position.z as f32);
        let frame = frame_of(f, Vec3::Z, origin);
        let hw = (c.width * 0.5) as f32;
        let panels = mat(r, pictures, "CrossingConcrete");
        place_model(w, r, &model("CrossingPanels"), panels, frame * Mat4::from_scale(Vec3::new(c.width as f32 + 0.6, 1.0, 1.0)), notes);
        let road_z = |y: f64| {
            let k = ((y + c.length) / CROSSING_STEP).clamp(0.0, (CROSSING_HEIGHTS - 1) as f64);
            let i = (k as usize).min(CROSSING_HEIGHTS - 2);
            c.profile[i] + (c.profile[i + 1] - c.profile[i]) * (k - i as f64)
        };
        // the county keeps the road plowed: its blacktop and lines out of the weather's snow (the shoulders keep it)
        let plowed = |mut m: Material| {
            m.sheltered = true;
            m
        };
        let (asphalt, white, yellow, gravel) = (plowed(mat(r, pictures, "Asphalt")), plowed(mat(r, pictures, "RoadPaintWhite")), plowed(mat(r, pictures, "RoadPaintYellow")), mat(r, pictures, "RoadGravel"));
        for side in [-1.0f32, 1.0] {
            let mut ys = vec![2.16f64];
            let mut y = CROSSING_STEP;
            while y <= c.length + 0.01 {
                ys.push(y);
                y += CROSSING_STEP;
            }
            for k in 0..ys.len().saturating_sub(1) {
                let a = origin + n * (side * ys[k] as f32);
                let b = origin + n * (side * ys[k + 1] as f32);
                // the Rust ground isn't cut flat round the road as the C++ game's is (GroundPatch): the road keeps to
                // its profile, but never under the ground
                let z = |p: Vec3, y: f64| road_z(y) as f32 + 0.12f32.max(ground.as_ref().map(|g| g.at(p.x, p.y) - road_z(y) as f32 + 0.25).unwrap_or(0.0));
                let pa = Vec3::new(a.x, a.y, z(a, side as f64 * ys[k]));
                let pb = Vec3::new(b.x, b.y, z(b, side as f64 * ys[k + 1]));
                let dir = (pb - pa).normalize_or(n * side);
                let mut up = dir.cross(f * -side).normalize_or(Vec3::Z) * if side > 0.0 { -1.0 } else { 1.0 };
                if up.z < 0.0 {
                    up = -up;
                }
                let start = if k == 0 { pa } else { pa - dir * 0.05 };
                let tm = frame_of(dir, up, start);
                let len = (pb - pa).length() + 0.1;
                let stretched = tm * Mat4::from_scale(Vec3::new(len, c.width as f32, 1.0));
                place_model(w, r, &model("RoadSegment"), asphalt, stretched, notes);
                place_model(w, r, &model("RoadPaintWhite"), white, stretched, notes);
                place_model(w, r, &model("RoadPaintYellow"), yellow, stretched, notes);
                let one = Mat4::from_scale(Vec3::new(len, 1.0, 1.0));
                place_model(w, r, &model("RoadShoulder"), gravel, tm * Mat4::from_translation(Vec3::new(0.0, hw, 0.0)) * one, notes);
                place_model(w, r, &model("RoadShoulder"), gravel, tm * Mat4::from_translation(Vec3::new(len, -hw, 0.0)) * Mat4::from_rotation_z(std::f32::consts::PI) * one, notes);
            }
        }
        let mph = ih_sim::line_plan::zone_mph(&zones, c.station);
        let mut view = CrossingView { station: c.station, warn: (mph * 0.44704 * 30.0).max(305.0), lamps: [Vec::new(), Vec::new()], arms: Vec::new(), down: 0.0 };
        for side in [-1.0f32, 1.0] {
            let x = (hw + 1.0) * -side;
            let y = 4.6 * side;
            let ground = road_z(y as f64) as f32 - origin.z;
            let mut at = frame * Mat4::from_translation(Vec3::new(x, y, ground));
            if side > 0.0 {
                at *= Mat4::from_rotation_z(std::f32::consts::PI);
            }
            if c.kind == 0 {
                for (m, ma) in [("CrossbuckPost", "CrossingSteel"), ("CrossbuckRailroad", "CrossbuckRailroad"), ("CrossbuckCrossing", "CrossbuckCrossing")] {
                    let material = mat(r, pictures, ma);
                    place_model(w, r, &model(m), material, at, notes);
                }
                continue;
            }
            let canti = c.kind == 3;
            let parts: [(&str, &str); 3] = if canti {
                [("CantileverMast", "CrossingBlack"), ("CantileverBuckRailroad", "CantileverBuckRailroad"), ("CantileverBuckCrossing", "CantileverBuckCrossing")]
            } else {
                [("FlasherMast", "CrossingBlack"), ("FlasherBuckRailroad", "FlasherBuckRailroad"), ("FlasherBuckCrossing", "FlasherBuckCrossing")]
            };
            for (m, ma) in parts {
                let material = mat(r, pictures, ma);
                place_model(w, r, &model(m), material, at, notes);
            }
            for lr in 0..2 {
                let lens = match (canti, lr) {
                    (true, 0) => "CantileverLampL",
                    (true, _) => "CantileverLampR",
                    (false, 0) => "FlasherLampL",
                    (false, _) => "FlasherLampR",
                };
                view.lamps[lr].extend(place_model(w, r, &model(lens), dark, at, notes));
            }
            if c.kind == 2 || canti {
                let black = mat(r, pictures, "CrossingBlack");
                place_model(w, r, &model("GateMechanism"), black, at, notes);
                // the arm reaches back across the approach lane to the road's centre line
                let hub = at * Mat4::from_translation(Vec3::new(0.0, -0.31, 0.95)) * Mat4::from_rotation_z(std::f32::consts::PI);
                let stretch = Mat4::from_scale(Vec3::new(((hw + 0.7) / 9.75).max(0.3), 1.0, 1.0));
                let raised = hub * Mat4::from_rotation_y(-std::f32::consts::FRAC_PI_2) * stretch;
                let stripes = mat(r, pictures, "GateStripes");
                let arm = place_parts(w, r, &model("GateArm"), stripes, raised, notes);
                let lamps = place_parts(w, r, &model("GateLamps"), dark, raised, notes);
                view.lamps[0].extend(lamps.iter().map(|(e, _)| *e));
                view.arms.push((arm, hub, stretch));
                view.arms.push((lamps, hub, stretch));
            }
        }
        // whistle posts a quarter mile out, on the engineer's right each way, facing the trains
        let (post, whistle) = (mat(r, pictures, "SignPost"), mat(r, pictures, "WhistlePost"));
        for west in [false, true] {
            let at = c.station + if west { 402.3 } else { -402.3 };
            if at <= 0.0 || at >= main.length() {
                continue;
            }
            let q = main.at(at);
            let mut fw = Vec3::new(q.forward.x as f32, q.forward.y as f32, 0.0).normalize_or(Vec3::X);
            if west {
                fw = -fw;
            }
            let right = fw.cross(Vec3::Z).normalize_or(Vec3::Y);
            let tm = frame_of(fw, Vec3::Z, on_ground(ground.as_ref(), Vec3::new(q.position.x as f32, q.position.y as f32, q.position.z as f32) + right * 3.6));
            place_model(w, r, &sign("WhistlePostPost"), post, tm, notes);
            place_model(w, r, &sign("WhistlePost"), whistle, tm, notes);
        }
        views.push(view);
    }
    println!("IH: {} crossings", views.len());
    Crossings { views, dark, lit }
}

/// Each crossing's warning as the train comes: lights flashing in turn from when it's `warn` out until its rear is
/// past, the gates coming down a few seconds after the lights start (about 10 s to come down) and up once it's gone.
fn step_crossings(w: &mut World, c: &mut Crossings, head: f64, rear: f64, time: f64, dt: f32) {
    let flash = ((time * 1.5) as i64 % 2) as usize;
    for v in &mut c.views {
        let coming = head > v.station - v.warn && rear < v.station + 3.0;
        for (lr, lamps) in v.lamps.iter().enumerate() {
            for &e in lamps {
                if let Some(m) = w.get_mut::<Model>(e) {
                    m.material = if coming && lr == flash { c.lit } else { c.dark };
                }
            }
        }
        // down after the lights have flashed a few seconds (the gates start 3 s in), up once it's clear
        let want = if coming && head > v.station - v.warn + 3.0 * 17.9 { 1.0 } else { 0.0 };
        let before = v.down;
        v.down = if want > v.down { (v.down + dt / 10.0).min(1.0) } else { (v.down - dt / 8.0).max(0.0) };
        if (v.down - before).abs() < 1e-6 {
            continue;
        }
        let angle = -std::f32::consts::FRAC_PI_2 * (1.0 - v.down);
        for (parts, hub, stretch) in &v.arms {
            let place = *hub * Mat4::from_rotation_y(angle) * *stretch;
            for (e, own) in parts {
                let (scale, rotation, translation) = (place * *own).to_scale_rotation_translation();
                if let Some(t) = w.get_mut::<Transform>(*e) {
                    *t = Transform { translation, rotation, scale };
                }
            }
        }
    }
}

// ------------------------------------------------------------------------------------------------------------- track

/// A model file's meshes as one mesh, upright (the C++ game's FBX files are Y-up: turned Z-up as the engine imports
/// them), from the nodes `keep` takes (a tree file holds its three levels of detail as nodes `X`, `X_lod1`, `X_lod2`).
fn whole_mesh(path: &Path, keep: impl Fn(&str) -> bool) -> Result<MeshData, String> {
    let file = hearth_assets::load(path)?;
    let mut out = MeshData::default();
    let up = Mat4::from_quat(hearth_assets::ModelFile::UP_FIX);
    let mut todo: Vec<(usize, Mat4)> = file.roots.iter().map(|&r| (r, up)).collect();
    while let Some((n, parent)) = todo.pop() {
        let node = &file.nodes[n];
        let m = parent * Mat4::from_scale_rotation_translation(node.scale, node.rotation, node.translation);
        if let Some(k) = node.mesh.filter(|_| keep(&node.name)) {
            for (mesh, _) in &file.meshes[k].parts {
                let base = out.vertices.len() as u32;
                let normal = Mat3::from_mat4(m).inverse().transpose();
                out.vertices.extend(mesh.vertices.iter().map(|v| Vertex { pos: m.transform_point3(Vec3::from(v.pos)).to_array(), normal: (normal * Vec3::from(v.normal)).normalize_or_zero().to_array(), uv: v.uv }));
                out.indices.extend(mesh.indices.iter().map(|i| i + base));
            }
        }
        todo.extend(node.children.iter().map(|&c| (c, m)));
    }
    Ok(out)
}

/// The rails, ties and ballast along the whole main line: each piece (Assets/Models/Track, 30 m) bent along the sim's
/// own spline and its banking, in 600 m stretches (each its own mesh, so the ones out of view aren't drawn).
fn track(w: &mut World, r: &mut Renderer, assets: &Path, line: &TrackSpline, pictures: &mut o3de::Pictures) -> Vec<String> {
    let mut notes = Vec::new();
    let pieces = [("TrackBallast30", "BallastGranite"), ("TrackTies30", "TieWood"), ("TrackRails30", "TrackRails")];
    for (model, material) in pieces {
        let path = assets.join("Models").join("Track").join(model).join(format!("{model}.fbx"));
        let piece = match whole_mesh(&path, |_| true) {
            Ok(m) => m,
            Err(e) => {
                notes.push(format!("{model}: {e}"));
                continue;
            }
        };
        let mut mat = o3de::material(r, pictures, &assets.join("Materials").join(format!("{material}.material")));
        // the snow lies on the ballast and ties; the wheels keep the railheads bright
        if model == "TrackRails30" {
            mat.sheltered = true;
        }
        let (lo, hi) = bounds(&piece, Mat4::IDENTITY);
        let length = (hi.x - lo.x).max(1.0) as f64;
        let stretch = (600.0 / length).round().max(1.0) * length;
        let mut from = 0.0;
        let total = line.length();
        while from < total {
            let to = (from + stretch).min(total);
            let mesh = bend(&piece, lo.x, length, line, from, to);
            let mid = line.at((from + to) * 0.5).position;
            let mid = Vec3::new(mid.x as f32, mid.y as f32, mid.z as f32);
            let mut local = mesh;
            for v in &mut local.vertices {
                v.pos = (Vec3::from(v.pos) - mid).to_array();
            }
            match r.add_mesh(&local) {
                Ok(id) => {
                    let e = w.spawn_named(model, Transform::at(mid));
                    w.insert(e, Model { mesh: id, material: mat });
                }
                Err(err) => notes.push(format!("{model}: {err}")),
            }
            from = to;
        }
    }
    notes
}

/// `piece` (running along +X from `lo_x`, `length` long, Y across, Z up) laid end to end from `from` to `to` along the
/// line, each corner bent onto the curve and its banking.
fn bend(piece: &MeshData, lo_x: f32, length: f64, line: &TrackSpline, from: f64, to: f64) -> MeshData {
    let mut out = MeshData::default();
    let count = ((to - from) / length).ceil().max(1.0) as usize;
    for k in 0..count {
        let start = from + k as f64 * length;
        let base = out.vertices.len() as u32;
        for v in &piece.vertices {
            let d = (start + (v.pos[0] - lo_x) as f64).min(to);
            let (at, frame) = frame_at(line, d);
            let p = at + frame * Vec3::new(0.0, v.pos[1], v.pos[2]);
            let n = (frame * Vec3::from(v.normal)).normalize_or_zero();
            out.vertices.push(Vertex { pos: p.to_array(), normal: n.to_array(), uv: [v.uv[0] + k as f32, v.uv[1]] });
        }
        out.indices.extend(piece.indices.iter().map(|i| i + base));
    }
    out
}

/// Where the line is at a distance, and its frame there: x along it, y to the left, z up through the banking.
fn frame_at(line: &TrackSpline, d: f64) -> (Vec3, Mat3) {
    let p = line.at(d);
    let fwd = Vec3::new(p.forward.x as f32, p.forward.y as f32, p.forward.z as f32).normalize_or_zero();
    let left0 = Vec3::Z.cross(fwd).normalize_or(Vec3::Y);
    let up0 = fwd.cross(left0).normalize_or(Vec3::Z);
    // banked: the outer rail higher (TrackPoint::bank, positive raising the right rail)
    let (s, c) = (p.bank as f32).sin_cos();
    let up = up0 * c + left0 * s;
    let left = up.cross(fwd).normalize_or(left0);
    (Vec3::new(p.position.x as f32, p.position.y as f32, p.position.z as f32), Mat3::from_cols(fwd, left, up))
}

// ------------------------------------------------------------------------------------------------------------ forest

const KINDS: [&str; 17] = [
    "Lodgepole", "Ponderosa", "Spruce", "DouglasFir", "Aspen", "Birch", "RedOak", "WhiteOak", "SugarMaple", "RedMaple",
    "Cottonwood", "Juniper", "Serviceberry", "Boulder", "Log", "Stump", "Fern",
];

/// Every tree in forest.bin (Tools/make_forest.py: 1.5 million within a mile of the line), each kind and variant's
/// foliage and wood as a set of copies on the graphics card, culled there to the ones in view.
fn forest(w: &mut World, r: &mut Renderer, assets: &Path, pictures: &mut o3de::Pictures, near_only: bool, clearings: &[Vec3]) -> Vec<String> {
    let cleared = |x: f32, y: f32| clearings.iter().any(|c| (x - c.x).powi(2) + (y - c.y).powi(2) < c.z * c.z);
    let mut notes = Vec::new();
    let data = match std::fs::read(assets.join("World").join("forest.bin")) {
        Ok(d) => d,
        Err(e) => return vec![format!("forest.bin: {e}")],
    };
    if data.len() < 28 || &data[0..4] != b"IHFR" {
        return vec!["forest.bin isn't one".into()];
    }
    let f32_at = |p: usize| f32::from_le_bytes(data[p..p + 4].try_into().unwrap());
    let i32_at = |p: usize| i32::from_le_bytes(data[p..p + 4].try_into().unwrap());
    let (cell, ox, oy, nx, ny) = (f32_at(8), f32_at(12), f32_at(16), i32_at(20) as usize, i32_at(24) as usize);
    let offsets: Vec<u32> = (0..=nx * ny).map(|k| u32::from_le_bytes(data[28 + 4 * k..32 + 4 * k].try_into().unwrap())).collect();
    let trees = 28 + 4 * (nx * ny + 1);
    // places by kind and variant
    let mut places: Vec<Vec<Mat4>> = vec![Vec::new(); KINDS.len() * 4];
    for cy in 0..ny {
        for cx in 0..nx {
            let c = cy * nx + cx;
            for t in offsets[c]..offsets[c + 1] {
                let p = trees + 8 * t as usize;
                let u16_at = |q: usize| u16::from_le_bytes([data[q], data[q + 1]]) as f32;
                let x = ox + (cx as f32 + u16_at(p) / 65535.0) * cell;
                let y = oy + (cy as f32 + u16_at(p + 2) / 65535.0) * cell;
                let z = u16_at(p + 4) / 50.0 - 100.0;
                let kv = data[p + 6] as usize;
                let ys = data[p + 7];
                let yaw = (ys >> 4) as f32 / 16.0 * std::f32::consts::TAU;
                let size = 0.55 + 0.04 * (ys & 15) as f32;
                if kv < places.len() && !cleared(x, y) {
                    places[kv].push(Mat4::from_scale_rotation_translation(Vec3::splat(size), Quat::from_rotation_z(yaw), Vec3::new(x, y, z)));
                }
            }
        }
    }
    let mut sets: Vec<Instanced> = Vec::new();
    let mut copies = 0;
    for (kv, at) in places.iter().enumerate() {
        if at.is_empty() {
            continue;
        }
        let (kind, variant) = (KINDS[kv / 4], kv % 4);
        let low = matches!(kind, "Juniper" | "Serviceberry" | "Boulder" | "Log" | "Stump" | "Fern");
        // real trees out to about a mile (the simple ones past 800 ft); the far stand-ins take over from there
        let reach = if low { 450.0 } else if near_only { 600.0 } else { FAR_FROM };
        for (part, material) in [("Foliage", format!("Foliage{kind}Winter")), ("Wood", format!("Bark{kind}"))] {
            let name = format!("{kind}{variant}_{part}");
            let path = assets.join("Models").join("Trees").join(&name).join(format!("{name}.fbx"));
            if !path.exists() {
                continue;
            }
            // full detail near, the file's simplest level far away
            let near = whole_mesh(&path, |n| !n.contains("_lod")).and_then(|m| r.add_mesh(&m));
            let far = whole_mesh(&path, |n| n.ends_with("_lod2")).ok().filter(|m| !m.indices.is_empty()).and_then(|m| r.add_mesh(&m).ok());
            let mesh = match near {
                Ok(m) => m,
                Err(e) => {
                    notes.push(format!("{name}: {e}"));
                    continue;
                }
            };
            let mat_path = assets.join("Materials").join("Trees").join(format!("{material}.material"));
            let mut mat = o3de::material(r, pictures, &mat_path);
            if part == "Wood" {
                mat.alpha_cutoff = 0.0;
                // the bark read bright orange in the low winter sun: browner and a touch darker
                mat.color = [mat.color[0] * 0.72, mat.color[1] * 0.74, mat.color[2] * 0.8, mat.color[3]];
            } else {
                // the winter needles are drawn with their snow on: the weather's snow on top of that turned whole
                // trees pale blue-white, so the foliage keeps out of it
                mat.sheltered = true;
                // and a little darker and greener: under the bright winter sky they read pale blue
                mat.color = [mat.color[0] * 0.72, mat.color[1] * 0.84, mat.color[2] * 0.66, mat.color[3]];
            }
            match r.add_instances(at) {
                Ok(set) => {
                    let split = if far.is_some() && !low { 250.0f32.min(reach) } else { reach };
                    sets.push(Instanced { mesh, material: mat, set, max_distance: split, min_distance: 0.0 });
                    if let (Some(f), false) = (far, low) {
                        sets.push(Instanced { mesh: f, material: mat, set, max_distance: reach, min_distance: split });
                    }
                    copies += at.len();
                }
                Err(e) => notes.push(format!("{name}: {e}")),
            }
        }
    }
    let (far_sets, far_copies) = far_forest(r, assets, pictures, &mut notes, &cleared);
    println!("IH: forest: {} kinds and variants, {copies} copies; {far_copies} far stand-ins", sets.len());
    sets.extend(far_sets);
    w.insert_resource(MoreInstanced(sets));
    notes
}

/// Where the far stand-ins take over from the real trees (m), and how far they go.
const FAR_FROM: f32 = 1600.0;
const FAR_TO: f32 = 15000.0;

/// The far forest (far_forest.bin: stand-ins over every mountainside, one for about nine real trees), each a pair of
/// crossed pictures of its kind from the C++ game's winter atlas (far_winter.png, far_trees.json), cut out, both sides
/// drawn: what the C++ game shows past its real trees.
fn far_forest(r: &mut Renderer, assets: &Path, pictures: &mut o3de::Pictures, notes: &mut Vec<String>, cleared: &dyn Fn(f32, f32) -> bool) -> (Vec<Instanced>, usize) {
    let world = assets.join("World");
    let (Ok(data), Some(meta)) = (std::fs::read(world.join("far_forest.bin")), std::fs::read_to_string(world.join("far_trees.json")).ok().and_then(|t| serde_json::from_str::<serde_json::Value>(&t).ok())) else {
        notes.push("no far forest (far_forest.bin, far_trees.json)".into());
        return (Vec::new(), 0);
    };
    if data.len() < 28 + 8 * KINDS.len() || &data[0..4] != b"IHFF" {
        notes.push("far_forest.bin isn't one".into());
        return (Vec::new(), 0);
    }
    let Some(atlas) = pictures.get(r, &assets.join("Textures").join("Trees").join("far_winter.png"), true) else {
        return (Vec::new(), 0);
    };
    let f32_at = |p: usize| f32::from_le_bytes(data[p..p + 4].try_into().unwrap());
    let i32_at = |p: usize| i32::from_le_bytes(data[p..p + 4].try_into().unwrap());
    let (cell, ox, oy, nx, ny) = (f32_at(8), f32_at(12), f32_at(16), i32_at(20) as usize, i32_at(24) as usize);
    let sizes: Vec<(f32, f32)> = (0..KINDS.len()).map(|k| (f32_at(28 + 8 * k), f32_at(32 + 8 * k))).collect();
    let off0 = 28 + 8 * KINDS.len();
    let offsets: Vec<u32> = (0..=nx * ny).map(|k| u32::from_le_bytes(data[off0 + 4 * k..off0 + 4 * k + 4].try_into().unwrap())).collect();
    let trees = off0 + 4 * (nx * ny + 1);
    let mut places: Vec<Vec<Mat4>> = vec![Vec::new(); KINDS.len()];
    for cy in 0..ny {
        for cx in 0..nx {
            let c = cy * nx + cx;
            for t in offsets[c]..offsets[c + 1] {
                let p = trees + 8 * t as usize;
                let u16_at = |q: usize| u16::from_le_bytes([data[q], data[q + 1]]) as f32;
                let x = ox + (cx as f32 + u16_at(p) / 65535.0) * cell;
                let y = oy + (cy as f32 + u16_at(p + 2) / 65535.0) * cell;
                let z = u16_at(p + 4) / 50.0 - 100.0;
                let kind = data[p + 6] as usize / 4;
                let ys = data[p + 7];
                let size = 0.55 + 0.04 * (ys & 15) as f32;
                let yaw = (ys >> 4) as f32 / 16.0 * std::f32::consts::TAU;
                if kind < places.len() && !cleared(x, y) {
                    places[kind].push(Mat4::from_scale_rotation_translation(Vec3::splat(size), Quat::from_rotation_z(yaw), Vec3::new(x, y, z)));
                }
            }
        }
    }
    let names: Vec<String> = meta["kinds"].as_array().into_iter().flatten().filter_map(|k| k.as_str().map(String::from)).collect();
    let cols = meta["cols"].as_u64().unwrap_or(4) as usize;
    let cellpx = [meta["cell"][0].as_f64().unwrap_or(256.0) as f32, meta["cell"][1].as_f64().unwrap_or(512.0) as f32];
    let atlaspx = [meta["atlas"][0].as_f64().unwrap_or(1024.0) as f32, meta["atlas"][1].as_f64().unwrap_or(2048.0) as f32];
    let material = Material { texture: Some(atlas), color: [1.0; 4], roughness: 0.95, alpha_cutoff: 0.5, double_sided: true, ..Material::default() };
    let mut out = Vec::new();
    let mut total = 0;
    for (k, at) in places.iter().enumerate() {
        let (width, height) = sizes[k];
        let Some(slot) = names.iter().position(|n| n == KINDS[k]) else { continue };
        if at.is_empty() || width <= 0.0 || height <= 0.0 {
            continue;
        }
        let (col, row) = ((slot % cols) as f32, (slot / cols) as f32);
        let (u0, v0) = (col * cellpx[0] / atlaspx[0], row * cellpx[1] / atlaspx[1]);
        let (u1, v1) = (u0 + cellpx[0] / atlaspx[0], v0 + cellpx[1] / atlaspx[1]);
        // two pictures crossed at right angles, standing on the ground
        let mut mesh = MeshData::default();
        for (dx, dy) in [(1.0f32, 0.0f32), (0.0, 1.0)] {
            let base = mesh.vertices.len() as u32;
            let h = width * 0.5;
            let normal = [-dy, dx, 0.0];
            for (sx, z, u, v) in [(-h, 0.0, u0, v1), (h, 0.0, u1, v1), (h, height, u1, v0), (-h, height, u0, v0)] {
                mesh.vertices.push(Vertex { pos: [dx * sx, dy * sx, z], normal, uv: [u, v] });
            }
            mesh.indices.extend([base, base + 1, base + 2, base, base + 2, base + 3]);
        }
        match r.add_mesh(&mesh).and_then(|m| r.add_instances(at).map(|set| (m, set))) {
            Ok((mesh, set)) => {
                out.push(Instanced { mesh, material, set, max_distance: FAR_TO, min_distance: FAR_FROM });
                total += at.len();
            }
            Err(e) => notes.push(format!("far {}: {e}", KINDS[k])),
        }
    }
    (out, total)
}

// ---------------------------------------------------------------------------------------------------------- the train

struct Part {
    part: String,
    kind: String,
    /// The truck (by its part name) a wheelset rides in.
    truck: Option<String>,
    model: String,
    material: String,
    pivot: Vec3,
    /// Rods: their crank pin (from the axle at the wheel's turn 0), how they move ("" riding the pin, "link" the main
    /// rod from pin to crosshead, "slide" the crosshead), the main axle, the crosshead's guide, and the wheels' radius.
    rod: Option<Rod>,
}

#[derive(Clone, Copy)]
struct Rod {
    crank: Vec3,
    motion: u8,
    axle: Vec3,
    guide: Vec3,
    gain: f32,
    radius: f32,
}

impl Rod {
    /// Where the rod moves to with the wheels turned `angle` (C++ TestLineComponent's spin, the same rules).
    fn moved(&self, angle: f32) -> Mat4 {
        let turn = Quat::from_rotation_y(angle);
        if self.motion == 0 {
            return Mat4::from_translation(turn * self.crank - self.crank);
        }
        let pin0 = self.axle + self.crank;
        let pin = self.axle + turn * self.crank;
        let length = (self.guide - pin0).length();
        let rise = self.guide.z - pin.z;
        let along = (length * length - rise * rise).max(0.0).sqrt();
        let end = Vec3::new(pin.x + if self.guide.x >= pin0.x { along } else { -along }, self.guide.y, self.guide.z);
        let moved = end.x - self.guide.x;
        if self.motion == 1 {
            let swing = Quat::from_rotation_arc((self.guide - pin0).normalize_or_zero(), (end - pin).normalize_or_zero());
            return Mat4::from_translation(pin) * Mat4::from_quat(swing) * Mat4::from_translation(-pin0);
        }
        Mat4::from_translation(Vec3::new(self.gain * moved, 0.0, 0.0))
    }
}

/// A piece of a car that moves on it: wheels turning, trucks swinging under the body on curves.
struct Moving {
    entity: Entity,
    /// Its place and turn on the car as it stands (pivot included).
    base_t: Vec3,
    base_r: Quat,
    pivot: Vec3,
    /// Wheels: their radius (feet in the files are metres here: the axle's height).
    radius: Option<f32>,
    /// Added to the wheels' turn: the left drivers lead the right by a quarter turn, as their rods do (the roster
    /// draws every driver with its crank pin at the top).
    phase: f32,
    /// A truck itself, or the truck (its pivot) the wheels are in.
    is_truck: bool,
    in_truck: Option<Vec3>,
    rod: Option<Rod>,
}

struct Vehicle {
    length: f64,
    parts: Vec<Part>,
}

/// A vehicle from Assets/Content/<id>/vehicle.json (Tools/roster: our own designs): its length and its parts.
fn vehicle(assets: &Path, id: &str) -> Result<Vehicle, String> {
    let path = assets.join("Content").join(id).join("vehicle.json");
    let text = std::fs::read_to_string(&path).map_err(|e| format!("{}: {e}", path.display()))?;
    let v: serde_json::Value = serde_json::from_str(&text).map_err(|e| format!("{}: {e}", path.display()))?;
    let n = |x: &serde_json::Value| x.as_f64().unwrap_or(0.0) as f32;
    let parts = v["parts"]
        .as_array()
        .into_iter()
        .flatten()
        .map(|p| Part {
            part: p["part"].as_str().unwrap_or("").to_string(),
            kind: p["kind"].as_str().unwrap_or("").to_string(),
            truck: p["truck"].as_str().map(str::to_string),
            model: p["model"].as_str().unwrap_or("").to_string(),
            material: p["material"].as_str().unwrap_or("").to_string(),
            pivot: Vec3::new(n(&p["pivot"][0]), n(&p["pivot"][1]), n(&p["pivot"][2])),
            rod: (p["kind"] == "rod").then(|| {
                let v3 = |x: &serde_json::Value| Vec3::new(n(&x[0]), n(&x[1]), n(&x[2]));
                Rod {
                    crank: v3(&p["crank"]),
                    motion: match p["motion"].as_str().unwrap_or("") {
                        "link" => 1,
                        "slide" => 2,
                        _ => 0,
                    },
                    axle: v3(&p["axle"]),
                    guide: v3(&p["guide"]),
                    gain: p["gain"].as_f64().unwrap_or(1.0) as f32,
                    radius: n(&p["wheel_radius"]),
                }
            }),
        })
        .collect();
    Ok(Vehicle { length: v["length"].as_f64().unwrap_or(15.0), parts })
}

/// Our 4-8-8-4, its tender and `cars` loaded covered hoppers: the sim's train (each car as long as its model) and an
/// entity for each car with its parts as children.
#[allow(clippy::too_many_arguments)]
fn consist(w: &mut World, r: &mut Renderer, assets: &Path, line: &TrackSpline, cars: usize, helper: bool, notes: &mut Vec<String>, pictures: &mut o3de::Pictures) -> (Train, Vec<Entity>, Option<Entity>, Vec<Vec<Moving>>) {
    // a helper: a second engine pushing on the rear (her pilot against the last car, her tender at the back)
    let pusher: &[&str] = if helper { &["ih_st_4884_ihr", "ih_st_4884_ihr_tender"] } else { &[] };
    let ids: Vec<&str> = ["ih_st_4884_ihr", "ih_st_4884_ihr_tender"].into_iter().chain(std::iter::repeat("ih_chop54_2").take(cars)).chain(pusher.iter().copied()).collect();
    let mut vehicles = Vec::new();
    for id in &ids {
        match vehicle(assets, id) {
            Ok(v) => vehicles.push(v),
            Err(e) => {
                notes.push(e);
                vehicles.push(Vehicle { length: 15.0, parts: Vec::new() });
            }
        }
    }
    let mut train = Train::new();
    let engine = CarSpec { length: vehicles[0].length, ..ih_sim::train::articulated_steam() };
    let tender = CarSpec { length: vehicles[1].length, ..ih_sim::train::steam_tender() };
    train.add_steam_locomotive(engine, SteamSpec::default(), tender);
    for v in &vehicles[2..2 + cars] {
        train.add_car(CarSpec { length: v.length, ..covered_hopper(true) });
    }
    if helper {
        let n = vehicles.len();
        let engine = CarSpec { length: vehicles[n - 2].length, ..ih_sim::train::articulated_steam() };
        let tender = CarSpec { length: vehicles[n - 1].length, ..ih_sim::train::steam_tender() };
        train.add_steam_locomotive(engine, SteamSpec::default(), tender);
    }
    // on the open main, about three miles out of the yard, already rolling at 40 mph
    train.place_at(5200.0);
    train.set_speed(CHASE_SPEED);

    if w.resource::<hearth_game::ModelCache>().is_none() {
        w.insert_resource(hearth_game::ModelCache::default());
    }
    let mut roots = Vec::new();
    let mut moving_all = Vec::new();
    let mut steam = None;
    for (k, (id, v)) in ids.iter().zip(&vehicles).enumerate() {
        let root = w.spawn_named(id, Transform::default());
        let mut moving = Vec::new();
        for p in &v.parts {
            let truck_pivot = p.truck.as_ref().and_then(|t| v.parts.iter().find(|q| &q.part == t)).map(|q| q.pivot);
            let path = assets.join("Content").join(id).join(&p.model).join(format!("{}.fbx", p.model));
            let parts = {
                let Some(cache) = w.resource_mut::<hearth_game::ModelCache>() else { continue };
                match cache.get(r, &path) {
                    Ok((up, n)) => {
                        notes.extend(n);
                        up.flat_parts()
                    }
                    Err(e) => {
                        notes.push(format!("{id} {}: {e}", p.model));
                        continue;
                    }
                }
            };
            let material = o3de::material(r, pictures, &assets.join("Content").join(id).join("materials").join(format!("{}.material", p.material)));
            for (model, local) in parts {
                // The roster's pieces come in facing backwards (made front-at-+X, they load front-at--X): turned
                // round here, about their own pivot (vehicle.json's pivots are front-at-+X already).
                let (scale, rotation, translation) = local.to_scale_rotation_translation();
                let turn = Quat::from_rotation_z(std::f32::consts::PI);
                let e = w.spawn_named(&p.model, Transform { translation: p.pivot + turn * translation, rotation: turn * rotation, scale });
                w.insert(e, Model { mesh: model.mesh, material });
                let _ = w.set_parent(e, Some(root));
                if p.kind == "wheels" || p.kind == "truck" || p.rod.is_some_and(|r| r.radius > 0.1) {
                    moving.push(Moving {
                        entity: e,
                        base_t: turn * translation,
                        base_r: turn * rotation,
                        pivot: p.pivot,
                        radius: (p.kind == "wheels" && p.pivot.z > 0.1).then_some(p.pivot.z),
                        is_truck: p.kind == "truck",
                        in_truck: truck_pivot,
                        rod: p.rod,
                        phase: if p.part.starts_with("driver") && p.part.ends_with("_l") { std::f32::consts::FRAC_PI_2 } else { 0.0 },
                    });
                }
            }
        }
        if k == 0 {
            // the stack, on the front engine's smokebox: the exhaust, worked harder the more steam she uses
            let stack = w.spawn_named("Stack", Transform::at(Vec3::new(11.4, 0.0, 5.4)));
            w.insert(stack, ParticleEmitter {
                gpu: true,
                rate: 220.0,
                max: 60000,
                lifetime: [5.0, 9.0],
                speed: [7.0, 12.0],
                spread: 8.0,
                gravity: -0.6,
                drag: 0.9,
                size: [0.9, 7.0],
                color_start: [0.92, 0.92, 0.94, 0.5],
                color_end: [0.85, 0.86, 0.9, 0.0],
                lit: true,
                radius: 0.3,
                wind: 1.0,
                soft: 2.0,
                ..ParticleEmitter::smoke()
            });
            let _ = w.set_parent(stack, Some(root));
            steam = Some(stack);
        }
        roots.push(root);
        moving_all.push(moving);
    }
    let _ = line;
    (train, roots, steam, moving_all)
}

// ---------------------------------------------------------------------------------------------------------- each frame

/// The sounds (the C++ game's, Assets/Sounds): the engine's exhaust beats, the wheels on the rails, the brakes, the
/// whistle, the crossings' bells and the wind, heard from the camera.
fn sounds<B: kira::backend::Backend>(w: &mut World, audio: &mut hearth_audio::Audio<B>, project: &Path) -> Vec<String> {
    use hearth_audio::events::SoundEvent;
    use hearth_audio::{Emitter, Listener};
    let mut notes = Vec::new();
    let dir = project.join("Assets").join("Sounds");
    for name in ["chuff1", "chuff2", "chuff3", "chuff4", "rail", "joint", "brakes", "hiss", "whistle", "bell", "country", "wind_strong"] {
        if let Err(e) = audio.load(name, &dir.join(format!("{name}.wav"))) {
            notes.push(format!("sound {name}: {e}"));
        }
    }
    let event = |name: &str, sounds: &[&str], volume: [f32; 2], pitch: [f32; 2], range: f32| SoundEvent { name: name.into(), sounds: sounds.iter().map(|s| s.to_string()).collect(), volume, pitch, range, ..SoundEvent::default() };
    audio.add_event(event("chuff", &["chuff1", "chuff2", "chuff3", "chuff4"], [-3.0, 0.0], [0.94, 1.06], 2500.0));
    audio.add_event(event("whistle", &["whistle"], [0.0, 0.0], [1.0, 1.0], 6000.0));
    audio.add_event(event("joint", &["joint"], [-10.0, -6.0], [0.95, 1.05], 400.0));
    let Some(mut s) = w.remove_resource::<State>() else { return notes };
    w.insert(s.camera, Listener);
    // the wind over the snow, all round
    w.insert(s.camera, Emitter { sound: "country".into(), volume: -14.0, looping: true, range: 1.0e6, ..Emitter::default() });
    // on the engine: the rails under her, and her brakes
    let engine = s.cars.first().copied();
    let mut loops = Vec::new();
    for (sound, range) in [("rail", 500.0), ("brakes", 600.0)] {
        let e = w.spawn_named(sound, Transform::default());
        w.insert(e, Emitter { sound: sound.into(), volume: -60.0, looping: true, range, ..Emitter::default() });
        loops.push(e);
    }
    // each crossing's bell
    let mut bells = Vec::new();
    for v in &s.crossings.views {
        let (p, _) = frame_at(&s.line, v.station);
        let e = w.spawn_named("CrossingBell", Transform::at(p + Vec3::Z * 3.0));
        w.insert(e, Emitter { sound: "bell".into(), volume: -60.0, looping: true, range: 700.0, ..Emitter::default() });
        bells.push(e);
    }
    s.sound = Some(Sounds { engine, rail: loops[0], brakes: loops[1], bells, beat: 0.0, whistled: f64::MIN, last_joint: 0.0 });
    w.insert_resource(s);
    notes
}

/// The sound's live parts (see `sounds`).
struct Sounds {
    engine: Option<Entity>,
    rail: Entity,
    brakes: Entity,
    bells: Vec<Entity>,
    /// how far through the drivers' turn to the next exhaust beat
    beat: f64,
    /// the crossing last whistled for
    whistled: f64,
    /// where along the line the last rail joint clicked
    last_joint: f64,
}

/// Each frame: the exhaust beats with the drivers (four a turn of her 70 in. drivers, louder the harder she works),
/// the rails' roar and the joints' click with speed, the brakes' squeal, the whistle for each crossing (a quarter mile
/// out) or on H, and the crossings' bells while they warn.
fn step_sounds(w: &mut World, s: &mut State, dt: f64, whistle_key: bool) {
    use hearth_audio::Emitter;
    let Some(snd) = s.sound.as_mut() else { return };
    let v = s.train.speed().abs();
    let head = s.train.head_position();
    let at = |e: Entity, w: &World| w.get::<Transform>(e).map(|t| t.translation);
    let engine_at = snd.engine.and_then(|e| at(e, w)).unwrap_or(Vec3::ZERO);
    // the beats
    let circumference = 1.778 * std::f64::consts::PI;
    snd.beat += v * dt / (circumference / 4.0);
    if snd.beat >= 1.0 {
        snd.beat = snd.beat.fract();
        hearth_audio::events::play_later(w, "chuff", engine_at + Vec3::Z * 4.5);
    }
    // a rail joint every 39 ft under the engine (the cars' clicks blur into the roar)
    if v > 0.5 && (head - snd.last_joint).abs() >= 11.89 {
        snd.last_joint = head;
        hearth_audio::events::play_later(w, "joint", engine_at);
    }
    let roar = if v < 0.3 { -60.0 } else { (-22.0 + 20.0 * (v / 25.0).min(1.0)) as f32 };
    let squeal = if s.play.brake > 0.0 && v > 0.5 { (-14.0 + 8.0 * (v / 20.0).min(1.0)) as f32 } else { -60.0 };
    for (e, vol) in [(snd.rail, roar), (snd.brakes, squeal)] {
        if let Some(t) = w.get_mut::<Transform>(e) {
            t.translation = engine_at;
        }
        if let Some(em) = w.get_mut::<Emitter>(e) {
            em.volume = vol;
        }
    }
    // the whistle: for the next crossing a quarter mile out, or on H
    let next = s.crossings.views.iter().map(|c| c.station).filter(|&c| c > head).fold(f64::MAX, f64::min);
    if whistle_key || (next < f64::MAX && next - head < 400.0 && v > 2.0 && (snd.whistled - next).abs() > 1.0) {
        if !whistle_key {
            snd.whistled = next;
        }
        hearth_audio::events::play_later(w, "whistle", engine_at + Vec3::Z * 5.0);
    }
    // the bells ring while their lights flash
    let rear = s.train.cars().last().map(|c| c.position).unwrap_or(head).min(head);
    for (c, &e) in s.crossings.views.iter().zip(&snd.bells) {
        let coming = head > c.station - c.warn && rear < c.station + 3.0;
        if let Some(em) = w.get_mut::<Emitter>(e) {
            em.volume = if coming { -4.0 } else { -60.0 };
        }
    }
}

/// The driver's panel (the owner's pick, the Trains 2010-style "T4", iron-horizon/mockups/2026-12-03-driver-hud in
/// hearth-workspace): the job and where you are (top left); the speed-limit sign (red when you're over it), the next
/// signal and how far, and the next junction (top right); a round map, north up, 2 miles across the ring (bottom
/// left); the speed dial with its ring to drag the speed you want, and back / stop / ahead (bottom right); and the
/// driver's commands along the bottom.
#[allow(deprecated)]
fn driving_panel(ui: &mut egui::Ui, w: &mut World) {
    use egui::{pos2, vec2, Align2, Color32, FontId, Pos2, Rect, Sense, Stroke};
    let Some(mut s) = w.remove_resource::<State>() else { return };
    let screen = ui.ctx().content_rect();
    let k = (screen.height() / 1440.0).clamp(0.5, 2.0);
    let panel = Color32::from_rgba_unmultiplied(40, 44, 50, 215);
    let dim = Color32::from_gray(170);
    let head = s.train.head_position();
    let mph = s.train.speed() / MPH;
    let miles = |m: f64| m / 1609.344;
    let painter = ui.ctx().layer_painter(egui::LayerId::new(egui::Order::Foreground, egui::Id::new("ih-t4")));
    let font = |size: f32| FontId::proportional(size * k);

    // top left: the job, the grade, the milepost
    {
        let grade = (s.line.at((head + 50.0).min(s.line.length())).position.z - s.line.at(head).position.z) / 50.0 * 100.0;
        let job = if s.play.auto { "Job: Run your train to the end of the line (autopilot)".to_string() } else { "Job: Run your train to the end of the line".to_string() };
        let r = Rect::from_min_size(pos2(32.0, 32.0) * k, vec2(560.0, 92.0) * k);
        painter.rect_filled(r, 12.0 * k, panel);
        painter.text(r.min + vec2(26.0, 20.0) * k, Align2::LEFT_TOP, job, font(24.0), Color32::WHITE);
        let extra = if s.play.time_scale > 1 { format!("   Time x{}", s.play.time_scale) } else { String::new() };
        let (hh, mm) = ((s.hour.floor() as u32), ((s.hour.fract() * 60.0) as u32));
        let clock = format!("{}:{mm:02} {}", if hh % 12 == 0 { 12 } else { hh % 12 }, if hh < 12 { "am" } else { "pm" });
        painter.text(r.min + vec2(26.0, 56.0) * k, Align2::LEFT_TOP, format!("{clock}   Grade {grade:+.1}%   Milepost {:.2}{extra}", miles(head)), font(20.0), dim);
    }

    // top right: limit, signal, junction
    {
        let col = Rect::from_min_size(pos2(screen.right() - 178.0 * k, 32.0 * k), vec2(146.0, 472.0) * k);
        painter.rect_filled(col, 14.0 * k, panel);
        let sign = Rect::from_center_size(pos2(col.center().x, col.top() + 82.0 * k), vec2(92.0, 116.0) * k);
        let over = mph.abs() > s.play.limit_mph + 2.0;
        painter.rect_filled(sign, 6.0 * k, if over { Color32::from_rgb(214, 48, 40) } else { Color32::WHITE });
        painter.rect_stroke(sign.shrink(5.0 * k), 4.0 * k, Stroke::new(3.0 * k, if over { Color32::WHITE } else { Color32::BLACK }), egui::StrokeKind::Inside);
        let ink = if over { Color32::WHITE } else { Color32::BLACK };
        painter.text(sign.center_top() + vec2(0.0, 18.0 * k), Align2::CENTER_TOP, "SPEED\nLIMIT", font(13.0), ink);
        painter.text(sign.center_bottom() - vec2(0.0, 14.0 * k), Align2::CENTER_BOTTOM, format!("{:.0}", s.play.limit_mph), font(44.0), ink);
        let lamp_box = Rect::from_center_size(pos2(col.center().x, col.top() + 230.0 * k), vec2(46.0, 120.0) * k);
        painter.rect_filled(lamp_box, 23.0 * k, Color32::from_gray(25));
        let aspect = s.play.next_signal.map(|x| x.1);
        for (i, on) in [Color32::from_rgb(80, 230, 120), Color32::from_rgb(250, 200, 60), Color32::from_rgb(240, 60, 50)].iter().enumerate() {
            let c = pos2(lamp_box.center().x, lamp_box.top() + (22.0 + 38.0 * i as f32) * k);
            painter.circle_filled(c, 14.0 * k, if aspect == Some(i as u8) { *on } else { Color32::from_gray(50) });
        }
        let sig = s.play.next_signal.map(|(m, _)| format!("{:.1} mi", miles(m - head))).unwrap_or_else(|| "none".into());
        painter.text(pos2(col.center().x, col.top() + 318.0 * k), Align2::CENTER_CENTER, sig, font(20.0), Color32::WHITE);
        // the next junction (a passing siding's switch) within two miles
        let junction = (0..s.net.siding_count()).flat_map(|i| [s.net.siding(i).from, s.net.siding(i).to]).filter(|&m| m > head && m - head < 3218.0).fold(f64::MAX, f64::min);
        let jb = Rect::from_center_size(pos2(col.center().x, col.top() + 386.0 * k), vec2(72.0, 72.0) * k);
        painter.rect_filled(jb, 8.0 * k, Color32::from_gray(if junction < f64::MAX { 70 } else { 45 }));
        let line_col = if junction < f64::MAX { Color32::WHITE } else { Color32::from_gray(110) };
        painter.line_segment([jb.center_bottom() - vec2(0.0, 12.0 * k), jb.center_top() + vec2(0.0, 12.0 * k)], Stroke::new(4.0 * k, line_col));
        painter.line_segment([jb.center() + vec2(0.0, 8.0 * k), jb.left_top() + vec2(16.0, 14.0) * k], Stroke::new(4.0 * k, line_col));
        if junction < f64::MAX {
            painter.text(jb.center_bottom() + vec2(0.0, 4.0 * k), Align2::CENTER_TOP, format!("{:.1} mi", miles(junction - head)), font(15.0), dim);
        }
    }

    // bottom left: the round map, north up, a mile to the ring's inner circle
    {
        let c = pos2(232.0 * k, screen.bottom() - 232.0 * k);
        let rad = 190.0 * k;
        painter.circle_filled(c, rad, Color32::from_rgba_unmultiplied(28, 34, 30, 225));
        painter.circle_stroke(c, rad, Stroke::new(8.0 * k, Color32::from_gray(150)));
        for f in [0.33f32, 0.66] {
            painter.circle_stroke(c, rad * f, Stroke::new(1.0 * k, Color32::from_rgba_unmultiplied(120, 140, 120, 90)));
        }
        let me = s.line.at(head).position;
        let scale = rad / 3218.0 as f32; // the ring is 2 miles out
        let to_map = |x: f64, y: f64| -> Pos2 { c + vec2((x - me.x) as f32 * scale, -((y - me.y) as f32) * scale) };
        let mut pts = Vec::new();
        let mut m = (head - 4000.0).max(0.0);
        while m < (head + 4000.0).min(s.line.length()) {
            let p = s.line.at(m).position;
            let q = to_map(p.x, p.y);
            if q.distance(c) < rad - 6.0 * k {
                pts.push(q);
            } else if pts.len() > 1 {
                painter.add(egui::Shape::line(std::mem::take(&mut pts), Stroke::new(3.0 * k, Color32::from_gray(225))));
            } else {
                pts.clear();
            }
            m += 40.0;
        }
        if pts.len() > 1 {
            painter.add(egui::Shape::line(pts, Stroke::new(3.0 * k, Color32::from_gray(225))));
        }
        for st in ih_sim::world_data::stations().iter().filter(|st| st.line < 0) {
            let p = s.line.at(st.along).position;
            let q = to_map(p.x, p.y);
            if q.distance(c) < rad - 8.0 * k {
                painter.circle_filled(q, 7.0 * k, Color32::from_rgb(90, 200, 110));
            }
        }
        if let Some((m, a)) = s.play.next_signal {
            let p = s.line.at(m).position;
            let q = to_map(p.x, p.y);
            if q.distance(c) < rad - 8.0 * k {
                painter.circle_filled(q, 7.0 * k, [Color32::from_rgb(80, 150, 240), Color32::from_rgb(250, 200, 60), Color32::from_rgb(240, 60, 50)][a.min(2) as usize]);
            }
        }
        // the train: a triangle pointing the way she's heading
        let f = s.line.at(head).forward;
        let d = vec2(f.x as f32, -(f.y as f32)).normalized();
        let n = vec2(-d.y, d.x);
        let tip = c + d * 18.0 * k;
        painter.add(egui::Shape::convex_polygon(vec![tip, c - d * 10.0 * k + n * 11.0 * k, c - d * 10.0 * k - n * 11.0 * k], Color32::from_rgb(250, 170, 40), Stroke::NONE));
        painter.text(c - vec2(0.0, rad - 26.0 * k), Align2::CENTER_CENTER, "N", font(20.0), Color32::from_gray(220));
        painter.text(c + vec2(0.0, rad - 26.0 * k), Align2::CENTER_CENTER, "2 mi", font(17.0), dim);
    }

    // bottom right: the speed dial and its ring
    {
        let c = pos2(screen.right() - 290.0 * k, screen.bottom() - 285.0 * k);
        let (outer, inner) = (200.0 * k, 150.0 * k);
        let top = 70.0f64;
        // 0 mph at the lower left, sweeping clockwise round the top to 70 at the lower right
        let angle_of = |v: f64| -> f32 { (225.0 - 270.0 * (v / top).clamp(0.0, 1.0)) as f32 * std::f32::consts::PI / 180.0 };
        let at = |a: f32, r: f32| c + vec2(a.cos(), -a.sin()) * r;
        painter.circle_filled(c, outer + 14.0 * k, Color32::from_rgba_unmultiplied(70, 74, 80, 215));
        painter.circle_filled(c, inner, Color32::from_rgb(30, 33, 38));
        let arc = |from: f64, to: f64, col: Color32, width: f32| {
            let n = 48;
            let pts: Vec<Pos2> = (0..=n).map(|i| at(angle_of(from + (to - from) * i as f64 / n as f64), (outer + inner) * 0.5)).collect();
            painter.add(egui::Shape::line(pts, Stroke::new(width, col)));
        };
        arc(0.0, top, Color32::from_gray(55), 34.0 * k);
        arc(0.0, mph.abs().min(top), if mph.abs() > s.play.limit_mph + 2.0 { Color32::from_rgb(230, 80, 60) } else { Color32::from_rgb(76, 200, 110) }, 34.0 * k);
        // the ring's handle at the speed set: drag it round to set the speed (that takes over from the autopilot)
        let set = (s.target / MPH).abs();
        let handle = at(angle_of(set), (outer + inner) * 0.5);
        let ring = ui.interact(Rect::from_center_size(c, vec2(outer, outer) * 2.0), egui::Id::new("ih-dial"), Sense::click_and_drag());
        if let Some(p) = ring.interact_pointer_pos().filter(|_| ring.dragged() || ring.clicked()) {
            let d = p - c;
            if d.length() > inner * 0.8 {
                let mut a = (-d.y).atan2(d.x).to_degrees() as f64;
                if a < -45.0 {
                    a += 360.0;
                }
                let v = ((225.0 - a) / 270.0 * top).clamp(0.0, top);
                s.target = v.round() * MPH * if s.target < 0.0 { -1.0 } else { 1.0 };
                s.play.auto = false;
            }
        }
        painter.circle_filled(handle, 19.0 * k, Color32::from_gray(235));
        painter.text(c - vec2(0.0, 22.0 * k), Align2::CENTER_CENTER, format!("{:.0}", mph.abs()), font(92.0), Color32::WHITE);
        painter.text(c + vec2(0.0, 48.0 * k), Align2::CENTER_CENTER, "MPH", font(24.0), dim);
        let set_txt = if s.play.auto { format!("auto {set:.0}") } else { format!("set {set:.0}") };
        painter.text(c + vec2(0.0, 88.0 * k), Align2::CENTER_CENTER, set_txt, font(24.0), Color32::from_rgb(250, 190, 60));
        // back / stop / ahead
        let reverse = s.target < 0.0 || (s.target == 0.0 && s.train.speed() < -0.1);
        for (i, which) in [-1, 0, 1].into_iter().enumerate() {
            let r = Rect::from_center_size(pos2(c.x - outer - 120.0 * k, c.y - 70.0 * k + i as f32 * 70.0 * k), vec2(78.0, 60.0) * k);
            let lit = match which { -1 => reverse, 1 => !reverse && s.target > 0.0, _ => s.target == 0.0 };
            painter.rect_filled(r, 8.0 * k, if lit { if which == 0 { Color32::from_gray(110) } else { Color32::from_rgb(70, 180, 100) } } else { Color32::from_rgba_unmultiplied(60, 64, 70, 225) });
            // drawn, not typed (the font has no arrows)
            let (m, h) = (r.center(), 12.0 * k);
            match which {
                0 => {
                    painter.rect_filled(Rect::from_center_size(m, vec2(h, h) * 1.7), 2.0 * k, Color32::WHITE);
                }
                d => {
                    let d = d as f32;
                    painter.add(egui::Shape::convex_polygon(vec![m + vec2(d * h, 0.0), m + vec2(-d * h * 0.8, -h), m + vec2(-d * h * 0.8, h)], Color32::WHITE, Stroke::NONE));
                }
            }
            if ui.interact(r, egui::Id::new(("ih-dir", i)), Sense::click()).clicked() {
                s.play.auto = false;
                let v = s.target.abs().max(if which == 0 { 0.0 } else { 5.0 * MPH });
                s.target = match which { -1 => -v, 1 => v, _ => 0.0 };
            }
        }
    }

    // along the bottom: the driver's commands (those not built yet are greyed)
    {
        let names = ["Drive to", "Couple", "Decouple", "Drive via", "Wait", "Load", "Stop"];
        let (bw, bh, gap) = (138.0 * k, 56.0 * k, 12.0 * k);
        let total = names.len() as f32 * (bw + gap) + gap;
        let bar = Rect::from_min_size(pos2(screen.center().x - total * 0.5, screen.bottom() - bh - 40.0 * k), vec2(total, bh + 2.0 * gap));
        painter.rect_filled(bar, 10.0 * k, panel);
        for (i, name) in names.iter().enumerate() {
            let r = Rect::from_min_size(pos2(bar.left() + gap + i as f32 * (bw + gap), bar.top() + gap), vec2(bw, bh));
            let works = matches!(*name, "Drive to" | "Stop" | "Wait");
            let on = (*name == "Drive to" && s.play.auto) || (*name == "Stop" && !s.play.auto && s.target == 0.0);
            painter.rect_filled(r, 7.0 * k, if on { Color32::from_rgb(40, 44, 50) } else { Color32::from_rgba_unmultiplied(58, 62, 68, 235) });
            painter.text(r.center(), Align2::CENTER_CENTER, *name, font(22.0), if works { Color32::WHITE } else { Color32::from_gray(120) });
            let resp = ui.interact(r, egui::Id::new(("ih-cmd", i)), Sense::click());
            if resp.clicked() && works {
                match *name {
                    "Drive to" => s.play.auto = true,
                    _ => {
                        s.play.auto = false;
                        s.target = 0.0;
                    }
                }
            }
        }
        let keys = Rect::from_center_size(pos2(screen.center().x, bar.top() - 26.0 * k), vec2(640.0, 30.0) * k);
        painter.rect_filled(keys, 8.0 * k, panel);
        painter.text(keys.center(), Align2::CENTER_CENTER, "W/S speed   Space brake   A autopilot   H whistle   T time   N +1 hour   C camera", font(17.0), Color32::from_gray(235));
    }
    w.insert_resource(s);
}

fn look_at(eye: Vec3, target: Vec3) -> Quat {
    // the camera looks along its +Y with +Z up
    let fwd = (target - eye).normalize_or(Vec3::Y);
    let right = fwd.cross(Vec3::Z).normalize_or(Vec3::X);
    let up = right.cross(fwd);
    Quat::from_mat3(&Mat3::from_cols(right, fwd, up))
}

fn step(w: &mut World) {
    let (dt, frame) = w.resource::<Time>().map(|t| (t.delta, t.frame)).unwrap_or((1.0 / 60.0, 0));
    let Some(mut s) = w.remove_resource::<State>() else { return };
    // the sim: the easy driver holds 40 mph; up to a tenth of a second a frame (a long frame doesn't run away)
    let sim_dt = (dt as f64).clamp(0.0, 0.1);
    let mut whistle = false;
    if s.playing {
        use hearth_game::input::KeyCode;
        use hearth_game::Control;
        let head = s.train.head_position();
        s.play.limit_mph = ih_sim::line_plan::zone_mph(&s.play.zones, head);
        if let Some(input) = w.resource::<hearth_game::Input>() {
            let held = |k: KeyCode| input.is_held(Control::Key(k));
            let tap = |k: KeyCode| input.just_pressed(Control::Key(k));
            let up = tap(KeyCode::KeyW) || tap(KeyCode::ArrowUp);
            let down = tap(KeyCode::KeyS) || tap(KeyCode::ArrowDown);
            if up || down {
                s.play.auto = false;
                let mph = (s.target / MPH / 5.0).round() * 5.0 + if up { 5.0 } else { -5.0 };
                s.target = mph.clamp(0.0, 70.0) * MPH;
            } else if !s.play.auto {
                // held: on up (or down) 5 mph a second
                let rate = 5.0 * MPH * sim_dt;
                if held(KeyCode::KeyW) || held(KeyCode::ArrowUp) {
                    s.target = (s.target + rate).min(70.0 * MPH);
                }
                if held(KeyCode::KeyS) || held(KeyCode::ArrowDown) {
                    s.target = (s.target - rate).max(0.0);
                }
            }
            s.play.brake = if held(KeyCode::Space) { 1.0 } else { 0.0 };
            if s.play.brake > 0.0 {
                s.target = 0.0;
                s.play.auto = false;
            }
            if tap(KeyCode::KeyA) {
                s.play.auto = !s.play.auto;
            }
            whistle = tap(KeyCode::KeyH);
            if tap(KeyCode::KeyN) {
                s.hour = (s.hour + 1.0).rem_euclid(24.0);
            }
            if tap(KeyCode::KeyT) {
                s.play.time_scale = match s.play.time_scale { 1 => 2, 2 => 4, _ => 1 };
            }
            if tap(KeyCode::KeyC) {
                s.play.camera = (s.play.camera + 1) % CAMERAS.len() as u8;
                s.play.trackside = None;
            }
        }
        if s.play.auto {
            // the posted speed, slowing in time for the next lower one (the lowest over the next half mile)
            let mut lowest = s.play.limit_mph;
            let mut m = head;
            while m < head + 800.0 {
                lowest = lowest.min(ih_sim::line_plan::zone_mph(&s.play.zones, m));
                m += 50.0;
            }
            s.target = lowest * MPH;
            // and to a stand at the end of the line
            if head > s.line.length() - 400.0 {
                s.target = 0.0;
            }
        }
    }
    // standing with nothing set: the brakes held on (she'd roll back down a grade)
    if s.playing && s.target < 0.2 && s.train.speed().abs() < 1.0 {
        s.play.brake = s.play.brake.max(0.6);
    }
    // T: the clock run 1, 2 or 4 times as fast (the sim stepped that many times a frame)
    for _ in 0..s.play.time_scale.max(1) {
        if sim_dt > 0.0 {
            let c = s.driver.drive(&s.train, s.target, s.play.brake, sim_dt);
            s.train.step(&s.line, sim_dt, &c, &Weather::default());
        }
    }
    step_sounds(w, &mut s, sim_dt, whistle);
    // the clock: running with the game while playing (N: an hour on), held in the tests
    if s.playing {
        s.hour = (s.hour + sim_dt * s.play.time_scale.max(1) as f64 / 3600.0).rem_euclid(24.0);
    }
    // the sun moved on in 2-minute steps of the clock: turned a hair every frame, its shadow maps came out a little
    // different each frame and the shadows crawled and jumped
    let (sun, hour) = (s.sun, (s.hour * 30.0).floor() / 30.0);
    if s.sun_hour != Some(hour) {
        s.sun_hour = Some(hour);
        set_time(w, sun, hour, &mut s.lamps_lit, &mut s.daylight_base);
    }
    s.lamp_check -= dt as f64;
    if s.lamp_check <= 0.0 {
        s.lamp_check = 0.5;
        let eye = w.get::<Transform>(s.camera).map(|t| t.translation).unwrap_or(Vec3::ZERO);
        street_lamps_near(w, eye, s.lamps_lit == Some(true));
    }
    // each car on the rails where the sim has it
    let mut loco = (Vec3::ZERO, Mat3::IDENTITY);
    let mut tender = loco;
    for (k, car) in s.train.cars().iter().enumerate() {
        let (at, frame3) = frame_at(&s.line, car.position);
        if k == 0 {
            loco = (at, frame3);
        }
        if k == 1 {
            tender = (at, frame3);
        }
        if let Some(t) = s.cars.get(k).and_then(|&e| w.get_mut::<Transform>(e)) {
            t.translation = at;
            t.rotation = Quat::from_mat3(&frame3);
        }
        // its trucks on the rails under it (swung and shifted on curves), its wheels rolling
        let body = Quat::from_mat3(&frame3).inverse();
        let on_car = |x: f32| {
            let (p, f) = frame_at(&s.line, car.position + x as f64);
            let local = body * (p - at);
            let dir = body * f.x_axis;
            (Vec2::new(local.x, local.y), dir.y.atan2(dir.x))
        };
        for m in s.moving.get(k).into_iter().flatten() {
            if let Some(rod) = m.rod {
                let angle = ((car.position / rod.radius as f64) % std::f64::consts::TAU) as f32;
                let mv = rod.moved(angle);
                let (_, turn, _) = mv.to_scale_rotation_translation();
                if let Some(t) = w.get_mut::<Transform>(m.entity) {
                    t.translation = mv.transform_point3(m.pivot + m.base_t);
                    t.rotation = turn * m.base_r;
                }
                continue;
            }
            let spin = m.radius.map(|r| Quat::from_rotation_y(((car.position / r as f64) % std::f64::consts::TAU) as f32 + m.phase)).unwrap_or(Quat::IDENTITY);
            let truck = if m.is_truck { Some(m.pivot) } else { m.in_truck };
            let (translation, rotation) = match truck {
                Some(tp) => {
                    let (xy, yaw) = on_car(tp.x);
                    let swing = Quat::from_rotation_z(yaw);
                    let at_truck = Vec3::new(xy.x, xy.y, tp.z);
                    (at_truck + swing * (m.pivot - tp + spin * m.base_t), swing * spin * m.base_r)
                }
                None => (m.pivot + spin * m.base_t, spin * m.base_r),
            };
            if let Some(t) = w.get_mut::<Transform>(m.entity) {
                t.translation = translation;
                t.rotation = rotation;
            }
        }
    }
    // the signals: the railway sees where the train is, and each signal shows its aspect (twice a second)
    s.signal_clock += dt as f64;
    if s.signal_clock >= 0.5 || frame < 3 {
        s.signal_clock = 0.0;
        let moves = [Movement { train: &s.train, route: &s.net, westbound: false }];
        s.railway.update(&moves);
        let infos = s.railway.signals(&moves);
        let head = s.train.head_position();
        s.play.next_signal = s.signals.places.iter().zip(&infos).filter(|((m, west), _)| !*west && *m > head).min_by(|a, b| a.0 .0.total_cmp(&b.0 .0)).map(|((m, _), i)| (*m, match i.aspect {
            Aspect::Clear => 0u8,
            Aspect::Approach => 1,
            Aspect::Stop => 2,
        }));
        for (lamps, info) in s.signals.lamps.iter().zip(&infos) {
            let lit = match info.aspect {
                Aspect::Clear => 0,
                Aspect::Approach => 1,
                Aspect::Stop => 2,
            };
            for (k, lamp) in lamps.iter().enumerate() {
                for &e in lamp {
                    if let Some(m) = w.get_mut::<Model>(e) {
                        m.material = if k == lit { s.signals.lit[k] } else { s.signals.dark };
                    }
                }
            }
        }
    }
    // the crossings warn the road as the train comes
    {
        let head = s.train.head_position();
        let rear = s.train.cars().last().map(|c| c.position).unwrap_or(head);
        let time = w.resource::<Time>().map(|t| t.elapsed).unwrap_or(0.0);
        step_crossings(w, &mut s.crossings, head, rear.min(head), time, dt);
    }
    // the exhaust follows how hard she's worked
    if let (Some(e), Some(engine)) = (s.steam, s.train.steam()) {
        if let Some(em) = w.get_mut::<ParticleEmitter>(e) {
            em.rate = 40.0 + (engine.steam_use() as f32 * 25.0).min(300.0);
        }
    }
    // the chase view: behind and to the left of the engine, looking along her ("side": beside her drivers, low)
    let (at, f) = loco;
    let next_signal = s.signals.places.iter().filter(|(m, west)| !*west && *m > s.train.head_position() + 40.0).map(|(m, _)| *m).fold(f64::MAX, f64::min);
    let next_mile = ((s.train.head_position() + 60.0) / 1609.344).ceil() * 1609.344;
    let next_crossing = s.crossings.views.iter().map(|v| v.station).filter(|&m| m > s.train.head_position() + 30.0).fold(f64::MAX, f64::min);
    // playing: the camera chosen with C
    let head_now = s.train.head_position();
    let play_cam = if s.playing {
        match s.play.camera {
            1 => Some((at + f.x_axis * 2.0 + f.y_axis * 9.0 + Vec3::Z * 2.2, at + f.x_axis * 1.0 + Vec3::Z * 1.4)),
            2 => {
                let post = match s.play.trackside {
                    Some(p) if p > head_now - 120.0 => p,
                    _ => head_now + 260.0,
                };
                s.play.trackside = Some(post);
                let (pp, pf) = frame_at(&s.line, post.min(s.line.length()));
                Some((pp - pf.y_axis * 14.0 + Vec3::Z * 2.5, at + Vec3::Z * 2.0))
            }
            3 => Some((at - f.x_axis * 90.0 + f.y_axis * 30.0 + Vec3::Z * 110.0, at + f.x_axis * 40.0)),
            _ => None,
        }
    } else {
        None
    };
    let (eye, target) = if let Some(v) = play_cam {
        v
    } else if s.town_view && !s.town_centres.is_empty() {
        // over the nearest town, from 150 ft up and a block off its depot
        let head = frame_at(&s.line, s.train.head_position()).0;
        let c = s.town_centres.iter().copied().min_by(|a, b| a.distance(head).total_cmp(&b.distance(head))).unwrap_or(head);
        let off = (c - head).truncate().normalize_or(Vec2::X).extend(0.0);
        if s.street_view {
            // at the street corner nearest the town's middle, from up a lamp post, looking along the street
            // in the middle of the street 100 ft back from the corner, at a lamp's height, looking over the crossing
            let (k, d) = s.corners.iter().copied().min_by(|a, b| a.0.distance(c).total_cmp(&b.0.distance(c))).unwrap_or((c, off));
            if s.from_above {
                (k + d * 0.5 + Vec3::Z * 45.0, k)
            } else {
                (k + d * 30.0 + Vec3::Z * 5.0, k - d * 20.0 + Vec3::Z * 0.5)
            }
        } else {
            (c - off * 160.0 + Vec3::Z * 55.0, c + off * 120.0)
        }
    } else if let Some(along) = s.at_view {
        let (sp, sf) = frame_at(&s.line, along);
        (sp - sf.y_axis * 26.0 - sf.x_axis * 22.0 + Vec3::Z * 1.0, sp + sf.x_axis * 6.0 - Vec3::Z * 3.0)
    } else if s.station_view {
        // across the track from the nearest station on the main line, looking at its depot
        let head = s.train.head_position();
        let st = ih_sim::world_data::stations().iter().filter(|st| st.line < 0).min_by(|a, b| (a.along - head).abs().total_cmp(&(b.along - head).abs()));
        let (along, side) = st.map(|st| (st.along, st.side as f32)).unwrap_or((head, 1.0));
        let (sp, sf) = frame_at(&s.line, along);
        (sp - sf.y_axis * side * 30.0 - sf.x_axis * 25.0 + Vec3::Z * 5.0, sp + sf.y_axis * side * 12.0 + Vec3::Z * 4.0)
    } else if s.crossing_view && next_crossing < f64::MAX {
        // on the road 80 ft back from the crossing ahead, on the track's left, looking at it
        let (cp, cf) = frame_at(&s.line, next_crossing);
        (cp + cf.y_axis * 24.0 - cf.x_axis * 6.0 + Vec3::Z * 2.0, cp + Vec3::Z * 1.5)
    } else if s.milepost_view {
        // beside the line just short of the next milepost
        let (sp, sf) = frame_at(&s.line, next_mile - 14.0);
        let (gp, gf) = frame_at(&s.line, next_mile);
        (sp - sf.y_axis * 1.2 + Vec3::Z * 2.4, gp - gf.y_axis * 4.2 + Vec3::Z * 1.6)
    } else if s.signal_view && next_signal < f64::MAX {
        // from the cab's height, 120 ft short of the next signal ahead
        let (sp, sf) = frame_at(&s.line, next_signal - 36.0);
        let (gp, gf) = frame_at(&s.line, next_signal);
        (sp - sf.y_axis * 1.6 + Vec3::Z * 4.2, gp - gf.y_axis * 3.4 + Vec3::Z * 4.6)
    } else if s.cars_view {
        // beside the tender and the first hopper, from the right, low: the cars up close
        let (t, tf) = tender;
        (t - tf.y_axis * 9.0 - tf.x_axis * 9.0 + Vec3::Z * 2.5, t - tf.x_axis * 6.0 + Vec3::Z * 2.0)
    } else if s.shore {
        (Vec3::new(-6500.0, 5500.0, 17.0), Vec3::new(-6400.0, 6300.0, -2.5))
    } else if s.lake {
        (Vec3::new(-6000.0, 5200.0, 165.0), Vec3::new(-5800.0, 6450.0, -2.5))
    } else if s.trees {
        (at - f.y_axis * 30.0 + Vec3::Z * 3.0, at - f.y_axis * 60.0 + f.x_axis * 10.0 + Vec3::Z * 6.0)
    } else if s.side {
        (at + f.x_axis * 2.0 + f.y_axis * 9.0 + Vec3::Z * 2.2, at + f.x_axis * 1.0 + Vec3::Z * 1.4)
    } else {
        (at - f.x_axis * 48.0 + f.y_axis * 16.0 + Vec3::Z * 11.0, at + f.x_axis * 12.0 + Vec3::Z * 2.0)
    };
    if let Some(t) = w.get_mut::<Transform>(s.camera) {
        t.translation = eye;
        t.rotation = look_at(eye, target);
    }
    // the frame rate: said every 5 s; with --bench, measured over its frames, then a screenshot and the program ends
    s.frames_since += 1;
    let now = w.resource::<Time>().map(|t| t.elapsed).unwrap_or(0.0);
    if now - s.last_report >= 5.0 {
        let fps = s.frames_since as f64 / (now - s.last_report).max(1e-6);
        println!("IH: {fps:.1} fps, {:.1} mph", s.train.speed() * 2.23694);
        if let Some(p) = w.resource::<hearth_game::profile::Profile>() {
            let parts: Vec<String> = p.parts.iter().filter(|(_, ms)| *ms >= 0.05).map(|(n, ms)| format!("{n} {ms:.2}")).collect();
            let card: f32 = p.parts.iter().filter(|(n, _)| n.starts_with("graphics card:")).map(|(_, ms)| ms).sum();
            println!("IH-PARTS triangles {} | draw calls {} | window {} | graphics card in all {card:.1} | {}", p.triangles, p.draw_calls, p.present, parts.join(" | "));
        }
        s.last_report = now;
        s.frames_since = 0;
    }
    if let Some(b) = s.bench.as_mut() {
        if frame > b.warmup && !b.done {
            b.times.push(dt * 1000.0);
            if b.times.len() as u64 >= b.frames {
                b.done = true;
                let mut sorted = b.times.clone();
                sorted.sort_by(|x, y| x.total_cmp(y));
                let mean = sorted.iter().sum::<f32>() / sorted.len() as f32;
                let worst1 = sorted[(sorted.len() as f32 * 0.99) as usize..].iter().sum::<f32>() / (sorted.len() - (sorted.len() as f32 * 0.99) as usize).max(1) as f32;
                println!("IH-BENCH fps={:.1} low1pct={:.1} mean_ms={:.2} worst_ms={:.2} frames={}", 1000.0 / mean, 1000.0 / worst1, mean, sorted.last().copied().unwrap_or(0.0), sorted.len());
                let _ = std::fs::create_dir_all(&s.shots);
                let shot = s.shots.join(format!("bench-{}.png", std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH).map(|d| d.as_secs()).unwrap_or(0)));
                println!("IH-SHOT {}", shot.display());
                w.insert_resource(hearth_game::automation::ScreenshotRequest(Some(shot)));
                b.quit_at = Some(frame + 3);
            }
        }
        if b.quit_at.is_some_and(|q| frame >= q) {
            let mut p = hearth_game::playtest::Playtest::new(Path::new("bench"));
            p.quit = true;
            w.insert_resource(p);
        }
    }
    w.insert_resource(s);
}
