// The bloom as a filter of PixiJS, in both of its languages: its last pass is the filter itself, which first applies three
// more, each into a texture of the pool's at half the resolution, as PixiJS' own blur goes through its passes.
import { Filter, GlProgram, GpuProgram, Texture, TexturePool } from "pixi.js";
import "pixi.js/filters";

const vertex = `#version 300 es
in vec2 aPosition;
out vec2 vUV;
uniform vec4 uInputSize;
uniform vec4 uOutputFrame;
uniform vec4 uOutputTexture;
void main() {
  vec2 at = (aPosition * uOutputFrame.zw + uOutputFrame.xy) * 2.0 / uOutputTexture.xy;
  gl_Position = vec4(at.x - 1.0, (at.y - 1.0) * uOutputTexture.z, 0.0, 1.0);
  vUV = aPosition * uOutputFrame.zw * uInputSize.zw;
}`;

const fragmentHead = `#version 300 es
precision highp float;
in vec2 vUV;
out vec4 finalColor;
uniform sampler2D uTexture;
uniform sampler2D uBlurred;
uniform vec4 uInputSize;
uniform vec4 uInputClamp;
`;

const wgslHead = `
struct GlobalFilterUniforms {
  uInputSize: vec4f, uInputPixel: vec4f, uInputClamp: vec4f, uOutputFrame: vec4f, uGlobalFrame: vec4f, uOutputTexture: vec4f,
}
@group(0) @binding(0) var<uniform> gfu: GlobalFilterUniforms;
@group(0) @binding(1) var uTexture: texture_2d<f32>;
@group(0) @binding(2) var uSampler: sampler;
struct Fragment { @builtin(position) position: vec4f, @location(0) uv: vec2f }
@vertex fn mainVertex(@location(0) aPosition: vec2f) -> Fragment {
  let at = (aPosition * gfu.uOutputFrame.zw + gfu.uOutputFrame.xy) * 2.0 / gfu.uOutputTexture.xy;
  return Fragment(vec4f(at.x - 1.0, (at.y - 1.0) * gfu.uOutputTexture.z, 0.0, 1.0),
                  aPosition * gfu.uOutputFrame.zw * gfu.uInputSize.zw);
}
`;

// A texel of the half's is two of the scene's pixels, in which a filter's sizes are told.
const glBlur = (step) => `
void main() {
  vec4 sum = vec4(0.0);
  for (int i = -8; i <= 8; i++) {
    vec2 at = clamp(vUV + float(i) * vec2(${step}) * 2.0 * uInputSize.zw, uInputClamp.xy, uInputClamp.zw);
    sum += exp(float(-i * i) / 32.0) * vec4(texture(uTexture, at).rgb, 1.0);
  }
  finalColor = vec4(sum.rgb / sum.a, 1.0);
}`;
const wgslBlur = (step) => `
@fragment fn mainFragment(@location(0) uv: vec2f) -> @location(0) vec4f {
  var sum = vec4f();
  for (var i = -8; i <= 8; i++) {
    let at = clamp(uv + f32(i) * vec2f(${step}) * 2.0 * gfu.uInputSize.zw, gfu.uInputClamp.xy, gfu.uInputClamp.zw);
    sum += exp(f32(-i * i) / 32.0) * vec4f(textureSampleLevel(uTexture, uSampler, at, 0.0).rgb, 1.0);
  }
  return vec4f(sum.rgb / sum.a, 1.0);
}`;

const options = (fragment, source, resources = {}) => ({
  glProgram: GlProgram.from({ vertex, fragment: fragmentHead + fragment }),
  gpuProgram: GpuProgram.from({
    vertex: { source: wgslHead + source, entryPoint: "mainVertex" },
    fragment: { source: wgslHead + source, entryPoint: "mainFragment" },
  }),
  resources,
  blendMode: "none",
});

export class Bloom extends Filter {
  constructor() {
    super(options(`
void main() {
  vec2 blurredUV = vUV * uInputSize.xy / 2.0 / vec2(textureSize(uBlurred, 0));
  finalColor = vec4(texture(uTexture, vUV).rgb + texture(uBlurred, blurredUV).rgb, 1.0);
}`, `
@group(1) @binding(0) var uBlurred: texture_2d<f32>;
@fragment fn mainFragment(@location(0) uv: vec2f) -> @location(0) vec4f {
  let blurredUV = uv * gfu.uInputSize.xy / 2.0 / vec2f(textureDimensions(uBlurred));
  return vec4f(textureSample(uTexture, uSampler, uv).rgb + textureSample(uBlurred, uSampler, blurredUV).rgb, 1.0);
}`, { uBlurred: Texture.EMPTY.source }));
    this.threshold = new Filter(options(`
void main() { finalColor = vec4(max(texture(uTexture, vUV).rgb - 0.5, 0.0), 1.0); }`, `
@fragment fn mainFragment(@location(0) uv: vec2f) -> @location(0) vec4f {
  return vec4f(max(textureSample(uTexture, uSampler, uv).rgb - 0.5, vec3f()), 1.0);
}`));
    this.across = new Filter(options(glBlur("1.0, 0.0"), wgslBlur("1.0, 0.0")));
    this.down = new Filter(options(glBlur("0.0, 1.0"), wgslBlur("0.0, 1.0")));
  }

  apply(filterManager, input, output, clear) {
    const half = { width: input.frame.width, height: input.frame.height, resolution: 0.5 };
    const first = TexturePool.getOptimalTexture(half), second = TexturePool.getOptimalTexture(half);
    filterManager.applyFilter(this.threshold, input, first, true);
    filterManager.applyFilter(this.across, first, second, true);
    filterManager.applyFilter(this.down, second, first, true);
    this.resources.uBlurred = first.source;
    filterManager.applyFilter(this, input, output, clear);
    TexturePool.returnTexture(first);
    TexturePool.returnTexture(second);
  }
}
