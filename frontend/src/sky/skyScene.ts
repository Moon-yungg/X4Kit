// The three.js side of a sky's page: its parts as the game draws them, seen from the middle (where the sectors are) or from outside. What
// lies all around (background, stars, large nebulae) is drawn first and goes with the camera; the rest has its place. docs/SKIES.md
import {
  AdditiveBlending, AmbientLight, BufferAttribute, BufferGeometry, CanvasTexture, Color, Matrix4, Mesh, NoToneMapping, Object3D, PerspectiveCamera, PointLight, Points, HalfFloatType,
  PointsMaterial, Quaternion, Raycaster, Scene, Sphere, Box3, Sprite, SpriteMaterial, Vector2, Vector3, WebGLRenderer, WebGLRenderTarget, MeshBasicMaterial, ShaderMaterial, type Material,
} from "three";
import { OrbitControls } from "three/addons/controls/OrbitControls.js";
import { FullScreenQuad } from "three/addons/postprocessing/Pass.js";
import type { Quat } from "../angles";
import { FreeFlight } from "../freeFlight";
import { GameMaterials, type MaterialData, type Wanted } from "../gameMaterials";
import { Grips } from "../grips";
import type { ShownPart } from "../modelScene";
import { wheelZoomsAlways } from "../orbitWheel";
import { around, membersOf, placeNow, pointNow, type Edits, type Place, type Sky, type SkyLight, type SkyPart, type V3 } from "./model";
import { kSuns, lightColor, skyLight, worn, type Look } from "./skyMaterials";

export const kScale = 1e-6;  // a unit is a thousand kilometres
const kPick = 6;             // pixels a click may move
const css = (name: string) => new Color(getComputedStyle(document.documentElement).getPropertyValue(name).trim());
const seen = (at: V3) => new Vector3(at[0] * kScale, at[1] * kScale, -at[2] * kScale);   // the game's z runs the other way
const told = (v: Vector3): V3 => [v.x / kScale, v.y / kScale, -v.z / kScale];
const mirroredTurn = ([x, y, z, w]: Quat) => new Quaternion(-x, -y, z, w);

export type Choice = { group: string } | { light: string } | null;
export interface Moved { by: V3; turn: Quat }  // about the grips' place

function dot(draw: (g: CanvasRenderingContext2D) => void, size = 128): CanvasTexture {
  const c = document.createElement("canvas");
  c.width = c.height = size;
  draw(c.getContext("2d")!);
  const t = new CanvasTexture(c);
  t.colorSpace = "srgb";
  return t;
}
const glow = () => dot((g) => {
  const r = g.createRadialGradient(64, 64, 0, 64, 64, 64);
  for (const [at, a] of [[0, 1], [0.08, 1], [0.13, 0.55], [0.3, 0.16], [0.6, 0.04], [1, 0]]) r.addColorStop(at, `rgba(255,255,255,${a})`);
  g.fillStyle = r, g.fillRect(0, 0, 128, 128);
});
const ring = (width: number) => dot((g) => {
  g.strokeStyle = "#fff", g.lineWidth = width;
  g.beginPath(), g.arc(256, 256, 250, 0, Math.PI * 2), g.stroke();
}, 512);

