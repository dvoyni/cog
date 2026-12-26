//! Effects in Bevy by its fast way: an entity for each glow, all with one mesh and one Material2d, which adds and draws
//! them as instances of one another; each one's MeshTag is its place in the material's storage buffer, which holds its
//! tint, under a plugin for the bloom. WebGL2 has no storage buffers.
use bevy::{
    asset::AssetMetaCheck, mesh::{MeshTag, MeshVertexBufferLayoutRef}, prelude::*,
    render::{
        render_resource::{
            AsBindGroup, BlendComponent, BlendFactor, BlendOperation, BlendState, RenderPipelineDescriptor,
            SpecializedMeshPipelineError,
        },
        storage::ShaderBuffer,
    },
    shader::ShaderRef,
    sprite_render::{AlphaMode2d, Material2d, Material2dKey, Material2dPipeline, Material2dPlugin},
    window::{PresentMode, WindowResolution}, winit::WinitSettings,
};

mod bloom;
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

/// A glow's light, by its alpha, on top of what is there, whose own alpha stays.
const ADD: BlendState = BlendState {
    color: BlendComponent { src_factor: BlendFactor::SrcAlpha, dst_factor: BlendFactor::One, operation: BlendOperation::Add },
    alpha: BlendComponent { src_factor: BlendFactor::Zero, dst_factor: BlendFactor::One, operation: BlendOperation::Add },
};

#[derive(AsBindGroup, Asset, TypePath, Clone)]
struct AddingMaterial {
    #[texture(0)]
    #[sampler(1)]
    image: Handle<Image>,
    #[storage(2, read_only)]
    sprites: Handle<ShaderBuffer>,
}

impl Material2d for AddingMaterial {
    fn fragment_shader() -> ShaderRef {
        "adding.wesl".into()
    }

    fn alpha_mode(&self) -> AlphaMode2d {
        AlphaMode2d::Blend
    }

    fn specialize(
        _: &Material2dPipeline, descriptor: &mut RenderPipelineDescriptor, _: &MeshVertexBufferLayoutRef,
        _: Material2dKey<Self>,
    ) -> Result<(), SpecializedMeshPipelineError> {
        descriptor.fragment.as_mut().unwrap().targets[0].as_mut().unwrap().blend = Some(ADD);
        Ok(())
    }
}

/// Each glow's tint, and what all share.
#[derive(Resource)]
struct Looks {
    each: Vec<[f32; 4]>,
    buffer: Handle<ShaderBuffer>,
    mesh: Handle<Mesh>,
    material: Handle<AddingMaterial>,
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
                        title: "effects".into(),
                        // Real pixels, whatever the display's scale.
                        resolution: WindowResolution::new(1920, 1080).with_scale_factor_override(1.0),
                        present_mode: PresentMode::AutoNoVsync,
                        ..default()
                    }),
                    ..default()
                }),
        )
        .add_plugins((Material2dPlugin::<AddingMaterial>::default(), bloom::BloomPlugin))
        .insert_resource(WinitSettings::continuous())
        .insert_resource(ClearColor(Color::BLACK))
        .insert_resource(Random(1))
        .init_resource::<Clock>()
        .init_resource::<Sprites>()
        .add_systems(Startup, setup)
        .add_systems(Update, (resize, step).chain())
        .run();
}

fn setup(
    mut commands: Commands, assets: Res<AssetServer>, mut meshes: ResMut<Assets<Mesh>>,
    mut buffers: ResMut<Assets<ShaderBuffer>>, mut materials: ResMut<Assets<AddingMaterial>>,
) {
    commands.spawn(Camera2d);
    let buffer = buffers.add(ShaderBuffer::from(vec![[0.0f32; 4]]));
    let material = materials.add(AddingMaterial { image: assets.load("glow.png"), sprites: buffer.clone() });
    commands.insert_resource(Looks { each: vec![], buffer, mesh: meshes.add(Rectangle::new(256.0, 256.0)), material });
}

/// Every sprite's entity, in the order they were made.
#[derive(Resource, Default)]
struct Sprites(Vec<Entity>);

fn resize(
    mut commands: Commands, time: Res<Time<Real>>, mut looks: ResMut<Looks>, mut clock: ResMut<Clock>,
    mut sprites: ResMut<Sprites>, mut random: ResMut<Random>,
    mut buffers: ResMut<Assets<ShaderBuffer>>, mut exit: MessageWriter<AppExit>,
) {
    let Some(wanted) = clock.frame(time.elapsed_secs_f64()) else { return };
    if wanted == 0 {
        exit.write(AppExit::Success);
        return;
    }
    while sprites.0.len() > wanted {
        commands.entity(sprites.0.pop().unwrap()).despawn();
    }
    looks.each.truncate(wanted);
    for i in sprites.0.len()..wanted {
        let at = Vec3::new(random.next() * WIDTH - WIDTH / 2.0, random.next() * HEIGHT - HEIGHT / 2.0, 0.0);
        let velocity = Vec2::new(random.next() * 400.0 - 200.0, random.next() * 400.0 - 200.0);
        let angle = random.next() * std::f32::consts::TAU;
        let spin = random.next() * 6.0 - 3.0;
        let scale = 0.5 + random.next();
        // Added as linear light, a tint this much brighter looks as the others' of 40 of 255.
        let mut channel = || 100.0 / 255.0 * random.next();
        looks.each.push(Color::srgb(channel(), channel(), channel()).to_linear().to_f32_array());
        let look = (Mesh2d(looks.mesh.clone()), MeshMaterial2d(looks.material.clone()), MeshTag::new(i as u32));
        let transform =
            Transform { translation: at, rotation: Quat::from_rotation_z(angle), scale: Vec3::new(scale, scale, 1.0) };
        sprites.0.push(commands.spawn((look, transform, Motion { velocity, angle, spin })).id());
    }
    let mut buffer = buffers.get_mut(&looks.buffer).unwrap();
    buffer.clear();
    buffer.extend(looks.each.iter().copied());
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
