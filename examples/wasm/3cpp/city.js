// examples/demos/city.js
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

// examples/demos/city.js
var { scene, camera, renderer, run } = stage({
  fov: 58,
  far: 1600,
  exposure: 1.1,
  bloom: [0.85, 0.7, 0.9],
  orbit: null
});
var BLOCK = 24;
var ROAD = 9;
var SPAN = 12;
var time = { value: 0 };
var haze = `
const vec3 GLOW=vec3(.095,.024,.085),NIGHT=vec3(.006,.010,.030);
vec3 haze(vec3 c,vec3 world){
 float d=length(world-cameraPosition),low=exp(-max(0.,world.y)*.02);
 float up=max(0.,(world.y-cameraPosition.y)/max(d,.001));
 vec3 far=mix(GLOW,NIGHT,smoothstep(0.,.42,up));
 return mix(c,far,1.-exp(-d*d*.000038*(.35+low)));
}`;
var sky = new T2.Mesh(
  new T2.SphereGeometry(1200, 48, 24),
  new T2.ShaderMaterial({
    side: T2.BackSide,
    depthWrite: false,
    vertexShader: "varying vec3 vRay;void main(){vRay=position;gl_Position=projectionMatrix*modelViewMatrix*vec4(position,1.);}",
    fragmentShader: `varying vec3 vRay;${noise}${haze}
void main(){
 vec3 d=normalize(vRay),c=mix(GLOW,NIGHT,smoothstep(0.,.42,d.y));
 // Low cloud lit from below.
 vec2 p=d.xz/(max(d.y,0.)+.16);
 c+=GLOW*1.3*smoothstep(.42,.8,fbm(vec3(p*1.3,2.),6))*smoothstep(0.,.12,d.y)*smoothstep(.75,.1,d.y);
 vec3 s=floor(d*520.);
 c+=vec3(.8,.85,1.)*step(.9988,hash(s))*smoothstep(.25,.6,d.y)*.7;
 gl_FragColor=vec4(c,1.);
}`
  })
);
sky.renderOrder = -1;
scene.add(sky);
var pass = `varying vec3 vWorld;varying vec3 vFace;varying vec3 vTint;varying vec2 vFacade;`;
var facade = new T2.ShaderMaterial({
  uniforms: { time },
  side: T2.DoubleSide,
  vertexShader: `${pass}
void main(){
 vec4 world=modelMatrix*vec4(position,1.);
 vWorld=world.xyz;vFace=normal;vTint=tint;vFacade=uv;
 gl_Position=projectionMatrix*viewMatrix*world;
}`,
  fragmentShader: `${pass}uniform float time;${noise}${haze}
void main(){
 vec3 p=vWorld;p.y=abs(p.y);
 vec3 c=vec3(.006,.007,.012);
 if(abs(vFace.y)<.5){
  // Windows sit on a metre grid, so neighbouring towers line up.
  float across=abs(vFace.x)>.5?p.z:p.x;
  vec2 grid=vec2(across/.62,p.y/.98),cell=floor(grid),f=fract(grid);
  float seed=hash(vec3(cell,floor(vTint.r*91.)+vFace.x*3.+vFace.z*7.));
  // Whole floors go dark together, and offices light in runs.
  float run=hash(vec3(floor(cell.x/5.),cell.y,vTint.b*57.));
  float on=step(.74-.34*vTint.g,seed*.55+run*.45);
  vec2 soft=fwidth(grid)*1.2;
  float glass=smoothstep(.12,.12+soft.x,f.x)*smoothstep(.12,.12+soft.x,1.-f.x)*smoothstep(.22,.22+soft.y,f.y)*smoothstep(.16,.16+soft.y,1.-f.y);
  // Far away a window is smaller than a pixel; settle on the average.
  glass=mix(glass,.5,smoothstep(.45,1.1,max(soft.x,soft.y)));
  vec3 warm=mix(vec3(1.,.44,.13),vec3(.34,.62,1.),step(.80,fract(seed*37.)));
  // Ceiling lights fade toward the sill, behind blinds of varied height.
  float room=mix(.25,1.,smoothstep(.2,.85,f.y))*mix(.35,1.,step(fract(seed*17.)*.8,f.y));
  room=mix(room,.55,smoothstep(.3,.8,soft.y));
  c+=warm*glass*on*room*(.10+1.5*pow(fract(seed*91.),4.));
  c+=vec3(.010,.013,.028)*glass*(1.-on);
  // Sign strips run up some corners.
  float strip=step(.52,vTint.b)*(smoothstep(.985,.993,vFacade.x)+smoothstep(.015,.007,vFacade.x));
  vec3 neon=vTint.g<.33?vec3(1.,.08,.42):vTint.g<.66?vec3(.05,.75,1.):vec3(1.,.42,.06);
  c+=neon*strip*4.;
  c+=neon*step(.80,vTint.r)*smoothstep(.985,.992,vFacade.y)*3.;
 }
 gl_FragColor=vec4(haze(c,p),1.);
}`
});
var rand = random(2027);
var boxes = [];
function box(w, h, d, x, y, z, tint) {
  const g = new T2.BoxGeometry(w, h, d).translate(x, y + h / 2, z);
  g.setAttribute("color", new T2.Float32BufferAttribute(
    Array.from({ length: g.attributes.position.count }, () => tint).flat(),
    3
  ));
  boxes.push(g);
}
for (let i = -SPAN; i <= SPAN; i++)
  for (let j = -SPAN; j <= SPAN; j++) {
    const lots = rand() < 0.55 ? 2 : 1, size = (BLOCK - ROAD) / lots;
    const centre = Math.exp(-(i * i + j * j) / 34);
    for (let a = 0; a < lots; a++)
      for (let b = 0; b < lots; b++) {
        const w = size - 1.2 - rand() * 1.4, d = size - 1.2 - rand() * 1.4;
        const h = 7 + rand() * 20 + centre * rand() ** 1.6 * 95;
        const x = (i + 0.5) * BLOCK + (a - (lots - 1) / 2) * size;
        const z = (j + 0.5) * BLOCK + (b - (lots - 1) / 2) * size;
        const tint = [rand(), rand(), rand()];
        box(w, h, d, x, 0, z, tint);
        if (h > 34) {
          box(w * 0.68, h * 0.28, d * 0.68, x, h, z, tint);
          if (h > 60) box(0.35, h * 0.3, 0.35, x, h * 1.28, z, [0.95, 0.1, 0]);
        }
      }
  }
