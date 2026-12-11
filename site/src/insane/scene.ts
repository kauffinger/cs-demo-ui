// The insane homepage's 3D scene: a night desert courtyard with a throne of CRT monitors, a planted bomb, fire,
// smoke and tracers, KSCERATO's real speed trace as a neon ribbon, one floating card per section, and for Jeff the
// Eiffel Tower far behind and a baguette.
import { CAPTURE } from "./scene/capture"; // first: it seeds Math.random in capture mode
import * as THREE from "three";
import type { CardDef, SceneHandle, SceneOptions, Stage } from "./contract";
import { LIMIT, MAX_SPEED, SPEED } from "../lib/trace";
import { installCapture } from "./scene/capture-api";
import { createCards } from "./scene/cards";
import { createDebris } from "./scene/debris";
import { createEnvironment } from "./scene/environment";
import { createFx } from "./scene/fx";
import { createParis } from "./scene/paris";
import { createPost } from "./scene/post";
import { FIRES } from "./scene/fx";
import { EYE, UNIT, createRound } from "./scene/round";
import type { Rect } from "./scene/tower";
import type { Frame } from "./scene/shared";
import { createTower } from "./scene/tower";
import { SHOT_INDEX, createTrace3D } from "./scene/trace3d";
import { clamp, damp, fontsReady, lerp } from "./scene/util";
import { muzzleFlash } from "./scene/textures";

interface Pose {
  pos: THREE.Vector3;
  look: THREE.Vector3;
  fov: number;
  rate: number;
}

const V = (x: number, y: number, z: number) => new THREE.Vector3(x, y, z);

// A critically damped spring toward a fixed target, exact for any dt, so a move eases in and out at any frame rate.
// The result goes in `sp`.
const sp = { x: 0, v: 0 };
function spring(x: number, v: number, target: number, w: number, dt: number) {
  const o = x - target;
  const k = Math.exp(-w * dt);
  const t = (v + w * o) * dt;
  sp.x = target + (o + t) * k;
  sp.v = (v - w * t) * k;
}
// Spring stiffness per unit of a pose's rate: about as long to settle as damp() at that rate, without the jolt at
// the start.
const SPRING = 1.6;
const smooth = (x: number) => x * x * (3 - 2 * x);
/** The integral of damp(x, target, rate) over the next dt: what a clock running at that eased rate advances. */
const dampSum = (x: number, target: number, rate: number, dt: number) =>
  target * dt + ((x - target) * (1 - Math.exp(-rate * dt))) / rate;
// The kick rises over a few frames instead of in one: its fast part decays at KICK_IN.
const KICK_IN = 30;

const POSES: Record<Stage, Pose> = {
  dark: { pos: V(0, 7.5, 82), look: V(0, 12.5, 0), fov: 40, rate: 1.2 },
  strafe: { pos: V(0, 9.5, 54), look: V(0, 12.5, 0), fov: 42, rate: 0.9 },
  stop: { pos: V(0, 9.5, 54), look: V(0, 12.5, 0), fov: 42, rate: 0.9 },
  fire: { pos: V(0, 9.5, 54), look: V(0, 12.5, 0), fov: 42, rate: 0.9 },
  reveal: { pos: V(0, 9, 39), look: V(0, 13.5, 0), fov: 50, rate: 1.1 },
};

// Round mode, before the first round: the camera flies to the spawn and looks level at the throne, where the
// first-person view starts. The fov is CS2's 90 degrees across at 16:9.
const ROUND_POSE: Pose = { pos: V(EYE.x, EYE.y, EYE.z), look: V(EYE.x, EYE.y, 0), fov: 58.7, rate: 0.8 };

// Where the trace and crosshair sit in the intro, and in the reveal sky.
const TRACE_INTRO = { pos: V(0, 7.6, 24), rotY: -0.16, scale: 1 };
const TRACE_SKY = { pos: V(0, 31, -62), rotY: 0, scale: 2.6 };
const CROSS_INTRO = { pos: V(0, 13.2, 25), scale: 1 };
const CROSS_CROWN = { pos: V(0, 28.6, -1.6), scale: 0.75 };

/** Index where the speed last falls under the limit before the shot. */
const STOP_INDEX = (() => {
  let i = SHOT_INDEX;
  while (i > 0 && SPEED[i - 1] < LIMIT) i--;
  return i;
})();

const FOG_DARK = new THREE.Color(0x06141c);
const FOG_REVEAL = new THREE.Color(0x1d0b2c);

