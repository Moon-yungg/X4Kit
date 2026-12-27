// The game's materials for the 3D view (host model.mesh `materials`, model.textures): three.js materials that read a
// mesh's tint and masks as the game's own shaders do (docs/formats/xmf.md, "Materials"), and the textures behind them.
import {
  AdditiveBlending, CompressedTexture, DataTexture, DoubleSide, LinearFilter, LinearMipmapLinearFilter, Material, Matrix3,
  MeshStandardMaterial, NoColorSpace, RED_GREEN_RGTC2_Format, RED_RGTC1_Format, RepeatWrapping, RGBA_BPTC_Format,
  RGBA_S3TC_DXT1_Format, RGBA_S3TC_DXT3_Format, RGBA_S3TC_DXT5_Format, RGBAFormat, ShaderMaterial, SRGBColorSpace, Texture, UnsignedByteType,
  Vector3, Vector4, type CompressedPixelFormat, type IUniform,
} from "three";
import { requestBuffers } from "./buffers";
import { skyMaterial, skyTextures, type SkyLightUniforms } from "./sky/skyMaterials";

export interface MaterialData {
  // solid; cutout, decal: holes by alpha; glass: blended; multimat: finish by vertex; unlit: screens; light, distortion:
  // effects; logo, code: pictures the game fills in at run time, the owner's logo and the ship's code; cornea: only shines
  // planet, atmosphere: of skies (sky/skyMaterials.ts)
  kind: "solid" | "cutout" | "decal" | "glass" | "multimat" | "unlit" | "light" | "distortion" | "logo" | "code" | "cornea" | "planet" | "atmosphere";
  shader: string;
  blend?: string;
  maps: Record<string, string>;
  values: Record<string, number>;
  colors: Record<string, [number, number, number, number]>;
}

// values of a paint mod (libraries/paintmods.xml): the shaders' U_override_* and U_pattern_*
export interface Paint {
  id?: string;
  faction: string;
  hue: number;
  brightness: number;
  saturation: number;
  metal: number;
  smooth: number;
  dirt: number;
  extradirt: number;
  pattern?: string;  // a texture laid over the painted places; empty: none
  scale?: number;
  strength?: number;
  sharpness?: number;
  invert?: boolean;
  color?: [number, number, number, number];
}

// texture coordinates moving over time: keys are [frame, value], 30 frames a second
export interface UvMove {
  set: number;
  start: number;
  end: number;
  u: [number, number][];
  v: [number, number][];
  turn: [number, number][];
  tileU: [number, number][];
  tileV: [number, number][];
}

// the value at a frame, straight between keys
export function keyed(keys: [number, number][], frame: number, fallback: number): number {
  if (!keys.length) return fallback;
  if (frame <= keys[0][0]) return keys[0][1];
  for (let i = 1; i < keys.length; i++) {
    const [f1, v1] = keys[i];
    if (frame > f1) continue;
    const [f0, v0] = keys[i - 1];
    return f1 > f0 ? v0 + ((v1 - v0) * (frame - f0)) / (f1 - f0) : v1;
  }
  return keys[keys.length - 1][1];
}

// where a loop stands after `seconds`. Its first frame follows its last one, so the way back into the loop is a frame, too
export function moveMatrix(m: UvMove, seconds: number, out: Matrix3): Matrix3 {
  const length = m.end - m.start + 1;
  const frame = m.start - 1 + ((((seconds * 30) % length) + length) % length);
  const turn = keyed(m.turn, frame, 0), c = Math.cos(turn), s = Math.sin(turn);
  const su = keyed(m.tileU, frame, 1), sv = keyed(m.tileV, frame, 1);
  // tiling and turning around the picture's middle, then the offset
  return out.set(
    su * c, -sv * s, 0.5 - 0.5 * (su * c - sv * s) + keyed(m.u, frame, 0),
    su * s, sv * c, 0.5 - 0.5 * (su * s + sv * c) + keyed(m.v, frame, 0),
    0, 0, 1,
  );
}

// (WebView2 140 and later decode by themselves, many times faster; TypeScript's library does not know it yet)
const decode = (Uint8Array as unknown as { fromBase64?: (s: string) => Uint8Array<ArrayBuffer> }).fromBase64;
export function bytes(base64: string | ArrayBuffer): ArrayBuffer {
  if (typeof base64 !== "string") return base64;
  if (decode) return decode.call(Uint8Array, base64).buffer;
  const text = atob(base64);
  const out = new Uint8Array(text.length);
  for (let i = 0; i < text.length; i++) out[i] = text.charCodeAt(i);
  return out.buffer;
}

// ---- textures ----

interface TextureData {
  format: string;
  levels: [number, number, number][];  // width, height, bytes
  data: string | ArrayBuffer;
}

interface Kept {
  texture: Texture | null;  // null: the game has none, or it is broken
  size: number;             // asked with
  bytes: number;
  users: number;
}

const kKeepBytes = 128_000_000;  // of textures no view shows any more, for the next model; those in use do not count
const kBatch = 8;                // files per request: the host has two workers for everything
const kept = new Map<string, Kept>();  // least recently used first