var city = T2.mergeGeometries(boxes);
var towers = new T2.Mesh(city, facade);
var mirror = new T2.Mesh(city, facade);
mirror.scale.y = -1;
towers.frustumCulled = mirror.frustumCulled = false;
scene.add(mirror, towers);
var road = new T2.Mesh(
  new T2.PlaneGeometry(2400, 2400).rotateX(-Math.PI / 2),
  new T2.ShaderMaterial({
    uniforms: { time },
    transparent: true,
    depthWrite: false,
    vertexShader: `varying vec3 vWorld;
void main(){vWorld=(modelMatrix*vec4(position,1.)).xyz;gl_Position=projectionMatrix*modelViewMatrix*vec4(position,1.);}`,
    fragmentShader: `varying vec3 vWorld;uniform float time;${noise}${haze}
const float BLOCK=${BLOCK}.;
// One lane of cars: a bright head and a fading trail.
vec3 lane(float across,float along,float at,float way,float id){
 float x=abs(across-at);
 float s=along*way-time*(11.+4.*fract(id*.37)),cell=floor(s/17.),f=fract(s/17.);
 float car=step(.42,hash(vec3(cell,id,3.)));
 float trail=pow(f,7.)*smoothstep(1.,.93,f);
 vec3 tint=way>0.?vec3(1.,.9,.72):vec3(1.,.045,.03);
 return tint*car*trail*exp(-x*x*26.)*4.5+tint*car*trail*exp(-x*x*1.3)*.22;
}
void main(){
 vec2 p=vWorld.xz,block=floor(p/BLOCK+.5),q=p-block*BLOCK;
 float wet=smoothstep(.38,.62,fbm(vec3(p*.13,1.),4));
 vec3 V=normalize(cameraPosition-vWorld);
 float fresnel=.05+.95*pow(1.-max(V.y,0.),4.);
 vec3 c=vec3(.006,.007,.011);
 bool onX=abs(q.x)<${ROAD / 2},onZ=abs(q.y)<${ROAD / 2};
 if(onX&&!onZ){
  c+=vec3(.16,.14,.1)*(1.-smoothstep(.05,.05+fwidth(q.x),abs(q.x)))*step(.5,fract(p.y/4.));
 }else if(onZ&&!onX){
  c+=vec3(.16,.14,.1)*(1.-smoothstep(.05,.05+fwidth(q.y),abs(q.y)))*step(.5,fract(p.x/4.));
 }
 for(int i=0;i<2;i++){
  float k=float(i)*1.9+1.1;
  c+=lane(q.x,p.y,k,1.,block.x*3.+float(i))+lane(q.x,p.y,-k,-1.,block.x*5.+float(i)+9.);
  c+=lane(q.y,p.x,-k,1.,block.y*7.+float(i)+20.)+lane(q.y,p.x,k,-1.,block.y*11.+float(i)+40.);
 }
 float mirror=clamp(fresnel*(.35+.65*wet)+.10*wet,0.,.8);
 // Beyond the last block there is nothing to reflect.
 mirror*=smoothstep(300.,220.,max(abs(vWorld.x),abs(vWorld.z)));
 gl_FragColor=vec4(haze(c,vWorld),1.-mirror);
}`
  })
);
scene.add(road);
var S = BLOCK;
var path = new T2.CatmullRomCurve3(
  [
    [0, 9, 6.6],
    [0, 6, 4],
    [0, 5, 1.4],
    [0.7, 8, 0.2],
    [2, 13, 0],
    [3.4, 26, -0.3],
    [4, 46, -2],
    [3.6, 60, -4],
    [1.6, 52, -5],
    [0.2, 34, -4.6],
    [-1, 22, -4],
    [-2.6, 13, -4],
    [-3.7, 9, -3.6],
    [-4, 7, -2],
    [-4, 8, 1],
    [-4, 14, 4],
    [-3.4, 28, 6],
    [-1.6, 24, 7.4]
  ].map(([x, y, z]) => new T2.Vector3(x * S, y, z * S)),
  true
);
var yaw = 0;
var pitch = 0;
var held = null;
var el = renderer.domElement;
el.addEventListener("pointerdown", (e) => {
  held = [e.clientX, e.clientY];
  el.setPointerCapture(e.pointerId);
});
el.addEventListener("pointermove", (e) => {
  if (!held) return;
  yaw += (e.clientX - held[0]) * 4e-3;
  pitch = Math.max(-0.9, Math.min(0.9, pitch + (e.clientY - held[1]) * 3e-3));
  held = [e.clientX, e.clientY];
});
for (const name of ["pointerup", "pointercancel"]) el.addEventListener(name, () => held = null);
var from = new T2.Vector3();
var ahead = new T2.Vector3();
run((t, dt) => {
  time.value = t;
  sky.position.copy(camera.position);
  if (!held) {
    yaw *= Math.exp(-dt * 0.8);
    pitch *= Math.exp(-dt * 0.8);
  }
  const u = t / 95 % 1;
  from.copy(path.getPointAt(u));
  ahead.copy(path.getPointAt((u + 0.035) % 1)).sub(from).normalize();
  const heading = Math.atan2(ahead.x, ahead.z) + yaw;
  const tilt = Math.asin(Math.max(-0.5, Math.min(0.5, ahead.y))) * 0.6 + pitch + 0.02;
  camera.position.copy(from);
  camera.lookAt(
    from.x + Math.sin(heading) * Math.cos(tilt),
    from.y + Math.sin(tilt),
    from.z + Math.cos(heading) * Math.cos(tilt)
  );
});
