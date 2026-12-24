// A model as .glb bytes in a small 3D view: the preview of a character before anything is written (host
// character.preview). Draws only when something changed. three.js comes with this module only.
import { useEffect, useRef, useState } from "react";
import {
  Box3, Color, DirectionalLight, GridHelper, Group, HemisphereLight, Mesh, MeshStandardMaterial, NeutralToneMapping, PerspectiveCamera, PMREMGenerator,
  Scene, SkeletonHelper, Sphere, Texture, Vector3, WebGLRenderer, type Object3D,
} from "three";
import { OrbitControls } from "three/addons/controls/OrbitControls.js";
import { FreeFlight } from "../freeFlight";
import { wheelZoomsAlways } from "../orbitWheel";
import { RoomEnvironment } from "three/addons/environments/RoomEnvironment.js";
import { GLTFLoader } from "three/addons/loaders/GLTFLoader.js";
import { bytes } from "../gameMaterials";
import { t } from "../i18n";
import { useLargeView } from "../LargeView";
import { Checkbox, cx, SelectField } from "../ui";

const token = (name: string) => new Color(getComputedStyle(document.documentElement).getPropertyValue(name).trim() || "gray");

function free(root: Object3D) {
  root.traverse((o) => {
    const mesh = o as Mesh;
    if (!mesh.isMesh) return;
    mesh.geometry.dispose();
    for (const m of [mesh.material].flat() as MeshStandardMaterial[]) {
      for (const v of Object.values(m)) if (v instanceof Texture) v.dispose();
      m.dispose();
    }
  });
}

// (the animation player builds on it: animation/stage.ts)
export class View {
  private renderer = new WebGLRenderer({ antialias: true });
  protected scene = new Scene();
  protected camera = new PerspectiveCamera(35, 1, 0.05, 100);
  protected controls: OrbitControls;
  private flight: FreeFlight;
  private bounds = new Sphere(new Vector3(), 1);
  private resize: ResizeObserver;
  private environment;
  protected model: Object3D | null = null;
  private bones: SkeletonHelper | null = null;
  protected floor: GridHelper | null = null;
  private frame = 0;
  private framed = false;

  constructor(private host: HTMLElement) {
    this.renderer.setPixelRatio(window.devicePixelRatio);
    this.renderer.toneMapping = NeutralToneMapping;
    this.scene.background = token("--model-background");
    const maker = new PMREMGenerator(this.renderer);
    this.environment = maker.fromScene(new RoomEnvironment(), 0.04);
    maker.dispose();
    this.scene.environment = this.environment.texture;
    this.scene.environmentIntensity = 0.55;
    this.scene.add(new HemisphereLight(token("--model-sky"), token("--model-ground"), 0.5));
    const key = new DirectionalLight(token("--model-light"), 1.8);
    key.position.set(-0.9, 1.1, 0.7);
    this.camera.add(key, key.target);
    this.scene.add(this.camera);
    host.appendChild(this.renderer.domElement);
    this.controls = new OrbitControls(this.camera, this.renderer.domElement);
    wheelZoomsAlways(this.controls);
    this.flight = new FreeFlight(this.controls, { radius: () => this.bounds.radius, center: () => this.bounds.center });
    this.controls.addEventListener("change", this.draw);
    this.resize = new ResizeObserver(this.layout);
    this.resize.observe(host);
    this.layout();
  }
  private layout = () => {
    const w = Math.max(1, this.host.clientWidth), h = Math.max(1, this.host.clientHeight);
    this.renderer.setSize(w, h);
    this.camera.aspect = w / h;
    this.camera.updateProjectionMatrix();
    this.draw();
  };
  protected draw = () => {
    if (!this.frame) this.frame = requestAnimationFrame(() => {
      this.frame = 0;
      this.renderer.render(this.scene, this.camera);
    });
  };
  show(model: Object3D) {
    this.clear();
    this.model = model;
    this.scene.add(model);
    model.updateMatrixWorld(true);
    model.traverse((o) => (o.frustumCulled = false));  // (a skinned mesh is judged by its bind box)
    const box = new Box3().setFromObject(model), size = box.getSize(new Vector3()), mid = box.getCenter(new Vector3());
    box.getBoundingSphere(this.bounds);
    this.floor = new GridHelper(4, 16, token("--model-grid-axis"), token("--model-grid"));
    this.floor.position.y = box.min.y;
    this.scene.add(this.floor);
    if (!this.framed) {  // a changed choice keeps the camera where the user put it
      const half = Math.tan((this.camera.fov * Math.PI) / 360);
      const away = Math.max(size.y / 2 / half, size.x / 2 / half / this.camera.aspect) * 1.12 + size.z / 2;
      this.controls.target.copy(mid);
      this.camera.position.set(mid.x + away * 0.32, mid.y + away * 0.08, mid.z + away * 0.94);
      this.framed = true;
    }
    this.controls.update();
    this.draw();
  }
  // the face shapes the model brings, and one of them shown
  shapes(): string[] {
    const all = new Set<string>();
    this.model?.traverse((o) => Object.keys((o as Mesh).morphTargetDictionary ?? {}).forEach((k) => all.add(k)));
    return [...all];
  }
  shape(name: string) {
    this.model?.traverse((o) => {
      const mesh = o as Mesh;
      if (!mesh.morphTargetInfluences) return;
      mesh.morphTargetInfluences.fill(0);
      const at = mesh.morphTargetDictionary?.[name];
      if (at !== undefined) mesh.morphTargetInfluences[at] = 1;
    });
    this.draw();
  }
  skeleton(on: boolean) {
    if (this.bones) {
      this.scene.remove(this.bones);
      this.bones.dispose();
      this.bones = null;
    }
    if (on && this.model) {
      this.bones = new SkeletonHelper(this.model);
      const m = this.bones.material as unknown as { depthTest: boolean };
      m.depthTest = false;
      this.scene.add(this.bones);
    }
    this.draw();
  }
  private clear() {
    this.skeleton(false);
    if (this.model) {
      this.scene.remove(this.model);
      free(this.model);
      this.model = null;
    }
    if (this.floor) {
      this.scene.remove(this.floor);
      this.floor.dispose();
      this.floor = null;
    }
  }
  dispose() {
    this.clear();
    cancelAnimationFrame(this.frame);
    this.resize.disconnect();
    this.flight.dispose();
    this.controls.dispose();
    this.environment.dispose();
    this.renderer.dispose();
    this.renderer.forceContextLoss();
    this.renderer.domElement.remove();
  }
}

