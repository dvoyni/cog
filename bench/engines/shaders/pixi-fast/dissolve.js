// PixiJS' own shader of particles, its fragments the dissolve's and the colour's alpha the moment, in both its languages.
// The images stand every 256 pixels of the 1024: a fragment's place on its own, in pixels.
export const vertex = `attribute vec2 aVertex;
attribute vec2 aUV;
attribute vec4 aColor;

attribute vec2 aPosition;
attribute float aRotation;

uniform mat3 uTranslationMatrix;
uniform float uRound;
uniform vec2 uResolution;
uniform vec4 uColor;

varying vec2 vUV;
varying vec4 vColor;

vec2 roundPixels(vec2 position, vec2 targetSize)
{       
    return (floor(((position * 0.5 + 0.5) * targetSize) + 0.5) / targetSize) * 2.0 - 1.0;
}

void main(void){
    float cosRotation = cos(aRotation);
    float sinRotation = sin(aRotation);
    float x = aVertex.x * cosRotation - aVertex.y * sinRotation;
    float y = aVertex.x * sinRotation + aVertex.y * cosRotation;

    vec2 v = vec2(x, y);
    v = v + aPosition;

    gl_Position = vec4((uTranslationMatrix * vec3(v, 1.0)).xy, 0.0, 1.0);

    if(uRound == 1.0)
    {
        gl_Position.xy = roundPixels(gl_Position.xy, uResolution);
    }

    vUV = aUV;
    vColor = aColor;
}`;

export const fragment = `
precision highp float;
varying vec2 vUV;
varying vec4 vColor;
uniform sampler2D uTexture;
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
  float edge = 1.0 - smoothstep(vColor.a, vColor.a + 0.15, n);
  gl_FragColor = vec4(mix(color.rgb, vec3(1.0, 0.6, 0.1) * color.a, edge), color.a) * step(vColor.a, n) * vec4(vColor.rgb, 1.0);
}`;

export const wgsl = `
struct ParticleUniforms {
  uTranslationMatrix:mat3x3<f32>,
  uColor:vec4<f32>,
  uRound:f32,
  uResolution:vec2<f32>,
};

fn roundPixels(position: vec2<f32>, targetSize: vec2<f32>) -> vec2<f32>
{
  return (floor(((position * 0.5 + 0.5) * targetSize) + 0.5) / targetSize) * 2.0 - 1.0;
}

@group(0) @binding(0) var<uniform> uniforms: ParticleUniforms;

@group(1) @binding(0) var uTexture: texture_2d<f32>;
@group(1) @binding(1) var uSampler : sampler;

struct VSOutput {
    @builtin(position) position: vec4<f32>,
    @location(0) uv : vec2<f32>,
    @location(1) color : vec4<f32>,
  };
@vertex
fn mainVertex(
  @location(0) aVertex: vec2<f32>,
  @location(1) aPosition: vec2<f32>,
  @location(2) aUV: vec2<f32>,
  @location(3) aColor: vec4<f32>,
  @location(4) aRotation: f32,
) -> VSOutput {
  
   let v = vec2(
       aVertex.x * cos(aRotation) - aVertex.y * sin(aRotation),
       aVertex.x * sin(aRotation) + aVertex.y * cos(aRotation)
   ) + aPosition;

   var position = vec4((uniforms.uTranslationMatrix * vec3(v, 1.0)).xy, 0.0, 1.0);

   if(uniforms.uRound == 1.0) {
       position = vec4(roundPixels(position.xy, uniforms.uResolution), position.zw);
   }

    let vColor = aColor;

  return VSOutput(
   position,
   aUV,
   vColor,
  );
}

fn hash(c: vec2f) -> f32 { return fract(52.9829189 * fract(dot(c, vec2f(0.06711056, 0.00583715)))); }
fn noise(at: vec2f) -> f32 {
  let p = at * 0.4;
  let c = floor(p);
  let f = (p - c) * (p - c) * (3.0 - 2.0 * (p - c));
  return mix(mix(hash(c), hash(c + vec2f(1.0, 0.0)), f.x),
             mix(hash(c + vec2f(0.0, 1.0)), hash(c + vec2f(1.0, 1.0)), f.x), f.y);
}
@fragment
fn mainFragment(@location(0) uv: vec2f, @location(1) tint: vec4f) -> @location(0) vec4f {
  let color = textureSample(uTexture, uSampler, uv);
  let n = noise(fract(uv * 4.0) * 256.0);
  let edge = 1.0 - smoothstep(tint.a, tint.a + 0.15, n);
  return vec4f(mix(color.rgb, vec3f(1.0, 0.6, 0.1) * color.a, edge), color.a) * step(tint.a, n) * vec4f(tint.rgb, 1.0);
}`;
