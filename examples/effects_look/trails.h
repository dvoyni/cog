// PROTOTYPE, throwaway: the trails themselves. The places a thing was at are kept with their times; each frame they are
// made into points, smoothed, in one buffer for all trails, and the vertex shader widens them, to the camera or as the
// thing stood. main.c has the scene and what is asked.

enum { MOST_SAMPLES = 128, MOST_POINTS = 1 << 18, MOST_TRAILS = 2200, STRIP_KINDS = 6 };
enum { TO_CAMERA, AS_THING };                          // facing
enum { LINE, STREAKS, SMOKE, CHEVRONS, FLAT };         // images
enum { STRETCHED, WITH_HEAD, AS_LAID };                // the image along it
enum { BY_BUFFER, BY_MESHES, BY_ONE_MESH };            // how many are drawn

typedef struct sample { v3 p, half, v, w; float time, way; uint32_t piece; } sample;
typedef struct look {
    float seconds, width, end_width, least, jump, cover, repeat;   // cover: 0 adds light, 1 hides what is behind
    float head[4], tail[4]; int facing, image, along; bool is_smoothed, is_widened, is_parted, is_rounded, fades_end_on, is_drawn_in, outlives;
} look;
typedef struct trail {
    sample *samples; uint32_t count, most, piece; float way; bool is_used, has_thing; look look;
    cog_world world; cog_entity entity; uint32_t layers; int32_t order; int strip; cog_mesh own;
} trail;
typedef struct gpu_point { v3 p; float s; v3 half; float way; } gpu_point;       // a negative way begins a piece
typedef struct gpu_trail { uint32_t first, count, facing, image; float width, end_width, repeat, length; uint32_t along, is_widened, fades_end_on, is_rounded; float head[4], tail[4], cover[4]; } gpu_trail;
static_assert(sizeof(gpu_trail) == 96);

static gpu_point points[MOST_POINTS]; static uint32_t point_count, most_points_seen;
static trail trails[MOST_TRAILS]; static uint32_t trail_end;
static cog_gfx_buffer point_buffer; static cog_component trail_component; static cog_material trail_material, trail_mesh_material; static cog_mesh strips[STRIP_KINDS];
static cog_mesh one_mesh;