// The game adds up light far brighter than a screen shows, then lays a film curve (ACES) over it at an exposure that follows what is seen.
// One exposure here, measured on screenshots of the game (docs/SKIES.md)
const kExposure = 1.35;
const develop = () => new ShaderMaterial({
  uniforms: { seen: { value: null }, exposure: { value: kExposure } }, depthTest: false, depthWrite: false, toneMapped: false,
  vertexShader: "varying vec2 at; void main() { at = uv; gl_Position = vec4(position.xy, 0.0, 1.0); }",
  fragmentShader: /* glsl */ `
varying vec2 at;
uniform sampler2D seen;
uniform float exposure;
void main() {
  // (S. Hill's fit: bright colours pale, as they do in the game)
  vec3 x = mat3(0.59719, 0.07600, 0.02840, 0.35458, 0.90834, 0.13383, 0.04823, 0.01566, 0.83777) * (max(texture2D(seen, at).rgb, 0.0) * exposure);
  x = (x * (x + 0.0245786) - 0.000090537) / (x * (0.983729 * x + 0.4329510) + 0.238081);
  x = clamp(mat3(1.60475, -0.10208, -0.00327, -0.53108, 1.10813, -0.07276, -0.07367, -0.00605, 1.07602) * x, 0.0, 1.0);
  gl_FragColor = vec4(mix(x * 12.92, 1.055 * pow(x, vec3(1.0 / 2.4)) - 0.055, step(0.0031308, x)), 1.0);
}`,
});

interface Shown { part: SkyPart; mesh: Mesh<BufferGeometry, Material | Material[]>; source: ShownPart; keys: string[] }

declare global {
  interface Window { __x4kitSky?: { stats(): unknown; look(x: number, y: number, z: number): void; at(part: string): number[] | null } }
}

export class SkyScene {
  private renderer: WebGLRenderer;
  private far = new Scene();   // around the camera
  private near = new Scene();
  private marks = new Scene();  // over the picture, in the page's own colours
  private light16 = new WebGLRenderTarget(1, 1, { type: HalfFloatType, samples: 4 });
  private film = develop();
  private screen = new FullScreenQuad(this.film);
  private camera = new PerspectiveCamera(60, 1, 0.1, 40000);
  private controls: OrbitControls;
  private flight: FreeFlight;
  private grips: Grips;
  private pivot = new Object3D();
  private shown: Shown[] = [];
  private materials: GameMaterials | null = null;
  private data: Record<string, MaterialData> = {};
  private light = skyLight();
  private suns: { light: SkyLight; sprite: Sprite; lamp: PointLight }[] = [];
  private ambient = new AmbientLight(0xffffff, 0);
  private points: Points | null = null;
  private mark: Sprite;
  private middle: Sprite;
  private plain = new MeshBasicMaterial({ visible: false });
  private glow = glow();
  private sky: Sky | null = null;
  private edits: Edits | null = null;
  private choice: Choice = null;
  private inside = true;
  private frame = 0;
  private frames = 0;
  private resize: ResizeObserver;
  private down: { x: number; y: number; moved: boolean } | null = null;
  private start: { at: Vector3; turn: Quaternion } | null = null;
  private live: { places: Record<string, Place>; light?: SkyLight } | null = null;
  private looks = new Map<string, string>();
  private airs = new WeakMap<object, number[]>();  // as the materials say, before anything is resized
  private gone = false;
  onPick: ((choice: Choice) => void) | null = null;
  onDrag: ((m: Moved) => { places: Record<string, Place>; light?: SkyLight }) | null = null;  // where all of the choice would be
  onMoved: ((m: Moved) => void) | null = null;
  onLost: (() => void) | null = null;