const formats: Record<string, CompressedPixelFormat> = {
  BC1: RGBA_S3TC_DXT1_Format, BC2: RGBA_S3TC_DXT3_Format, BC3: RGBA_S3TC_DXT5_Format, BC4: RED_RGTC1_Format,
  BC5: RED_GREEN_RGTC2_Format, BC7: RGBA_BPTC_Format,
};

// colours are stored for the eye (sRGB), everything else (normals, smoothness, detail) as plain numbers
const isColor = (property: string) => property === "diffuse_map" || property === "color_glow_map" || property === "color_dirt_map" || property === "diffuse_paint_map" || property === "diffuse2_map";

function build(d: TextureData, color: boolean, layers: boolean): Texture {
  const data = new Uint8Array(bytes(d.data));
  let at = 0;
  const mipmaps = d.levels.map(([width, height, size]) => ({ width, height, data: data.subarray(at, (at += size)) }));
  const compressed = formats[d.format];
  const t = compressed !== undefined
    ? new CompressedTexture(mipmaps as unknown as ImageData[], mipmaps[0].width, mipmaps[0].height, compressed, UnsignedByteType)
    : new DataTexture(mipmaps[0].data, mipmaps[0].width, mipmaps[0].height, RGBAFormat, UnsignedByteType);
  t.colorSpace = color ? SRGBColorSpace : NoColorSpace;
  t.wrapS = t.wrapT = RepeatWrapping;
  if (!layers) {
    const mips = compressed === undefined || mipmaps.length > 1;
    t.generateMipmaps = compressed === undefined;
    t.magFilter = LinearFilter;
    t.minFilter = mips ? LinearMipmapLinearFilter : LinearFilter;
    t.anisotropy = 8;
  }
  t.needsUpdate = true;
  return t;
}

function trim(): void {
  let spare = 0;
  for (const k of kept.values()) if (!k.users) spare += k.bytes;
  for (const [key, k] of kept) {
    if (spare <= kKeepBytes) break;
    if (k.users) continue;
    spare -= k.bytes;
    k.texture?.dispose();
    kept.delete(key);
  }
}

// one picture may be read as colour here and as numbers there
const keyOf = (file: string, color: boolean) => (color ? "c:" : "n:") + file;

export interface Wanted {
  file: string;
  color: boolean;
}

// reads what is not kept yet (or kept smaller) and calls `arrived` after each batch; stops when `live` says so
export async function loadTextures(wanted: Wanted[], size: number, live: () => boolean, arrived: () => void): Promise<void> {
  const missing = [...new Map(wanted.map((w) => [keyOf(w.file, w.color), w])).entries()]
    .filter(([key]) => (kept.get(key)?.size ?? 0) < size);
  for (let at = 0; at < missing.length && live(); at += kBatch) {
    const part = missing.slice(at, at + kBatch);
    const { textures } = await requestBuffers<{ textures: (TextureData | null)[] }>("model.textures", { files: part.map(([, w]) => w.file), size });
    part.forEach(([key, w], i) => {
      const d = textures[i];
      const old = kept.get(key);
      if (old && old.size >= size) return;  // another view was faster
      const next: Kept = {
        texture: d && d.levels.length ? build(d, w.color, w.file.startsWith("layers:")) : null, size,
        bytes: d ? d.levels.reduce((n, l) => n + l[2], 0) : 0, users: old?.users ?? 0,
      };
      // a finer version replaces the coarse one in place, for every material that shows it
      if (old?.texture && next.texture) {
        replaced.set(old.texture, next.texture);
        old.texture.dispose();
      }
      kept.delete(key);
      kept.set(key, next);
    });
    if (live()) arrived();
  }
}
const replaced = new WeakMap<Texture, Texture>();

export const textureBytes = () => {
  let used = 0, spare = 0;
  for (const k of kept.values()) k.users ? (used += k.bytes) : (spare += k.bytes);
  return { used, spare, count: kept.size };
};

// ---- materials ----

// the shaders of the second generation (complex_surface_pom.f, complex_boron_pom.f): tint and dirt follow the relief
const deep = (m: MaterialData) => /^p2_complex_(surface|boron)/.test(m.shader);

// the pictures a material is drawn with, by the shader's name for them
export function texturesOf(m: MaterialData): Record<string, Wanted> {
  const out: Record<string, Wanted> = {};
  if (m.kind === "distortion" || m.kind === "logo") return out;
  const names = m.kind === "light" || m.kind === "unlit"
    ? ["diffuse_map", "diffuse2_map", "uvoffset_map"]
    : m.kind === "code" ? ["diffuse_map"] : m.kind === "cornea" ? ["normal_map"]
    : ["diffuse_map", "normal_map", "normal_detail_map", "smooth_map", "metal_map", "color_glow_map", "diffuse_detail_map", "color_dirt_map", "diffuse_paint_map"];
  if (deep(m)) names.push("height_map");
  for (const p of names) {
    if (m.maps[p]) out[p] = { file: m.maps[p], color: isColor(p) };
  }
  // steering jets (p1_effect_unlit) have no picture but a glow; plain white without it
  if (m.kind === "light" && !m.maps.diffuse_map && m.maps.color_glow_map) out.diffuse_map = { file: m.maps.color_glow_map, color: true };
  if (m.kind === "multimat" && m.maps.diffuse_detail3d_map) out.layers = { file: `layers:${m.maps.diffuse_detail3d_map}`, color: false };
  return out;
}

