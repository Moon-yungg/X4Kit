// How the game's shaders draw what only a sky has: globes painted from several masks, the air around them, and star fields
// (shadergl/glsl/p1/high/planet_*.glsl, starfield, complex_unlit, background; docs/SKIES.md). Left out: what moves, the shine of water, and
// fading into what stands close behind.
import {
  AdditiveBlending, Color, CustomBlending, DoubleSide, NormalBlending, OneFactor, OneMinusSrcColorFactor, ShaderMaterial, Vector3, Vector4, type IUniform, type Material, type Texture,
} from "three";
import type { MaterialData, Wanted } from "../gameMaterials";

export const kSuns = 4;
// the light of a sky, shared by all its materials; places in the scene's units
export interface SkyLightUniforms {
  [name: string]: IUniform;
  sSunAt: { value: Vector3[] };
  sSunLight: { value: Vector3[] };  // colour; black: none
  sAmbient: { value: Vector3 };
}
export const skyLight = (): SkyLightUniforms => ({
  sSunAt: { value: Array.from({ length: kSuns }, () => new Vector3(0, 0, 1)) },
  sSunLight: { value: Array.from({ length: kSuns }, () => new Vector3()) },
  sAmbient: { value: new Vector3() },
});

type Way = "earth" | "moving" | "surface" | "boron" | "moon" | "gas" | "gases" | "sun" | "burning";
const wayOf = ({ shader: s }: MaterialData): Way =>
  s.includes("planet_sun") ? "sun" : s.includes("sun_surface") ? "burning" : s.includes("planet_gas_mv") ? "gases" : /planet_(gas|bd)/.test(s) ? "gas" : s.includes("planet_moon") ? "moon"
    : s.includes("_bor_mv") ? "boron" : s.includes("_mv_un") ? "surface" : s.includes("earthlike_mv") ? "moving" : "earth";
const ground = ["diffuse_map", "diffuse_detail_map", "polar_map", "citymap_map", "color_glow_map", "normal_map", "normal_detail_map", "cloudmap_map"];
const layers = [...ground, "color_height_map", "color_climate_map", "uvoffset_map", "moisture_map"];
const maps: Record<Way, string[]> = {
  earth: [...ground, "color_height_map", "color_climate_map", "color_extraglow_map", "clouds_detail_mask_map", "densecloudmap_map"],
  moon: [...ground, "clouds_mask_map", "clouds_detail_mask_map", "densecloudmap_map"],
  moving: layers, boron: layers, surface: [...layers, "water_map"],
  gas: ["diffuse_map", "diffuse_detail_map", "color_height_map", "normal_map", "normal_detail_map", "color_glow_map"],
  gases: ["diffuse_map", "diffuse_detail_map", "color_height_map", "normal_map", "normal_detail_map", "uvoffset_map"],
  sun: ["diffuse_map", "diffuse_detail_map", "color_height_map", "normal_map"],
  burning: ["diffuse_map", "diffuse2_map", "diffuse3_map"],
};
const lit = ["diffuse_map", "diffuse2_map", "diffuse3_map", "alpha1_map", "alpha2_map", "alpha3_map"];
const isStarfield = (m: MaterialData) => m.shader.includes("starfield");
const isLight = (m: MaterialData) => m.kind === "unlit" || m.shader.includes("p1_stars") || m.shader.includes("simple_hdr_out") || (m.kind === "light" && !isStarfield(m));

// the pictures one of these is drawn with, or null: it is drawn as on ships. The planets' shaders (SHADERFLAG_DONT_DECODE_SRGB)
// reckon with colours as they are stored and turn the sum linear, all others with linear ones
export function skyTextures(m: MaterialData): Record<string, Wanted> | null {
  if (m.kind === "atmosphere") return {};
  const names = m.kind === "planet" ? maps[wayOf(m)] : isStarfield(m) ? lit.slice(0, 3) : isLight(m) ? lit : null;
  const linear = m.kind !== "planet" || wayOf(m) === "burning";
  return names && Object.fromEntries(names.filter((n) => m.maps[n]).map((n) => [n, { file: m.maps[n], color: linear && n.startsWith("diffuse") }]));
}

// what the shaders read by name, with the values they have where a material says nothing (shadergl/ogl/*.xml)
const numbers: Record<string, number> = {
  diffusestr: 1, diffoffsetu: 0, diffoffsetv: 0, diffscalev: 1, basesamples: 3, samples: 1, waterlevel: 0.15, polarscale: 0.5, icecolscale: 0,
  diffuse_detailstr: 1, diffuse_detail_tiling: 3, diffuse_detail_tiling_v: 3, diffdetailoffsetu: 0, diffdetailoffsetv: 0, diffdetailscalev: 1, diffdetailcutoff: 0.05,
  color_heightstr: 1, heightscalev: 1, heightoffsetu: 0, heightoffsetv: 0, colorfactor: 0, color_climatestr: 1,
  citymap_tiling: 1, citymap_tiling_v: 1, citylevel: 0.15, color_glowstr: 1, extraglowlevel: 0, color_extraglowstr: 1, color_extraglow_tiling: 1, color_extraglow_tiling_v: 1,
  normalstr: 1, normal_detailstr: 1, normal_detail_tiling: 3, normal_detail_tiling_v: 3,
  cloudmapstr: 1, clouds_maskstr: 1, clouds_detail_maskstr: 1.3, clouds_detail_mask_tiling: 3, clouds_detail_mask_tiling_v: 3, cloudsdiffoffsetu: 0, cloudsdiffdetailoffsetu: 0, cloudsdiffdetailoffsetv: 0,
  cloudcutoff: 0.2, densecutoff: 0.5, cloud_colorfactor: 0, cloudiness: 0.5, uvoffsetstr: 1, moisturestr: 1, blur: 0, is_lava: 0, lavalevel: 0, water_tiling: 1, water_tiling_v: 1,
  diffuse2str: 1, diffuse3str: 1, dblend1: 1, dblend2: 1, alpha1str: 1, alpha2str: 1, alpha3str: 1, angle_fade_speed: 0, angle_fade_offset: 0,
};