  constructor(private host: HTMLElement) {
    this.renderer = new WebGLRenderer({ antialias: true });
    this.renderer.setPixelRatio(window.devicePixelRatio);
    this.renderer.autoClear = false;
    this.renderer.toneMapping = NoToneMapping;
    host.appendChild(this.renderer.domElement);
    const el = this.renderer.domElement;
    el.addEventListener("webglcontextlost", () => !this.gone && this.onLost?.());
    this.mark = new Sprite(new SpriteMaterial({ map: ring(6), color: css("--model-chosen"), depthTest: false, depthWrite: false, transparent: true }));
    this.middle = new Sprite(new SpriteMaterial({ map: ring(40), color: css("--model-mark"), depthTest: false, depthWrite: false, transparent: true, sizeAttenuation: false }));
    this.middle.scale.setScalar(0.025);
    this.near.add(this.ambient);
    this.marks.add(this.mark, this.middle, this.pivot);
    this.film.uniforms.seen.value = this.light16.texture;
    this.controls = new OrbitControls(this.camera, el);
    wheelZoomsAlways(this.controls);
    this.controls.maxDistance = 9000;
    this.flight = new FreeFlight(this.controls, { radius: () => Math.max(5, this.camera.position.length() * 0.5), center: () => this.controls.target, allowed: () => !this.inside });
    this.controls.addEventListener("change", this.draw);
    this.grips = new Grips(this.camera, el, { changed: this.draw, dragged: () => this.drag(), held: (on) => this.hold(on) });
    this.marks.add(...this.grips.helpers);
    el.addEventListener("pointerdown", this.press);
    el.addEventListener("pointermove", this.sweep);
    el.addEventListener("pointerup", this.release);
    el.addEventListener("wheel", this.zoom, { passive: false });
    this.resize = new ResizeObserver(() => this.layout());
    this.resize.observe(host);
    this.view(true);
    this.layout();
    window.__x4kitSky = {
      stats: () => ({ parts: this.shown.length, triangles: this.renderer.info.render.triangles, frames: this.frames, inside: this.inside, fov: this.camera.fov, camera: this.camera.position.toArray(), suns: this.suns.length, stars: this.points?.geometry.getAttribute("position").count ?? 0, materials: this.materials?.progress(), broken: this.renderer.info.programs?.filter((p) => (p as unknown as { diagnostics?: { runnable: boolean } }).diagnostics?.runnable === false).length, grip: this.grips.over }),
      look: (x, y, z) => this.face(new Vector3(x, y, -z)),
      at: (part) => {
        const s = this.shown.find((q) => q.part.id === part || q.part.name === part);
        return s ? this.spot(s.part) : null;
      },
    };
  }

  // the sky as it is in the mod: its meshes, what they are painted with, and its stars
  show(sky: Sky, parts: ShownPart[], materials: Record<string, MaterialData>, stars: number[]) {
    this.empty();
    this.sky = sky;
    this.data = {};
    const byName = new Map(sky.parts.map((p) => [p.name.toLowerCase(), p]));
    for (const source of parts) {
      const part = byName.get(source.name.toLowerCase());
      if (!part || part.kind === "hidden" || source.hidden || !source.count || !source.shape) continue;
      const g = new BufferGeometry().setIndex(source.buffers.index);
      for (const [name, a] of Object.entries(source.buffers.attributes)) g.setAttribute(name, a);
      g.setDrawRange(source.first, source.count);
      const { min, max } = source.shape;
      g.boundingBox = new Box3(new Vector3(...min), new Vector3(...max));
      g.boundingSphere = g.boundingBox.getBoundingSphere(new Sphere());
      const mesh = new Mesh<BufferGeometry, Material | Material[]>(g, this.plain);
      mesh.matrixAutoUpdate = false;
      mesh.frustumCulled = false;
      const keys: string[] = [];
      for (const [i, group] of source.groups.entries()) {
        if (!group.count) continue;
        const key = `${part.id}\n${group.material}\n${i}`, m = materials[group.material];
        if (m) this.data[key] = worn(m, undefined);
        g.addGroup(group.first, group.count, keys.push(key) - 1);
      }
      // far ones first, light last (rings and air over the globe)
      const order: Record<string, number> = { background: 0, stars: 1, nebula: 2, planet: 3, moon: 3, sun: 3, object: 3, ring: 4, atmosphere: 5 };
      mesh.renderOrder = order[part.kind];
      const shown = { part, mesh, source, keys };
      mesh.onBeforeRender = (_r, _s, _c, _g, material) => this.centre(shown, material);
      (around(part) ? this.far : this.near).add(mesh);
      source.buffers.geometries.push(g);
      ++source.buffers.users;
      this.shown.push(shown);
    }
    this.materials = new GameMaterials({ ...this.data }, null, "", { light: this.light, scale: kScale });
    this.looks.clear();
    if (stars.length) {
      const at = new Float32Array(stars.length / 2), of = new Float32Array(stars.length / 2);
      for (let i = 0, k = 0; i + 5 < stars.length; i += 6, k += 3) {
        // (all as far away: only where they are seen counts)
        const v = new Vector3(stars[i], stars[i + 1], -stars[i + 2]).setLength(500);
        at.set([v.x, v.y, v.z], k), of.set([stars[i + 3] ** 2.2, stars[i + 4] ** 2.2, stars[i + 5] ** 2.2], k);
      }
      const g = new BufferGeometry().setAttribute("position", new BufferAttribute(at, 3)).setAttribute("color", new BufferAttribute(of, 3));
      this.points = new Points(g, new PointsMaterial({ size: 1.6 * window.devicePixelRatio, sizeAttenuation: false, vertexColors: true, transparent: true, blending: AdditiveBlending, depthWrite: false, depthTest: false }));  // (many backgrounds are nearer than they are put)
      this.points.renderOrder = 1;
      this.points.frustumCulled = false;
      this.far.add(this.points);
    }
    this.refresh();
  }

