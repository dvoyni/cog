//! The small game in Bevy: a TilemapChunk for each layer, an entity for each person and each particle with Bevy's
//! Sprite, drawn in order by their z, the sparks' with a SpriteMaterial, which adds, and a HUD of Bevy's UI.
use bevy::{
    asset::AssetMetaCheck,
    image::{ImageArrayLayout, ImageLoaderSettings},
    mesh::MeshVertexBufferLayoutRef,
    prelude::*,
    render::render_resource::{
        AsBindGroup, BlendComponent, BlendFactor, BlendOperation, BlendState, RenderPipelineDescriptor,
        SpecializedMeshPipelineError,
    },
    sprite_render::{AlphaMode2d, Material2dKey, Material2dPipeline, TileData, TilemapChunk, TilemapChunkTileData},
    window::{PresentMode, WindowResolution},
    winit::WinitSettings,
};

mod clock;
mod rules;
use clock::Clock;
use rules::*;

/// A spark's light, by its alpha, on top of what is there, whose own alpha stays.
const ADD: BlendState = BlendState {
    color: BlendComponent {
        src_factor: BlendFactor::SrcAlpha,
        dst_factor: BlendFactor::One,
        operation: BlendOperation::Add,
    },
    alpha: BlendComponent {
        src_factor: BlendFactor::Zero,
        dst_factor: BlendFactor::One,
        operation: BlendOperation::Add,
    },
};

#[derive(AsBindGroup, Asset, Reflect, Clone)]
struct AddingMaterial {}

impl MaterialExtension2d for AddingMaterial {
    fn alpha_mode(&self) -> Option<AlphaMode2d> {
        Some(AlphaMode2d::Blend)
    }

    fn specialize(
        _: &Material2dPipeline, descriptor: &mut RenderPipelineDescriptor, _: &MeshVertexBufferLayoutRef,
        _: Material2dKey<Self>,
    ) -> Result<(), SpecializedMeshPipelineError> {
        descriptor.fragment.as_mut().unwrap().targets[0].as_mut().unwrap().blend = Some(ADD);
        Ok(())
    }
}

/// What people and particles share.
#[derive(Resource)]
struct Look {
    people: [Handle<Image>; 4],
    frames: Handle<TextureAtlasLayout>,
    particles: Handle<Image>,
    adding: Handle<AddingMaterial>,
}

/// Whose particle it is, and which of its two kinds.
#[derive(Component)]
struct Emitted {
    person: Entity,
    is_spark: bool,
}

/// Every person's entity and its particles', in the order they were made.
#[derive(Resource, Default)]
struct People(Vec<(Entity, Vec<Entity>)>);

/// The frames shown.
#[derive(Resource, Default)]
struct Shown(usize);

#[derive(Component)]
struct Fill(usize);

#[derive(Component)]
struct Label(usize);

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
    let mut random = Random(1);
    App::new()
        .add_plugins(
            DefaultPlugins
                .set(AssetPlugin { file_path: ".".into(), meta_check: AssetMetaCheck::Never, ..default() })
                .set(WindowPlugin {
                    primary_window: Some(Window {
                        title: "game".into(),
                        // Real pixels, whatever the display's scale.
                        resolution: WindowResolution::new(1920, 1080).with_scale_factor_override(1.0),
                        present_mode: PresentMode::AutoNoVsync,
                        ..default()
                    }),
                    ..default()
                }),
        )
        .add_plugins(SpriteMaterialPlugin::<AddingMaterial>::default())
        .insert_resource(WinitSettings::continuous())
        .insert_resource(ClearColor(Color::BLACK))
        .insert_resource(Map::new(&mut random))
        .insert_resource(random)
        .insert_resource(ParticleRandom(1))
        .init_resource::<Clock>()
        .init_resource::<People>()
        .init_resource::<Shown>()
        .add_systems(Startup, (setup, add_hud))
        .add_systems(Update, (resize, step_people, step_particles, step_hud).chain())
        .run();
}

/// Where a thing of the map is in Bevy's world, whose y goes up, by how low its person stands and its place among them.
fn place(at: Vec2, feet: f32, part: f32) -> Vec3 {
    Vec3::new(at.x, -at.y, feet * 0.25 + part * 0.001)
}

