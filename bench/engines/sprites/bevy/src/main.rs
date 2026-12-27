//! Sprites in Bevy: an entity for each, with Bevy's Sprite and Transform and the game's Motion, moved by one system.
use bevy::{asset::AssetMetaCheck, prelude::*, window::{PresentMode, WindowResolution}, winit::WinitSettings};

mod clock;
use clock::Clock;

const WIDTH: f32 = 1920.0;
const HEIGHT: f32 = 1080.0;
const STEP: f32 = 1.0 / 60.0;

#[derive(Component)]
struct Motion {
    velocity: Vec2,
    angle: f32,
    spin: f32,
}

#[derive(Resource)]
struct Sheet {
    image: Handle<Image>,
    layout: Handle<TextureAtlasLayout>,
}

#[derive(Resource)]
struct Random(u64);

impl Random {
    fn next(&mut self) -> f32 {
        self.0 = self.0 * 16807 % 2147483647;
        (self.0 as f64 / 2147483647.0) as f32
    }
}

// Unless the game calls Bevy's constructors itself, the linker has every call from the page run them all again
// (docs.rs/inventory, WebAssembly and constructors).
#[cfg(target_arch = "wasm32")]
unsafe extern "C" {
    fn __wasm_call_ctors();
}

fn main() {
    #[cfg(target_arch = "wasm32")]
    unsafe {
        __wasm_call_ctors();
    }
    App::new()
        .add_plugins(
            DefaultPlugins
                .set(AssetPlugin { file_path: ".".into(), meta_check: AssetMetaCheck::Never, ..default() })
                .set(WindowPlugin {
                    primary_window: Some(Window {
                        title: "sprites".into(),
                        // Real pixels, whatever the display's scale.
                        resolution: WindowResolution::new(1920, 1080).with_scale_factor_override(1.0),
                        present_mode: PresentMode::AutoNoVsync,
                        ..default()
                    }),
                    ..default()
                }),
        )
        .insert_resource(WinitSettings::continuous())
        .insert_resource(ClearColor(Color::BLACK))
        .insert_resource(Random(1))
        .init_resource::<Clock>()
        .init_resource::<Sprites>()
        .add_systems(Startup, setup)
        .add_systems(Update, (resize, step).chain())
        .run();
}

fn setup(mut commands: Commands, assets: Res<AssetServer>, mut layouts: ResMut<Assets<TextureAtlasLayout>>) {
    commands.spawn(Camera2d);
    let layout = TextureAtlasLayout::from_grid(UVec2::splat(16), 4, 4, Some(UVec2::splat(240)), None);
    commands.insert_resource(Sheet { image: assets.load("sprites.png"), layout: layouts.add(layout) });
}

/// Every sprite's entity, in the order they were made.
#[derive(Resource, Default)]
struct Sprites(Vec<Entity>);

fn resize(
    mut commands: Commands, time: Res<Time<Real>>, sheet: Res<Sheet>, mut clock: ResMut<Clock>,
    mut sprites: ResMut<Sprites>, mut random: ResMut<Random>, mut exit: MessageWriter<AppExit>,
) {
    let Some(wanted) = clock.frame(time.elapsed_secs_f64()) else { return };
    if wanted == 0 {
        exit.write(AppExit::Success);
        return;
    }
    while sprites.0.len() > wanted {
        commands.entity(sprites.0.pop().unwrap()).despawn();
    }
    for i in sprites.0.len()..wanted {
        let at = Vec3::new(random.next() * WIDTH - WIDTH / 2.0, random.next() * HEIGHT - HEIGHT / 2.0, 0.0);
        let velocity = Vec2::new(random.next() * 400.0 - 200.0, random.next() * 400.0 - 200.0);
        let angle = random.next() * std::f32::consts::TAU;
        let spin = random.next() * 6.0 - 3.0;
        let scale = 0.5 + random.next();
        let color = Color::srgb(0.4 + 0.6 * random.next(), 0.4 + 0.6 * random.next(), 0.4 + 0.6 * random.next());
        let mut sprite =
            Sprite::from_atlas_image(sheet.image.clone(), TextureAtlas { layout: sheet.layout.clone(), index: i % 16 });
        sprite.color = color;
        let transform =
            Transform { translation: at, rotation: Quat::from_rotation_z(angle), scale: Vec3::new(scale, scale, 1.0) };
        sprites.0.push(commands.spawn((sprite, transform, Motion { velocity, angle, spin })).id());
    }
}

fn step(mut sprites: Query<(&mut Transform, &mut Motion)>) {
    for (mut at, mut motion) in &mut sprites {
        at.translation += (motion.velocity * STEP).extend(0.0);
        let p = at.translation;
        if p.x < -WIDTH / 2.0 && motion.velocity.x < 0.0 || p.x > WIDTH / 2.0 && motion.velocity.x > 0.0 {
            motion.velocity.x = -motion.velocity.x;
        }
        if p.y < -HEIGHT / 2.0 && motion.velocity.y < 0.0 || p.y > HEIGHT / 2.0 && motion.velocity.y > 0.0 {
            motion.velocity.y = -motion.velocity.y;
        }
        motion.angle += motion.spin * STEP;
        at.rotation = Quat::from_rotation_z(motion.angle);
    }
}