const uniformOf: Record<string, string> = {
  diffuse_map: "gDiffuse", normal_map: "gNormal", smooth_map: "gSmooth", metal_map: "gMetal", color_glow_map: "gGlow",
  diffuse_detail_map: "gDetail", color_dirt_map: "gDirt", height_map: "gHeight", layers: "gLayers",
  normal_detail_map: "gFine", diffuse_paint_map: "gLaid", diffuse2_map: "gDiffuse2", uvoffset_map: "gOffset",
};

const vertexHead = /* glsl */ `
attribute vec4 tint;
attribute vec4 mask;
attribute vec2 uv2nd;
uniform mat3 gMove0, gMove1;
varying vec2 vGameUv;
varying vec2 vSecondUv;
varying vec4 vTint;
varying vec4 vMask;
#ifdef G_PAINT
varying vec3 vLocal, vLocalNormal;
#endif
`;
const vertexBody = /* glsl */ `
vGameUv = (gMove0 * vec3(uv, 1.0)).xy;
vSecondUv = uv2nd.x < -20000.0 ? uv2nd : (gMove1 * vec3(uv2nd, 1.0)).xy;
#ifdef G_PAINT
vLocal = position;
vLocalNormal = normal;
#endif
vTint = vec4(pow(tint.rgb, vec3(2.2)), tint.a);
vMask = mask;
`;

const fragmentHead = /* glsl */ `
varying vec2 vGameUv;
varying vec4 vTint;
varying vec4 vMask;
varying vec2 vSecondUv;
uniform sampler2D gDiffuse, gNormal, gSmooth, gMetal, gGlow, gDetail, gDirt, gHeight, gLayers, gFine, gLaid;
uniform float gGlowBoost;   // what the light setting makes of glowing places
uniform vec3 gFineScale;    // tiling u, v, strength
uniform float gLaidStrength;
#ifdef G_PAINT
varying vec3 vLocal, vLocalNormal;
uniform sampler2D gPattern;
uniform vec4 gPatternShape;  // scale, strength, sharpness, inverted
uniform vec4 gPatternColor;  // alpha 0: no pattern
#endif
#ifdef G_CODE
uniform float gCode[6];      // the glyphs of the ship's code: A to Z, 0 to 9
#endif
uniform vec4 gColor;
uniform vec4 gValues;       // smoothness, metalness, normal strength, glow strength
uniform vec3 gDetailScale;  // tiling u, v, strength
uniform vec3 gDirtScale;
uniform vec3 gPaint;        // hue in radians, brightness, saturation
uniform vec4 gPaintFinish;  // metal, smooth, dirt, extra dirt

float gOverlay(float a, float b) {
  return mix(2.0 * a * b, 1.0 - 2.0 * (1.0 - b) * (1.0 - a), clamp(10.0 * (a - 0.45), 0.0, 1.0));
}
// the shaders' make_ColorMatrix: brightness, then saturation, then hue around the grey axis, each by the mask
vec3 gPainted(vec3 c, float m) {
  c *= gPaint.y * m + 1.0;
  c = mix(vec3(dot(c, vec3(0.3086, 0.6094, 0.0820))), c, gPaint.z * m + 1.0);
  float a = gPaint.x * m, k = 0.57735026919;
  vec3 axis = vec3(k);
  c = c * cos(a) - cross(axis, c) * sin(a) + axis * dot(axis, c) * (1.0 - cos(a));
  return clamp(c, 0.0, 1.0);
}
// tangent and binormal from the texture coordinates. The files' tangents point against u and their binormals along v,
// and the shaders negate the tangent: a normal's red is +u, its green +v
vec3 gPerturbed(vec3 eye, vec3 n, vec3 map, float side) {
  vec3 q0 = dFdx(eye), q1 = dFdy(eye);
  vec2 st0 = dFdx(vGameUv), st1 = dFdy(vGameUv);
  vec3 q1perp = cross(q1, n), q0perp = cross(n, q0);
  vec3 t = q1perp * st0.x + q0perp * st1.x, b = q1perp * st0.y + q0perp * st1.y;
  float det = max(dot(t, t), dot(b, b));
  float s = det == 0.0 ? 0.0 : inversesqrt(det) * side;
  return normalize(t * s * map.x + b * s * map.y + n * map.z);
}
`;

