// examples/demos/planet.js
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
  const camera2 = new T.PerspectiveCamera(fov, 1, near, far);
  camera2.position.set(...position);
  camera2.lookAt(...target);
  let controls = null;
  if (orbit) {
    controls = new T.OrbitControls(camera2, renderer.domElement);
    controls.target.set(...target);
    Object.assign(controls, { enableDamping: true, enablePan: false }, orbit);
  }
  const composer = new T.EffectComposer(renderer);
  composer.addPass(new T.RenderPass(scene2, camera2));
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
    globalThis.demo = { renderer, scene: scene2, camera: camera2, draw };
  }
  return { renderer, scene: scene2, camera: camera2, controls, run: run2 };
}
function random(seed) {
  return () => (seed = seed * 16807 % 2147483647) / 2147483647;
}
var noise = `
float hash(vec3 p){p=fract(p*.3183099+vec3(.71,.113,.419));p*=17.;return fract(p.x*p.y*p.z*(p.x+p.y+p.z));}
float noise3(vec3 x){
 vec3 i=floor(x),f=fract(x);f=f*f*(3.-2.*f);
 return mix(mix(mix(hash(i),hash(i+vec3(1,0,0)),f.x),mix(hash(i+vec3(0,1,0)),hash(i+vec3(1,1,0)),f.x),f.y),
  mix(mix(hash(i+vec3(0,0,1)),hash(i+vec3(1,0,1)),f.x),mix(hash(i+vec3(0,1,1)),hash(i+vec3(1,1,1)),f.x),f.y),f.z);
}
float fbm(vec3 p,int octaves){
 float sum=0.,gain=.5;
 for(int i=0;i<octaves;i++){sum+=gain*noise3(p);p=p*2.03+vec3(1.7,9.2,3.1);gain*=.5;}
 return sum;
}`;

