// examples/demos/glass.js
import * as T2 from "three";

// examples/stage.js
import * as T from "three";
var most = 2;
var pixelRatio = () => Math.min(most, Math.max(1.5, devicePixelRatio));
function stage({
  fov = 40,
  position = [0, 2, 8],
  target = [0, 0, 0],
  near = 0.1,
  far = 200,
  exposure = 1,
  bloom = [0.6, 0.5, 1],
  orbit = {},
  shadows = false
} = {}) {
  const renderer = new T.WebGLRenderer({ preserveDrawingBuffer: true });
  renderer.setPixelRatio(pixelRatio());
  renderer.setSize(innerWidth, innerHeight, false);
  renderer.toneMapping = T.ACESFilmicToneMapping;
  renderer.toneMappingExposure = exposure;
  renderer.shadowMap.enabled = shadows;
  document.body.prepend(renderer.domElement);
  const scene2 = new T.Scene();
  const camera = new T.PerspectiveCamera(fov, 1, near, far);
  camera.position.set(...position);
  camera.lookAt(...target);
  let controls = null;
  if (orbit) {
    controls = new T.OrbitControls(camera, renderer.domElement);
    controls.target.set(...target);
    Object.assign(controls, { enableDamping: true, enablePan: false }, orbit);
  }
  const composer = new T.EffectComposer(renderer);
  composer.addPass(new T.RenderPass(scene2, camera));
  composer.addPass(
    new T.UnrealBloomPass(new T.Vector2(innerWidth, innerHeight), ...bloom)
  );
  composer.addPass(new T.OutputPass());
  const fxaa = new T.ShaderPass(T.FXAAShader);
  composer.addPass(fxaa);
  function resize() {
    const ratio = pixelRatio();
    renderer.setPixelRatio(ratio);
    renderer.setSize(innerWidth, innerHeight, false);
    composer.setPixelRatio(ratio);
    composer.setSize(innerWidth, innerHeight);
    fxaa.uniforms.resolution.value.set(
      1 / (innerWidth * ratio),
      1 / (innerHeight * ratio)
    );
    camera.aspect = innerWidth / innerHeight;
    camera.fov = camera.aspect > 1.2 ? fov : Math.atan(
      Math.tan(fov * Math.PI / 360) * 1.2 / Math.max(camera.aspect, 0.55)
    ) * 360 / Math.PI;
    camera.updateProjectionMatrix();
  }
  resize();
  addEventListener("resize", resize);
  function run2(update) {
    let last = 0;
    function draw(ms) {
      const seconds = ms / 1e3, delta = Math.min(0.05, Math.max(0, seconds - last));
      last = seconds;
      controls?.update();
      update(seconds, delta);
      composer.render(delta);
    }
    let since = 0, frames = 0;
    renderer.setAnimationLoop((ms) => {
      if (!since || ms - since > 6e3) [since, frames] = [ms, 0];
      else if (++frames === 60) {
        if (ms - since > 60 * 22 && most > 1) {
          most = Math.max(1, Math.min(most, pixelRatio()) - 0.25);
          resize();
        }
        [since, frames] = [ms, 0];
      }
      draw(ms);
    });
    globalThis.demo = { renderer, scene: scene2, camera, draw };
  }
  return { renderer, scene: scene2, camera, controls, run: run2 };
}

// examples/demos/glass.js
var { scene, run } = stage({
  fov: 32,
  position: [0, 2.3, 10.5],
  target: [0, 1.15, 0],
  exposure: 0.95,
  bloom: [0.55, 0.7, 1],
  orbit: { minDistance: 6, maxDistance: 15, maxPolarAngle: 1.5 },
  shadows: true
});
var W = 512;
var H = 256;
var sky = new Float32Array(W * H * 4);
var boxes = [
  { u: 0.98, v: 0.7, w: 0.07, h: 0.14, c: [15, 13.5, 11.5] },
  { u: 0.5, v: 0.64, w: 0.035, h: 0.2, c: [6, 9, 15] },
  { u: 0.68, v: 0.7, w: 0.09, h: 0.08, c: [11, 9, 8] },
  { u: 0.86, v: 0.6, w: 0.018, h: 0.24, c: [16, 7, 4] }
];
for (let y = 0; y < H; y++)
  for (let x = 0; x < W; x++) {
    const v = (y + 0.5) / H, i = 4 * (y * W + x), up = Math.max(0, v - 0.45);
    const c = [0.05 + up * 0.32, 0.055 + up * 0.36, 0.075 + up * 0.5];
    for (const box of boxes) {
      const du = Math.abs(((x + 0.5) / W - box.u + 1.5) % 1 - 0.5) / box.w, dv = Math.abs(v - box.v) / box.h;
      const edge = Math.max(0, Math.min(1, (1 - Math.max(du, dv)) * 9));
      for (let k = 0; k < 3; k++) c[k] += box.c[k] * edge;
    }
    sky.set([...c, 1], i);
  }