const vertex = /* glsl */ `
attribute vec4 tint;
attribute vec2 uvSky1, uvSky2, uvSky3;
varying vec2 vUv, vUv1, vUv2, vUv3;
varying vec4 vTint;
varying vec3 vWorld, vOut;
varying float vFade;
uniform float angle_fade_speed, angle_fade_offset;
void main() {
  vUv = uv;
  // (a globe without a second set of coordinates: its clouds lie as its ground does)
  vUv1 = uvSky1.x < -20000.0 ? uv : uvSky1;
  vUv2 = uvSky2;
  vUv3 = uvSky3;
  vTint = tint;
  vec4 at = modelMatrix * vec4(position, 1.0);
  vWorld = at.xyz;
  vOut = mat3(modelMatrix) * normal;
  // light seen edge on fades
  vFade = angle_fade_speed > 0.0 ? clamp(pow(abs(dot(normalize(vOut), normalize(vWorld - cameraPosition))), angle_fade_speed) - angle_fade_offset, 0.0, 1.0) : 1.0;
  gl_Position = projectionMatrix * viewMatrix * at;
}`;
const head = /* glsl */ `
#define SUNS ${kSuns}
varying vec2 vUv, vUv1, vUv2, vUv3;
varying vec4 vTint;
varying vec3 vWorld, vOut;
varying float vFade;
uniform vec3 sSunAt[SUNS], sSunLight[SUNS], sAmbient, sMiddle;
uniform vec4 sShift;      // hue in radians, saturation, brightness, contrast
uniform vec4 color_atmo;
vec3 screen(vec3 a, vec3 b) { return 1.0 - (1.0 - a) * (1.0 - b); }
vec3 overlay(vec3 a, vec3 b) {
  return mix(2.0 * a * b, 1.0 - 2.0 * (1.0 - b) * (1.0 - a), clamp(10.0 * (dot(a, vec3(0.299, 0.587, 0.114)) - 0.45), 0.0, 1.0));
}
vec3 shifted(vec3 c) {
  c = (c * sShift.z - 0.5) * sShift.w + 0.5;
  c = mix(vec3(dot(c, vec3(0.3086, 0.6094, 0.0820))), c, sShift.y);
  vec3 axis = vec3(0.57735026919);
  return c * cos(sShift.x) - cross(axis, c) * sin(sShift.x) + axis * dot(axis, c) * (1.0 - cos(sShift.x));
}
vec3 linear(vec3 c) { return pow(max(c, 0.0), vec3(2.2)); }
`;

// scattering of light in air (S. O'Neil)
const air = /* glsl */ `
uniform vec4 sAir;        // outer, inner radius, density, depth of the scale
uniform vec4 sScatter;    // Rayleigh, Mie, sun, -
uniform vec3 sWaves;      // 1 / wavelength^4
float sScale(float c) {
  float x = 1.0 - c;
  return 0.25 * exp(-0.00287 + x * (0.459 + x * (3.83 + x * (-6.80 + x * 5.25))));
}`;
// planet_atmosphere_scattering.vert. eye, at: from the globe's middle. How much light its air sends on the way
const inAir = /* glsl */ `
vec3 sInAir(vec3 eye, vec3 at, vec3 sun) {
  vec3 ray = at - eye;
  float far = length(ray), height = length(eye);
  ray /= far;
  float b = 2.0 * dot(eye, ray), c = height * height - sAir.x * sAir.x;
  float near = height > sAir.x ? 0.5 * (-b - sqrt(max(0.0, b * b - 4.0 * c))) : 0.0;
  vec3 start = eye + ray * near;
  far -= near;
  float scale = 1.0 / (sAir.x - sAir.y);
  float offset = exp(-1.0 / sAir.w) * sScale(dot(ray, start) / sAir.x);
  float part = far / 3.0, scaled = part * scale;
  vec3 p = start + ray * part * 0.5, sum = vec3(0.0);
  for (int i = 0; i < 3; i++) {
    float h = length(p), depth = exp(scale / sAir.w * (sAir.y - h));
    float scatter = offset + depth * (sScale(dot(sun, p) / h) - sScale(dot(ray, p) / h));
    sum += clamp(exp(-scatter * (sWaves * sScatter.x + sScatter.y) * 12.5663706), 0.0, 1.0) * depth * scaled;
    p += ray * part;
  }
  return sum;
}`;
// planet_moon.vert: what the ground under it sees of it
const overGround = /* glsl */ `
vec3 sHaze(vec3 eye, vec3 at, vec3 sun) {
  if (sAir.x <= sAir.y) return vec3(0.0);
  vec3 ray = at - eye;
  float far = length(ray), height = length(eye);
  ray /= far;
  float b = 2.0 * dot(eye, ray), c = height * height - sAir.x * sAir.x;
  float near = 0.5 * (-b - sqrt(max(0.0, b * b - 4.0 * c)));
  float part = (far - near) / 2.0, scale = 1.0 / (sAir.x - sAir.y), h = length(at);
  float both = sScale(dot(sun, at) / h) + sScale(dot(-ray, at) / h);
  vec3 p = eye + ray * (near + part * 0.5), sum = vec3(0.0), left = vec3(0.0);
  for (int i = 0; i < 2; i++) {
    float depth = exp(min(scale / sAir.w * (sAir.y - length(p)), 8.0));
    left = exp(-depth * both * (sWaves * sScatter.x + sScatter.y) * 12.5663706);
    sum += left * depth * part * scale;
    p += ray * part;
  }
  return 1.0 - exp(-sum * (sWaves * sScatter.x + sScatter.y) * sScatter.z - 0.25 * left);
}`;