static const char trail_wgsl[] =
"#include cog:wgsl/scene\n"
"struct Trail { first: u32, count: u32, facing: u32, image: u32, width: f32, end_width: f32, repeat: f32, length: f32, along: u32, is_widened: u32, fades_end_on: u32, is_rounded: u32, head: vec4f, tail: vec4f, cover: vec4f }\n"
"struct Point { p: vec3f, s: f32, half: vec3f, way: f32 }\n"
"@group(0) @binding(2) var<storage> instances: array<Trail>;\n"
"@group(1) @binding(0) var<storage> points: array<Point>;\n"
"struct F { @builtin(position) position: vec4f, @location(0) uvw: vec3f, @location(1) s: f32, @location(4) cap: f32, @location(5) seen: f32, @location(2) @interpolate(flat) image: u32, @location(3) @interpolate(flat) slot: u32 }\n"
"fn to_viewer(p: vec3f) -> vec3f { if scene.projection[3][3] == 1.0 { return normalize(vec3f(scene.view[0][2], scene.view[1][2], scene.view[2][2])); } return normalize(scene.camera_position - p); }\n"
"fn across(along: vec3f, v: vec3f) -> vec3f { let c = cross(along, v); let l = length(c); return select(vec3f(0.0), c / max(l, 1e-9), l > 1e-6); }\n"
// A corner: x which end of the section, y the side, z the section.
"@vertex fn vs_color(@builtin(instance_index) i: u32, @location(0) corner: vec3f) -> F { var o: F; let slot = cog_slot(i); let t = instances[slot]; let k = u32(corner.z);\n"
" o.position = vec4f(0.0, 0.0, 2.0, 1.0); if k + 1u >= t.count { return o; }\n"
" let b = t.first + k; if points[b + 1u].way < 0.0 { return o; } let at = b + u32(corner.x); let q = points[at]; let way = abs(q.way);\n"
" let w = mix(t.width, t.end_width, q.s); var side: vec3f; o.cap = 1.0; o.seen = 1.0;\n"
" if t.facing == 1u { side = q.half * (w / max(t.width, 1e-6)); } else {\n"
"  let has_before = at > t.first && points[at].way >= 0.0; let has_after = at + 1u < t.first + t.count && points[min(at + 1u, t.first + t.count - 1u)].way >= 0.0; let v = to_viewer(q.p); if t.is_rounded != 0u { o.cap = q.half.x; }\n"
"  var a = vec3f(0.0); var c = vec3f(0.0); if has_before { a = across(q.p - points[at - 1u].p, v); } if has_after { c = across(points[at + 1u].p - q.p, v); }\n"
"  if t.fades_end_on != 0u { let d = select(points[at + 1u].p - q.p, q.p - points[at - 1u].p, has_before); o.seen = smoothstep(0.03, 0.3, length(cross(normalize(d), v))); }\n  if !has_before { a = c; } if !has_after { c = a; } var n = a + c; let l = length(n); if l < 0.05 { n = a; } else { n = n / l; }\n"
"  var wide = 1.0; if t.is_widened != 0u { wide = 1.0 / max(dot(n, a), 0.5); } side = n * w * 0.5 * wide; }\n"
" o.position = scene.projection * scene.view * vec4f(q.p + side * corner.y, 1.0);\n"
// A share of the width goes with its width, so that an image on a trail that narrows is not bent along the diagonal.
" var u = way / max(t.length, 1e-5); if t.repeat > 0.0 { u = way / t.repeat; } let z = max(w, 1e-4); o.uvw = vec3f(u * z, corner.y * z, z); o.s = q.s; o.image = t.image; o.slot = slot; return o; }\n"
"fn h(p: vec2f) -> f32 { var q = vec2u(vec2i(p)) * vec2u(1597334673u, 3812015801u); let m = (q.x ^ q.y) * 1597334673u; return f32(m >> 8u) / 16777216.0; }\n"
"fn n(p: vec2f) -> f32 { let i = floor(p); let f = fract(p); let u = f * f * (3.0 - 2.0 * f); return mix(mix(h(i), h(i + vec2f(1.0, 0.0)), u.x), mix(h(i + vec2f(0.0, 1.0)), h(i + vec2f(1.0, 1.0)), u.x), u.y); }\n"
"@fragment fn fs_color(in: F) -> @location(0) vec4f { let t = instances[in.slot]; let u = in.uvw.x / in.uvw.z; let v = in.uvw.y / in.uvw.z; let s = saturate(in.s); var c = mix(t.head, t.tail, s); var a = c.a; let past = 1.0 - in.cap; let e = min(length(vec2f(v, past)), 1.0); a *= in.seen;\n"
" switch in.image { case 0u: { let core = 1.0 - smoothstep(0.0, 0.35, e); a *= pow(1.0 - e, 1.6); c = vec4f(mix(c.rgb, vec3f(1.0), core * 0.6 * (1.0 - s)), 1.0); }\n"
"  case 1u: { let tip = 0.5 + 0.5 * v; let lines = 0.55 + 0.45 * n(vec2f(tip * 22.0, 3.0)); a *= pow(tip, 1.4) * lines * (1.0 - smoothstep(0.96, 1.0, tip)); c = vec4f(mix(c.rgb, vec3f(1.0), smoothstep(0.82, 0.95, tip) * 0.7 * (1.0 - s)), 1.0); }\n"
"  case 2u: { let f = n(vec2f(u * 4.0, v * 1.5 + 9.0)) * 0.6 + n(vec2f(u * 9.0, v * 4.0)) * 0.4; a *= (1.0 - smoothstep(0.45, 1.0, e + (f - 0.5) * 0.7)) * (0.55 + 0.6 * f); c = vec4f(c.rgb * (0.8 + 0.4 * f), 1.0); }\n"
"  case 3u: { let g = fract(u + e * 0.35); a *= 0.25 + 0.75 * step(g, 0.5); } default: {} }\n"
" a = saturate(a); return vec4f(c.rgb * a, a * t.cover.x); }\n";

