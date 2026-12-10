import { useCallback, useEffect, useRef, useState } from "react";
import type { PointerEvent as ReactPointerEvent } from "react";
import { BUTTONS, FIRST, KEYS, LIMIT, MAX_SPEED, TICK_MS, accurateSpeed, judge, speedAt, timingText } from "../lib/trace";
import { BAD, CARDS, GOLD, OK, WARN } from "./contract";
import type { AudioEngine, CardDef, SceneHandle, Stage } from "./contract";
import Console from "./Console";
import Crosshair from "./Crosshair";
import { MEANING, NAME, VIDEO, VIDEO_BY } from "../lib/credits";
import { DEFAULT_SENSITIVITY, HIT_DAMAGE, MAX_SENSITIVITY, MIN_SENSITIVITY, RoundGame } from "./round/game";
import type { FirstShot } from "./round/game";
import RoundHud from "./round/RoundHud";

const RELEASES = "https://github.com/kauffinger/cs-demo-ui/releases/latest";
const SHOT_TICK = 195303; // KSCERATO's shot, FURIA vs NaVi, Nuke, round 22 (trace.ts)
const SHOT = judge(0); // stopped 31 ms before
const STOP_TICK = SHOT.from; // the first tick of the accurate stretch
const PLAYBACK = 1.6; // the strafe plays 1.6x slower than real time
const BOMB_SECONDS = 40;
const BEEP_FROM = 10000; // ms left when the beeping starts
const ROUND_MS = 100; // 600 rounds a minute
const MAG = 30;
const RELOAD_MS = 2400;
const POSTURE_MS = 3 * 60 * 1000; // on the page this long, once a visit
const STREAK = 10; // accurate first shots in a row for "DATA IS SEXY"
const CONTEXT_WAIT_MS = 5000; // a lost WebGL context this long, with the tab in view: the plain hero instead
// Where each round of a spray goes, in px at 900 px tall, relative to the crosshair: up for the first ten,
// then a sway left and right. Our own pattern, in the spirit of a rifle's.
const RECOIL: [number, number][] = [
  [0, 0], [0, -9], [1, -21], [-1, -35], [2, -50], [3, -66], [1, -81], [-2, -95], [-6, -107], [-13, -116],
  [-21, -121], [-29, -123], [-24, -127], [-12, -129], [3, -131], [17, -131], [30, -128], [38, -126], [31, -130],
  [18, -133], [4, -135], [-10, -134], [-21, -132], [-27, -134], [-17, -136], [-3, -137], [11, -136], [24, -134],
  [31, -135], [26, -137],
];
// ?mode=round: play a round instead of the homepage's hero.
const ROUND = typeof location !== "undefined" && new URLSearchParams(location.search).get("mode") === "round";
const ROUND_URL = "/?mode=round";
const SENSITIVITY_KEY = "cope-sensitivity";
const RAW_KEY = "cope-raw-input";
// Chrome's raw input on macOS reports a small fraction of the movement, so there it starts off.
const MAC = typeof navigator !== "undefined" && /^Mac/.test(navigator.platform);
const SPIKE = 600; // pixels in one event, without raw input
const KONAMI = ["ArrowUp", "ArrowUp", "ArrowDown", "ArrowDown", "ArrowLeft", "ArrowRight", "ArrowLeft", "ArrowRight", "b", "a"];

interface Hole {
  id: number;
  x: number;
  y: number;
  accurate: boolean;
  speed: number;
  /** The burst's first round: shows how it was timed. */
  label: boolean;
  /** It hit a monitor: no hole drawn, only the label. */
  onTv: boolean;
}

interface Feed {
  id: number;
  who: string;
  team: "ct" | "t";
  what: string;
  color: string;
  own?: boolean;
}

const FEED: Omit<Feed, "id">[] = [
  { who: "KSCERATO", team: "ct", what: `ACCURATE · ${timingText(SHOT)}`, color: OK, own: true },
  { who: "YOU", team: "ct", what: "DROPPED A DEMO", color: "#f2f2f2" },
  { who: "PANEL", team: "t", what: "MOVING · 152 u/s", color: WARN },
  { who: "PANEL", team: "t", what: "94 ms TOO EARLY", color: WARN },
  { who: "PANEL", team: "ct", what: "ACCURATE · stopped 31 ms before", color: OK },
  { who: "PANEL", team: "t", what: "IN AIR", color: BAD },
  { who: "REVIEW", team: "ct", what: "NEXT BAD SHOT", color: "#f2f2f2" },
  { who: "COPE", team: "ct", what: "EXCUSE DENIED", color: OK },
];
const BAGUETTE_FEED: Omit<Feed, "id"> = { who: "YOU", team: "t", what: "BAGUETTE · 0 u/s", color: GOLD };
const SHEET_FEED: Omit<Feed, "id"> = { who: "ME IF I HAVE TO FILL ANOTHER SHEET", team: "t", what: "SPREADSHEET", color: "#f2f2f2" };
const ANSWER_FEED: Omit<Feed, "id"> = { who: "PANEL", team: "ct", what: `? = ${timingText(SHOT)}`, color: OK };
const STREAK_FEED: Omit<Feed, "id"> = { who: "COPE", team: "ct", what: `${STREAK} ACCURATE IN A ROW`, color: OK };

const keysAt = (tick: number) => {
  const b = BUTTONS[tick - FIRST] ?? 0;
  return KEYS.filter(([, bit]) => (b & bit) !== 0).map(([k]) => k);
};

function releaseMouse() {
  if (document.pointerLockElement) document.exitPointerLock();
}

function prefersReducedMotion() {
  return typeof window !== "undefined" && window.matchMedia("(prefers-reduced-motion: reduce)").matches;
}

/** Insane mode, until WebGL is gone for good: then the page's plain hero. */
export default function Insane() {
  const [plain, setPlain] = useState(false);
  const toPlain = useCallback(() => setPlain(true), []);
  return plain ? null : <Live onPlain={toPlain} />;
}