// planet_earthlike, planet_earthlike_mv, _mv_un, _bor_mv, planet_moon, planet_gas, planet_gas_mv, planet_sun (.frag.glsl)
const planet = /* glsl */ `${air}${overGround}
vec4 over(vec4 a, vec4 b) { return vec4(a.rgb * a.a + b.rgb * (1.0 - a.a), min(a.a + b.a, 1.0)); }
float edge(vec3 a, vec3 b, float power) { return pow(max(1.0 - abs(dot(a, b)), 0.0), power); }
vec3 bent(vec3 n, vec3 map) {
  vec3 q0 = dFdx(vWorld), q1 = dFdy(vWorld);
  vec2 s0 = dFdx(vUv), s1 = dFdy(vUv);
  vec3 a = cross(q1, n), b = cross(n, q0), t = a * s0.x + b * s1.x, u = a * s0.y + b * s1.y;
  float d = max(dot(t, t), dot(u, u));
  return d == 0.0 ? n : normalize((t * map.x + u * map.y) * inversesqrt(d) + n * map.z);
}
vec2 leaning(sampler2D map, vec2 uv) { return texture2D(map, uv).xy * 2.0 - 1.0; }
vec3 upright(vec2 lean) { return vec3(lean, sqrt(max(0.0, 1.0 - dot(lean, lean)))); }
#ifdef W_MOVING
vec2 drift() {
  #ifdef HAS_UVOFFSET_MAP
    return uvoffsetstr * (textureLod(uvoffset_map, vUv1, blur).rg - 0.5) * 2.0;
  #endif
  return vec2(0.0);
}
#endif
void main() {
  vec3 n = normalize(vOut), glow = vec3(0.0), relief = vec3(0.0, 0.0, 1.0), c = vec3(0.0);
  float detail = diffuse_detailstr * vTint.r;
#if defined(W_SUN)
  #ifdef HAS_DIFFUSE_MAP
    for (float i = 1.0; i <= 4.0; i++) if (i <= floor(basesamples)) c += texture2D(diffuse_map, vec2(vUv.x, vUv.y * diffscalev) * i + vec2(diffoffsetu, diffoffsetv)).rgb;
    c *= diffusestr / (basesamples + 0.01);
  #endif
  #ifdef HAS_DIFFUSE_DETAIL_MAP
    vec3 sum = vec3(1.0);
    float side = 1.0;
    for (float i = 1.0; i <= 6.0; i++) if (i <= floor(samples)) {
      side = -side;  // (turned before it is used: the first picture lies backwards)
      sum *= 2.0 * texture2D(diffuse_detail_map, vec2(vUv.x * diffuse_detail_tiling, vUv.y * diffdetailscalev * diffuse_detail_tiling_v) * i * -side + vec2(diffdetailoffsetu, diffdetailoffsetv)).rgb;
    }
    c *= sum * detail * smoothstep(max(0.0, diffdetailcutoff - 0.2), diffdetailcutoff + 0.001, sum.r);
  #endif
  c = clamp(c, 0.0, 1.0);
  #ifdef HAS_COLOR_HEIGHT_MAP
    c = color_heightstr * texture2D(color_height_map, vec2(0.0625 + 0.125 * heightoffsetu, 1.0 - max(0.01, min(0.99 * heightscalev, c.g * heightscalev + heightoffsetv)))).rgb;
  #endif
  #ifdef HAS_NORMAL_MAP
    vec3 grain = vec3(1.0);
    for (float i = 1.0; i <= 3.0; i++) grain *= texture2D(normal_map, vec2(vUv.x, vUv.y * diffscalev) * 30.0 * i * (i == 2.0 ? -1.0 : 1.0) + vec2(diffoffsetu, diffoffsetv)).rgb;
    c += grain * 0.1 * normalstr;
  #endif
  gl_FragColor = vec4(2.0 * linear(clamp(shifted(c), 0.0, 1.0)), 1.0);
#elif defined(W_BURNING)
  vec3 one = diffusestr * texture2D(diffuse_map, vUv).rgb;
  c = (one + texture2D(diffuse_map, vUv * 4.0).rgb + texture2D(diffuse_map, vUv * -8.0).rgb) / 3.0;
  #if defined(HAS_DIFFUSE2_MAP) && defined(HAS_DIFFUSE3_MAP)
    c += c * texture2D(diffuse3_map, vec2(texture2D(diffuse2_map, vUv).r + texture2D(diffuse2_map, vUv * -2.0).r, 0.5)).rgb;
  #endif
  c = pow(max(c, 0.0), vec3(1.6));
  gl_FragColor = vec4(c * max(1.0, (c.g + c.b) * 10.0), 1.0);
#else
  float ice = 0.0;
  #if defined(W_GAS) || defined(W_GASES)
    vec3 sum = vec3(0.0);
    #ifdef W_GAS
      vec2 uv = vec2(vUv.x, vUv.y * diffscalev) + vec2(diffoffsetu - 0.5, diffoffsetv);
      #ifdef HAS_DIFFUSE_MAP
        c = 2.0 * diffusestr * linear(texture2D(diffuse_map, uv).rgb);
      #endif
    #else
      // several layers of the same picture, bent by another
      vec2 off = drift() * vec2(1.0, -1.0);
      vec4 seen = vec4(0.0);
      #ifdef HAS_DIFFUSE_MAP
        for (float i = 1.0; i <= 6.0; i++) if (i <= floor(samples)) {
          #ifdef W_SHARP
            vec4 layer = textureLod(diffuse_map, vUv * i + off, 0.0);
          #else
            vec4 layer = textureLod(diffuse_map, vUv * i + off, blur);
          #endif
          layer.rgb *= 1.0 - i * 0.2;
          seen = over(seen, layer);
        }
      #endif
      c = seen.rgb;
    #endif
    vec2 lean = vec2(0.0), fine = vec2(0.0);
    float side = 1.0, count = floor(samples);
    for (float i = 1.0; i <= 6.0; i++) {
      if (i > count) break;
      #ifdef W_GAS
        vec2 at = vec2(vUv.x * diffuse_detail_tiling, vUv.y * diffdetailscalev * diffuse_detail_tiling_v) * pow(2.66, i) * side + vec2(diffdetailoffsetu, diffdetailoffsetv);
        side = -side;
        #ifdef HAS_DIFFUSE_DETAIL_MAP
          sum += linear(texture2D(diffuse_detail_map, at).rgb);
        #endif
      #else
        vec2 at = vec2(vUv.x * diffuse_detail_tiling, vUv.y * diffdetailscalev * diffuse_detail_tiling_v) * pow(2.0, i) + vec2(diffdetailoffsetu, diffdetailoffsetv) + off;
        #ifdef HAS_DIFFUSE_DETAIL_MAP
          sum += textureLod(diffuse_detail_map, at, blur).rgb;
        #endif
        #ifdef HAS_NORMAL_MAP
          lean += (textureLod(normal_map, vUv * i + off, blur).xy * 2.0 - 1.0) / count;
        #endif
      #endif
      #ifdef HAS_NORMAL_DETAIL_MAP
        fine += leaning(normal_detail_map, at) * normal_detailstr;
      #endif
    }
    #ifdef HAS_DIFFUSE_DETAIL_MAP
      if (count > 0.0) sum /= count;
      c = max(c, sum * detail * smoothstep(diffdetailcutoff - 0.2, diffdetailcutoff, sum.r));
    #endif
    c = clamp(c, 0.0, 1.0);
    #ifdef HAS_COLOR_HEIGHT_MAP
      vec3 h = texture2D(color_height_map, vec2(0.015625 + 0.03125 * heightoffsetu, c.r * heightscalev + heightoffsetv)).rgb;
      c = mix((screen(c, h) + h) * 0.5, h, colorfactor);
    #endif
    #ifdef HAS_NORMAL_MAP
      #ifdef W_GAS
        lean = leaning(normal_map, uv);
      #endif
      relief = normalize(upright(lean * normalstr) + vec3(fine, 0.0));
    #endif
  #else
    vec4 here = vec4(0.6);
    #ifdef HAS_DIFFUSE_MAP
      here = diffusestr * texture2D(diffuse_map, vUv + vec2(diffoffsetu, 0.0));
    #endif
    vec2 fine = vUv * vec2(diffuse_detail_tiling, diffuse_detail_tiling_v) + vec2(diffdetailoffsetu, diffdetailoffsetv);
    #ifdef HAS_DIFFUSE_DETAIL_MAP
      here.rgb = (here.rgb + texture2D(diffuse_detail_map, fine).rgb * detail) / (diffusestr + detail);
    #endif
    here = clamp(here, 0.0, 1.0);
    c = here.rgb;
    float height = c.r, low = waterlevel;
    vec4 pole = vec4(0.0);
    #ifdef HAS_POLAR_MAP
      pole = texture2D(polar_map, vUv);
    #endif
    #ifdef W_MOON
      pole.rgb = mix(color_plains.rgb * 0.5, pole.rgb, icecolscale);
    #endif
    #ifdef W_SURFACE
      height = here.a;
      ice = smoothstep(polarscale - 0.01, polarscale, pow(pole.a, 2.2) + height * 0.5 * sign(polarscale)) * -sign(polarscale - 1.0);
    #else
      ice = smoothstep(polarscale - 0.01, polarscale, pole.a + (height + 0.2) * 0.2 * sign(polarscale)) * -sign(polarscale - 1.0);
    #endif
    ice = max(ice, 0.0);
    bool land = height >= low;
    float smoothed = 1.0;
    #ifdef W_MOON
      if (!land) {
        float t = smoothstep(low * 0.7, low, (c.r + c.g + c.b) / 3.0);
        c = mix(overlay(c, color_plains.rgb), c, t);
        smoothed = t * 0.75 + 0.25;
      }
      land = true;
    #else
      vec3 sea = color_water.rgb, was = c;
      c = pole.rgb * ice * 1.5;
      #ifdef W_SURFACE
        float hot = 0.0;
        if (height < lavalevel) {
          #ifdef HAS_WATER_MAP
            if (is_lava > 0.0) sea = texture2D(water_map, vUv * vec2(water_tiling, water_tiling_v)).rgb * 0.5 + pow(smoothstep(lavalevel - 0.1, lavalevel, height), 2.5) * vec3(0.0626, 0.1255, 0.05);
          #endif
          c += max(sea, sea * (2.01 - lavalevel + height * 1.52)) + max(vec3(0.0), (height - lavalevel * 0.85) * vec3(1.0, 1.0, 0.5));
          hot = (1.0 - smoothstep(lavalevel - 0.2, lavalevel, height)) * is_lava;
        }
      #endif
      if (!land) {
        c += max(sea, sea * (2.01 - low + height * 1.52)) + max(vec3(0.0), (height - low * 0.85) * vec3(1.0, 1.0, 0.5));
        #if defined(W_BORON) && defined(HAS_COLOR_GLOW_MAP)
          // (its cities lie under water)
          float deep = max(0.0, 1.0 - height / low);
          vec4 city = texture2D(color_glow_map, vUv * vec2(citymap_tiling, citymap_tiling_v) + vec2(diffdetailoffsetu, diffdetailoffsetv));
          glow = city.rgb * color_water.rgb * 6.0 * color_glowstr * max(0.0, height / low - (1.0 - citylevel)) * sqrt(deep) * step(1.0001 - citylevel, city.a);
          c += glow;
        #endif
      } else {
        c += was;
        #ifdef HAS_COLOR_HEIGHT_MAP
          vec3 h = texture2D(color_height_map, vec2((height - low) / (1.0 - low), 0.5)).rgb;
          c *= mix(vec3(1.0), h, W_SHARE(color_heightstr));
          height = max(h.b, 0.0);
        #endif
        #ifdef HAS_COLOR_CLIMATE_MAP
          vec2 zone = vec2(vUv.x, vUv.y + sign(vUv.y - 0.5) * (0.5 - polarscale / 2.0));
          #ifdef W_SURFACE
            c *= mix(vec3(1.0), texture2D(color_climate_map, zone).rgb, color_climatestr);
          #else
            vec3 k = texture2D(color_climate_map, zone * vec2(2.0, 1.0)).rgb;
            c = min(c.r, min(c.g, c.b)) > 0.99 ? vec3(1.0) : c * k + (c + k) / 4.0;
          #endif
        #endif
      }
    #endif
    if (land) {
      #if defined(HAS_COLOR_GLOW_MAP) && !defined(W_BORON)
        #ifdef HAS_CITYMAP_MAP
          vec2 plan = vUv * vec2(citymap_tiling, citymap_tiling_v) + vec2(diffdetailoffsetu, diffdetailoffsetv);
          vec4 city = texture2D(color_glow_map, plan);
          float built = step(1.0001 - citylevel, city.a);
          glow = city.rgb * color_glowstr * built;
          if (built * texture2D(citymap_map, plan * 25.0).a * texture2D(citymap_map, plan * 35.0).a > 0.04)
            c = overlay(c, 0.5 * (texture2D(citymap_map, plan * 1000.0).rgb + texture2D(citymap_map, plan * 100.0).rgb));
        #elif defined(W_SURFACE)
          glow = texture2D(color_glow_map, vUv).rgb * color_glowstr;
        #endif
      #endif
      #ifdef HAS_COLOR_EXTRAGLOW_MAP
        vec4 more = texture2D(color_extraglow_map, vUv * vec2(color_extraglow_tiling, color_extraglow_tiling_v) + vec2(diffdetailoffsetu, diffdetailoffsetv));
        glow += more.rgb * color_extraglowstr * step(1.0001 - extraglowlevel, more.a);
      #endif
      #ifdef HAS_NORMAL_MAP
        relief = upright(leaning(normal_map, vUv + vec2(diffoffsetu, 0.0)) * normalstr * smoothed);
        #ifdef HAS_NORMAL_DETAIL_MAP
          #ifdef W_MOON
            float first = 1.0;
          #else
            float first = normalstr;
          #endif
          relief.xy += (leaning(normal_detail_map, fine) * first + leaning(normal_detail_map, vUv * vec2(normal_detail_tiling, normal_detail_tiling_v) + vec2(diffdetailoffsetu, diffdetailoffsetv)) * 0.75) * normal_detailstr * smoothed;
        #endif
        relief = normalize(relief);
      #endif
      #ifndef W_MOON
        ice = min(1.0, ice + smoothstep(0.8, 0.99, height));  // (snow on the heights)
      #endif
    }
    c = mix(c, pole.rgb * 1.5, ice);
    relief = mix(relief, vec3(0.0, 0.0, 1.0), ice);
  #endif
  c = clamp(shifted(c), 0.0, 1.0);
  vec3 b = bent(n, relief), sent = c * sAmbient, eye = cameraPosition - sMiddle, at = vWorld - sMiddle, to = normalize(cameraPosition - vWorld), l = vec3(0.0, 1.0, 0.0), haze = vec3(0.0);
  float most = 0.0;
  for (int i = 0; i < SUNS; i++) {
    float strength = max(sSunLight[i].r, max(sSunLight[i].g, sSunLight[i].b));
    if (strength <= 0.0) continue;
    vec3 way = normalize(sSunAt[i] - vWorld);
    sent += clamp(c * sSunLight[i] * max(0.0, dot(b, way)), 0.0, 1.0);
    haze = max(haze, sHaze(eye, at, way));
    if (strength > most) most = strength, l = way;
  }
  float day = dot(l, n);
  #if defined(W_GAS) || defined(W_GASES)
    sent += c * haze * sAir.z;
    #ifdef W_GASES
      float rim = abs(dot(to, n));
      if (rim < 0.075) sent *= rim / 0.075;
    #elif defined(HAS_COLOR_GLOW_MAP)
      // planet_bd: a dwarf star's own light, whitest in the middle
      vec4 ember = texture2D(color_glow_map, vUv + vec2(diffdetailoffsetu, diffdetailoffsetv));
      float edgy = 1.0 - abs(dot(to, b));
      glow = clamp(shifted(ember.rgb * color_glowstr), 0.0, 1.0) * (1.0 - edgy) * 0.5 + ember.a * ember.rgb * (6.0 * (1.0 - pow(edgy, 0.15)) + 12.0 * (1.0 - pow(edgy, 0.05)));
    #endif
  #else
    vec3 shade = vec3(1.0);
    vec4 cloud = color_atmo, breath = color_atmo;
    #ifdef W_MOVING
      breath.rgb = linear(color_atmo.rgb);
      breath.a += edge(l, n, 6.0) * 0.075;
      #ifndef W_SURFACE
        breath.a += edge(to, n, 6.0) * pow(color_atmo.a, 0.3);
      #endif
      #if !defined(W_SURFACE) && !defined(W_BORON)
        breath.a -= (1.0 - edge(to, n, 0.2)) * color_atmo.a / 2.0;
      #endif
      #ifdef HAS_CLOUDMAP_MAP
        // three layers, bent by one picture and thinned by the wet regions of another
        vec2 uv = vUv1 + drift() + vec2(cloudsdiffoffsetu, 0.0), aside = -normalize(n - l).xy * vec2(0.001, -0.001);
        vec3 wet = vec3(cloudiness, pow(cloudiness, 1.5), cloudiness * cloudiness);
        #ifdef HAS_MOISTURE_MAP
          wet *= moisturestr * texture2D(moisture_map, vUv).rgb;
        #endif
        vec4 one = cloudmapstr * texture2D(cloudmap_map, uv * 2.0), two = cloudmapstr * texture2D(cloudmap_map, uv * 4.0), three = cloudmapstr * texture2D(cloudmap_map, uv);
        one.a *= wet.r, two.a *= wet.g, three.a *= wet.b;
        cloud = over(over(three, two), one);
        cloud.a = clamp((cloud.a * 2.5 - 0.5) * 1.25 + 0.5, 0.0, 1.0);
        vec4 near = over(over(texture2D(cloudmap_map, uv + aside) * wet.b, texture2D(cloudmap_map, uv * 4.0 + aside) * wet.g), texture2D(cloudmap_map, uv * 2.0 + aside) * wet.r);
        if (cloud.a < 1.0 && (near.a * 1.5 - 0.5) * 1.25 + 0.5 > 0.45) shade -= mix(0.99, 0.5, clamp(day, 0.0, 1.0));
      #endif
      cloud = max(breath, cloud);
      cloud.rgb = mix(cloud.rgb, linear(color_atmo.rgb), clamp(cloud_colorfactor, 0.0, 1.0));
    #else
      #ifdef W_MOON
        breath.a += edge(l, n, 6.0) * 0.075;
      #endif
      breath.a += edge(to, n, 6.0) * pow(color_atmo.a, 0.3) - (1.0 - edge(to, n, 0.2)) * color_atmo.a / 2.0;
      cloud = breath;
      #ifdef HAS_CLOUDMAP_MAP
        float share = clouds_detail_maskstr * vTint.r, whole = cloudmapstr, mask;
        vec2 uv = vUv1 + vec2(cloudsdiffoffsetu, 0.0);
        #ifdef W_MOON
          vec2 thin = vUv1 * vec2(clouds_detail_mask_tiling, clouds_detail_mask_tiling_v) + vec2(cloudsdiffdetailoffsetu, cloudsdiffdetailoffsetv);
          whole = clouds_maskstr;
          mask = 0.0;
          #ifdef HAS_CLOUDS_MASK_MAP
            mask = clouds_maskstr * texture2D(clouds_mask_map, uv).r;
          #endif
        #else
          vec2 thin = vUv1 * vec2(clouds_detail_mask_tiling, clouds_detail_mask_tiling_v) + vec2(cloudsdiffoffsetu, cloudsdiffdetailoffsetv);
          mask = cloudmapstr * texture2D(cloudmap_map, uv).r;
        #endif
        #ifdef HAS_CLOUDS_DETAIL_MASK_MAP
          mask = (mask + share * share * texture2D(clouds_detail_mask_map, thin).r) / max(whole + share, 0.0001);
        #endif
        mask = clamp(mask, 0.0, 1.0);
        float some = smoothstep(cloudcutoff - 0.4, cloudcutoff, mask), many = smoothstep(densecutoff - 0.4, densecutoff, mask);
        vec4 veil = max(some * max(texture2D(cloudmap_map, uv), texture2D(cloudmap_map, uv + vec2(0.25, 0.15))), share * some * texture2D(cloudmap_map, thin));
        #ifdef HAS_DENSECLOUDMAP_MAP
          veil = max(veil, many * max(texture2D(densecloudmap_map, uv + vec2(0.5, 0.125)), max(texture2D(densecloudmap_map, uv + vec2(-0.15, -0.25)), texture2D(densecloudmap_map, uv + vec2(0.25, 0.0)))));
        #endif
        cloud = max(breath, veil);
        // (their shadow lies a thousandth of the way round beside them: nothing to see from there)
        #ifdef W_MOON
          float thrown = veil.a;
        #else
          float thrown = max(veil.a, color_atmo.a);
        #endif
      #endif
      cloud.rgb = clamp(screen(cloud.rgb, breath.rgb), 0.0, 1.0);
      #ifdef W_MOON
        cloud.rgb += color_atmo.rgb;
      #else
        cloud.rgb = mix(cloud.rgb, color_atmo.rgb, clamp(cloud_colorfactor, 0.0, 1.0));
      #endif
      #ifdef HAS_CLOUDMAP_MAP
        if (cloud.a > 0.85) shade -= (1.0 - day) * 0.65 * cloud.a;
        if (thrown > 0.25) shade -= mix(1.0, 0.05, day) * 0.75 * thrown;
      #endif
    #endif
    #ifdef W_SURFACE
      sent += sea * 3.6 * hot;
      cloud.rgb += sea * cloud.rgb * 3.6 * hot;
      sent += haze.b * color_atmo.rgb * sAir.z;
    #endif
    sent = sent * haze.b + sent * (1.0 - sAir.z) + haze * sAir.z;
    #ifdef W_SURFACE
      sent += pow(clamp(-day - 0.1, 0.0, 1.0), 0.5) * glow * (1.0 - ice);
    #else
      sent += clamp(1.0 - dot(sent, vec3(0.299, 0.587, 0.114)) * 6.0, 0.0, 1.0) * glow * (1.0 - ice);
    #endif
    sent = mix(sent * max(shade, 0.0), cloud.rgb * 2.0 * haze + haze, clamp(cloud.a, 0.0, 1.0));
  #endif
  #ifdef W_GAS
    gl_FragColor = vec4(linear(min(min(sent, 1.0) + glow, 4.0)), 1.0);
  #else
    gl_FragColor = vec4(linear(min(sent, 1.0)), 1.0);
  #endif
#endif
}`;