  wanted = (): Wanted[] => this.materials?.wanted() ?? [];
  progress = () => this.materials?.progress() ?? { ready: 0, all: 0 };
  // takes the pictures that have arrived
  refresh() {
    if (!this.materials) return;
    this.materials.refresh();
    for (const s of this.shown) s.mesh.material = s.keys.map((k) => this.materials!.get(k) ?? this.plain);
    this.draw();
  }

  // what is unsaved
  edit(edits: Edits) {
    this.edits = edits;
    if (!this.sky || !this.materials) return;
    let restyled = false;
    for (const s of this.shown)
      for (const key of s.keys) {
        const look = edits.looks[s.part.id], text = JSON.stringify(look ?? "");
        if (!this.data[key] || (this.looks.get(key) ?? '""') === text) continue;
        this.looks.set(key, text);
        this.materials.restyle(key, worn(this.data[key], look));
        restyled = true;
      }
    if (restyled) this.refresh();
    if (this.points) this.points.visible = !edits.noStars;
    this.place();
  }
  // a colour or a slider on its way, before it is an edit
  preview(ids: string[], look: Look) {
    if (!this.materials) return;
    for (const s of this.shown)
      if (ids.includes(s.part.id))
        for (const key of s.keys) if (this.data[key]) this.looks.set(key, ""), this.materials.restyle(key, worn(this.data[key], { ...this.edits?.looks[s.part.id], ...look }));
    this.refresh();
  }

  choose(choice: Choice) {
    this.choice = choice;
    this.place();
  }

  view(inside: boolean) {
    this.inside = inside;
    this.controls.enabled = !inside;
    this.middle.visible = !inside;
    if (inside) {
      this.camera.position.set(0, 0, 0);
      this.camera.fov = 60;
      this.camera.updateProjectionMatrix();
    } else {
      this.camera.fov = 45;
      this.camera.updateProjectionMatrix();
      if (this.camera.position.lengthSq() < 1) this.camera.position.set(260, 320, 520), this.controls.target.set(0, 0, 0);
      this.controls.update();
    }
    this.draw();
  }

  // turns or flies to the choice
  find(choice: Choice = this.choice) {
    const at = this.where(choice);
    if (!at) return;
    if (this.inside) return this.face(at.at);
    const from = this.camera.position.clone().sub(this.controls.target).normalize();
    this.controls.target.copy(at.at);
    this.camera.position.copy(at.at).addScaledVector(from, Math.max(at.radius * 4, 0.5));
    this.controls.update();
    this.draw();
  }
  // where one looks, in the game's axes
  ahead(): V3 {
    const v = this.camera.getWorldDirection(new Vector3());
    return [v.x, v.y, -v.z];
  }