// `data`: one model, or several that make one person
export default function GlbView({ data, shapeName }: { data: string | string[]; shapeName?: (name: string) => string }) {
  const box = useRef<HTMLDivElement>(null);
  const view = useRef<View | null>(null);
  const [large, sizeButton] = useLargeView();
  const [bones, setBones] = useState(false);
  const [error, setError] = useState("");
  const [shown, setShown] = useState(0);
  const [shapes, setShapes] = useState<string[]>([]);
  const [shape, setShape] = useState("");
  useEffect(() => {
    try {
      view.current = new View(box.current!);
    } catch (e) {
      setError(t("model.noWebgl", { error: (e as Error).message }));
    }
    return () => {
      view.current?.dispose();
      view.current = null;
    };
  }, []);
  useEffect(() => {
    let live = true;
    Promise.all([data].flat().map((d) => new GLTFLoader().parseAsync(bytes(d), ""))).then((all) => {
      const whole = new Group();
      all.forEach((g) => whole.add(g.scene));
      if (!live || !view.current) return free(whole);
      view.current.show(whole);
      setShapes(shapeName ? view.current.shapes() : []);
      setError("");
      setShown((n) => n + 1);
    }, (e: Error) => live && setError(e.message));
    return () => {
      live = false;
    };
  }, [data]);  // eslint-disable-line react-hooks/exhaustive-deps
  useEffect(() => view.current?.skeleton(bones), [bones, shown]);
  useEffect(() => view.current?.shape(shape), [shape, shown]);
  return (
    <div className={cx("glb-view", large && "view-large")} data-shown={shown}>
      {sizeButton}
      <div className="glb-canvas" ref={box} />
      {error ? <p className="form-warning">{error}</p> : <Checkbox className="glb-bones" checked={bones} onChange={setBones} label={t("Show the bones")} />}
      {!error && shapeName && shapes.length > 0 && (
        <div className="glb-shapes"><SelectField ariaLabel={t("Face")} value={shapes.includes(shape) ? shape : ""} onChange={setShape}
          options={[{ value: "", label: t("Face at rest") }, ...shapes.map((s) => ({ value: s, label: shapeName(s) }))]} /></div>
      )}
    </div>
  );
}