const atmosphere = /* glsl */ `${air}${inAir}
void main() {
  vec3 eye = cameraPosition - sMiddle, at = vWorld - sMiddle, to = normalize(cameraPosition - vWorld);
  if (dot(to, vOut) <= 0.0) discard;
  vec3 sum = vec3(0.0);
  for (int i = 0; i < SUNS; i++) {
    if (max(sSunLight[i].r, max(sSunLight[i].g, sSunLight[i].b)) <= 0.0) continue;
    vec3 l = normalize(sSunAt[i] - vWorld);
    float f = dot(l, to);
    sum += smoothstep(-0.35, 0.05, dot(normalize(vOut), l)) * (0.75 + 0.75 * f * f) * sInAir(eye, at, l) * sWaves * sScatter.x * sScatter.z;
  }
  vec3 c = (1.0 - exp(-4.0 * sum)) * sAir.z;
  if (color_atmo.r < 1.0) c = color_atmo.rgb * c.b * c.b;
  gl_FragColor = vec4(clamp(c, 0.0, 1.0), 1.0);
}`;

const stars = /* glsl */ `
uniform vec3 pTiles;
void main() {
  vec3 mask = vec3(1.0), c = vec3(0.0);
  #ifdef HAS_DIFFUSE3_MAP
    mask = texture2D(diffuse3_map, vUv * pTiles.z).rgb;
  #endif
  #ifdef HAS_DIFFUSE_MAP
    c += texture2D(diffuse_map, vUv * pTiles.x).rgb * mask * 0.9;
  #endif
  #ifdef HAS_DIFFUSE2_MAP
    c += texture2D(diffuse2_map, vUv * pTiles.y).rgb * vec3(1.0, 1.0, 2.0) * mask.r * 0.25;
  #endif
  gl_FragColor = vec4(c * linear(color_emissive.rgb) * linear(vTint.rgb), 1.0);
}`;