  dispose() {
    this.gone = true;
    cancelAnimationFrame(this.frame);
    this.resize.disconnect();
    this.empty();
    this.flight.dispose();
    this.controls.dispose();
    this.grips.dispose();
    for (const s of [this.mark, this.middle]) s.material.map?.dispose(), s.material.dispose();
    this.glow.dispose();
    this.plain.dispose();
    this.light16.dispose();
    this.film.dispose();
    this.screen.dispose();
    this.renderer.dispose();
    this.renderer.forceContextLoss();
    this.renderer.domElement.remove();
  }

  private empty() {
    for (const { mesh, source } of this.shown) {
      mesh.removeFromParent();
      if (--source.buffers.users === 0) for (const g of source.buffers.geometries.splice(0)) g.dispose();
    }
    this.shown = [];
    this.materials?.dispose();
    this.materials = null;
    for (const s of this.suns) s.sprite.removeFromParent(), s.sprite.material.dispose(), s.lamp.removeFromParent();
    this.suns = [];
    if (this.points) this.points.removeFromParent(), this.points.geometry.dispose(), (this.points.material as Material).dispose(), (this.points = null);
  }

  private places = () => ({ ...this.edits?.places, ...this.live?.places });
  private spot = (p: SkyPart): V3 => pointNow(p, placeNow(this.sky!.parts, this.places(), p), p.middle);
  private lights = (): SkyLight[] => (this.sky?.lights ?? []).map((l) => (this.live?.light?.name === l.name ? this.live.light : this.edits?.lights[l.name] ?? l));

  // where everything is now
  private place() {
    const sky = this.sky;
    if (!sky) return;
    const places = this.places(), mirror = new Matrix4().makeScale(1, 1, -1), scene = new Matrix4().makeScale(kScale, kScale, kScale);
    for (const { part, mesh } of this.shown) {
      const now = placeNow(sky.parts, places, part), one = new Vector3(1, 1, 1);
      const to = new Matrix4().compose(new Vector3(...now.at), new Quaternion(...now.turn), new Vector3(now.scale, now.scale, now.scale));
      const from = new Matrix4().compose(new Vector3(...part.at), new Quaternion(...part.turn), one).invert();
      mesh.matrix.copy(scene).multiply(mirror).multiply(to.multiply(from)).multiply(mirror);
      mesh.matrixWorldNeedsUpdate = true;
      mesh.visible = !this.edits?.removed.has(part.id);
    }
    const suns = this.lights().filter((l) => l.sun).slice(0, kSuns), dark = this.lights().find((l) => !l.sun);
    while (this.suns.length > suns.length) {
      const s = this.suns.pop()!;
      s.sprite.removeFromParent(), s.sprite.material.dispose(), s.lamp.removeFromParent();
    }
    for (let i = 0; i < kSuns; i++) {
      const l = suns[i];
      this.light.sSunLight.value[i].copy(l ? lightColor(l.color, l.intensity) : new Vector3());
      if (!l) continue;
      const at = seen(l.at), color = new Color(l.color);
      this.light.sSunAt.value[i].copy(at);
      let s = this.suns[i];
      if (!s) {
        s = this.suns[i] = { light: l, lamp: new PointLight(0xffffff, 1, 0, 0), sprite: new Sprite(new SpriteMaterial({ map: this.glow, blending: AdditiveBlending, depthWrite: false, transparent: true })) };
        s.sprite.renderOrder = 6;
        this.near.add(s.lamp, s.sprite);
      }
      s.light = l;
      s.lamp.position.copy(at), s.lamp.color.copy(color), s.lamp.intensity = l.intensity * Math.PI * 1.5;  // (measured in the game)
      s.sprite.position.copy(at), s.sprite.material.color.copy(color).lerp(new Color(1, 1, 1), 0.4), s.sprite.scale.setScalar(Math.max(4, at.length() * 0.45));
    }
    this.light.sAmbient.value.copy(dark ? lightColor(dark.color, dark.intensity) : new Vector3());
    this.ambient.color.set(dark?.color ?? "#000"), (this.ambient.intensity = (dark?.intensity ?? 0) * Math.PI);
    const at = this.where(this.choice);
    this.mark.visible = !!at;
    if (at) this.mark.position.copy(at.at), this.mark.scale.setScalar(at.radius * 2.15);
    if (!this.grips.dragging) {
      if (at) this.pivot.position.copy(at.at), this.pivot.quaternion.copy(at.turn), this.pivot.updateMatrixWorld();
      this.grips.hold(at ? this.pivot : null, !!this.choice && "light" in this.choice);
    }
    this.draw();
  }