// The same as vertices that the processor widened: what a mesh for each trail, or one for all, costs.
static const char trail_mesh_wgsl[] =
"#include cog:wgsl/scene\n@group(0) @binding(2) var<storage> instances: array<vec4f>;\n"
"struct F { @builtin(position) position: vec4f, @location(0) uv: vec2f, @location(1) color: vec4f }\n"
"@vertex fn vs_color(@builtin(instance_index) i: u32, @location(0) p: vec3f, @location(2) uv: vec2f, @location(4) color: vec4f) -> F { return F(scene.projection * scene.view * vec4f(p, 1.0), uv, color); }\n"
"@fragment fn fs_color(in: F) -> @location(0) vec4f { let a = in.color.a * pow(1.0 - abs(in.uv.y), 1.6); return vec4f(in.color.rgb * a, 0.0); }\n";

static void trails_start(void) {
    trail_component = ecs_api->component_register("look.trail", sizeof(gpu_trail));
    point_buffer = gfx_api->buffer_create(NEW, COG_GFX_BUFFER_STORAGE, (cog_bytes){points, sizeof points});
    trail_material = scene_api->material_create(NEW, &(cog_material_desc){.shader = gfx_api->shader_create(NEW, trail_wgsl, nullptr, 0), .blend = COG_GFX_BLEND_PREMULTIPLIED, .cull = COG_GFX_CULL_NONE, .no_depth_write = true, .instance_component = trail_component});
    scene_api->material_set_binding(trail_material, "points", (cog_gfx_bind){.buffer = point_buffer});
    trail_mesh_material = scene_api->material_create(NEW, &(cog_material_desc){.shader = gfx_api->shader_create(NEW, trail_mesh_wgsl, nullptr, 0), .blend = COG_GFX_BLEND_PREMULTIPLIED, .cull = COG_GFX_CULL_NONE, .no_depth_write = true});
    for (int k = 0; k < STRIP_KINDS; k++) {            // 16, 32 ... 512 sections
        const uint32_t n = 16u << k; static v3 v[512 * 4]; static uint32_t x[512 * 6];
        for (uint32_t i = 0; i < n; i++) { for (uint32_t c = 0; c < 4; c++) v[i * 4 + c] = (v3){c >> 1, c & 1 ? 1 : -1, (float)i}; const uint32_t q[6] = {0, 1, 2, 2, 1, 3}; for (int c = 0; c < 6; c++) x[i * 6 + (uint32_t)c] = i * 4 + q[c]; }
        strips[k] = scene_api->mesh_create(NEW, (cog_mesh_layout){{COG_GFX_VERTEX_FLOAT32X3}}, (cog_bytes){v, n * 4 * sizeof *v}, (cog_bytes){x, n * 6 * 4});
    }
}

static trail *trail_make(cog_world world, look l, uint32_t layers, int32_t order, uint32_t most) {
    for (uint32_t i = 0; i < MOST_TRAILS; i++) {
        trail *t = &trails[i]; if (t->is_used) continue;
        sample *kept = t->most >= most ? t->samples : realloc(t->samples, most * sizeof *kept); const uint32_t room = t->most > most ? t->most : most;
        *t = (trail){.samples = kept, .most = room, .is_used = true, .has_thing = true, .look = l, .world = world, .layers = layers, .order = order, .strip = -1};
        if (i >= trail_end) trail_end = i + 1;
        return t;
    }
    return nullptr;
}
static float angle_between(v3 a, v3 b) { const float l = cog_vec3_length(a) * cog_vec3_length(b); return l < 1e-12f ? 0 : acosf(cog_clamp(cog_vec3_dot(a, b) / l, -1, 1)); }