// examples/demos/planet.js
var { scene, camera, run } = stage({
  fov: 34,
  position: [-1.6, 0.9, 6.6],
  target: [0, 0, 0],
  exposure: 1.05,
  bloom: [0.5, 0.65, 1.1],
  orbit: { minDistance: 2.9, maxDistance: 14 }
});
scene.background = new T2.Color(66054);
var toSun = new T2.Vector3(-0.86, 0.3, 0.42).normalize();
var time = { value: 0 };
var varyings = `
varying vec3 vLocal;varying vec3 vWorldNormal;varying vec3 vWorld;`;
var vertexShader = `${varyings}
void main(){
 vLocal=position;
 vWorldNormal=normalize(mat3(modelMatrix)*normal);
 vec4 world=modelMatrix*vec4(position,1.);
 vWorld=world.xyz;
 gl_Position=projectionMatrix*modelViewMatrix*vec4(position,1.);
}`;
var shader = (fragmentShader, more) => new T2.ShaderMaterial({
  vertexShader,
  fragmentShader: `${varyings}
uniform vec3 toSun;uniform float time;${noise}
${fragmentShader}`,
  uniforms: { toSun: { value: toSun }, time },
  ...more
});
var globe = new T2.Mesh(
  new T2.SphereGeometry(1.5, 160, 100),
  shader(`
float cloud(vec3 p,int octaves){
 vec3 q=p*2.3;float a=time*.006+.35*sin(p.y*5.);
 q.xz=mat2(cos(a),-sin(a),sin(a),cos(a))*q.xz;
 q+=.9*vec3(fbm(q*1.1+3.,3),fbm(q*1.1+19.,3),0.);
 return smoothstep(.5,.78,fbm(q*vec3(1.,1.45,1.),octaves)*1.10);
}
void main(){
 vec3 p=normalize(vLocal),N=normalize(vWorldNormal),V=normalize(cameraPosition-vWorld);
 // Continents are noise in a warped space. The slope reuses that warp.
 vec3 q=p*1.45+vec3(3.1,.7,5.2);
 q+=.55*vec3(fbm(q*1.3,3),fbm(q*1.3+7.,3),fbm(q*1.3+13.,3));
 float e=.005,h=fbm(q,7)-.565;
 vec3 slope=vec3(fbm(q+vec3(e,0,0),7),fbm(q+vec3(0,e,0),7),fbm(q+vec3(0,0,e),7))-.565-h;
 slope-=dot(slope,p)*p;
 float ground=smoothstep(-.004,.006,h);
 float lat=abs(p.y)+.12*(fbm(p*6.,4)-.5);
 vec3 lowland=mix(vec3(.035,.085,.025),vec3(.30,.20,.095),smoothstep(.38,.62,fbm(p*3.6+11.,5)+.25*(.35-lat)));
 vec3 earth=mix(lowland,vec3(.17,.135,.10),smoothstep(.05,.14,h));
 earth=mix(earth,vec3(.85,.89,.95),smoothstep(.76,.84,lat+h*.6)+smoothstep(.16,.21,h));
 vec3 sea=mix(vec3(.004,.022,.065),vec3(.015,.11,.15),smoothstep(-.09,0.,h));
 vec3 albedo=mix(sea,earth,ground);
 vec3 bumped=normalize(N-ground*slope*(9./e)*.017);
 float day=dot(N,toSun),lit=max(0.,dot(bumped,toSun))*smoothstep(-.06,.12,day);
 float cover=cloud(p,7),shade=1.-.55*cloud(normalize(p+toSun*.012),4);
 vec3 H=normalize(V+toSun);
 float glint=(1.-ground)*(1.-cover)*(pow(max(0.,dot(N,H)),260.)*3.2+pow(max(0.,dot(N,H)),28.)*.16);
 vec3 dusk=mix(vec3(1.,.36,.12),vec3(1.,.95,.88),smoothstep(-.02,.32,day));
 vec3 rgb=albedo*lit*shade*dusk*3.1+glint*dusk*smoothstep(0.,.2,day);
 rgb=mix(rgb,vec3(.92,.95,1.)*dusk*(max(0.,day)*2.5+.006),cover*.93);
 // Towns gather on low ground and show after dark.
 float town=smoothstep(.56,.78,noise3(p*70.)*.45+noise3(p*210.)*.55)*smoothstep(.5,.66,fbm(p*7.+31.,4))*ground*(1.-smoothstep(.07,.12,h))*smoothstep(.72,.6,lat);
 rgb+=vec3(1.,.56,.2)*town*3.2*(1.-cover*.8)*smoothstep(.02,-.16,day);
 float rim=pow(1.-max(0.,dot(N,V)),3.2);
 rgb+=vec3(.16,.42,1.)*rim*smoothstep(-.2,.45,day)*1.25;
 gl_FragColor=vec4(rgb,1.);
}`)
);
var air = new T2.Mesh(
  new T2.SphereGeometry(1.62, 128, 80),
  shader(
    `
void main(){
 vec3 V=normalize(vWorld-cameraPosition);
 // How close this sight line passes to the centre, from ground to space.
 float miss=length(cameraPosition-dot(cameraPosition,V)*V);
 float glow=pow(clamp((1.62-miss)/.12,0.,1.),2.6);
 float day=dot(normalize(vWorld),toSun);
 vec3 tint=mix(vec3(.8,.26,.10),vec3(.2,.5,1.),smoothstep(-.18,.16,day));
 gl_FragColor=vec4(tint*glow*smoothstep(-.32,.35,day)*1.7,1.);
}`,
    { side: T2.BackSide, transparent: true, depthWrite: false, blending: T2.AdditiveBlending }
  )
);
var world = new T2.Group();
world.rotation.z = 0.36;
world.add(globe);
scene.add(world, air);
var moon = new T2.Mesh(
  new T2.SphereGeometry(0.2, 64, 40),
  shader(`
void main(){
 vec3 p=normalize(vLocal);
 float n=fbm(p*5.,7),e=.01;
 vec3 slope=vec3(fbm((p+vec3(e,0,0))*9.,6),fbm((p+vec3(0,e,0))*9.,6),fbm((p+vec3(0,0,e))*9.,6))-fbm(p*9.,6);
 float lit=max(0.,dot(normalize(vWorldNormal-slope*2.4),toSun));
 gl_FragColor=vec4(mix(vec3(.09,.085,.08),vec3(.21,.20,.185),smoothstep(.38,.6,n))*lit*2.4,1.);
}`)
);
scene.add(moon);
var rand = random(41);
for (const [count, size, level] of [[5200, 1.2, 0.55], [1100, 1.8, 1.1], [110, 2.8, 3]]) {
  const xyz = [], rgb = [];
  for (let i = 0; i < count; i++) {
    const z = rand() * 2 - 1, a = rand() * 2 * Math.PI, r = Math.sqrt(1 - z * z), heat = rand();
    xyz.push(90 * r * Math.cos(a), 90 * z, 90 * r * Math.sin(a));
    const b = level * (0.4 + 0.6 * rand());
    rgb.push(b * (0.72 + 0.28 * heat), b * 0.86, b * (1.05 - 0.35 * heat));
  }
  const g = new T2.BufferGeometry();
  g.setAttribute("position", new T2.Float32BufferAttribute(xyz, 3));
  g.setAttribute("color", new T2.Float32BufferAttribute(rgb, 3));
  scene.add(new T2.Points(g, new T2.PointsMaterial({
    size: size * Math.min(devicePixelRatio, 2),
    sizeAttenuation: false,
    vertexColors: true
  })));
}
run((t) => {
  time.value = t;
  globe.rotation.y = 0.6 + t * 0.022;
  const a = 0.35 + t * 0.03;
  moon.position.set(3.1 * Math.cos(a), 0.75, -3.1 * Math.sin(a));
  moon.rotation.y = t * 0.05;
});
