//! The bloom as a plugin of the game's, after Bevy's example of a custom post-processing pass: a system of the render
//! world's, after the camera's own passes, which draws four more, the first three into textures of half the size.
use bevy::{
    core_pipeline::{schedule::Core2d, Core2dSystems, FullscreenShader},
    prelude::*,
    render::{
        render_resource::{
            binding_types::{sampler, texture_2d},
            *,
        },
        renderer::{RenderContext, RenderDevice, ViewQuery},
        view::ViewTarget,
        Render, RenderApp, RenderStartup, RenderSystems,
    },
};

const FORMAT: TextureFormat = TextureFormat::Rgba8UnormSrgb;

pub struct BloomPlugin;

impl Plugin for BloomPlugin {
    fn build(&self, app: &mut App) {
        let Some(render_app) = app.get_sub_app_mut(RenderApp) else { return };
        render_app
            .add_systems(RenderStartup, init_bloom)
            .add_systems(Render, prepare_bind_groups.in_set(RenderSystems::PrepareBindGroups))
            .add_systems(Core2d, draw_bloom.in_set(Core2dSystems::PostProcess));
    }
}

#[derive(Resource)]
struct Bloom {
    layout: BindGroupLayoutDescriptor,
    sampler: Sampler,
    halves: [TextureView; 2],
    threshold: CachedRenderPipelineId,
    across: CachedRenderPipelineId,
    down: CachedRenderPipelineId,
    add: CachedRenderPipelineId,
}

fn init_bloom(
    mut commands: Commands, device: Res<RenderDevice>, assets: Res<AssetServer>, fullscreen: Res<FullscreenShader>,
    pipelines: Res<PipelineCache>,
) {
    let color = || texture_2d(TextureSampleType::Float { filterable: true });
    let layout = BindGroupLayoutDescriptor::new(
        "bloom",
        &BindGroupLayoutEntries::sequential(
            ShaderStages::FRAGMENT,
            (color(), sampler(SamplerBindingType::Filtering), color()),
        ),
    );
    let shader: Handle<Shader> = assets.load("bloom.wesl");
    let queue = |entry: &'static str| {
        pipelines.queue_render_pipeline(RenderPipelineDescriptor {
            label: Some(entry.into()),
            layout: vec![layout.clone()],
            vertex: fullscreen.to_vertex_state(),
            fragment: Some(FragmentState {
                shader: shader.clone(),
                entry_point: Some(entry.into()),
                targets: vec![Some(ColorTargetState { format: FORMAT, blend: None, write_mask: ColorWrites::ALL })],
                ..default()
            }),
            ..default()
        })
    };
    let half = || {
        let texture = device.create_texture(&TextureDescriptor {
            label: Some("bloom"),
            size: Extent3d { width: 960, height: 540, depth_or_array_layers: 1 },
            mip_level_count: 1,
            sample_count: 1,
            dimension: TextureDimension::D2,
            format: FORMAT,
            usage: TextureUsages::RENDER_ATTACHMENT | TextureUsages::TEXTURE_BINDING,
            view_formats: &[],
        });
        texture.create_view(&TextureViewDescriptor::default())
    };
    let bloom = Bloom {
        sampler: device.create_sampler(&SamplerDescriptor {
            mag_filter: FilterMode::Linear,
            min_filter: FilterMode::Linear,
            ..default()
        }),
        halves: [half(), half()],
        threshold: queue("threshold"),
        across: queue("across"),
        down: queue("down"),
        add: queue("add"),
        layout: layout.clone(),
    };
    commands.insert_resource(bloom);
}

/// The passes' bind groups for one of the camera's two textures, whichever the scene was drawn into.
struct SceneGroups {
    scene: TextureViewId,
    threshold: BindGroup,
    add: BindGroup,
}

#[derive(Component)]
struct BloomGroups {
    scenes: [SceneGroups; 2],
    across: BindGroup,
    down: BindGroup,
}

fn prepare_bind_groups(
    mut commands: Commands, views: Query<(Entity, &ViewTarget, Option<&BloomGroups>)>, bloom: Option<Res<Bloom>>,
    pipelines: Res<PipelineCache>, device: Res<RenderDevice>,
) {
    let Some(bloom) = bloom else { return };
    let group = |source: &TextureView, blurred: &TextureView| {
        device.create_bind_group(
            "bloom",
            &pipelines.get_bind_group_layout(&bloom.layout),
            &BindGroupEntries::sequential((source, &bloom.sampler, blurred)),
        )
    };
    let [first, second] = &bloom.halves;
    for (entity, target, groups) in &views {
        let scenes = [target.main_texture_view(), target.main_texture_other_view()];
        if groups.is_some_and(|groups| scenes.iter().all(|s| groups.scenes.iter().any(|g| g.scene == s.id()))) {
            continue;
        }
        commands.entity(entity).insert(BloomGroups {
            scenes: scenes.map(|s| SceneGroups { scene: s.id(), threshold: group(s, s), add: group(s, first) }),
            across: group(first, first),
            down: group(second, second),
        });
    }
}

fn draw_bloom(
    view: ViewQuery<(&ViewTarget, &BloomGroups)>, bloom: Option<Res<Bloom>>, pipelines: Res<PipelineCache>,
    mut ctx: RenderContext,
) {
    let Some(bloom) = bloom else { return };
    let ready = |id| pipelines.get_render_pipeline(id);
    let (Some(threshold), Some(across), Some(down), Some(add)) =
        (ready(bloom.threshold), ready(bloom.across), ready(bloom.down), ready(bloom.add))
    else {
        return;
    };
    let (target, groups) = view.into_inner();
    let post = target.post_process_write();
    let Some(scene) = groups.scenes.iter().find(|g| g.scene == post.source.id()) else { return };
    let [first, second] = &bloom.halves;
    for (into, pipeline, group) in [
        (first, threshold, &scene.threshold),
        (second, across, &groups.across),
        (first, down, &groups.down),
        (post.destination, add, &scene.add),
    ] {
        let mut pass = ctx.command_encoder().begin_render_pass(&RenderPassDescriptor {
            label: Some("bloom"),
            color_attachments: &[Some(RenderPassColorAttachment {
                view: into,
                depth_slice: None,
                resolve_target: None,
                ops: Operations::default(),
            })],
            depth_stencil_attachment: None,
            timestamp_writes: None,
            occlusion_query_set: None,
            multiview_mask: None,
        });
        pass.set_pipeline(pipeline);
        pass.set_bind_group(0, group, &[]);
        pass.draw(0..3, 0..1);
    }
}