// p1/high/complex_unlit, simple_unlit and background (p1_stars): up to three pictures and three masks. A layer without coordinates on
// the mesh is not drawn (shadergl/ogl/p1_complex_unlit.xml, "depends")
const layered = /* glsl */ `
vec4 laid(vec4 c, vec4 d, float strength, float how) {
  d *= strength * strength;  // (multiplied in twice)
  if (how == 2.0) return c + d;
  if (how == 3.0) return c - d;
  if (how == 4.0) return vec4(screen(c.rgb, d.rgb), 1.0 - (1.0 - c.a) * (1.0 - d.a));
  if (how == 5.0) return vec4(overlay(c.rgb, d.rgb), overlay(c.aaa, d.aaa).r);
  if (how == 6.0) return (c + d) * 0.5;
  return c * d;
}
void main() {
  vec4 c = diffuse_color;
  float first = 1.0, both = 1.0;
  #ifdef HAS_DIFFUSE_MAP
    c = diffusestr * texture2D(diffuse_map, vUv);
  #elif defined(W_STARS)
    c = vec4(1.0);
  #endif
  #ifdef HAS_DIFFUSE2_MAP
    #ifdef W_STARS
      c *= diffuse2str * texture2D(diffuse2_map, vUv1);
    #else
      c = laid(c, texture2D(diffuse2_map, vUv1), diffuse2str, dblend1);
    #endif
  #endif
  if (vUv2.x > -20000.0) {
    #ifdef HAS_DIFFUSE3_MAP
      c = laid(c, texture2D(diffuse3_map, vUv2), diffuse3str, dblend2);
    #endif
    #ifdef HAS_ALPHA1_MAP
      first = alpha1str * texture2D(alpha1_map, vUv2).g;
    #endif
    #ifdef HAS_ALPHA2_MAP
      both *= alpha2str * texture2D(alpha2_map, vUv2).g;
    #endif
  }
  #ifdef HAS_ALPHA3_MAP
    both *= alpha3str * texture2D(alpha3_map, vUv3.x > -20000.0 ? vUv3 : vUv2.x > -20000.0 ? vUv2 : vUv).g;
  #endif
  vec3 l = shifted(c.rgb * linear(vTint.rgb) * linear(color_emissive.rgb) * first * both) * vFade;
  #ifdef W_STARS
    l = min(l, 1.0);
  #endif
  l = clamp(l, 0.0, 1000.0);
  #ifdef W_COVERS
    gl_FragColor = vec4(l, clamp(c.a * both * vFade, 0.0, 1.0));
  #else
    gl_FragColor = vec4(l, 1.0);
  #endif
}`;