fn setup(
    mut commands: Commands, assets: Res<AssetServer>, map: Res<Map>, mut layouts: ResMut<Assets<TextureAtlasLayout>>,
    mut materials: ResMut<Assets<AddingMaterial>>,
) {
    commands.spawn(Camera2d);
    let tileset = assets
        .load_builder()
        .with_settings(|settings: &mut ImageLoaderSettings| {
            settings.array_layout = Some(ImageArrayLayout::RowHeight { pixels: TILE as u32 });
        })
        .load("tiles.png");
    let chunk_size = UVec2::new(COLUMNS as u32, ROWS as u32);
    let size = Vec2::new((COLUMNS * TILE) as f32, (ROWS * TILE) as f32);
    for (layer, tiles) in [&map.ground, &map.above].into_iter().enumerate() {
        let tiles = tiles.iter().map(|tile| Some(TileData::from_tileset_index(*tile))).collect();
        commands.spawn((
            TilemapChunk {
                chunk_size,
                tile_display_size: UVec2::splat(TILE as u32),
                tileset: tileset.clone(),
                alpha_mode: AlphaMode2d::Blend,
            },
            TilemapChunkTileData::from_y_down_tiles(chunk_size, tiles),
            Transform::from_xyz(size.x / 2.0, -size.y / 2.0, layer as f32 - 2.0),
        ));
    }
    commands.insert_resource(Look {
        people: std::array::from_fn(|i| assets.load(format!("people{i}.png"))),
        frames: layouts.add(TextureAtlasLayout::from_grid(UVec2::splat(32), 8, 4, None, None)),
        particles: assets.load("particles.png"),
        adding: materials.add(AddingMaterial {}),
    });
}

fn add_hud(mut commands: Commands, assets: Res<AssetServer>) {
    let image = assets.load("hud.png");
    let add_box = |commands: &mut Commands, at: Vec2, part: Rect, color: Color| {
        let node = Node {
            position_type: PositionType::Absolute,
            left: px(at.x),
            top: px(at.y),
            width: px(part.width()),
            height: px(part.height()),
            ..default()
        };
        commands.spawn((node, ImageNode { image: image.clone(), rect: Some(part), color, ..default() })).id()
    };
    let colors = [Color::srgb_u8(214, 64, 64), Color::srgb_u8(70, 120, 224), Color::srgb_u8(224, 178, 64)];
    for (i, color) in colors.into_iter().enumerate() {
        let at = Vec2::new(16.0, 16.0 + i as f32 * 28.0);
        add_box(&mut commands, at, Rect::new(0.0, 0.0, 256.0, 20.0), Color::WHITE);
        let fill = add_box(&mut commands, at, Rect::new(0.0, 24.0, 256.0, 44.0), color);
        commands.entity(fill).insert(Fill(i));
    }
    for i in 0..40 {
        let at = Vec2::new((702 + i % 10 * 52) as f32, (860 + i / 10 * 52) as f32);
        add_box(&mut commands, at, Rect::new(0.0, 48.0, 48.0, 96.0), Color::WHITE);
        let x = (i % 8 * 32) as f32;
        add_box(&mut commands, at + 8.0, Rect::new(x, 96.0, x + 32.0, 128.0), Color::WHITE);
    }
    let font: Handle<Font> = assets.load("font.ttf");
    for i in 0..LABELS {
        let at = place_label(i);
        commands.spawn((
            Label(i),
            Text::new(write_label(i, 0, 0)),
            TextFont { font: font.clone().into(), font_size: FontSize::Px(15.0), ..default() },
            TextColor(Color::srgb_u8(238, 232, 213)),
            Node { position_type: PositionType::Absolute, left: px(at.x), top: px(at.y), ..default() },
        ));
    }
}