const fragmentColor = /* glsl */ `
vec4 gBase = gColor;
#ifdef G_DIFFUSE
  #ifdef G_CODE
    // a vertex says by its tint's alpha which of the six places it belongs to; the glyphs stand in columns of eight
    int gPlace = vTint.a < 0.1 ? 0 : vTint.a < 0.2 ? 1 : vTint.a < 0.35 ? 2 : vTint.a < 0.5 ? 3 : vTint.a < 0.65 ? 4 : 5;
    float gGlyph = gCode[gPlace];
    gBase = texture2D(gDiffuse, vGameUv + vec2(floor(gGlyph / 8.0), mod(gGlyph, 8.0)) / 8.0);
  #elif defined(G_GLASS)
    gBase *= texture2D(gDiffuse, vGameUv);
  #else
    gBase = texture2D(gDiffuse, vGameUv);
  #endif
  #ifdef G_DIFFUSE_GREY
    gBase = vec4(gBase.rrr, 1.0);
  #endif
#endif
#ifdef G_CUTOUT
  // the edge falls where the alpha crosses a half, softened over one pixel by the picture's antialiasing (as the game's
  // AlphaTestWithCoverage)
  float gEdge = (gBase.a - 0.5) / max(fwidth(gBase.a), 0.0001) + 0.5;
  if (gEdge <= 0.0) discard;
#endif
float gS = gValues.x, gM = gValues.y;
#ifdef G_MULTIMAT
  // the finish of a vertex: smoothness, metalness and the layer whose average stands for its pattern
  vec4 gLayer = texelFetch(gLayers, ivec2(min(int(vMask.b * 255.0 + 0.5), textureSize(gLayers, 0).x - 1), 0), 0);
  gBase.rgb *= gLayer.r;
  gS = vMask.r * gLayer.g;
  gM = vMask.g * gLayer.b;
#else
  #ifdef G_SMOOTH
    gS *= texture2D(gSmooth, vGameUv).r;
  #endif
  #ifdef G_METAL
    gM *= texture2D(gMetal, vGameUv).r;
  #endif
  #ifdef G_DETAIL
    vec3 gD = texture2D(gDetail, vGameUv * gDetailScale.xy).rgb * gDetailScale.z;
    gBase.rgb *= gD.r;
    gS = gOverlay(gS, gD.g);
    gM = gOverlay(gM, gD.b);
  #endif
#endif
#ifdef G_DEEP
  // the relief: full where nothing says otherwise. Hollows lose the tint's colour and gather dirt
  float gH = 1.0, gHollow = 1.0 - gBase.r;
  #ifdef G_HEIGHT
    gH = texture2D(gHeight, vGameUv).r;
    gHollow = 1.0 - gH;
  #endif
  vec3 gGrey = vec3(dot(vTint.rgb, vec3(0.3086, 0.6094, 0.0820)));
  gBase.rgb *= mix(gGrey, vTint.rgb, clamp((gH - 0.539) * 2.16, 0.0, 1.0));
#elif !defined(G_GLASS)
  gBase.rgb *= vTint.rgb;
#endif
#ifdef G_PAINT
  gBase.rgb = gPainted(gBase.rgb, vMask.r);
#endif
#if defined(G_LAID) && !defined(G_DEEP)
  // the dirt laid over the whole hull by coordinates of its own (complex_surface.f)
  if (vSecondUv.x > -20000.0) {
    #ifdef G_PAINT
      vec4 gLay = texture2D(gLaid, vSecondUv) * clamp(gLaidStrength + gPaintFinish.z, 0.0, 1.0);
    #else
      vec4 gLay = texture2D(gLaid, vSecondUv) * gLaidStrength;
    #endif
    gBase.rgb = mix(gBase.rgb, gLay.rgb, clamp(gLay.a, 0.0, 1.0));
    float gKept = mix(1.0, 0.15, clamp(2.0 * gLay.a, 0.0, 1.0));
    gS *= gKept;
    gM *= gKept;
  }
#endif
#if defined(G_DIRT) && !defined(G_MULTIMAT)
  vec4 gDirtMap = texture2D(gDirt, vGameUv * gDirtScale.xy);
#ifdef G_DEEP
  float gDirty = clamp(pow(vMask.a, 2.2) * gHollow * gDirtMap.a, 0.0, 1.0);
  gBase.rgb = mix(gBase.rgb, gDirtMap.rgb, gDirty);
  gS *= 1.0 - gDirty;
  gM *= 1.0 - gDirty;
#else
  #ifdef G_PAINT
    float gDirty = clamp(vMask.b * clamp(gDirtScale.z + gPaintFinish.z * vMask.r, 0.0, 1.0) + gPaintFinish.w * vMask.r, 0.0, 1.0);
  #else
    float gDirty = clamp(vMask.b * gDirtScale.z, 0.0, 1.0);
    #ifdef G_DIRT_ALPHA
      gDirty = clamp(vMask.a * gDirtScale.z, 0.0, 1.0);
    #endif
  #endif
  gBase.rgb = mix(gBase.rgb, gBase.rgb * gDirtMap.rgb, gDirty);
  gS -= gS * (1.0 - gDirtMap.a) * gDirty;
#endif
#endif
#if defined(G_LAID) && defined(G_DEEP)
  // the second generation lays it after the other dirt, and fully dull (complex_surface_pom.f)
  if (vSecondUv.x > -20000.0) {
    #ifdef G_PAINT
      float gLayStrength = clamp(gLaidStrength + gPaintFinish.z, 0.0, 1.0);
    #else
      float gLayStrength = gLaidStrength;
    #endif
    vec4 gLay = texture2D(gLaid, vSecondUv) * gLayStrength;
    gLayStrength *= gLay.a;
    gBase.rgb = mix(gBase.rgb, gLay.rgb, gLayStrength);
    gS *= 1.0 - gLayStrength;
    gM *= 1.0 - gLayStrength;
  }
#endif
#ifdef G_PAINT
  gS = clamp(gS + gPaintFinish.y * vMask.r, 0.0, 1.0);
  gM = clamp(gM + gPaintFinish.x * vMask.r, 0.0, 1.0);
  if (gPatternColor.a > 0.0 && vMask.r > 0.0) {
    // projected from three sides, blended by the normal; the game's z runs the other way
    vec3 gAt = vec3(vLocal.xy, -vLocal.z) / gPatternShape.x;
    vec3 gSides = pow(abs(normalize(vLocalNormal)), vec3(gPatternShape.z));
    gSides /= gSides.x + gSides.y + gSides.z;
    vec4 gP = texture2D(gPattern, -gAt.zy - 0.5) * gSides.x + texture2D(gPattern, -gAt.xz - 0.5) * gSides.y + texture2D(gPattern, -gAt.xy - 0.5) * gSides.z;
    if (gPatternShape.w > 0.5) gP.rgb = 1.0 - gP.rgb;
    gP *= gPatternShape.y;
    gP.a *= vMask.r;
    gBase.rgb = gBase.rgb * (1.0 - gP.a) + pow(max(gP.rgb, 0.0), vec3(2.2)) * gPatternColor.rgb * gP.a;
    float gMatte = gP.a * length(gP.rgb);
    gM = clamp(gM * (1.0 - gMatte) + 0.1 * gMatte, 0.0, 1.0);
    gS = clamp(gS * (1.0 - gMatte) + 0.5 * gMatte, 0.0, 1.0);
  }
#endif
diffuseColor = vec4(gBase.rgb, diffuseColor.a);
#if defined(G_GLASS) || defined(G_MARK)
  diffuseColor.a = gBase.a;
#endif
#ifdef G_CUTOUT
  diffuseColor.a = min(gEdge, 1.0);
#endif
`;