const rad = Math.PI / 180;
// one of these, or null: drawn as on ships. `scale`: of the scene to the metres the values are in. All give linear light: the page's last
// pass turns it into what a screen shows (skyScene.ts)
export function skyMaterial(m: MaterialData, textures: Record<string, Texture>, light: SkyLightUniforms, scale: number): { material: Material; uniforms: Record<string, IUniform> } | null {
  const v = (name: string, fallback: number) => m.values[name] ?? fallback, rgb = (name: string, fallback: number[]) => new Vector4(...(m.colors[name] ?? fallback));
  const globe = m.kind === "planet", way = wayOf(m);
  const fragment = globe ? planet : m.kind === "atmosphere" ? atmosphere : isStarfield(m) ? stars : isLight(m) ? layered : null;
  if (!fragment) return null;
  const defines: Record<string, string> = Object.fromEntries(Object.keys(textures).map((n) => [`HAS_${n.toUpperCase()}`, ""]));
  const outer = v("fouterradius", 0) * scale, inner = Math.min(v("finnerradius", 0) * scale, outer * 0.9999), wave = (name: string, fallback: number) => 1 / v(name, fallback) ** 4;
  const uniforms: Record<string, IUniform> = {
    ...light,
    sMiddle: { value: new Vector3() },
    sShift: { value: new Vector4(v("base_hue_shift", 0) * rad, v("base_saturation_shift", 1), v("base_brightness_shift", 1), v("base_contrast_shift", 1)) },
    sAir: { value: new Vector4(outer, inner, outer > 0 ? v("fdensity", 1) : 0, v("fscaledepth", 0.25)) },
    sScatter: { value: new Vector4(v("m_kr", 0.0025), v("m_km", 0.001), v("m_esun", globe ? 2 : 4), 0) },
    sWaves: { value: new Vector3(wave("wavelength_red", 0.65), wave("wavelength_green", 0.57), wave("wavelength_blue", 0.475)) },
    pTiles: { value: new Vector3(v("diffuse_tiling", 1), v("diffuse2_tiling", 1), v("diffuse3_tiling", 1)) },
    color_atmo: { value: rgb("color_atmo", globe ? [0, 0, 0, 0] : [1, 1, 1, 1]) },  // (opaque black in the shaders' own files: every globe without it would be black)
    color_water: { value: rgb("color_water", [0, 0, 0, 1]) },
    color_plains: { value: rgb("color_plains", [0, 0, 0, 1]) },
    color_emissive: { value: rgb("color_emissive", [1, 1, 1, 1]) },
    diffuse_color: { value: rgb("diffuse_color", [1, 1, 1, 1]) },
  };
  for (const [name, value] of Object.entries(numbers)) uniforms[name] = { value: v(name, value) };
  // (what the oldest globes and their successors do not share)
  if (globe && /earth|moon/.test(way)) uniforms.cloudmapstr.value = v("cloudmapstr", 1.3);
  for (const [name, texture] of Object.entries(textures)) uniforms[name] = { value: texture };
  const covers = !globe && /^(PRE)?ALPHA8/.test(m.blend ?? ""), haze = m.blend === "SCREEN";
  if (globe) defines[`W_${way.toUpperCase()}`] = "";
  if (/moving|surface|boron|gases/.test(way)) defines.W_MOVING = "";
  if (m.shader.includes("p1_stars")) defines.W_STARS = "";
  if (m.shader.includes("gas_mv_un")) defines.W_SHARP = "";
  if (covers) defines.W_COVERS = "";
  defines["W_SHARE(x)"] = way === "surface" ? "(x)" : "1.0";
  const named = `${head}
uniform float ${Object.keys(numbers).join(", ")};
uniform vec4 color_water, color_plains, color_emissive, diffuse_color;
${Object.keys(textures).map((n) => `uniform sampler2D ${n};`).join("\n")}`;
  const solid = globe || (m.blend ?? "NONE") === "NONE";
  const material = new ShaderMaterial({
    uniforms, defines, vertexShader: vertex, fragmentShader: named + fragment, side: DoubleSide, toneMapped: false,
    ...(solid ? {} : { transparent: true, depthWrite: false, blending: covers ? NormalBlending : haze ? CustomBlending : AdditiveBlending }),
  });
  if (haze) material.blendSrc = OneFactor, material.blendDst = OneMinusSrcColorFactor;
  return { uniforms, material };
}