fn resize(
    mut commands: Commands, time: Res<Time<Real>>, look: Res<Look>, map: Res<Map>, mut clock: ResMut<Clock>,
    mut people: ResMut<People>, mut random: ResMut<Random>, mut particle_random: ResMut<ParticleRandom>,
    mut labels: Query<(&Label, &mut Text)>, mut exit: MessageWriter<AppExit>,
) {
    let Some(wanted) = clock.frame(time.elapsed_secs_f64()) else { return };
    if wanted == 0 {
        exit.write(AppExit::Success);
        return;
    }
    while people.0.len() > wanted {
        let (person, particles) = people.0.pop().unwrap();
        commands.entity(person).despawn();
        for particle in particles {
            commands.entity(particle).despawn();
        }
    }
    for i in people.0.len()..wanted {
        let person = Person::new(&map, &mut random);
        let at = person.at;
        let atlas = TextureAtlas { layout: look.frames.clone(), index: person.frame() };
        let sprite = Sprite { image: look.people[i % 4].clone(), texture_atlas: Some(atlas), ..default() };
        let person = commands.spawn((person, sprite, Transform::from_translation(place(at, at.y, 1.0)))).id();
        let mut particles = vec![];
        for j in 0..40 {
            let is_spark = j >= 20;
            let age = (j % 20) as f32 / 20.0;
            let make = if is_spark { Particle::spark } else { Particle::puff };
            let particle = make(at, age, &mut particle_random);
            let x = if is_spark { 16.0 } else { 0.0 };
            // Added as linear light, a spark's tint this much brighter looks as the others' 255, 153, 51.
            let color = if is_spark { Color::srgb_u8(255, 235, 92) } else { Color::srgb_u8(204, 204, 217) };
            let rect = Some(Rect::new(x, 0.0, x + 16.0, 16.0));
            let sprite = Sprite { image: look.particles.clone(), rect, color, ..default() };
            let transform = Transform::from_translation(place(particle.at, at.y, if is_spark { 2.0 } else { 0.0 }));
            let mut entity = commands.spawn((particle, Emitted { person, is_spark }, sprite, transform));
            if is_spark {
                entity.insert(SpriteMaterial(look.adding.clone()));
            }
            particles.push(entity.id());
        }
        people.0.push((person, particles));
    }
    for (label, mut text) in &mut labels {
        if label.0 == 6 {
            text.0 = write_label(6, 0, wanted);
        }
    }
}

fn step_people(map: Res<Map>, mut people: Query<(&mut Person, &mut Transform, &mut Sprite)>) {
    for (mut person, mut transform, mut sprite) in &mut people {
        person.step(&map);
        transform.translation = place(person.at, person.at.y, 1.0);
        sprite.texture_atlas.as_mut().unwrap().index = person.frame();
    }
}

fn step_particles(
    people: Query<&Person>, mut particles: Query<(&mut Particle, &Emitted, &mut Transform, &mut Sprite)>,
    mut random: ResMut<ParticleRandom>,
) {
    for (mut particle, from, mut transform, mut sprite) in &mut particles {
        let Ok(person) = people.get(from.person) else { continue };
        particle.step(person.at, from.is_spark, &mut random);
        let left = 1.0 - particle.age;
        if from.is_spark {
            transform.translation = place(particle.at, person.at.y, 2.0);
            transform.scale = Vec3::splat(0.5);
            sprite.color.set_alpha(left);
        } else {
            transform.translation = place(particle.at, person.at.y, 0.0);
            transform.scale = Vec3::splat(1.0 + particle.age);
            sprite.color.set_alpha(0.6 * left);
        }
    }
}

fn step_hud(
    mut shown: ResMut<Shown>, mut camera: Single<&mut Transform, With<Camera2d>>,
    mut fills: Query<(&Fill, &mut Node, &mut ImageNode)>, mut labels: Query<(&Label, &mut Text)>,
) {
    shown.0 += 1;
    let at = camera_at(shown.0);
    camera.translation = Vec3::new(at.x + 960.0, -at.y - 540.0, camera.translation.z);
    for (fill, mut node, mut image) in &mut fills {
        let width = 256.0 * bar_level(fill.0, shown.0);
        node.width = px(width);
        image.rect = Some(Rect::new(0.0, 24.0, width, 44.0));
    }
    for (label, mut text) in &mut labels {
        if label.0 < CHANGING_LABELS {
            let written = write_label(label.0, shown.0, 0);
            if text.0 != written {
                text.0 = written;
            }
        }
    }
}
