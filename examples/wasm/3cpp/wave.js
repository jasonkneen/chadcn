// examples/demos/wave.js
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
  const renderer2 = new T.WebGLRenderer({ preserveDrawingBuffer: true });
  renderer2.setPixelRatio(pixelRatio());
  renderer2.setSize(innerWidth, innerHeight, false);
  renderer2.toneMapping = T.ACESFilmicToneMapping;
  renderer2.toneMappingExposure = exposure;
  renderer2.shadowMap.enabled = shadows;
  document.body.prepend(renderer2.domElement);
  const scene2 = new T.Scene();
  const camera2 = new T.PerspectiveCamera(fov, 1, near, far);
  camera2.position.set(...position);
  camera2.lookAt(...target);
  let controls = null;
  if (orbit) {
    controls = new T.OrbitControls(camera2, renderer2.domElement);
    controls.target.set(...target);
    Object.assign(controls, { enableDamping: true, enablePan: false }, orbit);
  }
  const composer = new T.EffectComposer(renderer2);
  composer.addPass(new T.RenderPass(scene2, camera2));
  composer.addPass(
    new T.UnrealBloomPass(new T.Vector2(innerWidth, innerHeight), ...bloom)
  );
  composer.addPass(new T.OutputPass());
  const fxaa = new T.ShaderPass(T.FXAAShader);
  composer.addPass(fxaa);
  function resize() {
    const ratio = pixelRatio();
    renderer2.setPixelRatio(ratio);
    renderer2.setSize(innerWidth, innerHeight, false);
    composer.setPixelRatio(ratio);
    composer.setSize(innerWidth, innerHeight);
    fxaa.uniforms.resolution.value.set(
      1 / (innerWidth * ratio),
      1 / (innerHeight * ratio)
    );
    camera2.aspect = innerWidth / innerHeight;
    camera2.fov = camera2.aspect > 1.2 ? fov : Math.atan(
      Math.tan(fov * Math.PI / 360) * 1.2 / Math.max(camera2.aspect, 0.55)
    ) * 360 / Math.PI;
    camera2.updateProjectionMatrix();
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
    renderer2.setAnimationLoop((ms) => {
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
    globalThis.demo = { renderer: renderer2, scene: scene2, camera: camera2, draw };
  }
  return { renderer: renderer2, scene: scene2, camera: camera2, controls, run: run2 };
}

// examples/demos/wave.js
var { scene, camera, renderer, run } = stage({
  fov: 30,
  position: [12.5, 11, 17],
  target: [0, 0.2, 0],
  exposure: 0.62,
  bloom: [0.18, 0.5, 1.6],
  orbit: { minDistance: 10, maxDistance: 34, maxPolarAngle: 1.35 },
  shadows: true
});
scene.background = new T2.Color(14275269);
scene.fog = new T2.Fog(14275269, 30, 62);
var W = 256;
var H = 128;
var sky = new Float32Array(W * H * 4);
for (let y = 0; y < H; y++)
  for (let x = 0; x < W; x++) {
    const v = (y + 0.5) / H, u = (x + 0.5) / W;
    const box = Math.abs(u - 0.3) < 0.09 && Math.abs(v - 0.75) < 0.1 ? 9 : 0;
    const k = 0.35 + 0.75 * Math.max(0, v - 0.4) + box;
    sky.set([k, k * 0.96, k * 0.9, 1], 4 * (y * W + x));
  }
var room = new T2.DataTexture(sky, W, H);
room.mapping = T2.EquirectangularReflectionMapping;
room.needsUpdate = true;
scene.environment = room;
scene.environmentIntensity = 0.75;
var sun = new T2.DirectionalLight(16773596, 3.4);
sun.position.set(-7, 11, 3);
sun.castShadow = true;
sun.shadow.mapSize.set(2048, 2048);
Object.assign(sun.shadow.camera, { left: -10, right: 10, top: 10, bottom: -10, near: 1, far: 34 });
sun.shadow.camera.updateProjectionMatrix();
sun.shadow.radius = 2.5;
sun.shadow.normalBias = 0.03;
scene.add(sun);
var floor = new T2.Mesh(
  new T2.PlaneGeometry(160, 160),
  new T2.MeshStandardMaterial({ color: 13616822, roughness: 0.85 })
);
floor.rotation.x = -Math.PI / 2;
floor.position.y = -1.6;
floor.receiveShadow = true;
scene.add(floor);
var N = 21;
var count = N * N;
var STEP = 0.56;
var tiles = new T2.InstancedMesh(
  new T2.RoundedBoxGeometry(0.5, 1.7, 0.5, 2, 0.08),
  new T2.MeshPhysicalMaterial({ color: 16777215, roughness: 0.38, clearcoat: 0.7, clearcoatRoughness: 0.12 }),
  count
);
tiles.castShadow = tiles.receiveShadow = true;
tiles.frustumCulled = false;
scene.add(tiles);
var height = new Float32Array(count);
var speed = new Float32Array(count);
var pull = new Float32Array(count);
var matrix = new T2.Matrix4();
var colour = new T2.Color();
var low = new T2.Color(933711);
var mid = new T2.Color(14273458);
var high = new T2.Color(14698015);
function push(cx, cz, amount, radius) {
  for (let i = 0; i < count; i++) {
    const dx = i % N - cx, dz = Math.floor(i / N) - cz;
    speed[i] += amount * Math.exp(-(dx * dx + dz * dz) / radius);
  }
}
var ray = new T2.Raycaster();
var pointer = new T2.Vector2();
var plane = new T2.Plane(new T2.Vector3(0, 1, 0), 0);
var hit = new T2.Vector3();
var hovering = false;
renderer.domElement.addEventListener("pointermove", (e) => {
  pointer.set(e.clientX / innerWidth * 2 - 1, 1 - e.clientY / innerHeight * 2);
  hovering = true;
});
renderer.domElement.addEventListener("pointerleave", () => hovering = false);
var next = 0.2;
var drop = 0;
var owed = 0;
var drops = [[5, 6], [15, 13], [10, 10], [4, 16], [17, 4], [12, 18]];
var TICK = 1 / 120;
function tick() {
  for (let i = 0; i < count; i++) {
    const x = i % N, z = Math.floor(i / N), h = height[i];
    const around = (x ? height[i - 1] : h) + (x < N - 1 ? height[i + 1] : h) + (z ? height[i - N] : h) + (z < N - 1 ? height[i + N] : h);
    pull[i] = 34 * (around - 4 * h) - 1.6 * h - 0.42 * speed[i];
  }
  for (let i = 0; i < count; i++) {
    speed[i] += pull[i] * TICK;
    height[i] += speed[i] * TICK;
  }
}
run((t, dt) => {
  if (t > next) {
    const [x, z] = drops[drop++ % drops.length];
    push(x, z, drop % 2 ? 15 : -13, 7);
    next = t + 2.4;
  }
  if (hovering) {
    ray.setFromCamera(pointer, camera);
    if (ray.ray.intersectPlane(plane, hit))
      push(hit.x / STEP + (N - 1) / 2, hit.z / STEP + (N - 1) / 2, -34 * dt, 3);
  }
  for (owed += dt; owed >= TICK; owed -= TICK) tick();
  for (let i = 0; i < count; i++) {
    const h = Math.max(-0.75, Math.min(1.5, height[i]));
    tiles.setMatrixAt(i, matrix.makeTranslation((i % N - (N - 1) / 2) * STEP, h - 0.7, (Math.floor(i / N) - (N - 1) / 2) * STEP));
    const k = Math.min(1, Math.abs(h) * 1.7);
    tiles.setColorAt(i, colour.copy(mid).lerp(h > 0 ? high : low, k));
  }
  tiles.instanceMatrix.needsUpdate = true;
  tiles.instanceColor.needsUpdate = true;
});
