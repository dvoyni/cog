// The dissolve, in both of PixiJS' languages. The images stand every 256 pixels of the 1024: a fragment's place on its
// own, in pixels.
export const vertex = `
attribute vec2 aPosition;
attribute vec2 aUV;
varying vec2 vUV;
uniform mat3 uProjectionMatrix;
uniform mat3 uWorldTransformMatrix;
uniform mat3 uTransformMatrix;
void main() {
  vUV = aUV;
  gl_Position = vec4((uProjectionMatrix * uWorldTransformMatrix * uTransformMatrix * vec3(aPosition, 1.0)).xy, 0.0, 1.0);
}`;

export const fragment = `
precision highp float;
varying vec2 vUV;
uniform sampler2D uTexture;
uniform vec4 uColor;
uniform float uMoment;
float hash(vec2 c) { return fract(52.9829189 * fract(dot(c, vec2(0.06711056, 0.00583715)))); }
float noise(vec2 p) {
  p *= 0.4;
  vec2 c = floor(p), f = p - c;
  f = f * f * (3.0 - 2.0 * f);
  return mix(mix(hash(c), hash(c + vec2(1.0, 0.0)), f.x),
         mix(hash(c + vec2(0.0, 1.0)), hash(c + vec2(1.0, 1.0)), f.x), f.y);
}
void main() {
  vec4 color = texture2D(uTexture, vUV);
  float n = noise(fract(vUV * 4.0) * 256.0);
  float edge = 1.0 - smoothstep(uMoment, uMoment + 0.15, n);
  gl_FragColor = vec4(mix(color.rgb, vec3(1.0, 0.6, 0.1) * color.a, edge), color.a) * step(uMoment, n) * uColor;
}`;

export const wgsl = `
struct GlobalUniforms {
  uProjectionMatrix: mat3x3f,
  uWorldTransformMatrix: mat3x3f,
  uWorldColorAlpha: vec4f,
  uResolution: vec2f,
}
struct LocalUniforms { uTransformMatrix: mat3x3f, uColor: vec4f, uRound: f32 }
struct Dissolve { uMoment: f32 }
@group(0) @binding(0) var<uniform> globalUniforms: GlobalUniforms;
@group(1) @binding(0) var<uniform> localUniforms: LocalUniforms;
@group(2) @binding(0) var uTexture: texture_2d<f32>;
@group(2) @binding(1) var uSampler: sampler;
@group(2) @binding(2) var<uniform> dissolve: Dissolve;
struct Fragment { @builtin(position) position: vec4f, @location(0) uv: vec2f }
@vertex fn mainVertex(@location(0) aPosition: vec2f, @location(1) aUV: vec2f) -> Fragment {
  let at = globalUniforms.uProjectionMatrix * globalUniforms.uWorldTransformMatrix * localUniforms.uTransformMatrix * vec3f(aPosition, 1.0);
  return Fragment(vec4f(at.xy, 0.0, 1.0), aUV);
}
fn hash(c: vec2f) -> f32 { return fract(52.9829189 * fract(dot(c, vec2f(0.06711056, 0.00583715)))); }
fn noise(at: vec2f) -> f32 {
  let p = at * 0.4;
  let c = floor(p);
  let f = (p - c) * (p - c) * (3.0 - 2.0 * (p - c));
  return mix(mix(hash(c), hash(c + vec2f(1.0, 0.0)), f.x),
             mix(hash(c + vec2f(0.0, 1.0)), hash(c + vec2f(1.0, 1.0)), f.x), f.y);
}
@fragment fn mainFragment(@location(0) uv: vec2f) -> @location(0) vec4f {
  let color = textureSample(uTexture, uSampler, uv);
  let n = noise(fract(uv * 4.0) * 256.0);
  let edge = 1.0 - smoothstep(dissolve.uMoment, dissolve.uMoment + 0.15, n);
  return vec4f(mix(color.rgb, vec3f(1.0, 0.6, 0.1) * color.a, edge), color.a) * step(dissolve.uMoment, n) * localUniforms.uColor;
}`;
