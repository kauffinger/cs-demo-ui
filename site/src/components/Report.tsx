import { useEffect, useId, useRef, useState } from "react";
import type { DragEvent } from "react";
import type { Demo, FromWorker, PlayerReport, Shot, ToWorker } from "../lib/report/types";

// The panel's colours (hud_panel_model.h).
const INK = "#f2f2f2";
const WARN = "#f2b33d";
const BAD = "#ef4b3f";

// The panel's words for a bad shot (hud_panel_model.cpp).
const VERDICT: Record<string, [string, string]> = {
  moving: ["MOVING", "text-warn"],
  recovering: ["RECOVERING", "text-warn"],
  in_air: ["IN AIR", "text-bad"],
};

type State =
  | { step: "idle" }
  | { step: "reading"; name: string; done: number; total: number }
  | { step: "error"; message: string; detail: string }
  | { step: "ready"; name: string; demo: Demo; isCutShort: boolean; seconds: number };

const megabytes = (bytes: number) => `${Math.round(bytes / 1e6)} MB`;

function clock(shot: Shot, demo: Demo) {
  const seconds = Math.max(0, Math.floor((shot.tick - demo.first_tick) * demo.tick_interval));
  return `${Math.floor(seconds / 60)}:${String(seconds % 60).padStart(2, "0")}`;
}

const weaponName = (weapon: string) => weapon.replace(/^weapon_/, "").replace(/_/g, " ");

// Graph layout in CSS pixels: drawn at its real width, so its text keeps its size on a phone.
const MAX_W = 640;
const L = 34;
const R = 10;
const TOP = 12;
const BASE = 112;
const LANE_Y = 124;
const LANE_STEP = 13;
const LANE_H = 5;
const LANES: [string, (keys: number, ground: number) => boolean][] = [
  ["A", (keys) => keys >= 0 && (keys & 2) !== 0],
  ["D", (keys) => keys >= 0 && (keys & 8) !== 0],
  ["W", (keys) => keys >= 0 && (keys & 1) !== 0],
  ["S", (keys) => keys >= 0 && (keys & 4) !== 0],
  ["AIR", (_, ground) => ground === 0],
];
const AXIS_Y = LANE_Y + LANES.length * LANE_STEP + 12;
const H = AXIS_Y + 4;
const label = "font-head font-semibold text-[11px] tracking-[0.06em] fill-faint";