const fragmentNormal = /* glsl */ `
#ifdef G_NORMAL
  vec2 gXy = (texture2D(gNormal, vGameUv).xy * 2.0 - 1.0) * gValues.z;
  #ifdef G_FINE
    gXy += (texture2D(gFine, vGameUv * gFineScale.xy).xy * 2.0 - 1.0) * gFineScale.z;
  #endif
  #ifdef G_NORMAL_UP
    gXy.y = -gXy.y;
  #endif
  normal = gPerturbed(-vViewPosition, normal, vec3(gXy, sqrt(max(0.0, 1.0 - dot(gXy, gXy)))), faceDirection);
#endif
`;

const fragmentGlow = /* glsl */ `
#ifdef G_GLOW
  vec4 gG = texture2D(gGlow, vGameUv) * gValues.w;
  #ifdef G_GLOW_GREY
    gG.rgb = gG.rrr;
  #endif
  totalEmissiveRadiance += gG.rgb * gGlowBoost;
#endif
`;

// complex_unlit.f, complex_unlit_uvdistort.f, simple_unlit.f: two pictures blended, tinted, turned in colour
const lightFragment = /* glsl */ `
varying vec2 vGameUv;
varying vec2 vSecondUv;
varying vec4 vTint;
varying vec3 vToEye;
varying vec3 vEyeNormal;
uniform sampler2D gDiffuse, gDiffuse2, gOffset;
uniform vec4 gColor;
uniform vec3 gLit;          // colour
uniform vec4 gStrength;     // of the first picture, of the second, how they blend, overall
uniform vec4 gShift;        // hue in radians, brightness, saturation, contrast
uniform vec4 gWave;         // tiling u, v, speed u, v of the offset picture
uniform float gWaveStrength, gTime;
uniform vec3 gFresnel;      // power, boost, least
uniform float gBounded;     // 1: no bloom follows, keep within what a screen shows
float gOverlay(float a, float b) {
  return mix(2.0 * a * b, 1.0 - 2.0 * (1.0 - b) * (1.0 - a), clamp(10.0 * (a - 0.45), 0.0, 1.0));
}
vec2 gBent(vec2 uv) {
#ifdef G_OFFSET
  return uv + gWaveStrength * (texture2D(gOffset, uv * gWave.xy + gTime * gWave.zw).rg - 0.5) * 2.0;
#else
  return uv;
#endif
}
void main() {
  vec4 c = gColor;
#ifdef G_DIFFUSE
  c = gStrength.x * texture2D(gDiffuse, gBent(vGameUv));
  #ifdef G_DIFFUSE_GREY
    c = vec4(c.rrr, 1.0);
  #endif
#endif
#ifdef G_DIFFUSE2
  {
    // (the shaders multiply the second strength in twice)
    vec4 d = gStrength.y * gStrength.y * texture2D(gDiffuse2, gBent(vSecondUv));
    int how = int(gStrength.z + 0.5);
    if (how == 2) c += d;
    else if (how == 3) c -= d;
    else if (how == 4) c = 1.0 - (1.0 - c) * (1.0 - d);
    else if (how == 5) c = vec4(gOverlay(c.r, d.r), gOverlay(c.g, d.g), gOverlay(c.b, d.b), gOverlay(c.a, d.a));
    else if (how == 6) c = (c + d) * 0.5;
    else c *= d;
  }
#endif
  vec3 l = max(c.rgb, 0.0) * vTint.rgb * gLit * gShift.y;
  l = (l - 0.5) * gShift.w + 0.5;
  l = mix(vec3(dot(l, vec3(0.3086, 0.6094, 0.0820))), l, gShift.z);
  vec3 axis = vec3(0.57735026919);
  l = l * cos(gShift.x) - cross(axis, l) * sin(gShift.x) + axis * dot(axis, l) * (1.0 - cos(gShift.x));
  if (gFresnel.x > 0.0) l *= gFresnel.y - max(pow(max(dot(normalize(vToEye), normalize(vEyeNormal)), 0.0), gFresnel.x), gFresnel.z) * gFresnel.y;
  l = clamp(l, 0.0, 1000.0) * gStrength.w;
  gl_FragColor = vec4(mix(min(l, 8.0), 1.0 - exp(-l), gBounded), 1.0);
  #include <tonemapping_fragment>
  #include <colorspace_fragment>
}
`;
const lightVertex = `${vertexHead}
varying vec3 vToEye;
varying vec3 vEyeNormal;
void main() {
  ${vertexBody}
  if (vSecondUv.x < -20000.0) vSecondUv = vec2(0.0);  // as the game reads coordinates a mesh does not have
  vec4 eye = modelViewMatrix * vec4(position, 1.0);
  vToEye = -eye.xyz;
  vEyeNormal = normalMatrix * normal;
  gl_Position = projectionMatrix * eye;
}`;