  // the choice's place, how large it is, and how it is turned; none for what is all around
  private where(choice: Choice): { at: Vector3; radius: number; turn: Quaternion } | null {
    if (!choice || !this.sky) return null;
    if ("light" in choice) {
      const l = this.lights().find((x) => x.name === choice.light);
      return l?.sun ? { at: seen(l.at), radius: seen(l.at).length() * 0.04 || 1, turn: new Quaternion() } : null;
    }
    const all = membersOf(this.sky.parts, choice.group).filter((p) => !this.edits?.removed.has(p.id)), first = all.find((p) => p.id === choice.group) ?? all[0];
    if (!first || around(first)) return null;
    const now = placeNow(this.sky.parts, this.places(), first), size = Math.max(...all.map((p) => p.radius * placeNow(this.sky!.parts, this.places(), p).scale));
    return { at: seen(this.spot(first)), radius: size * kScale, turn: mirroredTurn(now.turn) };
  }

  private hold(on: boolean) {
    this.controls.enabled = !on && !this.inside;
    if (on) this.start = { at: this.pivot.position.clone(), turn: this.pivot.quaternion.clone() };
    else if (this.start) {
      const m = this.moved();
      this.start = null;
      this.live = null;
      if (m && (Math.hypot(...m.by) > 1 || Math.abs(m.turn[3]) < 0.9999999)) this.onMoved?.(m);
      this.place();
    }
  }
  private moved(): Moved | null {
    if (!this.start) return null;
    const by = told(this.pivot.position.clone().sub(this.start.at)), q = this.pivot.quaternion.clone().multiply(this.start.turn.clone().invert()).normalize();
    return { by, turn: [-q.x, -q.y, q.z, q.w] };
  }
  private drag() {
    const m = this.moved();
    if (!m || !this.onDrag) return;
    this.live = this.onDrag(m);
    this.place();
  }
  grabbed(): V3 | null {
    return this.start ? told(this.start.at) : this.where(this.choice) ? told(this.where(this.choice)!.at) : null;
  }

  // what a globe's shader reckons from: its middle now, and how large its air is
  private centre({ part, mesh, keys }: Shown, material: Material) {
    const i = Array.isArray(mesh.material) ? mesh.material.indexOf(material) : 0, u = this.materials?.uniformsOf(keys[i]);
    if (!u?.sMiddle) return;
    (u.sMiddle.value as Vector3).copy(seen(this.spot(part)));
    if (u.sAir) {
      const scale = placeNow(this.sky!.parts, this.places(), part).scale, air = u.sAir.value;
      const was = this.airs.get(air) ?? [air.x, air.y];
      this.airs.set(air, was);
      air.x = was[0] * scale, air.y = was[1] * scale;
    }
    (material as Material & { uniformsNeedUpdate?: boolean }).uniformsNeedUpdate = true;
  }

  // ---- the mouse ----