// Where the thing is now; half reaches from its middle to its edge, a blade's tip. The last sample is always the head.
static void trail_feed(trail *t, float now, v3 p, v3 half) {
    sample *s = t->samples; const look *l = &t->look; sample *h = t->count ? &s[t->count - 1] : nullptr; bool is_new = !h;
    if (h && l->jump > 0 && cog_vec3_length(cog_vec3_sub(p, h->p)) > l->jump) t->piece++, is_new = true;
    if (h && !is_new) {
        const sample *k = t->count > 1 && h[-1].piece == t->piece ? h - 1 : nullptr; const v3 tip = add(h->p, h->half);
        if (cog_vec3_length(cog_vec3_sub(add(p, half), tip)) < 1e-5f) { h->time = now; return; }   // it stands: what is behind it ages
        const float from_kept = k ? cog_vec3_length(cog_vec3_sub(tip, add(k->p, k->half))) : 1e9f;
        is_new = from_kept >= l->least || (from_kept > l->least * .2f && angle_between(cog_vec3_sub(h->p, k->p), cog_vec3_sub(p, h->p)) > .25f);   // the head stays as a kept one
    }
    if (is_new) { if (t->count == t->most) memmove(s, s + 1, (t->count - 1) * sizeof *s), t->count--; h = &s[t->count++]; }
    const float way = t->count < 2 ? 0 : h[-1].way + (h[-1].piece == t->piece ? cog_vec3_length(cog_vec3_sub(p, h[-1].p)) : 0);
    *h = (sample){.p = p, .half = half, .time = now, .way = way, .piece = t->piece};
}
static v3 hermite(v3 a, v3 va, v3 b, v3 vb, float u) {
    const float u2 = u * u, u3 = u2 * u; return add(add(mul(a, 2 * u3 - 3 * u2 + 1), mul(va, u3 - 2 * u2 + u)), add(mul(b, -2 * u3 + 3 * u2), mul(vb, u3 - u2)));
}
static v3 mix3(v3 a, v3 b, float u) { return add(mul(a, 1 - u), mul(b, u)); }
static constexpr float SHARP = 1.3f;   // a sharper turn, 75 degrees, is a corner and stays one
// The speeds at each sample, from its neighbours in its piece; at a corner only from what comes before, or after it.
static void find_speeds(trail *t) {
    sample *s = t->samples; const int n = (int)t->count;
    for (int i = 0; i < n; i++) {
        const bool b = i > 0 && s[i - 1].piece == s[i].piece, a = i + 1 < n && s[i + 1].piece == s[i].piece; const sample *x = b ? &s[i - 1] : &s[i], *y = a ? &s[i + 1] : &s[i]; const float long_ = y->time - x->time;
        s[i].v = s[i].w = (v3){0}; if (long_ > 1e-6f) s[i].v = mul(cog_vec3_sub(y->p, x->p), 1 / long_), s[i].w = mul(cog_vec3_sub(y->half, x->half), 1 / long_);
    }
}
static void put_point(v3 p, v3 half, float s, float way, bool begins) { if (point_count < MOST_POINTS) points[point_count++] = (gpu_point){p, s, half, begins ? -(way + 1e-6f) : way + 1e-6f}; }
// A piece's round end: a point half a width beyond it. half.x tells the shader how far in it is, 0 to 1.
static void round_ends(const look *l, uint32_t first) {
    static gpu_point from[4096]; const uint32_t n = point_count - first; if (n < 2 || n > 4096) return; memcpy(from, points + first, n * sizeof *from); point_count = first;
    for (uint32_t i = 0; i < n; i++) {
        gpu_point q = from[i]; const bool begins = q.way < 0, ends = i + 1 == n || from[i + 1].way < 0; const float w = .5f * cog_lerp(l->width, l->end_width, q.s), way = fabsf(q.way); q.half = (v3){1, 0, 0};
        if (begins && ends) continue;
        if (begins) { put_point(add(q.p, mul(cog_vec3_normalize(cog_vec3_sub(q.p, from[i + 1].p)), w)), (v3){0}, q.s, way, true); q.way = way; }
        points[point_count++] = q;
        if (ends) put_point(add(q.p, mul(cog_vec3_normalize(cog_vec3_sub(q.p, from[i - 1].p)), w)), (v3){0}, q.s, way, false);
    }
}

