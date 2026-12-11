// What rules.wasm returns (tools/webreport/report.cpp) and what the page and its worker say to each other.

export interface DemoPlayer {
  steamid: string;
  controller: number;
  name: string;
  first_shots: number;
}

export interface Demo {
  version: number;
  map: string;
  first_tick: number;
  last_tick: number;
  tick_interval: number;
  shot_records: boolean;
  players: DemoPlayer[];
  most_first_shots: number;
}

export interface Graph {
  from: number;
  speed: (number | null)[];
  ground: number[];
  keys: number[];
}

export interface Shot {
  tick: number;
  weapon: string;
  // 0 and "" when the kills don't prove them.
  round: number;
  round_clock: string;
  in_match: number;
  verdict: "accurate" | "moving" | "in_air" | "unknown" | "borderline" | "recovering";
  until_accurate: number;
  in_duel: number;
  bad: number;
  speed: number;
  line: number;
  timing: string;
  graph?: Graph | null;
}

export interface PlayerReport {
  summary: { first_shots: number; accurate: number; tagged: number };
  percent: number;
  lines: string[];
  breakdown: string;
  practise: string;
  shots: Shot[];
}

export type ToWorker = { type: "file"; file: File } | { type: "player"; index: number } | { type: "all" };

export type FromWorker =
  | { type: "progress"; done: number; total: number }
  | { type: "demo"; demo: Demo; isCutShort: boolean; seconds: number; historyBytes: number }
  | { type: "player"; index: number; report: PlayerReport | null }
  | { type: "all"; text: string }
  | { type: "error"; message: string; detail: string };