var tent = new T2.DataTexture(sky, W, H);
tent.mapping = T2.EquirectangularReflectionMapping;
tent.needsUpdate = true;
scene.environment = tent;
scene.background = new T2.Color(724243);
scene.fog = new T2.Fog(724243, 13, 30);
var key = new T2.DirectionalLight(16773341, 3.4);
key.position.set(-4, 8, 5);
key.castShadow = true;
key.shadow.mapSize.set(2048, 2048);
key.shadow.radius = 3;
key.shadow.normalBias = 0.02;
scene.add(key);
var physical = (o) => new T2.MeshPhysicalMaterial(o);
function add(geometry, material, x, y, z, parent = scene) {
  const mesh = new T2.Mesh(geometry, material);
  mesh.position.set(x, y, z);
  mesh.castShadow = !material.transmission;
  mesh.receiveShadow = true;
  parent.add(mesh);
  return mesh;
}
var floor = add(
  new T2.CircleGeometry(40, 96),
  physical({ color: 1711398, roughness: 0.5, clearcoat: 0.5, clearcoatRoughness: 0.3 }),
  0,
  0,
  0
);
floor.rotation.x = -Math.PI / 2;
var tubes = new T2.Group();
scene.add(tubes);
["#ff2a10", "#ff6a14", "#ffb45a", "#4cc3ff", "#1a5cff", "#4a22ff"].forEach((c, i) => {
  add(
    new T2.CylinderGeometry(0.035, 0.035, 4.6, 20),
    new T2.MeshStandardMaterial({ color: 0, emissive: c, emissiveIntensity: 2.6 }),
    (i - 2.5) * 0.78,
    2.3,
    -2.6 - 0.35 * Math.cos((i - 2.5) * 0.6),
    tubes
  ).castShadow = false;
});
var knot = add(
  new T2.TorusKnotGeometry(0.86, 0.3, 320, 48),
  physical({
    transmission: 1,
    roughness: 0.02,
    ior: 1.42,
    thickness: 0.65,
    attenuationColor: 12576511,
    attenuationDistance: 2.4
  }),
  0,
  1.75,
  0
);
var plinth = physical({ color: 2369070, roughness: 0.5, metalness: 0.2 });
add(new T2.CylinderGeometry(1.05, 1.1, 0.24, 96), plinth, 0, 0.12, 0);
var ring = [];
var sphere = new T2.SphereGeometry(0.56, 96, 64);
[
  // Car paint, soap film, turned brass, frosted glass, velvet, dark chrome.
  { color: 11735581, roughness: 0.42, metalness: 0.35, clearcoat: 1, clearcoatRoughness: 0.03 },
  { color: 1381916, roughness: 0.12, metalness: 0.6, iridescence: 1, iridescenceIOR: 1.7, iridescenceThicknessRange: [100, 460] },
  { color: 14721596, roughness: 0.3, metalness: 1, anisotropy: 0.85 },
  { transmission: 1, roughness: 0.38, ior: 1.3, thickness: 0.5, attenuationColor: 8317124, attenuationDistance: 0.9 },
  { color: 2757712, roughness: 0.95, sheen: 1, sheenColor: 12160255, sheenRoughness: 0.35 },
  { color: 10134453, roughness: 0.06, metalness: 1 }
].forEach((o, i) => ring.push(add(sphere, physical(o), 0, 0.56, 0)));
run((t) => {
  knot.rotation.set(t * 0.16, t * 0.27, 0);
  knot.position.y = 1.78 + 0.06 * Math.sin(t * 0.9);
  ring.forEach((ball, i) => {
    const a = i / ring.length * 2 * Math.PI + 0.52 + t * 0.12;
    ball.position.set(2.75 * Math.cos(a), 0.56, 2.05 * Math.sin(a));
    ball.rotation.y = -t * 0.4;
  });
});