function ShotGraph({ shot, demo, width: W }: { shot: Shot; demo: Demo; width: number }) {
  const clip = useId().replace(/:/g, "");
  const graph = shot.graph;
  if (!graph) return null;
  const count = graph.speed.length;
  const last = graph.from + count - 1;
  const top = Math.max(260, shot.line * 1.2, ...graph.speed.map((s) => s ?? 0));
  const x = (tick: number) => L + ((tick - graph.from) / Math.max(1, last - graph.from)) * (W - L - R);
  const y = (speed: number) => BASE - (speed / top) * (BASE - TOP);
  const tickWidth = (W - L - R) / Math.max(1, last - graph.from);
  const ly = y(shot.line);

  let path = "";
  let isDrawing = false;
  graph.speed.forEach((speed, i) => {
    if (speed === null) {
      isDrawing = false;
      return;
    }
    path += `${isDrawing ? "L" : "M"}${x(graph.from + i).toFixed(1)} ${y(speed).toFixed(1)}`;
    isDrawing = true;
  });

  const lanes = LANES.map(([name, isOn], row) => {
    const bars: [number, number][] = [];
    let start = -1;
    for (let i = 0; i <= count; i++) {
      const on = i < count && isOn(graph.keys[i], graph.ground[i]);
      if (on && start < 0) start = i;
      if (!on && start >= 0) {
        bars.push([graph.from + start, graph.from + i - 1]);
        start = -1;
      }
    }
    return { name, top: LANE_Y + row * LANE_STEP, bars };
  });

  const sx = x(shot.tick);
  const sy = y(shot.speed);
  const perHalfSecond = Math.round(0.5 / demo.tick_interval);
  const marks: [number, string][] = [
    [shot.tick - 2 * perHalfSecond, "−1 s"],
    [shot.tick - perHalfSecond, "−0.5 s"],
    [shot.tick + perHalfSecond, "+0.5 s"],
  ];
  const stop = shot.until_accurate > 0 ? shot.tick + shot.until_accurate : -1;

  return (
    <svg viewBox={`0 0 ${W} ${H}`} width={W} height={H} className="mt-2 block" role="img" aria-label={`Speed around the shot: ${shot.timing || shot.verdict}`}>
      <defs>
        <clipPath id={`${clip}-under`}>
          <rect x={0} y={ly} width={W} height={BASE + 4 - ly} />
        </clipPath>
        <clipPath id={`${clip}-over`}>
          <rect x={0} y={0} width={W} height={ly} />
        </clipPath>
      </defs>
      <line x1={L} x2={W - R} y1={BASE} y2={BASE} stroke="rgba(255,255,255,0.12)" />
      <line x1={L} x2={W - R} y1={ly} y2={ly} stroke="rgba(255,255,255,0.45)" strokeDasharray="4 4" />
      <text x={L - 6} y={ly + 4} textAnchor="end" className={label}>
        {Math.round(shot.line)}
      </text>
      <path d={path} fill="none" stroke={INK} strokeWidth={1.8} strokeLinejoin="round" clipPath={`url(#${clip}-under)`} />
      <path d={path} fill="none" stroke={WARN} strokeWidth={1.8} strokeLinejoin="round" clipPath={`url(#${clip}-over)`} />
      {lanes.map(({ name, top: laneTop, bars }) => (
        <g key={name}>
          <text x={L - 6} y={laneTop + LANE_H + 1} textAnchor="end" className={label}>
            {name}
          </text>
          <line x1={L} x2={W - R} y1={laneTop + LANE_H / 2} y2={laneTop + LANE_H / 2} stroke="rgba(255,255,255,0.06)" />
          {bars.map(([a, b]) => (
            <rect key={a} x={x(a)} y={laneTop} width={Math.max(2, x(b) - x(a) + tickWidth)} height={LANE_H} fill={name === "AIR" ? BAD : "rgba(225,225,225,0.78)"} />
          ))}
        </g>
      ))}
      {marks
        .filter(([tick]) => tick >= graph.from && tick <= last)
        .map(([tick, text]) => (
          <text key={text} x={x(tick)} y={AXIS_Y} textAnchor="middle" className={label}>
            {text}
          </text>
        ))}
      <text x={sx} y={AXIS_Y} textAnchor="middle" className={`${label} fill-dim`}>
        shot
      </text>
      <line x1={sx} x2={sx} y1={TOP - 6} y2={LANE_Y + LANES.length * LANE_STEP - 4} stroke="rgba(255,255,255,0.3)" />
      {stop > 0 && stop <= last && <line x1={sx} x2={x(stop)} y1={ly} y2={ly} stroke={WARN} strokeWidth={3} />}
      <g strokeLinecap="square">
        <path d={`M${sx - 5} ${sy - 5}L${sx + 5} ${sy + 5}M${sx + 5} ${sy - 5}L${sx - 5} ${sy + 5}`} stroke="#000" strokeOpacity={0.7} strokeWidth={5} />
        <path d={`M${sx - 5} ${sy - 5}L${sx + 5} ${sy + 5}M${sx + 5} ${sy - 5}L${sx - 5} ${sy + 5}`} stroke={shot.verdict === "in_air" ? BAD : WARN} strokeWidth={2.6} />
      </g>
    </svg>
  );
}