// The trail's points from the head back. false once nothing of it is left.
static bool trail_build(trail *t, float now, gpu_trail *out, cog_box *box) {
    const look *l = &t->look; sample *s = t->samples; const float oldest = now - l->seconds; uint32_t gone = 0;
    while (gone + 1 < t->count && s[gone + 1].time <= oldest) gone++;
    if (gone) memmove(s, s + gone, (t->count -= gone) * sizeof *s);
    if (t->count && s[t->count - 1].time <= oldest) t->count = 0;
    const uint32_t first = point_count; *box = (cog_box){{1e9f, 1e9f, 1e9f}, {-1e9f, -1e9f, -1e9f}};
    if (l->is_smoothed) find_speeds(t);
    const float top = t->count ? s[t->count - 1].way : 0; float reached = 0; bool begins = true;
    for (int i = (int)t->count - 1; i >= 0 && t->count > 1; i--) {
        const bool joined = i > 0 && s[i - 1].piece == s[i].piece; const float way = top - s[i].way, age = (now - s[i].time) / l->seconds;
        if (age > 1) break;
        put_point(s[i].p, s[i].half, age, way, begins), reached = way, begins = !joined; if (!joined) continue;
        if (l->is_parted && i + 1 < (int)t->count && s[i + 1].piece == s[i].piece && angle_between(cog_vec3_sub(s[i].p, s[i + 1].p), cog_vec3_sub(s[i - 1].p, s[i].p)) > SHARP) put_point(s[i].p, s[i].half, age, way, true);
        const sample *a = &s[i], *b = &s[i - 1]; const float dt = a->time - b->time; v3 va = mul(a->v, -dt), vb = mul(b->v, -dt), wa = mul(a->w, -dt), wb = mul(b->w, -dt); const v3 d = cog_vec3_sub(b->p, a->p), dh = cog_vec3_sub(b->half, a->half); int parts = 1;
        if (l->is_smoothed) {
            if (i + 1 < (int)t->count && s[i + 1].piece == a->piece && angle_between(cog_vec3_sub(a->p, s[i + 1].p), d) > SHARP) va = d, wa = dh;
            if (i > 1 && s[i - 2].piece == b->piece && angle_between(d, cog_vec3_sub(s[i - 2].p, b->p)) > SHARP) vb = d, wb = dh;
            const float bend = fmaxf(angle_between(va, vb), fmaxf(angle_between(add(va, wa), add(vb, wb)), fmaxf(angle_between(va, d), angle_between(d, vb)) * 2)); parts = (int)cog_clamp(ceilf(bend / .14f), 1, 12);
        }
        const float last = (now - b->time) / l->seconds, cut = last > 1 ? (1 - age) / (last - age) : 1;
        if (last > 1 && !l->is_drawn_in) break;
        for (int k = 1; k <= parts; k++) {
            float u = (float)k / (float)parts; const bool ends = u >= cut; if (ends) u = cut; else if (k == parts) break;
            const v3 p = l->is_smoothed ? hermite(a->p, va, b->p, vb, u) : mix3(a->p, b->p, u), half = l->is_smoothed ? hermite(a->half, wa, b->half, wb, u) : mix3(a->half, b->half, u);
            if (cut < 1 || !ends) put_point(p, half, age + (last - age) * u, way + (a->way - b->way) * u, false), reached = way + (a->way - b->way) * u; if (ends) break;
        }
        if (cut < 1) break;
    }
    if (l->is_rounded && l->facing == TO_CAMERA) round_ends(l, first);
    const float wide = fmaxf(l->width, l->end_width);
    for (uint32_t i = first; i < point_count; i++) { const float r = l->facing == AS_THING ? cog_vec3_length(points[i].half) * fmaxf(1, l->end_width / fmaxf(l->width, 1e-6f)) : wide; const v3 p = points[i].p; box->min = (v3){fminf(box->min.x, p.x - r), fminf(box->min.y, p.y - r), fminf(box->min.z, p.z - r)}, box->max = (v3){fmaxf(box->max.x, p.x + r), fmaxf(box->max.y, p.y + r), fmaxf(box->max.z, p.z + r)}; }
    // Laid: the pattern stays where it was, so the way is from where the trail began and not from its head.
    if (l->along == AS_LAID) { const float whole = l->repeat > 0 ? ceilf(top / l->repeat + 1) * l->repeat : 0; for (uint32_t i = first; i < point_count; i++) { const float w = fabsf(points[i].way), to = whole + w - top; points[i].way = points[i].way < 0 ? -to : to; } }
    const uint32_t count = point_count - first;
    *out = (gpu_trail){.first = first, .count = count, .facing = (uint32_t)l->facing, .image = (uint32_t)l->image, .width = l->width, .end_width = l->end_width, .repeat = l->along == STRETCHED ? 0 : l->repeat, .length = reached, .along = (uint32_t)l->along, .is_widened = l->is_widened, .fades_end_on = l->fades_end_on, .is_rounded = l->is_rounded, .cover = {l->cover}};
    memcpy(out->head, l->head, sizeof l->head), memcpy(out->tail, l->tail, sizeof l->tail);
    return count > 1;
}

