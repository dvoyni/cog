//! Text in Bevy: a Text2d for each paragraph, under the page's entity.
use bevy::{
    asset::AssetMetaCheck, prelude::*, sprite::Anchor, text::{LineHeight, TextBounds}, window::{PresentMode, WindowResolution},
    winit::WinitSettings,
};

mod clock;
mod paragraph;
use clock::Clock;
use paragraph::{LENGTH, Random, make_paragraph, page_offset};

const WIDTH: f32 = 1920.0;
const HEIGHT: f32 = 1080.0;

#[derive(Component)]
struct Page;

#[derive(Resource)]
struct FontFile(Handle<Font>);

/// Every paragraph's entity, in the order they were made, and the frames since the load began.
#[derive(Resource, Default)]
struct Paragraphs {
    entities: Vec<Entity>,
    shown: usize,
    is_still: bool,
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
                        title: "text".into(),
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
        .init_resource::<Random>()
        .init_resource::<Clock>()
        .init_resource::<Paragraphs>()
        .add_systems(Startup, setup)
        .add_systems(Update, (resize, step).chain())
        .run();
}

fn setup(mut commands: Commands, assets: Res<AssetServer>) {
    commands.spawn(Camera2d);
    commands.spawn((Page, Transform::from_xyz(-WIDTH / 2.0, HEIGHT / 2.0, 0.0), Visibility::default()));
    commands.insert_resource(FontFile(assets.load("font.ttf")));
}

fn resize(
    mut commands: Commands, time: Res<Time<Real>>, font: Res<FontFile>, page: Single<Entity, With<Page>>,
    mut clock: ResMut<Clock>, mut paragraphs: ResMut<Paragraphs>, mut random: ResMut<Random>,
    mut exit: MessageWriter<AppExit>,
) {
    let Some(wanted) = clock.frame(time.elapsed_secs_f64()) else { return };
    if wanted == 0 {
        exit.write(AppExit::Success);
        return;
    }
    (paragraphs.is_still, paragraphs.shown) = (wanted % LENGTH != 0, 0);
    let wanted = wanted / LENGTH;
    while paragraphs.entities.len() > wanted {
        commands.entity(paragraphs.entities.pop().unwrap()).despawn();
    }
    for i in paragraphs.entities.len()..wanted {
        let p = make_paragraph(i, &mut random);
        let entity = commands
            .spawn((
                Text2d::new(p.text),
                TextFont { font: font.0.clone().into(), font_size: FontSize::Px(15.0), ..default() },
                LineHeight::Px(19.0),
                TextColor(p.color),
                TextBounds::new_horizontal(472.0),
                Anchor::TOP_LEFT,
                Transform::from_xyz(p.at.x, -p.at.y, 0.0),
                ChildOf(*page),
            ))
            .id();
        paragraphs.entities.push(entity);
    }
}

fn step(mut paragraphs: ResMut<Paragraphs>, mut texts: Query<&mut Text2d>, mut page: Single<&mut Transform, With<Page>>) {
    paragraphs.shown += 1;
    if paragraphs.is_still {
        page.translation.y = HEIGHT / 2.0 + page_offset(paragraphs.shown);
        return;
    }
    let number = format!("{:06}", paragraphs.shown);
    for mut text in &mut texts {
        text.0.replace_range(30..36, &number);
    }
}