function Live({ onPlain }: { onPlain: () => void }) {
  const reduced = useRef(prefersReducedMotion());
  const startRevealed = useRef(
    ROUND || reduced.current || location.hash.length > 1 || sessionStorage.getItem("csdu-intro") === "seen",
  );
  const [stage, setStageState] = useState<Stage>(startRevealed.current ? "reveal" : "dark");
  const stageRef = useRef<Stage>(stage);
  const [tick, setTick] = useState(FIRST);
  const [sound, setSound] = useState<"waiting" | "on" | "off">("waiting");
  const [consoleOpen, setConsoleOpen] = useState(false);
  const consoleOpenRef = useRef(false);
  consoleOpenRef.current = consoleOpen;
  const [chaos, setChaos] = useState(false);
  const [noclip, setNoclip] = useState(false);
  const [hovered, setHovered] = useState<CardDef["id"] | null>(null);
  const [holes, setHoles] = useState<Hole[]>([]);
  const [score, setScore] = useState({ hit: 0, shots: 0 });
  const [feed, setFeed] = useState<Feed[]>([]);
  const [bomb, setBomb] = useState(BOMB_SECONDS);
  const [planted, setPlanted] = useState(true);
  const [plants, setPlants] = useState(0);
  const [boom, setBoom] = useState(false);
  const [flash, setFlash] = useState(0);
  const [scroll, setScroll] = useState(0);
  const [webgl, setWebgl] = useState(true);
  const [lost, setLost] = useState(false);
  const [hidden, setHidden] = useState(() => document.hidden);
  // A hidden tab, or the scene scrolled out of view: no frames, no sound scheduling, no ticking timers.
  const away = hidden || scroll >= 1;
  const awayRef = useRef(away);
  awayRef.current = away;

  const canvasRef = useRef<HTMLCanvasElement>(null);
  const scene = useRef<SceneHandle | null>(null);
  const audio = useRef<AudioEngine | null>(null);
  const pointerSpeed = useRef(0); // in "u/s", from the crosshair
  const hoveredRef = useRef<CardDef["id"] | null>(null);
  const strafeKeys = useRef<{ key: string; at: number } | null>(null);
  const konami = useRef<string[]>([]);
  const ids = useRef(0);
  const baguetteAt = useRef(0);
  const streak = useRef(0);
  const [posture, setPosture] = useState(false);
  const pushFeed = useCallback(
    (entry: Omit<Feed, "id">) => setFeed((f) => [...f, { ...entry, id: ++ids.current }].slice(-5)),
    [],
  );

  // Round mode: the rules live in RoundGame; React re-renders when it says something changed.
  const [roundVersion, setRoundVersion] = useState(0);
  const [hurt, setHurt] = useState(0);
  const [aiming, setAiming] = useState(false);
  const [paused, setPaused] = useState(false);
  const [verdict, setVerdict] = useState<{ id: number; text: string; ok: boolean } | null>(null);
  // Without pointer lock (refused, or not offered) the mouse still turns the view, from its movement.
  const lockFailed = useRef(false);
  // Raw mouse counts (unadjustedMovement), or the system's pointer movement with its speed and acceleration.
  const raw = useRef(false);
  const [rawShown, setRawShown] = useState<boolean | null>(null);
  const [rawWanted, setRawWanted] = useState(() => {
    const saved = typeof localStorage === "undefined" ? null : localStorage.getItem(RAW_KEY);
    return saved === null ? !MAC : saved === "1";
  });
  const rawWantedRef = useRef(rawWanted);
  const [, setSensitivity] = useState(DEFAULT_SENSITIVITY);
  const game = useRef<RoundGame | null>(null);
  if (ROUND && !game.current) {
    game.current = new RoundGame({
      judged: (shot: FirstShot) => {
        const j = shot.judgement!;
        pushFeed(
          j.accurate
            ? { who: "PANEL", team: "ct", what: `ACCURATE · ${timingText(j)}`, color: OK }
            : { who: "PANEL", team: "t", what: `MOVING · ${Math.round(shot.speed)} u/s · ${timingText(j)}`, color: WARN },
        );
      },
      changed: () => setRoundVersion((v) => v + 1),
      ended: (ending) => {
        scene.current?.setRound("off");
        releaseMouse();
        if (game.current) game.current.aiming = false;
        setAiming(false);
        if (ending === "exploded") {
          audio.current?.slam();
          audio.current?.flashbang();
          scene.current?.fire();
          setBoom(true);
          window.setTimeout(() => setBoom(false), 3200);
        } else if (ending === "defused") {
          audio.current?.radio();
          pushFeed({ who: "YOU", team: "ct", what: "DEFUSED THE BOMB", color: OK, own: true });
        }
      },
      beep: () => audio.current?.beep(),
    });
    const saved = Number(localStorage.getItem(SENSITIVITY_KEY));
    game.current.sensitivity = saved > 0 ? saved : DEFAULT_SENSITIVITY;
  }

  const setStage = useCallback((next: Stage) => {
    stageRef.current = next;
    setStageState(next);
    scene.current?.setStage(next);
    audio.current?.ambient(next);
    if (next === "reveal") sessionStorage.setItem("csdu-intro", "seen");
  }, []);

  // Sound: created at once, unlocked by the first gesture.
  const unlock = useCallback(async () => {
    const a = audio.current;
    if (!a || a.unlocked) return;
    await a.unlock();
    a.ambient(stageRef.current);
    setSound("on");
  }, []);

  useEffect(() => {
    let alive = true;
    import("./audio").then(({ createAudio }) => {
      if (!alive) return;
      audio.current = createAudio();
      audio.current.setAway(awayRef.current);
    });
    return () => {
      alive = false;
      audio.current?.dispose();
    };
  }, []);

  useEffect(() => {
    const onVisibility = () => setHidden(document.hidden);
    document.addEventListener("visibilitychange", onVisibility);
    return () => document.removeEventListener("visibilitychange", onVisibility);
  }, []);
  useEffect(() => audio.current?.setAway(away), [away]);

  // A lost WebGL context: the gradient while three.js waits for it, the plain hero if it doesn't come back.
  useEffect(() => {
    if (!lost || hidden) return;
    const t = setTimeout(onPlain, CONTEXT_WAIT_MS);
    return () => clearTimeout(t);
  }, [lost, hidden, onPlain]);

  // The 3D scene, loaded after the intro text has painted.
  useEffect(() => {
    const canvas = canvasRef.current;
    if (!canvas) return;
    let alive = true;
    let handle: SceneHandle | null = null;
    const onResize = () => handle?.resize(window.innerWidth, window.innerHeight);
    import("./scene")
      .then(({ createScene }) => {
        if (!alive) return;
        handle = createScene(canvas, {
          reducedMotion: reduced.current,
          cards: CARDS,
          round: ROUND,
          onContext: (ok) => setLost(!ok),
          onEnemyFire: (hit) => {
            const g = game.current;
            if (!g || g.status !== "live") return;
            audio.current?.gunshot();
            if (!hit) return;
            g.enemyFire(true);
            setHurt((n) => n + 1);
            pushFeed({ who: "CUTOUT", team: "t", what: `HIT YOU · -${HIT_DAMAGE}`, color: BAD });
          },
          onCard: (id) => {
            audio.current?.click();
            document.getElementById(id)?.scrollIntoView({ behavior: reduced.current ? "auto" : "smooth" });
          },
          onHover: (id) => {
            if (id && id !== hoveredRef.current) audio.current?.hover();
            hoveredRef.current = id;
            setHovered(id);
          },
        });
        scene.current = handle;
        handle.setStage(stageRef.current);
        onResize();
        window.addEventListener("resize", onResize);
      })
      .catch(() => setWebgl(false));
    return () => {
      alive = false;
      window.removeEventListener("resize", onResize);
      handle?.dispose();
      scene.current = null;
    };
  }, []);

  // The page stays put during the intro, and in round mode: a scroll would sink and dim the scene under the round.
  useEffect(() => {
    const still = stage !== "reveal" || ROUND;
    document.documentElement.classList.toggle("insane-intro", still);
    if (still) window.scrollTo(0, 0);
  }, [stage]);

  useEffect(() => {
    document.documentElement.classList.add("insane-live");
    return () => document.documentElement.classList.remove("insane-live", "insane-intro");
  }, []);

  // Scroll: the scene sinks, the HUD fades.
  useEffect(() => {
    const onScroll = () => {
      const p = Math.min(1, window.scrollY / window.innerHeight);
      setScroll(p);
      scene.current?.setScroll(p);
    };
    onScroll();
    window.addEventListener("scroll", onScroll, { passive: true });
    return () => window.removeEventListener("scroll", onScroll);
  }, []);

  useEffect(() => scene.current?.setChaos(chaos), [chaos]);
  useEffect(() => scene.current?.setNoclip(noclip), [noclip]);

  // Step 1 → 2: counter-strafe. KSCERATO's real trace plays until he is under the limit.
  const strafe = useCallback(() => {
    if (stageRef.current !== "dark") return;
    void unlock();
    audio.current?.radio();
    audio.current?.click();
    setStage("strafe");
  }, [setStage, unlock]);

  useEffect(() => {
    if (stage !== "strafe") return;
    let raf = 0;
    const start = performance.now();
    const step = (now: number) => {
      const t = Math.min(STOP_TICK, FIRST + Math.max(0, Math.floor((now - start) / (TICK_MS * PLAYBACK))));
      const speed = speedAt(t);
      setTick(t);
      scene.current?.setSpeed(speed);
      audio.current?.steps(speed);
      if (t >= STOP_TICK) {
        audio.current?.steps(0);
        setStage("stop");
        return;
      }
      raf = requestAnimationFrame(step);
    };
    raf = requestAnimationFrame(step);
    return () => cancelAnimationFrame(raf);
  }, [stage, setStage]);

  // Step 3: fire.
  const fire = useCallback(() => {
    if (stageRef.current !== "stop") return;
    void unlock();
    setTick(0);
    scene.current?.setSpeed(speedAt(0));
    scene.current?.fire();
    audio.current?.gunshot();
    window.setTimeout(() => audio.current?.slam(), 120);
    if (!reduced.current) setFlash((f) => f + 1);
    setStage("fire");
    window.setTimeout(() => setStage("reveal"), 2600);
  }, [setStage, unlock]);

  const skip = useCallback(() => {
    void unlock();
    audio.current?.click();
    setStage("reveal");
  }, [setStage, unlock]);

  // Keyboard: A then D strafes, space fires, Esc skips, ` opens the console, and the code.
  useEffect(() => {
    const onKey = (e: KeyboardEvent) => {
      if (e.key === "`" || e.key === "~" || e.key === "^") {
        e.preventDefault();
        void unlock();
        setConsoleOpen((o) => !o);
        return;
      }
      if (consoleOpen) return;
      const target = e.target as HTMLElement | null;
      if (target && /^(INPUT|TEXTAREA|SELECT)$/.test(target.tagName)) return;

      konami.current = [...konami.current, e.key].slice(-KONAMI.length);
      if (konami.current.join() === KONAMI.join()) {
        konami.current = [];
        void unlock();
        audio.current?.flashbang();
        setChaos((c) => !c);
      }

      const s = stageRef.current;
      const k = e.key.toLowerCase();
      if (k === "m") toggleSoundRef.current();
      if (s === "dark" && (k === "a" || k === "d")) {
        const prev = strafeKeys.current;
        if (prev && prev.key !== k && performance.now() - prev.at < 600) strafe();
        strafeKeys.current = { key: k, at: performance.now() };
      }
      if (s === "stop" && (e.key === " " || e.key === "Enter")) {
        e.preventDefault();
        fire();
      }
      if (s !== "reveal" && e.key === "Escape") skip();
    };
    window.addEventListener("keydown", onKey);
    return () => window.removeEventListener("keydown", onKey);
  }, [consoleOpen, fire, skip, strafe, unlock]);

  // Pointer → scene parallax.
  useEffect(() => {
    const onMove = (e: PointerEvent) => {
      scene.current?.setPointer((e.clientX / window.innerWidth) * 2 - 1, 1 - (e.clientY / window.innerHeight) * 2);
    };
    window.addEventListener("pointermove", onMove, { passive: true });
    return () => window.removeEventListener("pointermove", onMove);
  }, []);

  // Hover ticks on the sections' links and buttons.
  useEffect(() => {
    let last: Element | null = null;
    const onOver = (e: PointerEvent) => {
      const el = (e.target as Element | null)?.closest("[data-sfx='hover'], .cs-btn, .cs-btn-ghost");
      if (el && el !== last) audio.current?.hover();
      last = el ?? null;
    };
    document.addEventListener("pointerover", onOver, { passive: true });
    return () => document.removeEventListener("pointerover", onOver);
  }, []);

  // The kill feed. It waits while away and goes on from the same line.
  const feedAt = useRef(0);
  useEffect(() => {
    if (stage !== "reveal" || ROUND) {
      feedAt.current = 0;
      return;
    }
    if (away) return;
    if (feedAt.current === 0) pushFeed(FEED[feedAt.current++]);
    const timer = window.setInterval(() => pushFeed(FEED[feedAt.current++ % FEED.length]), 2600);
    return () => window.clearInterval(timer);
  }, [stage, pushFeed, away]);

  // Posture check: a radio line after a few minutes on the page, once a visit. Hidden time doesn't count.
  const postureCheck = useCallback(() => {
    audio.current?.radio();
    setPosture(true);
  }, []);
  const postureLeft = useRef(POSTURE_MS);
  useEffect(() => {
    if (stage !== "reveal") {
      postureLeft.current = POSTURE_MS;
      return;
    }
    if (hidden || sessionStorage.getItem("cope-posture")) return;
    const from = performance.now();
    const timer = window.setTimeout(() => {
      sessionStorage.setItem("cope-posture", "done");
      postureCheck();
    }, postureLeft.current);
    return () => {
      window.clearTimeout(timer);
      postureLeft.current = Math.max(0, postureLeft.current - (performance.now() - from));
    };
  }, [stage, postureCheck, hidden]);
  useEffect(() => {
    if (!posture) return;
    const timer = window.setTimeout(() => setPosture(false), 9000);
    return () => window.clearTimeout(timer);
  }, [posture]);

  // The bomb: silent until the last 10 s, then beeps faster. It goes off once; the console's `bomb` plants it again.
  useEffect(() => {
    if (stage !== "reveal" || reduced.current || !planted || ROUND) return;
    let left = BOMB_SECONDS * 1000;
    let last: number | null = performance.now();
    let nextBeep = 0;
    let raf = 0;
    let done = false;
    const counting = () => !document.hidden && window.scrollY < window.innerHeight * 0.5;
    const loop = (now: number) => {
      raf = 0;
      const dt = last === null ? 0 : now - last;
      // Out of sight the clock stops, and so do its frames; resume() starts them again.
      if (!counting()) {
        last = null;
        return;
      }
      last = now;
      left -= dt;
      if (left <= BEEP_FROM) {
        nextBeep -= dt;
        if (nextBeep <= 0) {
          audio.current?.beep();
          nextBeep = left > 5000 ? 1000 : left > 2000 ? 500 : 220;
        }
      }
      setBomb(Math.max(0, Math.ceil(left / 1000)));
      if (left <= 0) {
        done = true;
        audio.current?.slam();
        audio.current?.flashbang();
        scene.current?.fire();
        setBoom(true);
        window.setTimeout(() => setBoom(false), 3200);
        setPlanted(false);
      }
      if (!done) raf = requestAnimationFrame(loop);
    };
    const resume = () => {
      if (!raf && !done && counting()) raf = requestAnimationFrame(loop);
    };
    raf = requestAnimationFrame(loop);
    window.addEventListener("scroll", resume, { passive: true });
    document.addEventListener("visibilitychange", resume);
    return () => {
      cancelAnimationFrame(raf);
      window.removeEventListener("scroll", resume);
      document.removeEventListener("visibilitychange", resume);
    };
  }, [stage, planted, plants]);

  // Shooting in the reveal. Holding the button sprays: 600 rounds a minute, 30 to a magazine, each round kicked
  // further along the recoil pattern, and wide while the mouse moves. Only a burst's first round is judged, as the
  // panel judges first shots.
  const spray = useRef<{ timer: number; round: number } | null>(null);
  const sprayed = useRef(false);
  const aim = useRef({ x: 0, y: 0 });
  const [ammo, setAmmo] = useState(MAG);
  const ammoRef = useRef(MAG);
  const [reloading, setReloading] = useState(false);
  const reloadingRef = useRef(false);

  const reload = useCallback(() => {
    if (reloadingRef.current || ammoRef.current === MAG) return;
    reloadingRef.current = true;
    setReloading(true);
    audio.current?.click();
    window.setTimeout(() => {
      ammoRef.current = MAG;
      setAmmo(MAG);
      reloadingRef.current = false;
      setReloading(false);
    }, RELOAD_MS);
  }, []);

  // Round mode aims with the mouse captured, as a game does; Esc lets it go and pauses the round.
  const setAim = useCallback((on: boolean) => {
    const g = game.current;
    if (!g) return;
    g.aiming = on;
    setAiming(on);
    const hold = !on && g.status === "live";
    g.paused = hold;
    setPaused(hold);
    if (g.status === "live") scene.current?.setRound(hold ? "paused" : "live");
  }, []);

  const captureMouse = useCallback(() => {
    if (lockFailed.current) {
      setAim(true);
      return;
    }
    const fail = () => {
      lockFailed.current = true;
      setAim(true);
    };
    const gotRaw = (on: boolean) => {
      raw.current = on;
      setRawShown(on);
    };
    try {
      const el = document.body as HTMLElement & {
        requestPointerLock(options?: { unadjustedMovement?: boolean }): Promise<void> | void;
      };
      if (!rawWantedRef.current) {
        gotRaw(false);
        const plain = el.requestPointerLock();
        if (plain) plain.catch(fail);
        else window.setTimeout(() => document.pointerLockElement || fail(), 1000);
        return;
      }
      // Raw mouse counts where the browser offers them, else what the system gives. A browser without the promise
      // only says so by not locking.
      const p = el.requestPointerLock({ unadjustedMovement: true });
      if (p)
        p.then(
          () => gotRaw(true),
          () => {
            gotRaw(false);
            return Promise.resolve(el.requestPointerLock()).catch(fail);
          },
        );
      else {
        gotRaw(false);
        window.setTimeout(() => document.pointerLockElement || fail(), 1000);
      }
    } catch {
      fail();
    }
  }, [setAim]);

  const changeRaw = useCallback((on: boolean) => {
    rawWantedRef.current = on;
    setRawWanted(on);
    localStorage.setItem(RAW_KEY, on ? "1" : "0");
  }, []);

  const changeSensitivity = useCallback((v: number) => {
    const g = game.current;
    if (!g) return;
    g.sensitivity = v;
    setSensitivity(v);
    localStorage.setItem(SENSITIVITY_KEY, String(v));
  }, []);

  const startRound = useCallback(() => {
    const g = game.current;
    if (!g) return;
    void unlock();
    audio.current?.radio();
    setFeed([]);
    setHurt(0);
    setVerdict(null);
    ammoRef.current = MAG;
    setAmmo(MAG);
    g.setSolids(scene.current?.roundSolids() ?? []);
    g.start();
    scene.current?.setRound("live");
    captureMouse();
  }, [unlock, captureMouse]);

  useEffect(() => {
    if (!ROUND) return;
    const onLock = () => {
      if (document.pointerLockElement) {
        lockFailed.current = false;
        setAim(true);
      } else if (!lockFailed.current) setAim(false);
    };
    document.addEventListener("pointerlockchange", onLock);
    return () => document.removeEventListener("pointerlockchange", onLock);
  }, [setAim]);

  // The console takes the keyboard: the mouse goes free and the round pauses.
  useEffect(() => {
    if (ROUND && consoleOpen) releaseMouse();
    if (ROUND && consoleOpen && lockFailed.current) setAim(false);
  }, [consoleOpen, setAim]);

  // Round mode: the player's movement, 64 ticks a second, drives the eye, the crosshair and the footsteps.
  useEffect(() => {
    const g = game.current;
    if (!g) return;
    let raf = 0;
    let last: number | null = null;
    const loop = (now: number) => {
      raf = requestAnimationFrame(loop);
      const dt = last === null ? 0 : Math.min(0.1, (now - last) / 1000);
      last = now;
      const at = g.frame(dt);
      pointerSpeed.current = g.speed;
      // Before the first round the camera flies in to the spawn; from then on it is the player's eye.
      if (g.status !== "ready") scene.current?.setView(at.x, at.z, g.yaw, g.pitch);
      scene.current?.setSpeed(g.speed);
      audio.current?.steps(g.speed);
    };
    raf = requestAnimationFrame(loop);
    const typing = (e: KeyboardEvent) => {
      const t = e.target as HTMLElement | null;
      return consoleOpenRef.current || (t !== null && /^(INPUT|TEXTAREA|SELECT)$/.test(t.tagName));
    };
    // WASD by position on the keyboard, as CS binds them.
    const KEYS_BY_CODE: Record<string, keyof RoundGame["keys"]> = { KeyW: "w", KeyA: "a", KeyS: "s", KeyD: "d" };
    const onDown = (e: KeyboardEvent) => {
      if (typing(e)) return;
      const k = KEYS_BY_CODE[e.code];
      if (k) g.keys[k] = true;
      // Space and the arrows would scroll the page under the round.
      if (g.aiming && /^(Space|Arrow|Page)/.test(e.code)) e.preventDefault();
      const onButton = (e.target as HTMLElement | null)?.closest("button, a") != null;
      if (e.key === "Enter" && !onButton && g.status !== "live") startRound();
      if (e.key === "Enter" && !onButton && g.paused) captureMouse();
      // Without pointer lock the browser doesn't take Esc: pause here.
      if (e.key === "Escape" && lockFailed.current && g.aiming && g.status === "live") setAim(false);
    };
    const onUp = (e: KeyboardEvent) => {
      const k = KEYS_BY_CODE[e.code];
      if (k) g.keys[k] = false;
    };
    const release = () => {
      g.keys.w = g.keys.a = g.keys.s = g.keys.d = false;
    };
    let lastMove = 0;
    const onLook = (e: MouseEvent) => {
      if (!g.aiming || g.paused || g.status === "ready") return;
      // Without raw input, pointer lock now and then reports a jump of half the window in one event, out of nowhere.
      // A real flick builds up over a few events, so a big one right after a small one is the jump. Raw counts pass.
      const move = Math.max(Math.abs(e.movementX), Math.abs(e.movementY));
      const jump = !raw.current && move > SPIKE && move > lastMove * 4;
      lastMove = move;
      if (jump) return;
      g.look(e.movementX, e.movementY);
      // Straight to the camera, so the next frame drawn shows it whichever loop runs first.
      const at = g.frame(0);
      scene.current?.setView(at.x, at.z, g.yaw, g.pitch);
    };
    const onWheel = (e: WheelEvent) => {
      if (g.aiming) e.preventDefault();
    };
    window.addEventListener("keydown", onDown);
    window.addEventListener("keyup", onUp);
    window.addEventListener("blur", release);
    window.addEventListener("mousemove", onLook);
    window.addEventListener("wheel", onWheel, { passive: false });
    return () => {
      cancelAnimationFrame(raf);
      window.removeEventListener("keydown", onDown);
      window.removeEventListener("keyup", onUp);
      window.removeEventListener("blur", release);
      window.removeEventListener("mousemove", onLook);
      window.removeEventListener("wheel", onWheel);
      audio.current?.steps(0);
    };
  }, [startRound, captureMouse, setAim]);

  const stopSpray = useCallback(() => {
    if (!spray.current) return;
    window.clearInterval(spray.current.timer);
    spray.current = null;
  }, []);

  const round = useCallback(() => {
    const sp = spray.current;
    if (!sp) return;
    if (reloadingRef.current || window.scrollY > window.innerHeight * 0.6 || stageRef.current !== "reveal") {
      stopSpray();
      return;
    }
    if (ammoRef.current <= 0) {
      stopSpray();
      reload();
      return;
    }
    const n = sp.round++;
    ammoRef.current -= 1;
    setAmmo(ammoRef.current);
    // Round mode judges the speed from the keys by the panel's rule; the homepage, the mouse's.
    const speed = ROUND ? (game.current?.speed ?? 0) : pointerSpeed.current;
    const accurate = ROUND ? accurateSpeed(speed) : speed < LIMIT;
    const k = window.innerHeight / 900;
    const [rx, ry] = RECOIL[Math.min(n, RECOIL.length - 1)];
    const spread = (accurate ? 0 : 14 + (speed / MAX_SPEED) * 90) + (n > 0 ? 4 + n * 0.6 : 0);
    const angle = Math.random() * Math.PI * 2;
    const r = spread * Math.sqrt(Math.random()) * k;
    // Round mode fires through the middle of the screen, where the crosshair is.
    const ax = ROUND ? window.innerWidth / 2 : aim.current.x;
    const ay = ROUND ? window.innerHeight / 2 : aim.current.y;
    const x = ax + rx * k + Math.cos(angle) * r;
    const y = ay + ry * k + Math.sin(angle) * r;
    audio.current?.gunshot();
    const result = scene.current?.shoot((x / window.innerWidth) * 2 - 1, 1 - (y / window.innerHeight) * 2) ?? null;
    if (result?.screen === "question") {
      audio.current?.click();
      pushFeed(ANSWER_FEED);
    } else if (result?.kind === "enemy") audio.current?.shatter(result.head === true);
    else if (result && result.kind !== "baguette" && result.kind !== "cover") audio.current?.shatter(result.kind === "break");
    if (ROUND && game.current) {
      if (result?.kind === "enemy")
        pushFeed({ who: "YOU", team: "ct", what: result.head ? "CUTOUT · HEADSHOT" : "CUTOUT", color: "#f2f2f2", own: true });
      if (n === 0) {
        game.current.firstShot(result?.kind === "enemy", result?.head === true);
        setVerdict({ id: ++ids.current, text: accurate ? "ACCURATE" : `MOVING · ${Math.round(speed)} u/s`, ok: accurate });
      } else if (result?.kind === "enemy") game.current.sprayKill(result.head === true);
    }
    if (result?.screen === "sheet") pushFeed(SHEET_FEED);
    if (result?.kind === "baguette" && performance.now() - baguetteAt.current > 1500) {
      baguetteAt.current = performance.now();
      pushFeed(BAGUETTE_FEED);
    }
    if (n === 0) {
      setScore((s) => ({ hit: s.hit + (accurate ? 1 : 0), shots: s.shots + 1 }));
      streak.current = accurate ? streak.current + 1 : 0;
      if (streak.current === STREAK && !ROUND) {
        streak.current = 0;
        scene.current?.dataIsSexy();
        pushFeed(STREAK_FEED);
      }
    }
    // A monitor takes the round; anywhere else leaves a hole. The first round says how it was timed. Round mode's view
    // moves, so a hole on the screen would float: the verdict shows under the crosshair instead.
    if (ROUND || (result && n > 0)) return;
    const hole: Hole = {
      id: ++ids.current,
      x,
      y,
      accurate,
      speed: Math.round(speed),
      label: n === 0,
      onTv: result !== null,
    };
    setHoles((h) => [...h, hole].slice(-40));
    window.setTimeout(() => setHoles((h) => h.filter((o) => o.id !== hole.id)), 4500);
  }, [reload, stopSpray, pushFeed]);

  const startSpray = useCallback(() => {
    sprayed.current = true;
    stopSpray();
    spray.current = { timer: window.setInterval(round, ROUND_MS), round: 0 };
    round();
  }, [round, stopSpray]);

  // Round mode: the mouse button fires while aiming, wherever the captured pointer is.
  useEffect(() => {
    if (!ROUND) return;
    const onDown = (e: MouseEvent) => {
      const g = game.current;
      if (!g || e.button !== 0 || !g.aiming || g.paused || g.status !== "live" || reloadingRef.current) return;
      if (lockFailed.current && (e.target as HTMLElement | null)?.closest("a, button, input, [data-no-shoot]")) return;
      startSpray();
    };
    window.addEventListener("mousedown", onDown);
    return () => window.removeEventListener("mousedown", onDown);
  }, [startSpray]);

  useEffect(() => {
    if (!verdict) return;
    const timer = window.setTimeout(() => setVerdict(null), 1400);
    return () => window.clearTimeout(timer);
  }, [verdict]);

  const shoot = (e: ReactPointerEvent<HTMLDivElement>) => {
    if (ROUND || stageRef.current !== "reveal" || e.button !== 0) return;
    if (hoveredRef.current) return; // the scene opens the card
    if ((e.target as HTMLElement).closest("a, button, input, [data-no-shoot]")) return;
    void unlock();
    if (reloadingRef.current) return;
    aim.current = { x: e.clientX, y: e.clientY };
    startSpray();
  };

  // Releasing the button, leaving the window or losing focus ends the spray. The click that follows a spray must
  // not open a card the pointer ended on.
  useEffect(() => {
    const onMove = (e: PointerEvent) => {
      aim.current = { x: e.clientX, y: e.clientY };
    };
    const onUp = () => {
      stopSpray();
      // The click, if one follows, comes before this timer runs.
      window.setTimeout(() => (sprayed.current = false), 0);
    };
    const onClick = (e: MouseEvent) => {
      if (!sprayed.current) return;
      sprayed.current = false;
      e.stopPropagation();
    };
    const onKey = (e: KeyboardEvent) => {
      if (e.key.toLowerCase() === "r" && stageRef.current === "reveal" && !consoleOpenRef.current) reload();
    };
    window.addEventListener("pointermove", onMove, { passive: true });
    window.addEventListener("pointerup", onUp);
    window.addEventListener("pointercancel", onUp);
    window.addEventListener("blur", onUp);
    window.addEventListener("click", onClick, true);
    window.addEventListener("keydown", onKey);
    return () => {
      stopSpray();
      window.removeEventListener("pointermove", onMove);
      window.removeEventListener("pointerup", onUp);
      window.removeEventListener("pointercancel", onUp);
      window.removeEventListener("blur", onUp);
      window.removeEventListener("click", onClick, true);
      window.removeEventListener("keydown", onKey);
    };
  }, [reload, stopSpray]);

  const toggleSoundRef = useRef(() => {});
  const toggleSound = () => {
    const a = audio.current;
    if (!a) return;
    if (!a.unlocked) {
      void unlock();
      return;
    }
    a.setMuted(!a.muted);
    setSound(a.muted ? "off" : "on");
  };
  toggleSoundRef.current = toggleSound;

  const runCommand = useCallback(
    (cmd: string): string[] => {
      const [name, ...args] = cmd.trim().split(/\s+/);
      const arg = args.join(" ");
      switch (name.toLowerCase()) {
        case "":
          return [];
        case "help":
          return [
            "csdm_ui            open the panel",
            "play               play a round",
            "sensitivity N      mouse, as in CS2 (round mode)",
            "demo_gototick N    KSCERATO's speed at tick N (195213-195315)",
            "sv_cheats 1        you know what this does",
            "noclip             fly",
            "bomb               plant it again",
            "rush_b             do it",
            "snd_mute / snd_unmute",
            "download           get it",
            "cope               check an excuse",
            "paris              make it sparkle",
            "posture_check",
            "kill               start over",
            "clear, quit",
          ];
        case "csdm_ui":
          window.setTimeout(() => document.getElementById("panel")?.scrollIntoView({ behavior: "smooth" }), 250);
          setConsoleOpen(false);
          return ["Opening the panel."];
        case "demo_gototick": {
          const n = Number(arg);
          const t = n - SHOT_TICK;
          if (!Number.isInteger(n)) return ["Usage: demo_gototick <tick>"];
          if (t < FIRST || t > FIRST + 102) return [`Tick ${n} is outside this clip (195213-195315).`];
          const speed = speedAt(t);
          const keys = keysAt(t).join("") || "-";
          return [
            `Tick ${n}: ${speed.toFixed(1)} u/s, keys ${keys}, ${speed < LIMIT ? "ACCURATE" : "MOVING"} (limit ${LIMIT} u/s)`,
          ];
        }
        case "sv_cheats":
          if (arg === "1") {
            setChaos(true);
            audio.current?.flashbang();
            return ["sv_cheats changed to 1. Accuracy is still measured honestly."];
          }
          setChaos(false);
          return ["sv_cheats changed to 0."];
        case "rush_b":
        case "rush":
          setChaos((c) => !c);
          audio.current?.slam();
          return ["Cyka. Everyone B."];
        case "noclip":
          setNoclip((n) => !n);
          return [noclip ? "noclip OFF" : "noclip ON"];
        case "bomb":
          setBomb(BOMB_SECONDS);
          setPlanted(true);
          setPlants((n) => n + 1);
          return ["The bomb has been planted."];
        case "cope":
          return [`Checker Of Players' Excuses. Excuse: "he was running." KSCERATO: ${timingText(SHOT)}. Denied.`];
        case "posture_check":
        case "posture":
          postureCheck();
          return ["Posture check. Sit up straight."];
        case "data":
          scene.current?.dataIsSexy();
          return ["Data is sexy."];
        case "baguette":
          return ["0 u/s. Always accurate. Shoot it."];
        case "paris":
        case "eiffel":
          scene.current?.sparkle();
          return ["Bonsoir, Paris."];
        case "gg":
          return ["Long live critical thinking."];
        case "god":
          return ["Godmode doesn't fix counter-strafing."];
        case "give":
          return [`Unknown item '${arg}'. You already have everything: it's free.`];
        case "snd_mute":
          audio.current?.setMuted(true);
          setSound("off");
          return ["Sound off."];
        case "snd_unmute":
          void unlock();
          audio.current?.setMuted(false);
          setSound("on");
          return ["Sound on."];
        case "download":
          window.open(RELEASES, "_blank", "noopener");
          return ["Opening the latest release."];
        case "play":
        case "round":
          location.href = ROUND_URL;
          return ["Starting a round."];
        case "sensitivity":
        case "sens": {
          const g = game.current;
          const v = Number(arg);
          if (!g) return ["Only in a round: play"];
          if (!arg) return [`sensitivity ${g.sensitivity}`];
          if (!(v >= MIN_SENSITIVITY && v <= MAX_SENSITIVITY))
            return [`Usage: sensitivity <${MIN_SENSITIVITY}-${MAX_SENSITIVITY}>`];
          changeSensitivity(v);
          return [`sensitivity ${v}`];
        }
        case "kill":
          if (ROUND) {
            setConsoleOpen(false);
            startRound();
            return ["You died. New round."];
          }
          sessionStorage.removeItem("csdu-intro");
          setConsoleOpen(false);
          window.scrollTo(0, 0);
          setScore({ hit: 0, shots: 0 });
          setTick(FIRST);
          setStage("dark");
          return ["You died."];
        case "quit":
        case "disconnect":
          return ["Nice try."];
        case "connect":
          return ["This is a website."];
        case "echo":
          return [arg];
        case "bot_kick":
          return ["Kicked 9 bots. The panel stays."];
        case "clear":
          return ["\u0000clear"];
        default:
          return [`Unknown command: ${name}`];
      }
    },
    [noclip, setStage, unlock, postureCheck, startRound, changeSensitivity],
  );

  const liveSpeed = speedAt(tick);
  const tone = liveSpeed < LIMIT ? "ok" : liveSpeed >= MAX_SPEED * 0.95 ? "bad" : "warn";
  const intro = stage !== "reveal";
  const armed = planted && !reduced.current;
  const hudFade = Math.max(0, 1 - scroll * 1.8);
  const fade = (el: HTMLElement | null, value: number) => el?.style.setProperty("--fade", String(value));
  const feedList = (
    <ol className="hud-feed" aria-hidden="true">
      {feed.map((f) => (
        <li key={f.id} className={f.own ? "own" : ""}>
          <b className={f.team}>{f.who}</b>
          <Rifle />
          <em ref={(el) => el?.style.setProperty("color", f.color)}>{f.what}</em>
        </li>
      ))}
    </ol>
  );

  return (
    <div className={`insane-root stage-${stage}${chaos ? " chaos" : ""}`}>
      <canvas ref={canvasRef} className="insane-canvas" aria-hidden="true" />
      {(!webgl || lost) && <div className="insane-fallback" />}
      <div className="insane-grain" aria-hidden="true" />
      <div className="insane-scan" aria-hidden="true" />

      <div className="insane-bars" aria-hidden="true">
        <i />
        <i />
      </div>

      {flash > 0 && <div key={flash} className="insane-flash" aria-hidden="true" />}
      {boom && <div className="insane-boom" aria-hidden="true" />}

      {/* The hero layer: catches shots in the reveal. */}
      <div
        className={`insane-hero${hovered ? " is-card" : ""}`}
        onPointerDown={shoot}
        aria-hidden={intro ? undefined : "true"}
      >
        {intro && (
          <section className="intro" aria-live="polite">
            {stage === "dark" && (
              <div className="intro-step" key="dark">
                <p className="cs-eyebrow">Radio · Enemy spotted</p>
                <h1 className="intro-title">Do you hit your shots?</h1>
                <div className="accept">
                  <button className="cs-btn accept-btn" onClick={strafe} autoFocus>
                    Counter-strafe
                  </button>
                  <i className="accept-timer" aria-hidden="true" />
                </div>
                <p className="intro-hint">
                  or press <span className="cs-key">A</span> then <span className="cs-key">D</span>
                </p>
              </div>
            )}
            {stage === "strafe" && (
              <div className="intro-step strafing" key="strafe">
                <p className="cs-eyebrow">KSCERATO · Nuke · tick {SHOT_TICK + tick}</p>
                <p className={`speedo tone-${tone}`}>
                  {liveSpeed.toFixed(1)}
                  <small>u/s</small>
                </p>
                <p className="keys">
                  {KEYS.map(([k]) => (
                    <span key={k} className={`cs-key${keysAt(tick).includes(k) ? " down" : ""}`}>
                      {k}
                    </span>
                  ))}
                </p>
                <p className="intro-hint">Accurate under {LIMIT} u/s</p>
              </div>
            )}
            {stage === "stop" && (
              <div className="intro-step" key="stop">
                <p className="cs-eyebrow">
                  {speedAt(STOP_TICK).toFixed(1)} u/s · under {LIMIT}
                </p>
                <h1 className="intro-title">
                  <span className="tone-ok">Stopped</span>
                </h1>
                <div className="accept">
                  <button className="cs-btn accept-btn" onClick={fire} autoFocus>
                    Fire
                  </button>
                </div>
                <p className="intro-hint">
                  or press <span className="cs-key">Space</span>
                </p>
              </div>
            )}
            {stage === "fire" && (
              <div className="round-end ok" key="fire">
                <p className="round-end-title">Accurate</p>
                <p className="round-end-line">
                  {timingText(SHOT)} · {speedAt(0).toFixed(1)} u/s
                </p>
              </div>
            )}
          </section>
        )}

        {!intro && ROUND && game.current && (
          <RoundHud
            game={game.current}
            version={roundVersion}
            feed={feedList}
            hurt={hurt}
            paused={paused}
            verdict={verdict}
            onStart={startRound}
            onResume={captureMouse}
            onSensitivity={changeSensitivity}
            raw={rawShown}
            rawWanted={rawWanted}
            onRaw={changeRaw}
            ammo={
              <p className="hint hint-shoot" data-no-shoot>
                <span className="cs-key">R</span>Reload
                <span className={`ammo${ammo <= 5 ? " low" : ""}`}>
                  {reloading ? "Reloading" : <><b>{ammo}</b> / {MAG}</>}
                </span>
              </p>
            }
          />
        )}

        {!intro && !ROUND && (
          <div className="hud" ref={(el) => fade(el, hudFade)}>
            <div className="hud-brand">
              <b>{NAME}</b>
              <span className="hud-money">$0</span>
              <span className="hud-free">Free · CS2 and CS:GO</span>
            </div>

            <div className="scorebar" data-no-shoot>
              <div className="team ct">
                <b>{score.hit}</b>
                <span>Accurate</span>
              </div>
              <div className={`clock${armed && bomb <= 10 ? " hot" : ""}${armed ? " planted" : ""}`}>
                {armed && <Bomb />}
                <span>{reduced.current ? "1:55" : `0:${String(bomb).padStart(2, "0")}`}</span>
              </div>
              <div className="team t">
                <b>{score.shots - score.hit}</b>
                <span>Moving</span>
              </div>
            </div>

            {feedList}

            <div className="hud-center">
              <p className="cs-eyebrow">
                {NAME} · {MEANING}
              </p>
              <h1 className="hud-title">See whether your shots were accurate.</h1>
              <p className="hud-sub">
                A panel for CS2 demos, as seen in <a href={VIDEO}>{VIDEO_BY}'s video</a>. It shows if the player was
                slow enough to shoot.
              </p>
              <p className="hud-cta">
                <a className="cs-btn" href={RELEASES}>
                  Download for Windows
                </a>
                <a className="cs-btn-ghost" href={ROUND_URL}>
                  Play a round
                </a>
                <a className="cs-btn-ghost" href="#download">
                  Scroll <span aria-hidden="true">↓</span>
                </a>
              </p>
            </div>

            <p className="hint hint-shoot" data-no-shoot>
              <span className="cs-key">Mouse 1</span>
              {score.shots === 0 ? "Hold to spray. Stop the mouse first." : `${score.hit} of ${score.shots} first shots accurate`}
              <span className={`ammo${ammo <= 5 ? " low" : ""}`}>
                {reloading ? "Reloading" : <><b>{ammo}</b> / {MAG}</>}
              </span>
            </p>
          </div>
        )}
      </div>

      {holes.map((h) => (
        <div
          key={h.id}
          className={`hole ${h.accurate ? "hit" : "miss"}${h.onTv ? " on-tv" : ""}`}
          ref={(el) => {
            el?.style.setProperty("left", `${h.x}px`);
            el?.style.setProperty("top", `${h.y}px`);
          }}
          aria-hidden="true"
        >
          {!h.onTv && <i />}
          {h.label && <span>{h.accurate ? "ACCURATE" : `MOVING · ${h.speed} u/s`}</span>}
        </div>
      ))}

      <div className="corner corner-left" data-no-shoot ref={(el) => fade(el, intro ? 1 : hudFade)}>
        <button className="hint" onClick={() => setConsoleOpen(true)}>
          <span className="cs-key">`</span>Console
        </button>
        <button className="hint" onClick={toggleSound}>
          <span className="cs-key">M</span>
          {sound === "waiting" ? "Sound: waiting for a click" : sound === "on" ? "Sound on" : "Sound off"}
        </button>
      </div>

      {posture && (
        <div className="radio-line" data-no-shoot role="status">
          <p>
            <b>COPE</b> (RADIO): Posture check.
          </p>
          <button className="hint" onClick={() => setPosture(false)}>
            Dismiss
          </button>
        </div>
      )}

      {intro && (
        <button className="hint skip" onClick={skip}>
          <span className="cs-key">Esc</span>Skip
        </button>
      )}

      {chaos && <p className="chaos-banner" aria-hidden="true">RUSH B · RUSH B · RUSH B · RUSH B · RUSH B · RUSH B ·</p>}

      <Crosshair speedRef={pointerSpeed} hot={hovered !== null} keys={ROUND} centered={ROUND && aiming && !paused} />
      {consoleOpen && <Console onCommand={runCommand} onClose={() => setConsoleOpen(false)} onKey={() => audio.current?.key()} />}
    </div>
  );
}

// A rifle, side on, for the kill feed.
function Rifle() {
  return (
    <svg className="gun" viewBox="0 0 64 20" aria-hidden="true">
      <path
        d="M2 8h30l2-3h10l1 3h17v3H47l-1 2h-5l-2 6h-6l2-6h-4l-3 3h-5l1-3H9l-3 4H1l2-5z"
        fill="currentColor"
      />
    </svg>
  );
}

// The planted bomb, for the round clock.
function Bomb() {
  return (
    <svg className="bomb" viewBox="0 0 20 20" aria-hidden="true">
      <rect x="2" y="6" width="16" height="11" fill="none" stroke="currentColor" strokeWidth="2" />
      <path d="M6 6V3h8v3M6 10h3M11 10h3M6 13h8" stroke="currentColor" strokeWidth="2" fill="none" />
    </svg>
  );
}