typedef struct mesh_vertex { v3 p; float u, v; uint8_t color[4]; } mesh_vertex;
static mesh_vertex mesh_vertices[MOST_POINTS / 2]; static uint32_t mesh_indices[MOST_POINTS];
// Widened on the processor, to eye; gives the vertices and the indices it added.
static void widen(const gpu_trail *g, v3 eye, uint32_t *vertices, uint32_t *indices, uint32_t base) {
    uint32_t v = *vertices, x = *indices;
    for (uint32_t i = 0; i < g->count; i++) { const gpu_point *q = &points[g->first + i], *a = i ? q - 1 : q, *b = i + 1 < g->count ? q + 1 : q; const v3 side = mul(cog_vec3_normalize(cog_vec3_cross(cog_vec3_sub(b->p, a->p), cog_vec3_sub(eye, q->p))), .5f * cog_lerp(g->width, g->end_width, q->s));
        const float alpha = cog_lerp(g->head[3], g->tail[3], q->s); uint8_t c[4]; for (int k = 0; k < 3; k++) c[k] = (uint8_t)(255 * cog_clamp(cog_lerp(g->head[k], g->tail[k], q->s), 0, 1)); c[3] = (uint8_t)(255 * alpha);
        for (int k = -1; k <= 1; k += 2) { mesh_vertex *m = &mesh_vertices[v++]; *m = (mesh_vertex){add(q->p, mul(side, (float)k)), q->way, (float)k, {c[0], c[1], c[2], c[3]}}; }
        if (i + 1 < g->count && q[1].way >= 0) { const uint32_t w = v - 2 - base, t[6] = {w, w + 1, w + 2, w + 2, w + 1, w + 3}; memcpy(&mesh_indices[x], t, sizeof t), x += 6; } }
    *vertices = v, *indices = x;
}

static void trail_end_now(trail *t, cog_command_buffer buffer) { if (t->entity.generation) ecs_api->command_buffer_destroy_entities(buffer, &t->entity, 1); if (t->own.id) scene_api->mesh_destroy(t->own), t->own = (cog_mesh){0}; t->entity = (cog_entity){0}, t->is_used = false; }