  private press = (e: PointerEvent) => {
    if (e.button !== 0) return;
    this.down = { x: e.clientX, y: e.clientY, moved: !!this.grips.over };
    if (this.inside && !this.grips.over) this.renderer.domElement.setPointerCapture(e.pointerId);
  };
  private sweep = (e: PointerEvent) => {
    if (!this.down || this.grips.dragging) return;
    const x = e.clientX - this.down.x, y = e.clientY - this.down.y;
    if (!this.down.moved && Math.hypot(x, y) < kPick) return;
    this.down = { x: e.clientX, y: e.clientY, moved: true };
    if (!this.inside || this.grips.over) return;
    // the sky is taken hold of: it goes with the mouse
    const per = (this.camera.fov * Math.PI) / 180 / this.host.clientHeight, way = this.camera.getWorldDirection(new Vector3());
    const yaw = Math.atan2(way.x, -way.z) - x * per, pitch = Math.max(-1.55, Math.min(1.55, Math.asin(way.y) + y * per));
    this.face(new Vector3(Math.sin(yaw) * Math.cos(pitch), Math.sin(pitch), -Math.cos(yaw) * Math.cos(pitch)));
  };
  private release = (e: PointerEvent) => {
    const down = this.down;
    this.down = null;
    if (e.button !== 0 || !down || down.moved) return;
    const r = this.renderer.domElement.getBoundingClientRect(), at = new Vector2(((e.clientX - r.left) / r.width) * 2 - 1, 1 - ((e.clientY - r.top) / r.height) * 2);
    this.onPick?.(this.under(at));
  };
  private zoom = (e: WheelEvent) => {
    e.preventDefault();
    if (!this.inside) return;
    this.camera.fov = Math.max(3, Math.min(100, this.camera.fov * Math.pow(1.1, Math.sign(e.deltaY))));
    this.camera.updateProjectionMatrix();
    this.draw();
  };
  private face(way: Vector3) {
    this.camera.up.set(0, 1, 0);
    this.camera.lookAt(this.camera.position.clone().add(way.clone().normalize()));
    this.camera.updateMatrixWorld();
    this.draw();
  }
  private under(at: Vector2): Choice {
    const ray = new Raycaster();
    ray.setFromCamera(at, this.camera);
    for (const { light, sprite } of this.suns)
      if (ray.ray.direction.angleTo(sprite.position.clone().sub(this.camera.position)) < Math.max(0.02, (this.camera.fov * Math.PI) / 180 / 40)) return { light: light.name };
    // (its own test needs a side to be drawn: all materials here have both)
    const hits = this.shown.filter((s) => s.mesh.visible && !around(s.part)).map((s) => ({ s, hit: ray.intersectObject(s.mesh, false)[0] })).filter((h) => h.hit).sort((a, b) => a.hit.distance - b.hit.distance);
    return hits.length ? { group: hits[0].s.part.group } : null;
  }

  private layout() {
    const w = Math.max(1, this.host.clientWidth), h = Math.max(1, this.host.clientHeight);
    this.renderer.setSize(w, h);
    const { x, y } = this.renderer.getDrawingBufferSize(new Vector2());
    this.light16.setSize(x, y);
    this.camera.aspect = w / h;
    this.camera.updateProjectionMatrix();
    this.draw();
  }
  private draw = () => {
    if (!this.frame && !this.gone) this.frame = requestAnimationFrame(() => {
      this.frame = 0;
      this.render();
    });
  };
  private render() {
    ++this.frames;
    const c = this.camera, away = this.inside ? 1 : Math.max(0.02, c.position.distanceTo(this.controls.target) * 0.01);
    if (c.near !== away) c.near = away, c.updateProjectionMatrix();
    this.far.position.copy(c.position);
    const r = this.renderer;
    r.setClearColor(0x000000, 1);
    r.setRenderTarget(this.light16);
    r.clear();
    r.render(this.far, c);
    r.clearDepth();
    r.render(this.near, c);
    r.setRenderTarget(null);
    r.clear();
    this.screen.render(r);
    r.render(this.marks, c);
  }
}