function Player({ report, demo }: { report: PlayerReport; demo: Demo }) {
  const [duelsOnly, setDuelsOnly] = useState(false);
  const [width, setWidth] = useState(MAX_W);
  const list = useRef<HTMLOListElement>(null);
  useEffect(() => {
    const element = list.current;
    if (!element) return;
    const measure = () => setWidth(Math.min(MAX_W, Math.max(280, Math.floor(element.getBoundingClientRect().width))));
    measure();
    const observer = new ResizeObserver(measure);
    observer.observe(element);
    return () => observer.disconnect();
  }, []);
  if (report.lines.length === 0) {
    return <p className="mt-8 mb-0">No first shots of this player in the demo's match.</p>;
  }
  const bad = report.shots.filter((shot) => shot.bad === 1 && shot.in_match === 1);
  const inDuels = bad.filter((shot) => shot.in_duel === 1).length;
  const shown = duelsOnly ? bad.filter((shot) => shot.in_duel === 1) : bad;
  const { accurate, first_shots: firstShots, tagged } = report.summary;
  return (
    <>
      <p className="mt-10 mb-0 flex flex-wrap items-baseline gap-x-5 gap-y-1">
        <span className="font-head text-[clamp(56px,9vw,88px)] leading-none font-bold text-ink tabular-nums" data-report="percent">
          {report.percent}%
        </span>
        <span className="text-dim" data-report="score">
          {accurate} of {firstShots} first shots accurate{tagged > 0 ? `, ${tagged} of them tagged` : ""}
        </span>
      </p>
      <p className="mt-4 mb-0" data-report="breakdown">
        {report.breakdown}.
      </p>
      {report.practise && (
        <p className="mt-4 mb-0 border-l-2 border-warn pl-4 text-ink" data-report="practise">
          {report.practise}
        </p>
      )}

      <h2 className="mt-14 mb-2 border-t border-line pt-8 text-[24px] leading-[1.2]">Bad first shots</h2>
      <p className="m-0 text-sm text-dim">
        {bad.length} in the match. {inDuels} in duels: with a rifle or the Deagle, in the 2 s before a kill or a death.{" "}
        <label className="cursor-pointer whitespace-nowrap text-text">
          <input type="checkbox" checked={duelsOnly} onChange={(e) => setDuelsOnly(e.target.checked)} className="mr-1.5 align-[-1px] accent-[#f2f2f2]" />
          Duels only
        </label>
      </p>
      <ol ref={list} className="m-0 list-none p-0">
        {shown.map((shot) => {
          const [word, tone] = VERDICT[shot.verdict] ?? [shot.verdict, "text-dim"];
          return (
            <li key={shot.tick} className="border-b border-line py-5" data-report="shot" data-tick={shot.tick}>
              <p className="m-0 flex flex-wrap items-baseline gap-x-4 gap-y-1 tabular-nums">
                <span className={`font-head font-bold tracking-[0.12em] ${tone}`} data-report="verdict">
                  {word}
                </span>
                <span className="text-ink" data-report="timing">
                  {shot.timing}
                </span>
                <span className="text-sm text-dim">
                  {clock(shot, demo)} · tick {shot.tick} · <span className="uppercase">{weaponName(shot.weapon)}</span> · {Math.round(shot.speed)} u/s, limit{" "}
                  {Math.round(shot.line)}
                  {shot.in_duel === 1 ? " · duel" : ""}
                </span>
              </p>
              <ShotGraph shot={shot} demo={demo} width={width} />
            </li>
          );
        })}
      </ol>
    </>
  );
}