function surface(m: MaterialData, uniforms: Record<string, IUniform>, defines: Record<string, string>): MeshStandardMaterial {
  const material = new MeshStandardMaterial({ side: DoubleSide });
  material.defines = { ...material.defines, ...defines };
  material.onBeforeCompile = (shader) => {
    Object.assign(shader.uniforms, uniforms);
    shader.vertexShader = vertexHead + shader.vertexShader.replace("#include <begin_vertex>", `#include <begin_vertex>\n${vertexBody}`);
    shader.fragmentShader = fragmentHead + shader.fragmentShader
      .replace("#include <map_fragment>", fragmentColor)
      .replace("#include <roughnessmap_fragment>", "float roughnessFactor = clamp(1.01 - gS, 0.0, 1.0);")  // smooth2rough
      .replace("#include <metalnessmap_fragment>", "float metalnessFactor = clamp(gM, 0.0, 1.0);")
      .replace("#include <normal_fragment_maps>", fragmentNormal)
      .replace("#include <emissivemap_fragment>", fragmentGlow)
      // only what glows by itself may be brighter than white and bloom, not the sun's glint on bare metal
      .replace("#include <opaque_fragment>", "outgoingLight = min(outgoingLight - totalEmissiveRadiance, 1.0) + totalEmissiveRadiance;\n#include <opaque_fragment>");
  };
  if (m.kind === "glass" || m.kind === "logo" || m.kind === "code") {
    material.transparent = true;
    material.depthWrite = false;
  }
  if (m.kind === "decal" || m.kind === "cutout") material.alphaToCoverage = true;
  if (m.kind === "cornea") {  // clear: only its reflections show
    material.blending = AdditiveBlending;
    material.transparent = true;
    material.depthWrite = false;
  }
  if (m.kind === "decal" || m.kind === "logo" || m.kind === "code") {  // lies on the hull
    material.polygonOffset = true;
    material.polygonOffsetFactor = material.polygonOffsetUnits = -2;
  }
  return material;
}

const grey = (t: Texture | undefined) => (t as CompressedTexture | undefined)?.format === RED_RGTC1_Format;

const letters = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
const kCode = "KIT001";  // every ship of the game has a code of its own; this one says who drew it

const kPlain: Paint = { faction: "", hue: 0, brightness: 0, saturation: 0, metal: 0, smooth: 0, dirt: 0, extradirt: 0 };

interface Made {
  material: Material;
  uniforms: Record<string, IUniform>;
  moves: UvMove[];
}

// A material as it is used: the same one moves on one part and stands still on another
export const useKey = (name: string, moves?: UvMove[]) => (moves?.length ? `${name}\u0000${JSON.stringify(moves)}` : name);

// The materials of one model, by name. A material shows once its textures are there; until then get() has none
export class GameMaterials {
  private made = new Map<string, Made>();
  private held = new Set<string>();  // keys of `kept`
  private wireframe = false;
  private logo = "";
  private pattern = "";
  // shared by all: one value changes every material
  private shared = {
    gPaint: { value: new Vector3() }, gPaintFinish: { value: new Vector4() }, gPattern: { value: null as Texture | null },
    gPatternShape: { value: new Vector4(1, 0, 1, 0) }, gPatternColor: { value: new Vector4(1, 1, 1, 0) },
    gGlowBoost: { value: 1 }, gTime: { value: 0 }, gBounded: { value: 1 },
  };
  private paint: Paint = kPlain;

  // sky: drawn as the sky of a cluster, with that light and at that scale
  constructor(private data: Record<string, MaterialData>, paint: Paint | null = null, logo = "", private sky?: { light: SkyLightUniforms; scale: number }) {
    this.setOwner(paint, logo);
  }

  // more materials (another slot's equipment)
  add(data: Record<string, MaterialData>) {
    this.data = { ...this.data, ...data };
  }

  // looks otherwise from now on; there again after the next refresh()
  restyle(name: string, data: MaterialData) {
    this.data[name] = data;
    this.made.get(name)?.material.dispose();
    this.made.delete(name);
  }
  uniformsOf(name: string) {
    return this.made.get(name)?.uniforms;
  }