export function createScene(canvas: HTMLCanvasElement, opts: SceneOptions): SceneHandle {
  const reduced = opts.reducedMotion;
  // The frame reaches the canvas as one full-screen pass, so the canvas needs no depth buffer; capture mode's layer
  // renders draw the scene straight into it and keep one.
  const renderer = new THREE.WebGLRenderer({ canvas, antialias: false, depth: !!CAPTURE, powerPreference: "high-performance" });
  // Pixel ratio: capped, and lowered further if frames run slow.
  const prMax = Math.min(window.devicePixelRatio || 1, reduced ? 1 : 1.5);
  let pr = prMax;
  renderer.setPixelRatio(pr);
  renderer.toneMapping = THREE.ACESFilmicToneMapping;
  renderer.toneMappingExposure = 1.05;
  renderer.outputColorSpace = THREE.SRGBColorSpace;

  const scene = new THREE.Scene();
  scene.fog = new THREE.FogExp2(FOG_DARK.clone(), 0.012);
  const fog = scene.fog as THREE.FogExp2;
  const camera = new THREE.PerspectiveCamera(40, 16 / 9, 0.1, 1500);
  scene.add(camera);

  const root = new THREE.Group();
  scene.add(root);
  const env = createEnvironment(scene);
  root.add(env.group);
  const tower = createTower();
  root.add(tower.group);
  const fx = createFx(reduced);
  root.add(fx.group);
  const debris = createDebris(reduced);
  root.add(debris.group);
  const trace = createTrace3D();
  root.add(trace.group, trace.cross);
  const cards = createCards(opts.cards);
  root.add(cards.group);
  const paris = createParis();
  root.add(paris.group);
  // Round mode: a cutout's round flies past the eye, or into it.
  const enemyFrom = new THREE.Vector3();
  const round = opts.round
    ? createRound(tower.solids, (from, hit) => {
        enemyFrom.copy(from);
        const to = camera.position.clone();
        to.x += (hit ? 0.25 : 1.2) * (Math.random() < 0.5 ? -1 : 1);
        to.y += hit ? -0.3 : (Math.random() - 0.3) * 1.2;
        fx.shoot(enemyFrom, to);
        opts.onEnemyFire?.(hit);
      })
    : null;
  if (round) {
    root.add(round.group);
    cards.group.visible = false;
  }
  // Round mode's first-person view, from the game once a round has begun: u and radians.
  const view = { on: false, x: 0, z: 0, yaw: 0, pitch: 0 };

  // Muzzle flash, carried by the camera at the bottom right where a gun would be.
  const flashMat = new THREE.SpriteMaterial({
    map: muzzleFlash(),
    color: new THREE.Color(2.6, 1.45, 0.5),
    blending: THREE.AdditiveBlending,
    depthWrite: false,
    depthTest: false,
    fog: false,
  });
  const flashSprite = new THREE.Sprite(flashMat);
  flashSprite.position.set(0.56, -0.42, -1.5);
  flashSprite.visible = false;
  camera.add(flashSprite);
  const flashLight = new THREE.PointLight(0xffd9a0, 0, 80, 1.1);
  flashLight.position.set(0.6, -0.4, -2);
  camera.add(flashLight);

  const post = createPost(renderer, scene, camera);
  const fu = post.final;
  fu.uGrain.value = reduced ? 0.035 : 0.075;
  fu.uScan.value = 0.1;
  fu.uVig.value = 0.85;
  fu.uBarrel.value = 0.08;

  // State.
  let stage: Stage = "dark";
  let stageAt = 0;
  let realTime = 0;
  let simTime = 0;
  let last: number | null = null;
  let raf = 0;
  let disposed = false;
  let scroll = 0;
  let chaosOn = false;
  let noclip = false;
  const e = {
    reveal: 0,
    power: 0,
    staticAmt: 1,
    tension: 0,
    timeScale: 1,
    traceAlpha: 0,
    green: 0,
    cross: 0,
    shot: 0,
    layout: 0,
    chaos: 0,
    speed: 0,
    kick: 0,
    flash: 0,
    ca: 0,
    hue: 0,
    appear: 0,
  };
  let speedTarget = 0;
  let matchedHead = 0;
  let lastSpeedAt = -10;
  let whiteAt = -10; // only the intro's shot whites out the screen
  let crossSpin = 0;
  const camPos = POSES.dark.pos.clone();
  const camLook = POSES.dark.look.clone();
  const camVel = new THREE.Vector3();
  const lookVel = new THREE.Vector3();
  let fov = POSES.dark.fov;
  let fovVel = 0;
  let kickIn = 0;
  let kickSeen = 0;
  const nc = { pos: new THREE.Vector3(), yaw: 0, pitch: 0 };
  const ncEuler = new THREE.Euler();
  const par = new THREE.Vector2();
  const parE = new THREE.Vector2();
  const ray = new THREE.Vector2(9, 9);
  let rayOk = false;
  let hovered: CardDef["id"] | null = null;
  const raycaster = new THREE.Raycaster();

  const setHover = (id: CardDef["id"] | null) => {
    if (id === hovered) return;
    hovered = id;
    opts.onHover(id);
  };

  // Pointer: the canvas sits behind the page's overlay, so listen on window.
  const eligible = (target: EventTarget | null) => {
    if (!(target instanceof Element)) return false;
    if (!target.closest(".insane-hero, canvas")) return false;
    if (target.closest("a, button, input, [data-no-shoot]")) return false;
    return window.scrollY < window.innerHeight * 0.6;
  };
  const toNdc = (ev: PointerEvent | MouseEvent) => {
    const rect = canvas.getBoundingClientRect();
    const w = rect.width || window.innerWidth;
    const h = rect.height || window.innerHeight;
    ray.set(((ev.clientX - rect.left) / w) * 2 - 1, -((ev.clientY - rect.top) / h) * 2 + 1);
    par.copy(ray);
    unwarp(ray);
  };
  const onMove = (ev: PointerEvent) => {
    toNdc(ev);
    rayOk = eligible(ev.target);
    if (!rayOk) setHover(null);
  };
  const onClick = (ev: MouseEvent) => {
    toNdc(ev);
    if (!eligible(ev.target)) return;
    const id = pick();
    if (id) opts.onCard(id);
  };
  const onLeave = () => {
    rayOk = false;
    setHover(null);
  };
  const onVisibility = () => (document.hidden ? stop() : wake());
  // A lost context (a GPU reset, or the driver taking its memory back) stops the frames. three.js asks for it back and
  // rebuilds its GL objects when it returns; then they start again.
  let lost = false;
  // A page in the back/forward cache keeps its context, and Chrome caches up to six pages: hundreds of megabytes of GPU
  // memory each. The context goes while the page is cached and comes back when it is shown. Its lost event can come
  // after the page is shown again, and the context can only come back after that event. Firefox drops the event of a
  // context lost on pagehide, and the context never comes back: only Chromium (the one with a freeze event) frees it.
  const loseContext = "onfreeze" in document ? renderer.getContext().getExtension("WEBGL_lose_context") : null;
  let cached: "hidden" | "shown" | null = null;
  const comeBack = () => {
    loseContext?.restoreContext();
    // Not back within a second: a lost context like any other.
    setTimeout(() => {
      if (cached !== "shown" || disposed) return;
      cached = null;
      opts.onContext?.(false);
    }, 1000);
  };
  const onLost = () => {
    lost = true;
    stop();
    if (!cached) opts.onContext?.(false);
    else if (cached === "shown") comeBack();
  };
  const onRestored = () => {
    lost = false;
    cached = null;
    opts.onContext?.(true);
    wake();
  };
  const onPageHide = (e: PageTransitionEvent) => {
    if (!e.persisted || lost || cached || !loseContext) return;
    cached = "hidden";
    loseContext.loseContext();
  };
  const onPageShow = (e: PageTransitionEvent) => {
    if (!e.persisted || cached !== "hidden") return;
    cached = "shown";
    if (lost) comeBack();
  };
  canvas.addEventListener("webglcontextlost", onLost);
  canvas.addEventListener("webglcontextrestored", onRestored);
  window.addEventListener("pagehide", onPageHide);
  window.addEventListener("pageshow", onPageShow);
  if (!CAPTURE) {
    window.addEventListener("pointermove", onMove, { passive: true });
    window.addEventListener("click", onClick);
    document.documentElement.addEventListener("pointerleave", onLeave);
    window.addEventListener("blur", onLeave);
    document.addEventListener("visibilitychange", onVisibility);
  }

  /** Screen to scene coordinates (NDC): the final pass bends the picture, so a point on screen shows the scene
   *  from elsewhere. The same formula as post.ts's barrel. */
  function unwarp(v: THREE.Vector2) {
    return v.multiplyScalar(1 + fu.uBarrel.value * (v.lengthSq() - 2) * 0.5);
  }

  function pick(): CardDef["id"] | null {
    if (round || e.appear < 0.6 || scroll > 0.6) return null;
    raycaster.setFromCamera(ray, camera);
    const hit = raycaster.intersectObjects(cards.meshes, false)[0];
    return hit ? (hit.object.userData.id as CardDef["id"]) : null;
  }

  let cssW = 1;
  let cssH = 1;
  function size(w: number, h: number) {
    w = Math.max(1, Math.floor(w));
    h = Math.max(1, Math.floor(h));
    cssW = w;
    cssH = h;
    renderer.setPixelRatio(pr);
    renderer.setSize(w, h, false);
    post.setSize(w, h);
    fx.setPixelRatio(renderer.getPixelRatio() * (h / 900));
    paris.setPixelRatio(renderer.getPixelRatio() * (h / 900));
    camera.aspect = w / h;
    // The gun sits at the bottom right of a 16:9 view; narrower views bring it in so it stays on screen.
    flashSprite.position.x = 0.56 * Math.min(1, camera.aspect / (16 / 9));
    camera.updateProjectionMatrix();
  }
  size(canvas.clientWidth || window.innerWidth, canvas.clientHeight || window.innerHeight);

  const ready = fontsReady().then(() => {
    if (disposed) return;
    tower.refresh();
    cards.refresh();
    trace.refresh();
  });

  const frame: Frame = {
    time: 0,
    dt: 0,
    realTime: 0,
    realDt: 0,
    reveal: 0,
    power: 0,
    staticAmt: 1,
    tension: 0,
    chaos: 0,
    reduced,
    camera,
  };

  const tmp = new THREE.Vector3();
  const tmp2 = new THREE.Vector3();
  const muzzleWorld = new THREE.Vector3();
  const shotNdc = new THREE.Vector2();

  function whiteout(): number {
    if (reduced) return 0;
    const w = realTime - whiteAt;
    if (w < 0.09) return 0;
    if (w < 0.2) return smooth((w - 0.09) / 0.11);
    if (w < 0.45) return 1;
    // Falls off like the flash's light, but ends at zero instead of leaving a faint veil for seconds.
    return Math.pow(1 - Math.min(1, (w - 0.45) / 1.4), 3);
  }

  function step(dt: number) {
    realTime += dt;
    const st = realTime - stageAt;
    // Reduced motion jumps between states instead of easing.
    const R = (rate: number) => (reduced ? 60 : rate);

    // Stage targets.
    const isIntro = stage === "strafe" || stage === "stop" || stage === "fire";
    const t = {
      reveal: stage === "reveal" ? 1 : 0,
      power: stage === "dark" ? 0 : stage === "strafe" ? clamp(st / 1.5, 0, 1) : 1,
      staticAmt: stage === "reveal" ? 0 : 1,
      tension: isIntro ? 1 : 0,
      timeScale: stage === "stop" ? 0.025 : 1,
      traceAlpha: stage === "dark" ? 0 : stage === "reveal" ? 0.85 : 1,
      green: stage === "stop" || stage === "fire" ? 1 : 0,
      cross: stage === "stop" || stage === "fire" || stage === "reveal" ? 1 : 0,
      shot: stage === "fire" || stage === "reveal" ? 1 : 0,
      layout: stage === "reveal" ? 1 : 0,
    };
    e.reveal = damp(e.reveal, t.reveal, R(stage === "reveal" ? 2.2 : 3), dt);
    e.power = stage === "strafe" && !reduced ? Math.max(e.power, t.power) : damp(e.power, t.power, R(4), dt);
    e.staticAmt = damp(e.staticAmt, t.staticAmt, R(3), dt);
    e.tension = damp(e.tension, t.tension, R(2), dt);
    // The scene clock runs at the eased time scale, summed exactly over the step so it lands alike at any frame rate.
    const tsRate = stage === "stop" ? 14 : 4;
    const sdt = dampSum(e.timeScale, t.timeScale, tsRate, dt);
    e.timeScale = damp(e.timeScale, t.timeScale, tsRate, dt);
    e.traceAlpha = damp(e.traceAlpha, t.traceAlpha, R(3), dt);
    e.green = damp(e.green, t.green, R(9), dt);
    e.cross = damp(e.cross, t.cross, R(stage === "stop" ? 9 : 3), dt);
    e.shot = damp(e.shot, t.shot, R(10), dt);
    e.layout = damp(e.layout, t.layout, R(1.6), dt);
    const chaosDt = dampSum(e.chaos, chaosOn ? 1 : 0, 2.5, dt);
    e.chaos = damp(e.chaos, chaosOn ? 1 : 0, 2.5, dt);
    e.appear = stage === "reveal" ? Math.min(1, e.appear + dt / (reduced ? 0.6 : 1.8)) : damp(e.appear, 0, 6, dt);
    e.speed = damp(e.speed, isIntro || stage === "dark" || round ? speedTarget : 0, 10, dt);

    simTime += sdt;

    // The trace's head.
    let headTarget = 0;
    if (stage === "strafe") {
      const timed = clamp(st / 1.6, 0, 1) * (STOP_INDEX - 1);
      headTarget = realTime - lastSpeedAt < 0.35 ? matchedHead : Math.max(matchedHead, timed);
    } else if (stage === "stop") headTarget = Math.max(matchedHead, STOP_INDEX + 1);
    else if (stage === "fire" || stage === "reveal") headTarget = SPEED.length - 1;
    trace.head = headTarget < trace.head && stage === "dark" ? 0 : damp(trace.head, headTarget, R(stage === "fire" ? 6 : 16), dt);

    // Fire: flash, kick, aberration.
    e.flash = damp(e.flash, 0, 11, dt);
    // The kick shown is the difference of two decays, so it rises over ~70 ms and falls back slowly.
    kickIn = Math.min(e.kick, kickIn + Math.max(0, e.kick - kickSeen));
    e.kick = damp(e.kick, 0, 5, dt);
    kickIn = damp(kickIn, 0, KICK_IN, dt);
    kickSeen = e.kick;
    const kick = (e.kick - kickIn) * (KICK_IN / (KICK_IN - 5));
    e.ca = damp(e.ca, 0, 8, dt);
    const white = whiteout();

    // Layout of the trace and crosshair.
    const L = e.layout;
    trace.group.position.lerpVectors(TRACE_INTRO.pos, TRACE_SKY.pos, L);
    trace.group.rotation.y = lerp(TRACE_INTRO.rotY, TRACE_SKY.rotY, L);
    trace.group.scale.setScalar(lerp(TRACE_INTRO.scale, TRACE_SKY.scale, L));
    trace.cross.position.lerpVectors(CROSS_INTRO.pos, CROSS_CROWN.pos, L);
    // The crosshair stays square and upright; only chaos spins its ticks, and they settle back on the quarter turn.
    crossSpin += sdt * e.chaos * 3 * (reduced ? 0.3 : 1);
    if (e.chaos < 0.01 && !chaosOn) crossSpin = damp(crossSpin, Math.round(crossSpin / (Math.PI / 2)) * (Math.PI / 2), 2, dt);
    trace.update({ green: e.green, alpha: e.traceAlpha, shot: e.shot, crossShow: e.cross * lerp(CROSS_INTRO.scale, CROSS_CROWN.scale, L), crossSpin, layout: L });

    // Fog.
    fog.color.copy(FOG_DARK).lerp(FOG_REVEAL, e.reveal);
    // Thins as the monitors power up rather than in one frame at the strafe's start.
    const fogD = e.power >= 1 ? 0.0105 : lerp(0.0125, 0.0105, e.power);
    fog.density = lerp(fogD, 0.0062, e.reveal);

    // Chaos: everything spins.
    root.rotation.y += chaosDt * 0.9 * (reduced ? 0.2 : 1);
    if (e.chaos < 0.01 && !chaosOn) root.rotation.y = damp(root.rotation.y, Math.round(root.rotation.y / (Math.PI * 2)) * Math.PI * 2, 2, dt);
    root.position.y = -scroll * 7;

    // Camera.
    const pose = round && stage === "reveal" ? ROUND_POSE : POSES[stage];
    const fps = round !== null && view.on && !noclip;
    if (fps) {
      // The player's eye. Footsteps bob it a little; a shot's kick pitches it up and back, like CS's view punch.
      const bob = reduced ? 0 : Math.abs(Math.cos(realTime * 7.2)) * 0.04 * (e.speed / MAX_SPEED);
      camera.position.set(view.x * UNIT, EYE.y + bob, view.z * UNIT);
      camera.rotation.set(view.pitch + kick * 0.05, view.yaw, 0, "YXZ");
      camPos.copy(camera.position);
      camLook.copy(camera.getWorldDirection(tmp)).multiplyScalar(20).add(camPos);
      camVel.set(0, 0, 0);
      lookVel.set(0, 0, 0);
    } else if (noclip) {
      nc.yaw -= par.x * 1.3 * dt;
      nc.pitch = damp(nc.pitch, par.y * 0.7, 3, dt);
      tmp.set(0, 0, -1).applyEuler(ncEuler.set(nc.pitch, nc.yaw, 0, "YXZ"));
      nc.pos.addScaledVector(tmp, (reduced ? 3 : 8) * dt);
      nc.pos.x = clamp(nc.pos.x, -48, 48);
      nc.pos.z = clamp(nc.pos.z, -42, 90);
      nc.pos.y = clamp(nc.pos.y, 1.5, 60);
      camera.position.copy(nc.pos);
      camera.quaternion.setFromEuler(ncEuler.set(nc.pitch, nc.yaw, Math.sin(realTime * 0.7) * 0.03, "YXZ"));
      camPos.copy(nc.pos);
      camLook.copy(nc.pos).add(tmp.multiplyScalar(20));
      camVel.set(0, 0, 0);
      lookVel.set(0, 0, 0);
    } else if (reduced) {
      const rate = R(pose.rate);
      camPos.set(damp(camPos.x, pose.pos.x, rate, dt), damp(camPos.y, pose.pos.y, rate, dt), damp(camPos.z, pose.pos.z, rate, dt));
      camLook.set(damp(camLook.x, pose.look.x, rate, dt), damp(camLook.y, pose.look.y, rate, dt), damp(camLook.z, pose.look.z, rate, dt));
    } else {
      const w = pose.rate * SPRING;
      spring(camPos.x, camVel.x, pose.pos.x, w, dt);
      camPos.x = sp.x;
      camVel.x = sp.v;
      spring(camPos.y, camVel.y, pose.pos.y, w, dt);
      camPos.y = sp.x;
      camVel.y = sp.v;
      spring(camPos.z, camVel.z, pose.pos.z, w, dt);
      camPos.z = sp.x;
      camVel.z = sp.v;
      spring(camLook.x, lookVel.x, pose.look.x, w, dt);
      camLook.x = sp.x;
      lookVel.x = sp.v;
      spring(camLook.y, lookVel.y, pose.look.y, w, dt);
      camLook.y = sp.x;
      lookVel.y = sp.v;
      spring(camLook.z, lookVel.z, pose.look.z, w, dt);
      camLook.z = sp.x;
      lookVel.z = sp.v;
    }
    if (!noclip && !fps) {
      tmp.copy(camPos);
      tmp2.copy(camLook);
      // Round mode moves the eye only by the player's keys, and a little by footsteps.
      const motion = (reduced ? 0.3 : 1) * (round ? 0.15 : 1);
      // Slow orbit in the reveal.
      const orbit = Math.sin(realTime * 0.07) * 0.2 * e.reveal * motion;
      tmp.sub(tmp2).applyAxisAngle(THREE.Object3D.DEFAULT_UP, orbit).add(tmp2);
      // Parallax.
      parE.set(damp(parE.x, par.x, 2.5, dt), damp(parE.y, par.y, 2.5, dt));
      const pk = lerp(0.6, 2.6, e.reveal) * motion;
      tmp.x += parE.x * pk;
      tmp.y += parE.y * pk * 0.5;
      // Breathing.
      tmp.y += Math.sin(realTime * 0.55) * 0.18 * motion;
      tmp.x += Math.sin(realTime * 0.31) * 0.12 * motion;
      let roll = Math.sin(realTime * 0.4) * 0.004 * motion;
      if (!reduced) {
        // Strafing: sway and bob with speed, like footsteps.
        const k = (e.speed / MAX_SPEED) * (round ? 0.15 : 1);
        const ph = realTime * 7.2;
        tmp.x += Math.sin(ph) * 0.45 * k;
        tmp.y += Math.abs(Math.cos(ph)) * 0.28 * k;
        roll += Math.sin(ph) * 0.014 * k;
        // Shot: kick and shake. The shake follows time, not frames, so it looks the same at any frame rate; the two
        // draws stay so the parts after the camera get the same random numbers.
        tmp2.y += kick * 3.2;
        tmp.z += kick * 1.4;
        const sh = kick * 0.35;
        Math.random();
        Math.random();
        tmp.x += (Math.sin(realTime * 41) * 0.3 + Math.sin(realTime * 27 + 1.3) * 0.2) * sh;
        tmp.y += (Math.sin(realTime * 37 + 0.7) * 0.3 + Math.sin(realTime * 23 + 2.1) * 0.2) * sh;
        roll += Math.sin(realTime * 1.3) * 0.22 * e.chaos;
      }
      camera.position.copy(tmp);
      camera.lookAt(tmp2);
      camera.rotateZ(roll);
    }
    if (reduced) fov = damp(fov, pose.fov, R(pose.rate * 1.5), dt);
    else {
      spring(fov, fovVel, pose.fov - kick * 3, pose.rate * 1.5 * SPRING, dt);
      fov = sp.x;
      fovVel = sp.v;
    }
    if (Math.abs(camera.fov - fov) > 0.001) {
      camera.fov = fov;
      camera.updateProjectionMatrix();
    }
    camera.updateMatrixWorld();

    // Muzzle flash.
    flashSprite.visible = e.flash > 0.02;
    flashSprite.scale.setScalar(0.2 + e.flash * 0.75);
    flashMat.opacity = Math.min(0.5, e.flash * 1.5);
    flashLight.intensity = e.flash * 900;

    // Parts.
    frame.time = simTime;
    frame.dt = sdt;
    frame.realTime = realTime;
    frame.realDt = dt;
    frame.reveal = e.reveal;
    frame.power = e.power;
    frame.staticAmt = e.staticAmt;
    frame.tension = e.tension;
    frame.chaos = e.chaos;
    env.update(frame);
    env.flash.value = fx.flash;
    tower.update(frame);
    fx.update(frame);
    debris.update(frame);
    paris.update(frame);
    round?.update(frame);
    cards.update({ time: simTime, dt, appear: e.appear, chaos: e.chaos, reduced, hovered, camera });

    // Hover.
    const can = rayOk && window.scrollY < window.innerHeight * 0.6 && !noclip;
    setHover(can ? pick() : null);

    // Post.
    const speedK = stage === "strafe" ? e.speed / MAX_SPEED : 0;
    fu.uTime.value = realTime;
    fu.uCA.value = 0.001 + 0.0005 * e.reveal + speedK * 0.006 + e.ca * 0.006 + e.chaos * 0.012;
    if (chaosOn) e.hue = (e.hue + dt * 1.6) % (Math.PI * 2);
    else e.hue = damp(e.hue, e.hue > Math.PI ? Math.PI * 2 : 0, 3, dt);
    fu.uHue.value = e.hue < 0.001 || e.hue > Math.PI * 2 - 0.001 ? 0 : e.hue;
    fu.uSat.value = 1 - scroll * 0.75 + e.reveal * 0.1;
    fu.uDim.value = scroll * 0.85;
    fu.uWhite.value = white;
    post.bloom.strength = lerp(0.6, 0.85, e.reveal) + e.flash * 1.2 + fx.flash * 0.15;
    post.bloom.radius = 0.4;
    // The intro is a night scene lit mostly by the trace: a little more exposure keeps the throne readable.
    post.exposure = lerp(1.3, 1.05, e.reveal);
    // Lower in the dark intro so the trace's glow lights the throne; at 1.0 in the reveal so card text doesn't smear.
    post.bloom.threshold = lerp(0.7, 1.0, e.reveal);
  }

  let slowSum = 0;
  let slowN = 0;
  let warm = 0;
  function adapt(frameDt: number) {
    // Drop the pixel ratio in steps while frames take longer than ~45 fps. The first second is left out: shader
    // compiles and texture uploads make it slow on any machine.
    if (warm < 60) {
      warm++;
      return;
    }
    slowSum += frameDt;
    slowN++;
    if (slowN < 90) return;
    const avg = slowSum / slowN;
    slowSum = 0;
    slowN = 0;
    if (avg > 1 / 45 && pr > 0.75) {
      pr = Math.max(0.75, pr * 0.85);
      size(cssW, cssH);
    }
  }

  // Frames run only while the scene can be seen: not in a hidden tab, not scrolled away, with a context to draw into.
  // Otherwise the loop stops instead of idling, and wake() starts it again.
  let running = false;
  const seen = () => !disposed && !lost && !document.hidden && scroll < 1;
  function wake() {
    if (running || CAPTURE || !seen()) return;
    running = true;
    last = null;
    raf = requestAnimationFrame(loop);
  }
  function stop() {
    running = false;
    last = null;
    cancelAnimationFrame(raf);
  }
  function loop(now: number) {
    if (!seen()) {
      stop();
      return;
    }
    raf = requestAnimationFrame(loop);
    const raw = last === null ? 1 / 60 : (now - last) / 1000;
    const dt = clamp(raw, 0, 0.1);
    if (last !== null && raw < 0.5) adapt(raw);
    last = now;
    step(dt);
    post.render();
  }
  wake();

  const handle: SceneHandle = {
    setStage(next: Stage) {
      if (next === stage) return;
      const prev = stage;
      stage = next;
      stageAt = realTime;
      if (next === "strafe") {
        matchedHead = 0;
        if (prev === "dark") trace.head = 0;
      }
      if (next === "reveal" && whiteout() > 0.4) {
        // The whiteout hides the cut: start a little back and push in.
        camPos.copy(POSES.reveal.pos).add(V(0, 3, 14));
        camLook.copy(POSES.reveal.look);
        camVel.set(0, 0, 0);
        lookVel.set(0, 0, 0);
      }
      if (next === "dark") {
        trace.head = 0;
        e.appear = 0;
      }
    },
    setPointer(x: number, y: number) {
      par.set(clamp(x, -1, 1), clamp(y, -1, 1));
    },
    setSpeed(speed: number) {
      speedTarget = speed;
      if (round) return;
      lastSpeedAt = realTime;
      const from = Math.floor(matchedHead);
      for (let i = from; i < Math.min(SPEED.length, from + 24); i++) {
        if (Math.abs(SPEED[i] - speed) < 0.6) {
          matchedHead = i;
          break;
        }
      }
    },
    fire() {
      const intro = stage !== "reveal";
      if (intro) whiteAt = realTime;
      e.timeScale = 1;
      if (!reduced) {
        e.flash = intro ? 1 : 0.6;
        e.kick = intro ? 1 : 0.35;
        e.ca = intro ? 1 : 0.5;
        flashSprite.material.rotation = Math.random() * Math.PI * 2;
      }
      camera.updateMatrixWorld();
      flashSprite.getWorldPosition(muzzleWorld);
      trace.cross.getWorldPosition(tmp2);
      // Aim past the crosshair, into the throne.
      const target = tmp2.clone().sub(muzzleWorld).multiplyScalar(2.2).add(muzzleWorld);
      fx.shoot(muzzleWorld, target);
    },
    shoot(x: number, y: number) {
      if (!reduced) {
        e.flash = Math.max(e.flash, 0.25);
        e.kick = Math.min(0.7, e.kick + 0.1);
        flashSprite.material.rotation = Math.random() * Math.PI * 2;
      }
      camera.updateMatrixWorld();
      flashSprite.getWorldPosition(muzzleWorld);
      raycaster.setFromCamera(unwarp(shotNdc.set(x, y)), camera);
      const rh = round?.hitTest(raycaster) ?? null;
      if (rh) {
        fx.shoot(muzzleWorld, rh.point);
        if (rh.kind === "cover") {
          debris.burst(rh.point, rh.normal, 0.15);
          return { kind: "cover", screen: null };
        }
        round?.kill(rh.index);
        debris.burst(rh.point, rh.normal, rh.head ? 1 : 0.35);
        return { kind: "enemy", screen: null, head: rh.head };
      }
      const hit = tower.hitTest(raycaster);
      const bread = paris.hitBaguette(raycaster);
      const origin = raycaster.ray.origin;
      if (bread && (!hit || bread.distance < hit.point.distanceTo(origin))) {
        fx.shoot(muzzleWorld, bread.point);
        const normal = bread.face ? bread.face.normal.clone().transformDirection(bread.object.matrixWorld) : tmp2.set(0, 1, 0);
        debris.crumbs(bread.point, normal);
        return { kind: "baguette", screen: null };
      }
      const target = hit ? hit.point : tmp.copy(raycaster.ray.direction).multiplyScalar(90).add(origin);
      fx.shoot(muzzleWorld, target);
      if (!hit) return null;
      const { fresh, screen } = tower.breakMonitor(hit, simTime);
      debris.burst(hit.point, hit.normal, fresh ? 1 : 0.3);
      return { kind: fresh ? "break" : "hit", screen };
    },
    dataIsSexy() {
      tower.dataIsSexy();
    },
    setChaos(on: boolean) {
      chaosOn = on;
    },
    sparkle() {
      paris.sparkle();
    },
    setNoclip(on: boolean) {
      if (on === noclip) return;
      noclip = on;
      if (on) {
        nc.pos.copy(camera.position);
        const eul = new THREE.Euler().setFromQuaternion(camera.quaternion, "YXZ");
        nc.yaw = eul.y;
        nc.pitch = eul.x;
        setHover(null);
      }
    },
    setView(x: number, z: number, yaw: number, pitch: number) {
      view.on = true;
      view.x = x;
      view.z = z;
      view.yaw = yaw;
      view.pitch = pitch;
    },
    setRound(state: "live" | "paused" | "off") {
      round?.setState(state);
    },
    roundSolids(): Rect[] {
      if (!round) return [];
      const fires = FIRES.map(([x, z, r]) => ({ x0: x - r, x1: x + r, z0: z - r, z1: z + r }));
      return [...round.footprints(), ...tower.footprints(), ...fires];
    },
    setScroll(progress: number) {
      scroll = clamp(progress, 0, 1);
      if (scroll >= 1) stop();
      else wake();
    },
    resize(width: number, height: number) {
      size(width, height);
    },
    dispose() {
      if (disposed) return;
      disposed = true;
      stop();
      window.removeEventListener("pointermove", onMove);
      window.removeEventListener("click", onClick);
      document.documentElement.removeEventListener("pointerleave", onLeave);
      window.removeEventListener("blur", onLeave);
      document.removeEventListener("visibilitychange", onVisibility);
      canvas.removeEventListener("webglcontextlost", onLost);
      canvas.removeEventListener("webglcontextrestored", onRestored);
      window.removeEventListener("pagehide", onPageHide);
      window.removeEventListener("pageshow", onPageShow);
      const textures = new Set<THREE.Texture>();
      const materials = new Set<THREE.Material>();
      scene.traverse((o) => {
        const m = o as THREE.Mesh;
        if (m.geometry) m.geometry.dispose();
        const mat = m.material as THREE.Material | THREE.Material[] | undefined;
        if (mat) for (const x of Array.isArray(mat) ? mat : [mat]) materials.add(x);
        if (o instanceof THREE.InstancedMesh) o.dispose();
      });
      for (const mat of materials) {
        for (const v of Object.values(mat)) if (v instanceof THREE.Texture) textures.add(v);
        if (mat instanceof THREE.ShaderMaterial) {
          for (const u of Object.values(mat.uniforms)) if (u.value instanceof THREE.Texture) textures.add(u.value);
        }
        mat.dispose();
      }
      for (const t of textures) t.dispose();
      post.dispose();
      renderer.dispose();
    },
  };
  if (!CAPTURE) return handle;
  return installCapture({
    handle,
    renderer,
    scene,
    camera,
    composer: post.composer,
    step,
    render: () => post.render(),
    pointer(x, y) {
      par.set(x, y);
      unwarp(ray.set(x, y));
      rayOk = true;
    },
    unwarp: (v) => unwarp(v),
    ready,
    layers: {
      env: [env.group, ...scene.children.filter((o) => o !== root && o !== camera)],
      tower: [tower.group],
      fx: [fx.group, flashSprite],
      debris: [debris.group],
      trace: [trace.group, trace.cross, cards.group],
      paris: [paris.group],
    },
    cards: cards.meshes,
    baguette: paris.baguette,
    hitsTower: (r) => tower.hitTest(r) !== null,
  });
}