// what a part's look changes of its material, for the preview; as core/src/sky.cpp writes it
export interface Look { hue?: number; saturation?: number; brightness?: number; color?: string }
export function worn(is: MaterialData, look: Look | undefined): MaterialData {
  // (p1_stars uses neither shifts nor tint; coloured, it becomes a p1_complex_unlit)
  const stars = is.shader.includes("p1_stars");
  const m = stars ? { ...is, values: { ...is.values, base_hue_shift: 0, base_saturation_shift: 1, base_brightness_shift: 1, base_contrast_shift: 1 }, colors: { ...is.colors, color_emissive: [1, 1, 1, 1] as [number, number, number, number] } } : is;
  if (!look) return m;
  const values = { ...m.values }, colors = { ...m.colors };
  if (look.hue !== undefined) values.base_hue_shift = look.hue;
  if (look.saturation !== undefined) values.base_saturation_shift = look.saturation;
  if (look.brightness !== undefined) values.base_brightness_shift = look.brightness;
  if (look.color) {
    const n = Number.parseInt(look.color.slice(1), 16);
    // (full red would switch the colour of air off: core/src/sky.cpp, air_color)
    colors[m.kind === "atmosphere" ? "color_atmo" : "color_emissive"] = [Math.min(n >> 16, m.kind === "atmosphere" ? 254 : 255) / 255, ((n >> 8) & 255) / 255, (n & 255) / 255, 1];
  }
  return { ...m, values, colors };
}
// what globes are lit with: their shaders take a light's colour as stored and leave its intensity out (CALC_STRAUSS_PBR_ANI2 in common.glsl)
export const lightColor = (hex: string, intensity: number) => {
  const c = new Color(hex).convertLinearToSRGB();
  return new Vector3(c.r, c.g, c.b).multiplyScalar(intensity > 0 ? 1 : 0);
};