  // whose ship it is: the paint, and the logo's texture. Their pictures have to be loaded (wanted) and taken (refresh)
  setOwner(p: Paint | null, logo: string) {
    const v = (this.paint = p ?? kPlain);
    this.shared.gPaint.value.set((v.hue * Math.PI) / 180, v.brightness, v.saturation);
    this.shared.gPaintFinish.value.set(v.metal, v.smooth, v.dirt, v.extradirt);
    this.pattern = v.pattern ?? "";
    this.shared.gPatternColor.value.w = 0;  // until its picture is there
    if (logo !== this.logo) {
      this.logo = logo;
      for (const [key, m] of this.made)
        if (this.data[key.split("\u0000")[0]]?.kind === "logo") {
          m.material.dispose();
          this.made.delete(key);
        }
    }
  }

  // how bright glowing places and effects are; `bloom`: values above 1 go on to a bloom pass
  setLight(glow: number, bloom: boolean) {
    this.shared.gGlowBoost.value = glow;
    this.shared.gBounded.value = bloom ? 0 : 1;
  }

  private texturesOf(m: MaterialData): Record<string, Wanted> {
    const own = this.sky && skyTextures(m);
    if (own) return own;
    return m.kind === "logo" && this.logo ? { diffuse_map: { file: this.logo, color: true } } : texturesOf(m);
  }

  wanted(): Wanted[] {
    const all = Object.values(this.data).flatMap((m) => Object.values(this.texturesOf(m)));
    if (this.pattern) all.push({ file: this.pattern, color: false });  // the shader turns it linear itself
    return all;
  }

  // null: not there yet, or a name the game does not know. The first call for a part that moves makes its own copy
  get(name: string, moves?: UvMove[]): Material | null {
    const key = useKey(name, moves);
    const there = this.made.get(key);
    if (there || !moves?.length || !this.made.has(name)) return there?.material ?? null;
    const m = this.data[name], found = this.pictures(m);
    if (!found) return null;
    const made = this.make(m, found, moves);
    this.made.set(key, made);
    return made.material;
  }

  progress() {
    return { ready: Object.keys(this.data).filter((n) => this.made.has(n)).length, all: Object.keys(this.data).length };
  }

  private take(w: Wanted): Kept | null {
    const key = keyOf(w.file, w.color), k = kept.get(key);
    if (!k) return null;
    kept.delete(key);
    kept.set(key, k);  // used last
    if (!this.held.has(key)) {
      this.held.add(key);
      ++k.users;
    }
    return k;
  }

  private pictures(m: MaterialData): Record<string, Texture> | null {
    const want = Object.entries(this.texturesOf(m));
    if (!want.every(([, w]) => kept.has(keyOf(w.file, w.color)))) return null;
    const found: Record<string, Texture> = {};
    for (const [property, w] of want) {
      const t = this.take(w)!.texture;
      if (t) found[property] = t;
    }
    return found;
  }

  // makes the materials whose textures have arrived, and swaps in finer textures; true when something changed
  refresh(): boolean {
    let changed = false;
    for (const [name, m] of Object.entries(this.data)) {
      if (this.made.has(name)) continue;
      const found = this.pictures(m);
      if (!found) continue;
      this.made.set(name, this.make(m, found, []));
      changed = true;
    }
    if (this.pattern && !this.shared.gPatternColor.value.w) {
      const k = this.take({ file: this.pattern, color: false }), p = this.paint;
      if (k?.texture) {
        this.shared.gPattern.value = k.texture;
        this.shared.gPatternShape.value.set(p.scale ?? 1, p.strength ?? 1, p.sharpness ?? 1, p.invert ? 1 : 0);
        const [r, g, b] = (p.color ?? [1, 1, 1, 1]).map((c) => c ** 2.2);
        this.shared.gPatternColor.value.set(r, g, b, 1);
        changed = true;
      }
    }
    const finer = (u: IUniform) => {
      const t = u.value instanceof Texture ? replaced.get(u.value) : undefined;
      if (t) (u.value = t), (changed = true);
    };
    finer(this.shared.gPattern);
    for (const { uniforms } of this.made.values()) Object.values(uniforms).forEach(finer);
    return changed;
  }

  show(wireframe: boolean) {
    this.wireframe = wireframe;
    for (const { material } of this.made.values()) (material as MeshStandardMaterial).wireframe = wireframe;
  }

  // does anything of this change with time?
  moving(name: string, moves?: UvMove[]): boolean {
    const m = this.data[name];
    return !!m && m.kind !== "distortion" && (!!moves?.length || (m.kind === "light" && !!m.maps.uvoffset_map));
  }

  // sets everything that moves to where it is after `seconds`
  advance(seconds: number) {
    this.shared.gTime.value = seconds;
    for (const { uniforms, moves } of this.made.values())
      for (const move of moves) if (move.set < 3) moveMatrix(move, seconds, (move.set ? uniforms.gMove1 : uniforms.gMove0).value as Matrix3);
  }

  dispose() {
    for (const m of this.made.values()) m.material.dispose();
    this.made.clear();
    for (const key of this.held) {
      const k = kept.get(key);
      if (k) --k.users;
    }
    this.held.clear();
    trim();
  }