static cog_entity one_entity; static cog_world one_world;
// Every trail of world is made into points and its entity told of them; its entity is made, or goes, where it must.
static void trails_build(cog_world world, float now, int way, v3 eye) {
    const cog_command_buffer buffer = ecs_api->world_get_command_buffer(world); const cog_transform none = {.rotation = {0, 0, 0, 1}, .scale = {1, 1, 1}}; static const cog_mesh_layout mesh_layout = {{COG_GFX_VERTEX_FLOAT32X3, COG_GFX_VERTEX_NONE, COG_GFX_VERTEX_FLOAT32X2, COG_GFX_VERTEX_NONE, COG_GFX_VERTEX_UNORM8X4}};
    uint32_t all_vertices = 0, all_indices = 0; bool changed = false; cog_box all = {{-60, -5, -60}, {60, 60, 60}};
    for (uint32_t i = 0; i < trail_end; i++) {
        trail *t = &trails[i]; if (!t->is_used || t->world.id != world.id) continue;
        gpu_trail g; cog_box box; const bool is_seen = trail_build(t, now, &g, &box);
        if (!t->has_thing && (!is_seen || !t->look.outlives)) { trail_end_now(t, buffer), changed = true; continue; }
        if (way == BY_ONE_MESH) { if (is_seen) widen(&g, eye, &all_vertices, &all_indices, 0); continue; }
        if (!is_seen) { g.count = 0, box = (cog_box){{0, -1e4f, 0}, {.1f, -1e4f + 1, .1f}}; }
        int strip = 0; while (strip < STRIP_KINDS - 1 && (16u << strip) < g.count) strip++; if (strip < t->strip && g.count * 3 > (16u << strip)) strip = t->strip; if ((16u << strip) < g.count) g.count = 16u << strip;
        cog_mesh mesh = strips[strip]; if (way == BY_MESHES) { uint32_t v = 0, x = 0; widen(&g, eye, &v, &x, 0); if (x) { const cog_bytes vb = {mesh_vertices, v * sizeof *mesh_vertices}, xb = {mesh_indices, x * 4}; if (t->own.id) scene_api->mesh_update(t->own, vb, xb); else t->own = scene_api->mesh_create(NEW, mesh_layout, vb, xb); } mesh = t->own; }
        if (!t->entity.generation) {
            if (!mesh.id) continue;
            const cog_material material = way == BY_MESHES ? trail_mesh_material : trail_material; const cog_local_bounds bounds = {box}; const cog_visibility layers = {true, t->layers}; const cog_draw_order order = {t->order};
            ecs_api->command_buffer_create_entities(buffer, 1, (const cog_component[]){scene_api->transform_component(), scene_api->mesh_component(), scene_api->material_component(), trail_component, scene_api->local_bounds_component(), scene_api->visibility_component(), scene_api->draw_order_component()}, (const void *const[]){&none, &mesh, &material, &g, &bounds, &layers, &order}, 7, &t->entity), t->strip = strip, changed = true; continue;
        }
        *(gpu_trail *)ecs_api->entity_write(world, t->entity, trail_component) = g; ((cog_local_bounds *)ecs_api->entity_write(world, t->entity, scene_api->local_bounds_component()))->box = box;
        if (strip != t->strip && way == BY_BUFFER) *(cog_mesh *)ecs_api->entity_write(world, t->entity, scene_api->mesh_component()) = mesh, t->strip = strip;
    }
    if (way == BY_ONE_MESH && all_indices) { const cog_bytes vb = {mesh_vertices, all_vertices * sizeof *mesh_vertices}, xb = {mesh_indices, all_indices * 4}; if (one_mesh.id) scene_api->mesh_update(one_mesh, vb, xb); else one_mesh = scene_api->mesh_create(NEW, mesh_layout, vb, xb);
        if (!one_entity.generation) { const cog_local_bounds bounds = {all}; const cog_visibility layers = {true, 7}; ecs_api->command_buffer_create_entities(buffer, 1, (const cog_component[]){scene_api->transform_component(), scene_api->mesh_component(), scene_api->material_component(), scene_api->local_bounds_component(), scene_api->visibility_component()}, (const void *const[]){&none, &one_mesh, &trail_mesh_material, &bounds, &layers}, 5, &one_entity), one_world = world, changed = true; } }
    ecs_api->world_submit(world, buffer); if (changed) ecs_api->world_drain_buffers(world); while (trail_end && !trails[trail_end - 1].is_used) trail_end--;
}
