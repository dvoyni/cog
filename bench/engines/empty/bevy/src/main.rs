//! The empty game in Bevy: one sprite, read from sprite.png, in the middle of the window.
use bevy::{asset::AssetMetaCheck, prelude::*};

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
                    primary_window: Some(Window { resolution: (1920, 1080).into(), ..default() }),
                    ..default()
                }),
        )
        .add_systems(Startup, |mut commands: Commands, assets: Res<AssetServer>| {
            commands.spawn(Camera2d);
            commands.spawn(Sprite { custom_size: Some(Vec2::splat(64.0)), ..Sprite::from_image(assets.load("sprite.png")) });
        })
        .run();
}