  private make(m: MaterialData, textures: Record<string, Texture>, moves: UvMove[]): Made {
    const own = this.sky && skyMaterial(m, textures, this.sky.light, this.sky.scale);
    if (own) return { ...own, moves: [] };
    const value = (names: string[], fallback: number) => names.map((n) => m.values[n]).find((v) => v !== undefined) ?? fallback;
    // glass without a picture is clear, not white
    const color = m.colors.diffuse_color ?? [1, 1, 1, m.kind === "glass" && !m.maps.diffuse_map ? 0.12 : 1];
    const uniforms: Record<string, IUniform> = { gMove0: { value: new Matrix3() }, gMove1: { value: new Matrix3() }, gColor: { value: new Vector4(...color) } };
    const defines: Record<string, string> = {};
    for (const [property, texture] of Object.entries(textures)) {
      uniforms[uniformOf[property]] = { value: texture };
      defines[property === "layers" ? "G_MULTIMAT" : uniformOf[property].replace(/^g/, "G_").toUpperCase()] = "";
    }
    // a one-channel picture (BC4) is a grey one; the graphics card fills only its red
    if (grey(textures.diffuse_map)) defines.G_DIFFUSE_GREY = "";
    if (grey(textures.color_glow_map)) defines.G_GLOW_GREY = "";
    let material: Material;
    if (m.kind === "light" || m.kind === "unlit" || m.kind === "distortion") {
      const glow = m.colors.color_emissive ?? [1, 1, 1, 1];
      const light = m.kind === "light";
      Object.assign(uniforms, {
        gLit: { value: new Vector3(...glow.slice(0, 3).map((c) => c ** 2.2)) },
        gStrength: { value: new Vector4(value(["diffusestr"], 1), value(["diffuse2str"], 1), value(["dblend1"], 1), light ? 0.35 : 1) },
        gShift: { value: new Vector4((value(["base_hue_shift"], 0) * Math.PI) / 180, value(["base_brightness_shift"], 1), value(["base_saturation_shift"], 1), value(["base_contrast_shift"], 1)) },
        gWave: { value: new Vector4(value(["uvoffset_tiling"], 1), value(["uvoffset_tiling_v"], 1), value(["uvoffsetspeed_u"], 0), value(["uvoffsetspeed_v"], 0)) },
        gWaveStrength: { value: value(["uvoffsetstr"], 0) },
        gFresnel: { value: new Vector3(value(["fresnel_power"], 0), value(["fresnel_boost"], 1), value(["fresnel_min"], 0)) },
        gTime: this.shared.gTime, gBounded: this.shared.gBounded,
      });
      material = new ShaderMaterial({ uniforms, defines, vertexShader: lightVertex, fragmentShader: lightFragment, side: DoubleSide });
      if (light) {
        material.blending = AdditiveBlending;
        material.transparent = true;
        material.depthWrite = false;
      }
    } else {
      Object.assign(uniforms, this.shared, {
        gValues: { value: new Vector4(value(["smoothness", "mat_smoothness"], m.maps.smooth_map ? 1 : 0.5), value(["metallness", "metalness", "mat_metallness"], m.maps.metal_map ? 1 : 0), value(["normalstr"], 1), value(["color_glowstr"], 1)) },
        gDetailScale: { value: new Vector3(value(["diffuse_detail_tiling"], 3), value(["diffuse_detail_tiling_v"], 3), value(["diffuse_detailstr"], 1)) },
        gDirtScale: { value: new Vector3(value(["color_dirt_tiling"], 1), value(["color_dirt_tiling_v"], 1), value(["color_dirtstr"], 1)) },
        gFineScale: { value: new Vector3(value(["normal_detail_tiling"], 3), value(["normal_detail_tiling_v"], 3), value(["normal_detailstr"], 1)) },
        gLaidStrength: { value: value(["diffuse_paintstr"], 1) },
        gCode: { value: [...kCode].map((c) => letters.indexOf(c)) },
      });
      if (m.values.normal_up) defines.G_NORMAL_UP = "";
      if (deep(m)) defines.G_DEEP = "";
      if (m.kind === "decal" && m.shader.startsWith("p2_")) defines.G_DIRT_ALPHA = "";
      if (m.kind === "glass") defines.G_GLASS = "";
      if (m.kind === "logo" || m.kind === "code") defines.G_MARK = "";
      if (m.kind === "code") defines.G_CODE = "";
      if (m.kind === "cutout" || m.kind === "decal") defines.G_CUTOUT = "";
      if (m.kind === "solid" || m.kind === "cutout") defines.G_PAINT = "";
      if (m.kind === "cornea") {
        (uniforms.gColor.value as Vector4).set(0, 0, 0, 1);
        (uniforms.gValues.value as Vector4).x = 0.95;
      }
      material = surface(m, uniforms, defines);
    }
    // distortion bends what is behind it, a logo needs an owner: nothing to draw
    material.visible = m.kind !== "distortion" && (m.kind !== "logo" || !!this.logo);
    (material as MeshStandardMaterial).wireframe = this.wireframe;
    const made = { material, uniforms, moves };
    // where a loop begins, also while nothing moves
    for (const move of moves) if (move.set < 3) moveMatrix(move, this.shared.gTime.value, (move.set ? uniforms.gMove1 : uniforms.gMove0).value as Matrix3);
    return made;
  }
}
