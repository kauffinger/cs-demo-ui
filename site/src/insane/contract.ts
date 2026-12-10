// The interfaces between the insane homepage's parts: the orchestrator (Insane.tsx), the 3D scene (scene.ts),
// the synthesized sound (audio.ts) and the sections below the fold (Sections.tsx).

/** The cinematic intro's steps, then the reveal. */
export type Stage = "dark" | "strafe" | "stop" | "fire" | "reveal";

/** A floating card in the reveal. Clicking it scrolls to the section with this id. */
export interface CardDef {
  id: "start" | "timing" | "panel" | "review" | "after" | "download";
  title: string; // 1-2 words, upper case
  line: string; // one short line under the title
  glyph: "drop" | "graph" | "panel" | "step" | "check" | "arrow";
  color: string; // hex accent
}

export const OK = "#a3e35b";
export const WARN = "#f2b33d";
export const BAD = "#ef4b3f";
export const INK = "#f2f2f2";
export const GOLD = "#ffc21a";

export const CARDS: CardDef[] = [
  { id: "download", title: "DOWNLOAD", line: "Free. Windows.", glyph: "arrow", color: GOLD },
  { id: "start", title: "START", line: "Drop a demo on it.", glyph: "drop", color: INK },
  { id: "timing", title: "TRY IT", line: "Fire earlier or later.", glyph: "graph", color: OK },
  { id: "panel", title: "THE PANEL", line: "Accurate or not.", glyph: "panel", color: OK },
  { id: "review", title: "REVIEW", line: "Every kill, every tick.", glyph: "step", color: WARN },
  { id: "after", title: "AFTER", line: "Your first-shot score.", glyph: "check", color: OK },
];

export interface SceneOptions {
  reducedMotion: boolean;
  cards: CardDef[];
  /** Called when a reveal card is clicked. */
  onCard: (id: CardDef["id"]) => void;
  /** Called when the pointer enters or leaves a card (for hover sound and cursor). */
  onHover: (id: CardDef["id"] | null) => void;
  /** Round mode (?mode=round): no cards, a first-person eye, cutouts that pop up and fire back. */
  round?: boolean;
  /** Round mode: a cutout fired at the player; `hit` if the round hit. */
  onEnemyFire?: (hit: boolean) => void;
  /** The WebGL context was lost (false) or came back (true). */
  onContext?: (ok: boolean) => void;
}

/** A monitor with a joke on it: the beige COPE set, the "?" set, the spreadsheet. */
export type Screen = "cope" | "question" | "sheet";

/** What a round hit: "break" for a fresh break, "hit" for a dead set (or the "?" answering), "baguette"; in round
 *  mode also "enemy" (a cutout, which falls) and "cover". */
export interface Shot {
  kind: "break" | "hit" | "baguette" | "enemy" | "cover";
  screen: Screen | null;
  /** A cutout hit in its CRT head. */
  head?: boolean;
}

export interface SceneHandle {
  setStage(stage: Stage): void;
  /** Pointer in normalized device coordinates, -1..1, y up. */
  setPointer(x: number, y: number): void;
  /** Speed (u/s) shown during "stop": the camera and trace react to it. */
  setSpeed(speed: number): void;
  /** Muzzle flash, camera kick and tracer. */
  fire(): void;
  /** One round of a spray at a screen point (normalized device coordinates): a small flash and kick, a tracer,
   *  and a monitor that breaks. Null for a miss. */
  shoot(x: number, y: number): Shot | null;
  /** "DATA IS SEXY" blinks on a monitor. */
  dataIsSexy(): void;
  /** The Eiffel Tower's lights sparkle for a few seconds. */
  sparkle(): void;
  /** Easter egg: everything spins and the colours go wrong. */
  setChaos(on: boolean): void;
  /** Console command: free camera that drifts with the pointer. */
  setNoclip(on: boolean): void;
  /** Round mode: the player's eye, in u on the ground plane, yaw and pitch in radians (yaw 0 faces the throne). */
  setView(x: number, z: number, yaw: number, pitch: number): void;
  /** Round mode: cutouts pop up, freeze, or all go down. */
  setRound(state: "live" | "paused" | "off"): void;
  /** Round mode: ground plans of what the player walks into, in scene units. */
  roundSolids(): { x0: number; x1: number; z0: number; z1: number }[];
  /** 0..1, how far the page has scrolled past the hero; the scene dims and sinks. */
  setScroll(progress: number): void;
  resize(width: number, height: number): void;
  dispose(): void;
}

export interface AudioEngine {
  /** Must be called from a user gesture. Resolves when sound can play. */
  unlock(): Promise<void>;
  readonly unlocked: boolean;
  setMuted(muted: boolean): void;
  readonly muted: boolean;
  /** The tab is hidden or the scene scrolled away: the context sleeps and nothing is scheduled. UI sounds still
   *  play. */
  setAway(away: boolean): void;
  /** Ambient bed per stage: wind and a low drone, tension rising through the intro, a groove in the reveal. */
  ambient(stage: Stage): void;
  /** Footsteps that slow with speed (u/s); 0 stops them. */
  steps(speed: number): void;
  gunshot(): void;
  /** A CRT shot out: glass bursting, the tube popping, a crackle. `fresh` false for a set already dead. */
  shatter(fresh: boolean): void;
  /** Big impact for a title slam. */
  slam(): void;
  /** The planted-bomb beep. */
  beep(): void;
  /** Radio squelch before a line of text. */
  radio(): void;
  hover(): void;
  click(): void;
  /** Console keystroke. */
  key(): void;
  /** Rising flash-bang ring, 0..1 intensity. */
  flashbang(): void;
  dispose(): void;
}