export default function Report() {
  const [state, setState] = useState<State>({ step: "idle" });
  const [player, setPlayer] = useState(-1);
  const [report, setReport] = useState<PlayerReport | null>(null);
  const [steamId, setSteamId] = useState("");
  const [isOver, setIsOver] = useState(false);
  const worker = useRef<Worker | null>(null);
  const name = useRef("");
  const input = useRef<HTMLInputElement>(null);

  const send = (message: ToWorker) => worker.current?.postMessage(message);
  const choose = (index: number) => {
    setPlayer(index);
    setReport(null);
    if (index >= 0) send({ type: "player", index });
  };

  useEffect(() => {
    const made = new Worker(new URL("../lib/report/worker.ts", import.meta.url), { type: "module" });
    worker.current = made;
    made.onmessage = (event: MessageEvent<FromWorker>) => {
      const message = event.data;
      if (message.type === "progress") {
        setState({ step: "reading", name: name.current, done: message.done, total: message.total });
      } else if (message.type === "error") {
        setState({ step: "error", message: message.message, detail: message.detail });
      } else if (message.type === "demo") {
        setState({ step: "ready", name: name.current, demo: message.demo, isCutShort: message.isCutShort, seconds: message.seconds });
        setPlayer(message.demo.most_first_shots);
        setReport(null);
        if (message.demo.most_first_shots >= 0) made.postMessage({ type: "player", index: message.demo.most_first_shots } satisfies ToWorker);
      } else if (message.type === "player") {
        setReport(message.report);
      }
    };
    made.onerror = () => setState({ step: "error", message: "The reader stopped. Reload the page and try again.", detail: "" });
    return () => made.terminate();
  }, []);

  const read = (file: File | undefined) => {
    if (!file) return;
    name.current = file.name;
    setSteamId("");
    setState({ step: "reading", name: file.name, done: 0, total: file.size });
    send({ type: "file", file });
  };

  const onDrop = (event: DragEvent) => {
    event.preventDefault();
    setIsOver(false);
    read(event.dataTransfer.files[0]);
  };

  const isReading = state.step === "reading";
  const demo = state.step === "ready" ? state.demo : null;
  const bySteamId = demo && steamId.trim() ? demo.players.findIndex((p) => p.steamid === steamId.trim()) : -1;

  return (
    <div>
      <div
        onDragOver={(event) => {
          event.preventDefault();
          setIsOver(true);
        }}
        onDragLeave={() => setIsOver(false)}
        onDrop={onDrop}
        className={`border-y py-8 ${isOver ? "border-ink" : "border-line"}`}
      >
        <p className="m-0 text-ink">
          Drop a CS2 demo here, or{" "}
          <button
            type="button"
            disabled={isReading}
            onClick={() => input.current?.click()}
            className="cursor-pointer border-0 border-b border-faint bg-transparent p-0 pb-[3px] font-semibold text-ink hover:border-ink disabled:cursor-default disabled:text-dim"
          >
            choose a file
          </button>
          .
        </p>
        <p className="mt-2 mb-0 text-sm text-dim">
          The demo is read in this browser tab. Nothing is uploaded.
        </p>
        <input
          ref={input}
          type="file"
          accept=".dem"
          className="hidden"
          data-report="file"
          onChange={(event) => {
            read(event.target.files?.[0]);
            event.target.value = "";
          }}
        />
      </div>

      <div aria-live="polite">
        {state.step === "reading" && (
          <div className="mt-8" data-report="reading">
            <p className="m-0 tabular-nums">
              Reading {state.name}: {megabytes(state.done)} of {megabytes(state.total)}
            </p>
            <div className="mt-3 h-[3px] bg-line">
              <div className="h-full bg-ink" style={{ width: `${state.total > 0 ? (100 * state.done) / state.total : 0}%` }} />
            </div>
          </div>
        )}

        {state.step === "error" && (
          <div className="mt-8" data-report="error">
            <p className="m-0 text-ink">{state.message}</p>
            {state.detail && <p className="mt-2 mb-0 text-sm break-words text-faint">{state.detail}</p>}
          </div>
        )}
      </div>

      {state.step === "ready" && demo && (
        <section className="mt-8" data-report="ready">
          <p className="m-0 text-sm text-dim tabular-nums" data-report="read">
            {state.name} · {demo.map} · read in {state.seconds.toFixed(1)} s
          </p>
          {state.isCutShort && <p className="mt-2 mb-0 text-sm text-dim">The demo ends abruptly. This covers what's in it.</p>}
          {!demo.shot_records && (
            <p className="mt-2 mb-0 text-sm text-dim">This demo holds no shot records, so each shot is judged by the player's speed.</p>
          )}
          {demo.most_first_shots < 0 ? (
            <p className="mt-6 mb-0 text-ink" data-report="empty">
              No first shots found in this demo's match. Demos recorded before 28 July 2025 don't hold the players' speeds.
            </p>
          ) : (
            <>
              <p className="mt-6 mb-0 flex flex-wrap items-baseline gap-x-6 gap-y-3">
                <label>
                  <span className="mr-3 text-dim">Player</span>
                  <select
                    value={player}
                    onChange={(event) => {
                      setSteamId("");
                      choose(Number(event.target.value));
                    }}
                    data-report="player"
                    className="border-0 border-b border-faint bg-bg py-1 pr-2 font-semibold text-ink"
                  >
                    {demo.players.map((p, index) => (
                      <option key={index} value={index}>
                        {p.name || p.steamid} ({Math.max(0, p.first_shots)})
                      </option>
                    ))}
                  </select>
                </label>
                <label>
                  <span className="mr-3 text-dim">or SteamID64</span>
                  <input
                    value={steamId}
                    inputMode="numeric"
                    placeholder="7656…"
                    onChange={(event) => {
                      const value = event.target.value;
                      setSteamId(value);
                      const found = demo.players.findIndex((p) => p.steamid === value.trim());
                      if (found >= 0 && found !== player) choose(found);
                    }}
                    className="w-[13em] border-0 border-b border-faint bg-transparent py-1 text-ink tabular-nums placeholder:text-faint"
                  />
                </label>
                {steamId.trim() && bySteamId < 0 && <span className="text-sm text-dim">Not in this demo.</span>}
              </p>
              {report && <Player key={player} report={report} demo={demo} />}
            </>
          )}
        </section>
      )}
    </div>
  );
}
