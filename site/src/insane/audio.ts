// Synthesized sound for the insane homepage: Web Audio only, no files, no network.
// Graph: one-shots and beds -> master gain -> compressor -> speakers. Beds go through an ambient bus that big hits duck,
// and gunshots and impacts also feed a small two-tap echo so they bounce off walls.

import type { AudioEngine, Stage } from "./contract";

type LayerName = "wind" | "drone" | "tension" | "ring" | "groove";
const LAYERS: LayerName[] = ["wind", "drone", "tension", "ring", "groove"];

/** Bed levels per stage (0..1, scaled by LEVEL). */
const MIX: Record<Stage, Partial<Record<LayerName, number>>> = {
  dark: { wind: 1, drone: 1 },
  strafe: { wind: 0.8, drone: 1, tension: 1 },
  stop: { wind: 0.05, ring: 1 },
  fire: { wind: 0.25 },
  reveal: { wind: 0.45, groove: 1 },
};
const LEVEL: Record<LayerName, number> = { wind: 1, drone: 1, tension: 1, ring: 1, groove: 0.8 };

const MASTER = 0.7;
const CROSSFADE = 1.5;
const CUT = 0.25; // "stop" cuts rather than fades: the silence before the shot
const BPM = 128;
const STEP = 60 / BPM / 4; // sixteenth note

// A minor, i - VI - III - VII. Bass roots and choir voicings per bar.
const BASS_ROOTS = [55, 43.65, 65.41, 49];
const CHORDS = [
  [220, 261.63, 329.63],
  [174.61, 220, 261.63],
  [164.81, 196, 261.63],
  [196, 246.94, 293.66],
];
// Semitones above the bar's root per sixteenth; null leaves room for the kick.
const BASS_PATTERN: (number | null)[] = [null, 0, 12, 0, null, 7, 12, 0, null, 0, 12, 7, null, 12, 7, 0];

export interface AudioOptions {
  /** Context factory, for offline rendering in tests. Defaults to a new AudioContext. */
  context?: () => BaseAudioContext;
  /** How far ahead the scheduler books rhythmic events, in seconds. */
  lookahead?: number;
}

interface Layer {
  out: GainNode;
  sources: AudioScheduledSourceNode[];
  /** Books the layer's events up to `until`; events before `from` are passed over, not played. */
  schedule?: (until: number, from: number) => void;
  stopping: boolean;
}

function softClipCurve(drive: number): Float32Array<ArrayBuffer> {
  const n = 1024;
  const curve = new Float32Array(n);
  const norm = Math.tanh(drive);
  for (let i = 0; i < n; i++) {
    const x = (i / (n - 1)) * 2 - 1;
    curve[i] = Math.tanh(x * drive) / norm;
  }
  return curve;
}

function rand(lo: number, hi: number): number {
  return lo + Math.random() * (hi - lo);
}

/** Every sound, built on any BaseAudioContext so it can render offline. */
class Voices {
  private readonly noiseBuf: AudioBuffer;
  private readonly grit: Float32Array<ArrayBuffer> = softClipCurve(3);

  constructor(
    readonly ctx: BaseAudioContext,
    private readonly master: AudioNode,
    private readonly amb: GainNode,
    private readonly echo: AudioNode,
  ) {
    const len = Math.floor(ctx.sampleRate * 3);
    this.noiseBuf = ctx.createBuffer(1, len, ctx.sampleRate);
    const data = this.noiseBuf.getChannelData(0);
    for (let i = 0; i < len; i++) data[i] = Math.random() * 2 - 1;
  }

  // ---- building blocks

  osc(type: OscillatorType, freq: number, detune = 0): OscillatorNode {
    const o = this.ctx.createOscillator();
    o.type = type;
    o.frequency.value = freq;
    o.detune.value = detune;
    return o;
  }

  gain(v: number): GainNode {
    const g = this.ctx.createGain();
    g.gain.value = v;
    return g;
  }

  filter(type: BiquadFilterType, freq: number, q = 0.7): BiquadFilterNode {
    const f = this.ctx.createBiquadFilter();
    f.type = type;
    f.frequency.value = freq;
    f.Q.value = q;
    return f;
  }

  pan(v: number): StereoPannerNode {
    const p = this.ctx.createStereoPanner();
    p.pan.value = v;
    return p;
  }

  shaper(curve: Float32Array<ArrayBuffer> = this.grit): WaveShaperNode {
    const s = this.ctx.createWaveShaper();
    s.curve = curve;
    s.oversample = "2x";
    return s;
  }

  noise(): AudioBufferSourceNode {
    const s = this.ctx.createBufferSource();
    s.buffer = this.noiseBuf;
    s.loop = true;
    return s;
  }

  chain(...nodes: AudioNode[]): AudioNode {
    for (let i = 0; i < nodes.length - 1; i++) nodes[i].connect(nodes[i + 1]);
    return nodes[nodes.length - 1];
  }

  /** Attack to peak, exponential decay to silence. */
  env(p: AudioParam, t: number, peak: number, attack: number, decay: number): void {
    p.setValueAtTime(0, t);
    p.linearRampToValueAtTime(peak, t + attack);
    p.exponentialRampToValueAtTime(0.0001, t + attack + decay);
    p.setValueAtTime(0, t + attack + decay + 0.001);
  }

  /** Start sources at t, stop them at end, and free the nodes once done. */
  play(sources: AudioScheduledSourceNode[], nodes: AudioNode[], t: number, end: number): void {
    for (const s of sources) {
      if (s instanceof AudioBufferSourceNode) s.start(t, rand(0, 2.5));
      else s.start(t);
      s.stop(end);
    }
    const last = sources[sources.length - 1];
    last.onended = () => {
      for (const n of [...sources, ...nodes]) n.disconnect();
    };
  }

  /** Pull the beds down for a hit, then let them back up. */
  duck(t: number, depth: number, hold: number, recover: number): void {
    const g = this.amb.gain;
    g.cancelScheduledValues(t);
    g.setValueAtTime(g.value, t);
    g.linearRampToValueAtTime(depth, t + 0.02);
    g.setTargetAtTime(1, t + hold, recover / 3);
  }

  /** Percussive sine that drops in pitch: kicks, thumps, bodies. */
  thump(t: number, dest: AudioNode, from: number, to: number, drop: number, peak: number, decay: number): void {
    const o = this.osc("sine", from);
    o.frequency.setValueAtTime(from, t);
    o.frequency.exponentialRampToValueAtTime(to, t + drop);
    const g = this.gain(0);
    this.env(g.gain, t, peak, 0.002, decay);
    this.chain(o, g, dest);
    this.play([o], [g], t, t + decay + 0.05);
  }

  /** Filtered noise burst. */
  burst(t: number, dest: AudioNode, filters: BiquadFilterNode[], peak: number, attack: number, decay: number): void {
    const n = this.noise();
    const g = this.gain(0);
    this.env(g.gain, t, peak, attack, decay);
    this.chain(n, ...filters, g, dest);
    this.play([n], [...filters, g], t, t + attack + decay + 0.05);
  }

  /** Pure blip with a flat top. */
  blip(t: number, dest: AudioNode, type: OscillatorType, freq: number, peak: number, len: number): void {
    const o = this.osc(type, freq);
    const g = this.gain(0);
    g.gain.setValueAtTime(0, t);
    g.gain.linearRampToValueAtTime(peak, t + 0.002);
    g.gain.setValueAtTime(peak, t + len);
    g.gain.linearRampToValueAtTime(0, t + len + 0.012);
    this.chain(o, g, dest);
    this.play([o], [g], t, t + len + 0.03);
  }

  // ---- one-shots

  /** `rapid` for a round of a spray: quieter, with a shorter tail, so the rounds don't pile up. */
  gunshot(t: number, rapid = false): void {
    const out = this.gain(rapid ? 0.45 : 0.9);
    out.connect(this.master);
    const send = this.gain(0.5);
    out.connect(send).connect(this.echo);
    // Transient click.
    this.burst(t, out, [this.filter("highpass", 2500)], 0.8, 0.0005, 0.012);
    // Crack: distorted noise, lowpass sweeping shut.
    const n = this.noise();
    const lp = this.filter("lowpass", 11000, 0.9);
    lp.frequency.setValueAtTime(11000, t);
    lp.frequency.exponentialRampToValueAtTime(450, t + 0.17);
    const sh = this.shaper();
    const g = this.gain(0);
    this.env(g.gain, t, 0.9, 0.001, 0.17);
    this.chain(n, sh, lp, g, out);
    this.play([n], [sh, lp, g], t, t + 0.25);
    // Body and punch.
    this.thump(t, out, 125, 52, 0.11, 1, 0.24);
    this.thump(t, out, 320, 95, 0.05, 0.3, 0.06);
    // Tail: the room answering, a wide decaying wash.
    for (const side of [-0.6, 0.6]) {
      const tn = this.noise();
      const bp = this.filter("bandpass", side < 0 ? 650 : 900, 0.6);
      const tl = this.filter("lowpass", 2600);
      const tg = this.gain(0);
      tg.gain.setValueAtTime(0, t);
      tg.gain.linearRampToValueAtTime(rapid ? 0.1 : 0.18, t + 0.035);
      tg.gain.exponentialRampToValueAtTime(0.0005, t + (rapid ? 0.7 : 1.5));
      const p = this.pan(side);
      this.chain(tn, bp, tl, tg, p, out);
      this.play([tn], [bp, tl, tg, p], t, t + 1.55);
    }
    if (!rapid) this.duck(t, 0.35, 0.25, 1.2);
    else this.duck(t, 0.6, 0.05, 0.5);
    setTimeoutFree(out, send, 3);
  }

  /** A CRT shot out: the glass bursts, the tube pops, fragments tinkle down, the electronics crackle. */
  shatter(t: number, fresh: boolean): void {
    const out = this.gain(fresh ? 0.75 : 0.45);
    out.connect(this.master);
    const send = this.gain(0.35);
    out.connect(send).connect(this.echo);
    if (fresh) {
      // The crash of the face plate.
      this.burst(t, out, [this.filter("highpass", 2800), this.filter("peaking", 5200, 1.2)], 0.55, 0.001, 0.32);
      // The tube's vacuum letting go: a thud with a hollow whump.
      this.thump(t, out, 420, 70, 0.09, 0.7, 0.22);
      const w = this.noise();
      const lp = this.filter("lowpass", 1400, 1.4);
      lp.frequency.setValueAtTime(1400, t);
      lp.frequency.exponentialRampToValueAtTime(180, t + 0.25);
      const wg = this.gain(0);
      this.env(wg.gain, t, 0.5, 0.004, 0.25);
      this.chain(w, lp, wg, out);
      this.play([w], [lp, wg], t, t + 0.3);
    } else {
      // A dead set: a hard tink off the case.
      this.thump(t, out, 2400, 1700, 0.04, 0.35, 0.16);
    }
    // Fragments: short high pings scattered across the stereo field, falling off.
    const bits = fresh ? 16 : 4;
    for (let i = 0; i < bits; i++) {
      const at = t + 0.02 + Math.pow(Math.random(), 1.6) * (fresh ? 0.9 : 0.3);
      const o = this.osc("sine", rand(2600, 7400));
      const g = this.gain(0);
      const peak = rand(0.04, 0.12) * (1 - (at - t) * 0.7);
      this.env(g.gain, at, Math.max(0.01, peak), 0.001, rand(0.03, 0.09));
      const p = this.pan(rand(-0.8, 0.8));
      this.chain(o, g, p, out);
      this.play([o], [g, p], at, at + 0.12);
    }
    // Electrical crackle.
    const clicks = fresh ? 10 : 4;
    for (let i = 0; i < clicks; i++) {
      const at = t + 0.03 + Math.random() * (fresh ? 0.6 : 0.25);
      this.burst(at, out, [this.filter("bandpass", rand(1200, 3200), 2)], rand(0.15, 0.35), 0.0005, rand(0.004, 0.012));
    }
    if (fresh) this.duck(t, 0.6, 0.15, 0.8);
    setTimeoutFree(out, send, 2);
  }

  slam(t: number): void {
    const out = this.gain(0.5);
    out.connect(this.master);
    const send = this.gain(0.35);
    out.connect(send).connect(this.echo);
    // Sub drop and a harmonic so laptops hear it.
    this.thump(t, out, 82, 30, 1.4, 1, 2.2);
    this.thump(t, out, 165, 58, 0.9, 0.22, 0.9);
    // Crash: noise through a closing lowpass, stereo.
    for (const side of [-0.4, 0.4]) {
      const lp = this.filter("lowpass", 7000, 0.8);
      lp.frequency.setValueAtTime(7000, t);
      lp.frequency.exponentialRampToValueAtTime(220, t + 1.7);
      const p = this.pan(side);
      this.burst(t, p, [lp], 0.38, 0.003, 1.9);
      p.connect(out);
    }
    this.burst(t, out, [this.filter("highpass", 5500)], 0.1, 0.002, 1.1);
    // Metallic shimmer that swells and cuts off, like a reversed cymbal.
    const sb = this.gain(0);
    sb.gain.setValueAtTime(0.0001, t);
    sb.gain.exponentialRampToValueAtTime(1, t + 0.95);
    sb.gain.linearRampToValueAtTime(0, t + 1.02);
    const sp = this.pan(0);
    this.chain(sb, sp, out);
    sp.connect(this.echo);
    const partials = [523.3, 791.1, 1061.2, 1337.4, 1752.6, 2391.8, 3127.5];
    const parts: AudioScheduledSourceNode[] = [];
    partials.forEach((f, i) => {
      const o = this.osc(i % 2 ? "triangle" : "sine", f);
      o.frequency.setValueAtTime(f * 0.985, t);
      o.frequency.linearRampToValueAtTime(f, t + 1);
      const g = this.gain(0.05 / (1 + i * 0.35));
      this.chain(o, g, sb);
      parts.push(o);
      o.onended = () => g.disconnect();
    });
    const air = this.noise();
    const ah = this.filter("highpass", 6000);
    const ag = this.gain(0.06);
    this.chain(air, ah, ag, sb);
    parts.push(air);
    this.play(parts, [ah, ag, sb, sp], t, t + 1.05);
    this.duck(t, 0.2, 0.6, 2.5);
    setTimeoutFree(out, send, 4);
  }

  // Near the threshold of hearing on purpose: you can make it out, it doesn't nag.
  beep(t: number): void {
    const out = this.gain(0.25);
    out.connect(this.master);
    const lp = this.filter("lowpass", 3600);
    lp.connect(out);
    this.blip(t, lp, "square", 2600, 0.012, 0.09);
    this.blip(t, out, "sine", 2600, 0.06, 0.09);
    setTimeoutFree(out, lp, 0.5);
  }

  radio(t: number): void {
    const out = this.gain(1);
    out.connect(this.master);
    this.burst(t, out, [this.filter("highpass", 3000)], 0.22, 0.0005, 0.006);
    this.blip(t + 0.004, out, "sine", 1480, 0.05, 0.05);
    // Squelch: band-limited, slightly crushed noise with a fast flutter.
    const t0 = t + 0.06;
    const len = 0.22;
    const n = this.noise();
    const hp = this.filter("highpass", 1000);
    const lp = this.filter("lowpass", 3000);
    const bp = this.filter("bandpass", 1800, 0.8);
    const sh = this.shaper();
    const g = this.gain(0);
    g.gain.setValueAtTime(0, t0);
    g.gain.linearRampToValueAtTime(0.09, t0 + 0.006);
    g.gain.setValueAtTime(0.09, t0 + len);
    g.gain.linearRampToValueAtTime(0, t0 + len + 0.015);
    const flutter = this.osc("square", 31);
    const fg = this.gain(0.025);
    flutter.connect(fg).connect(g.gain);
    this.chain(n, hp, bp, sh, lp, g, out);
    this.play([flutter, n], [hp, lp, bp, sh, g, fg], t0, t0 + len + 0.03);
    this.burst(t0 + len + 0.01, out, [this.filter("highpass", 2500)], 0.15, 0.0005, 0.005);
    setTimeoutFree(out, null, 0.6);
  }

  hover(t: number): void {
    const g = this.gain(1);
    g.connect(this.master);
    this.thump(t, g, 3400, 2600, 0.02, 0.1, 0.018);
    setTimeoutFree(g, null, 0.2);
  }

  click(t: number): void {
    const out = this.gain(1.4);
    out.connect(this.master);
    this.burst(t, out, [this.filter("bandpass", 4000, 2)], 0.08, 0.0005, 0.008);
    this.thump(t, out, 1800, 1500, 0.03, 0.07, 0.04);
    this.thump(t + 0.045, out, 1200, 1000, 0.03, 0.06, 0.05);
    setTimeoutFree(out, null, 0.3);
  }

  key(t: number): void {
    const p = this.pan(rand(-0.2, 0.2));
    p.connect(this.master);
    const out = this.gain(2);
    const k = rand(0.88, 1.12);
    out.connect(p);
    this.burst(t, out, [this.filter("bandpass", 3000 * k, 3)], 0.22, 0.0008, 0.022);
    this.thump(t, out, 170 * k, 110 * k, 0.025, 0.07, 0.03);
    setTimeoutFree(p, out, 0.2);
  }

  flashbang(t: number): void {
    const out = this.gain(1);
    out.connect(this.master);
    // The whine: two close sines beating, rising, then a long fade.
    for (const off of [0, 13]) {
      const o = this.osc("sine", 1800 + off);
      o.frequency.setValueAtTime(1800 + off, t);
      o.frequency.exponentialRampToValueAtTime(3600 + off, t + 0.5);
      o.frequency.linearRampToValueAtTime(3450 + off, t + 4);
      const g = this.gain(0);
      g.gain.setValueAtTime(0, t);
      g.gain.linearRampToValueAtTime(0.03, t + 0.5);
      g.gain.exponentialRampToValueAtTime(0.0003, t + 4);
      this.chain(o, g, out);
      this.play([o], [g], t, t + 4.05);
    }
    // Whoosh.
    const bp = this.filter("bandpass", 400, 0.8);
    bp.frequency.setValueAtTime(400, t);
    bp.frequency.exponentialRampToValueAtTime(5000, t + 0.35);
    bp.frequency.exponentialRampToValueAtTime(900, t + 1.6);
    this.burst(t, out, [bp], 0.4, 0.3, 1.4);
    this.duck(t, 0.12, 1.5, 2.5);
    setTimeoutFree(out, null, 4.5);
  }

  footstep(t: number, vol: number, left: boolean): void {
    const p = this.pan(left ? -0.12 : 0.12);
    p.connect(this.master);
    const k = (left ? 1 : 1.08) * rand(0.96, 1.04);
    this.thump(t, p, 92 * k, 55, 0.05, 0.32 * vol, 0.07);
    this.burst(t, p, [this.filter("bandpass", 900 * k, 1.1), this.filter("lowpass", 3500)], 0.3 * vol, 0.003, 0.06);
    this.burst(t + 0.008, p, [this.filter("highpass", 4000)], 0.05 * vol, 0.001, 0.03);
    setTimeoutFree(p, null, 0.3);
  }

  tinnitus(t: number): void {
    const o = this.osc("sine", 4000);
    const g = this.gain(0);
    g.gain.setValueAtTime(0, t);
    g.gain.linearRampToValueAtTime(0.028, t + 0.25);
    g.gain.exponentialRampToValueAtTime(0.0003, t + 3.2);
    this.chain(o, g, this.master);
    this.play([o], [g], t, t + 3.25);
  }

  // ---- beds: each returns a layer whose out starts silent

  layer(name: LayerName, t: number): Layer {
    switch (name) {
      case "wind":
        return this.wind();
      case "drone":
        return this.drone();
      case "tension":
        return this.tension(t);
      case "ring":
        return this.ring();
      case "groove":
        return this.groove(t);
    }
  }

  private lfo(freq: number, amount: number, target: AudioParam, sources: AudioScheduledSourceNode[]): void {
    const o = this.osc("sine", freq);
    const g = this.gain(amount);
    o.connect(g).connect(target);
    sources.push(o);
  }

  private bed(sources: AudioScheduledSourceNode[], out: GainNode, schedule?: Layer["schedule"]): Layer {
    out.connect(this.amb);
    const t = this.ctx.currentTime;
    for (const s of sources) {
      if (s instanceof AudioBufferSourceNode) s.start(t, rand(0, 2.5));
      else s.start(t);
    }
    return { out, sources, schedule, stopping: false };
  }

  private wind(): Layer {
    const out = this.gain(0);
    const src: AudioScheduledSourceNode[] = [];
    const n = this.noise();
    src.push(n);
    const bp = this.filter("bandpass", 420, 0.9);
    const lp = this.filter("lowpass", 2200);
    const gust = this.gain(0.45);
    const p = this.pan(0);
    this.lfo(0.071, 260, bp.frequency, src);
    this.lfo(0.113, 0.25, gust.gain, src);
    this.lfo(0.037, 0.45, p.pan, src);
    this.chain(n, bp, lp, gust, p, out);
    // A thin whistle riding the gusts.
    const wbp = this.filter("bandpass", 1300, 7);
    const wg = this.gain(0.1);
    this.lfo(0.053, 380, wbp.frequency, src);
    this.chain(n, wbp, wg, p);
    return this.bed(src, out);
  }

  private drone(): Layer {
    const out = this.gain(0);
    const lp = this.filter("lowpass", 140);
    lp.connect(out);
    const src: AudioScheduledSourceNode[] = [];
    for (const [f, v] of [
      [41, 0.055],
      [41.6, 0.055],
      [82.3, 0.025],
      [61.6, 0.012],
    ] as const) {
      const o = this.osc("sine", f);
      const g = this.gain(v);
      this.chain(o, g, lp);
      src.push(o);
    }
    return this.bed(src, out);
  }

  private tension(t: number): Layer {
    const out = this.gain(0);
    const src: AudioScheduledSourceNode[] = [];
    const lp = this.filter("lowpass", 180, 3);
    lp.frequency.setValueAtTime(180, t);
    lp.frequency.exponentialRampToValueAtTime(2600, t + 24);
    const swell = this.gain(0.4);
    swell.gain.setValueAtTime(0.4, t);
    swell.gain.linearRampToValueAtTime(1, t + 16);
    this.chain(lp, swell, out);
    for (const f of [110, 164.81, 220, 261.63]) {
      for (const d of [-9, 9]) {
        const o = this.osc("sawtooth", f, d);
        o.detune.setValueAtTime(d, t);
        o.detune.linearRampToValueAtTime(d + 100, t + 24); // creeps up a semitone
        const g = this.gain(0.022);
        this.chain(o, g, lp);
        src.push(o);
      }
    }
    // Heartbeat: lub-dub, a little faster as the tension builds.
    const hb = this.filter("lowpass", 220);
    hb.connect(out);
    const start = t + 0.4;
    let next = start;
    const layer = this.bed(src, out, (until, from) => {
      while (next < until && !layer.stopping) {
        if (next >= from) {
          this.thump(next, hb, 68, 42, 0.08, 0.3, 0.16);
          this.thump(next + 0.17, hb, 62, 40, 0.08, 0.19, 0.18);
        }
        next += Math.max(0.62, 0.85 - (next - start) * 0.012);
      }
    });
    return layer;
  }

  private ring(): Layer {
    const out = this.gain(0);
    const src: AudioScheduledSourceNode[] = [];
    for (const f of [5300, 5337]) {
      const o = this.osc("sine", f);
      const g = this.gain(0.006);
      this.chain(o, g, out);
      src.push(o);
    }
    return this.bed(src, out);
  }

  private groove(t: number): Layer {
    const out = this.gain(0);
    const src: AudioScheduledSourceNode[] = [];
    // Everything but the kick and hats pumps against the kick.
    const pump = this.gain(1);
    pump.connect(out);

    // Choir pad: stacked detuned saws through vowel formants.
    const padIn = this.gain(1);
    const padOut = this.gain(0.55);
    this.lfo(0.08, 0.12, padOut.gain, src);
    for (const [f, q, v] of [
      [650, 7, 1],
      [1080, 8, 0.55],
      [2650, 9, 0.22],
    ] as const) {
      const bp = this.filter("bandpass", f, q);
      const g = this.gain(v * 2.2);
      this.chain(padIn, bp, g, padOut);
    }
    const body = this.filter("lowpass", 700);
    const bg = this.gain(0.2);
    this.chain(padIn, body, bg, padOut);
    padOut.connect(pump);
    const vibrato = this.gain(7);
    const vib = this.osc("sine", 4.7);
    vib.connect(vibrato);
    src.push(vib);
    const padOsc: OscillatorNode[][] = CHORDS[0].map((f) =>
      [-13, 0, 11].map((d) => {
        const o = this.osc("sawtooth", f, d + rand(-3, 3));
        vibrato.connect(o.detune);
        const g = this.gain(0.022);
        this.chain(o, g, padIn);
        src.push(o);
        return o;
      }),
    );

    // Bass: gritty saws, shared drive.
    const bassBus = this.gain(1);
    const drive = this.shaper();
    const bassOut = this.gain(0.5);
    this.chain(bassBus, drive, bassOut, pump);

    // Hats and claps, slightly to the side.
    const hatPan = this.pan(0.18);
    hatPan.connect(out);
    const clap = this.gain(1);
    clap.connect(out);
    const clapSend = this.gain(0.15);
    this.chain(clap, clapSend, this.echo);

    let step = 0;
    let next = t + 0.1;
    const layer = this.bed(src, out, (until, from) => {
      while (next < until && !layer.stopping) {
        const s = step % 16;
        const bar = Math.floor(step / 16) % CHORDS.length;
        const at = next;
        if (s === 0) {
          CHORDS[bar].forEach((f, i) => {
            for (const o of padOsc[i]) o.frequency.setTargetAtTime(f, Math.max(at, from), 0.04);
          });
        }
        if (at >= from) {
          if (s % 4 === 0) {
            this.thump(at, out, 160, 46, 0.09, 0.75, 0.32);
            this.burst(at, out, [this.filter("highpass", 2000)], 0.1, 0.0005, 0.006);
            pump.gain.setValueAtTime(0.4, at);
            pump.gain.setTargetAtTime(1, at + 0.01, 0.08);
          }
          if (s % 4 === 2) this.burst(at, hatPan, [this.filter("highpass", 7500)], 0.13, 0.001, s === 14 ? 0.14 : 0.045);
          else if (s % 2 === 1) this.burst(at, hatPan, [this.filter("highpass", 9000)], 0.035, 0.001, 0.025);
          if (s === 4 || s === 12) this.burst(at, clap, [this.filter("bandpass", 1500, 1.2)], 0.2, 0.002, 0.14);
          const semi = BASS_PATTERN[s];
          if (semi !== null) this.bassNote(at, BASS_ROOTS[bar] * 2 ** (semi / 12), bassBus);
        }
        next += STEP;
        step++;
      }
    });
    return layer;
  }

  private bassNote(t: number, f: number, dest: AudioNode): void {
    const a = this.osc("sawtooth", f, -8);
    const b = this.osc("sawtooth", f, 8);
    const lp = this.filter("lowpass", 1800, 6);
    lp.frequency.setValueAtTime(1800, t);
    lp.frequency.exponentialRampToValueAtTime(240, t + 0.1);
    const g = this.gain(0);
    this.env(g.gain, t, 0.3, 0.004, 0.1);
    a.connect(lp);
    b.connect(lp);
    this.chain(lp, g, dest);
    this.play([a, b], [lp, g], t, t + 0.12);
  }
}

/** Disconnect a one-shot's output nodes once its sounds are surely done. */
function setTimeoutFree(a: AudioNode, b: AudioNode | null, seconds: number): void {
  setTimeout(
    () => {
      a.disconnect();
      b?.disconnect();
    },
    seconds * 1000 + 500,
  );
}

function rampTo(p: AudioParam, v: number, t: number, dur: number): void {
  if (typeof p.cancelAndHoldAtTime === "function") p.cancelAndHoldAtTime(t);
  else {
    p.cancelScheduledValues(t);
    p.setValueAtTime(p.value, t);
  }
  p.linearRampToValueAtTime(v, t + dur);
}

class Engine implements AudioEngine {
  private ctx: BaseAudioContext | null = null;
  private v: Voices | null = null;
  private master: GainNode | null = null;
  private unlocking: Promise<void> | null = null;
  private timer: ReturnType<typeof setInterval> | null = null;
  private disposed = false;
  private away = false;
  /** Between the beds and the master: silent while a UI sound wakes the context during an away spell. */
  private awayGain: GainNode | null = null;
  private napTimer: ReturnType<typeof setTimeout> | null = null;
  /** Rhythmic events before this time were due while away: they are passed over, not played late. */
  private skipBefore = 0;
  private isMuted = false;
  private stage: Stage | null = null;
  private pending: Stage | null = null;
  private readonly layers = new Map<LayerName, Layer>();
  private speed = 0;
  private nextStep = 0;
  private stepLeft = false;
  private readonly lookahead: number;

  constructor(private readonly options: AudioOptions) {
    this.lookahead = options.lookahead ?? 0.12;
  }

  get unlocked(): boolean {
    return this.v !== null;
  }

  get muted(): boolean {
    return this.isMuted;
  }

  unlock(): Promise<void> {
    if (this.disposed) return Promise.resolve();
    if (!this.unlocking) this.unlocking = this.start();
    return this.unlocking;
  }

  private async start(): Promise<void> {
    const ctx = this.options.context ? this.options.context() : new AudioContext({ latencyHint: "interactive" });
    this.ctx = ctx;
    const comp = ctx.createDynamicsCompressor();
    comp.threshold.value = -14;
    comp.knee.value = 10;
    comp.ratio.value = 6;
    comp.attack.value = 0.002;
    comp.release.value = 0.2;
    comp.connect(ctx.destination);
    const master = ctx.createGain();
    master.gain.value = this.isMuted ? 0 : MASTER;
    master.connect(comp);
    const amb = ctx.createGain();
    const awayGain = ctx.createGain();
    amb.connect(awayGain).connect(master);
    this.awayGain = awayGain;
    // Two-tap feedback echo: a hard wall left, a farther one right.
    const echo = ctx.createGain();
    for (const [time, fb, side] of [
      [0.087, 0.3, -0.5],
      [0.131, 0.24, 0.5],
    ] as const) {
      const d = ctx.createDelay(1);
      d.delayTime.value = time;
      const lp = ctx.createBiquadFilter();
      lp.type = "lowpass";
      lp.frequency.value = 2400;
      const g = ctx.createGain();
      g.gain.value = fb;
      const p = ctx.createStereoPanner();
      p.pan.value = side;
      const out = ctx.createGain();
      out.gain.value = 0.55;
      echo.connect(d);
      d.connect(lp);
      lp.connect(g);
      g.connect(d);
      lp.connect(p);
      p.connect(out);
      out.connect(master);
    }
    this.master = master;
    this.v = new Voices(ctx, master, amb, echo);
    if (ctx instanceof AudioContext && ctx.state !== "running") await ctx.resume();
    if (this.disposed) return;
    if (this.away) this.sleep();
    else this.timer = setInterval(() => this.tick(), 25);
    if (this.pending) this.ambient(this.pending);
  }

  setAway(away: boolean): void {
    if (away === this.away) return;
    this.away = away;
    if (!this.v || this.disposed) return;
    if (away) this.sleep();
    else this.wake();
  }

  /** Nothing scheduled, nothing rendered: the context is suspended and the scheduler stopped. */
  private sleep(): void {
    if (this.timer !== null) clearInterval(this.timer);
    this.timer = null;
    if (this.napTimer !== null) clearTimeout(this.napTimer);
    this.napTimer = null;
    const ctx = this.ctx;
    if (ctx instanceof AudioContext) void ctx.suspend();
  }

  private wake(): void {
    const ctx = this.ctx;
    if (!ctx) return;
    if (this.napTimer !== null) clearTimeout(this.napTimer);
    this.napTimer = null;
    this.awayGain?.gain.setValueAtTime(1, ctx.currentTime);
    this.skipBefore = ctx.currentTime;
    if (this.nextStep !== 0 && this.nextStep < ctx.currentTime) this.nextStep = ctx.currentTime + 0.02;
    if (ctx instanceof AudioContext) void ctx.resume();
    if (this.timer === null) this.timer = setInterval(() => this.tick(), 25);
    this.tick();
  }

  /** A UI sound while away (a hover over a section's link): the context runs for it with the beds silent, then
   *  sleeps again. Long enough for the longest one-shot, the flashbang's ring. */
  private nap(): void {
    const ctx = this.ctx;
    if (!(ctx instanceof AudioContext)) return;
    if (this.napTimer === null) {
      this.awayGain?.gain.setValueAtTime(0, ctx.currentTime);
      void ctx.resume();
    } else clearTimeout(this.napTimer);
    this.napTimer = setTimeout(() => {
      this.napTimer = null;
      if (this.away && !this.disposed) void ctx.suspend();
    }, 5000);
  }

  setMuted(muted: boolean): void {
    this.isMuted = muted;
    if (!this.ctx || !this.master) return;
    rampTo(this.master.gain, muted ? 0 : MASTER, this.ctx.currentTime, 0.08);
  }

  ambient(stage: Stage): void {
    const v = this.v;
    if (!v) {
      this.pending = stage;
      return;
    }
    if (stage === this.stage) return;
    this.stage = stage;
    const now = v.ctx.currentTime;
    const fade = stage === "stop" ? CUT : CROSSFADE;
    const mix = MIX[stage];
    for (const name of LAYERS) {
      const target = (mix[name] ?? 0) * LEVEL[name];
      let layer = this.layers.get(name);
      if (target > 0) {
        if (!layer) {
          layer = v.layer(name, now);
          this.layers.set(name, layer);
        }
        rampTo(layer.out.gain, target, now, fade);
      } else if (layer) {
        this.release(layer, now, fade);
        this.layers.delete(name);
      }
    }
    if (stage === "fire") v.tinnitus(now + 0.12);
    this.tick();
  }

  private release(layer: Layer, now: number, fade: number): void {
    layer.stopping = true;
    rampTo(layer.out.gain, 0, now, fade);
    const end = now + fade + 0.05;
    for (const s of layer.sources) s.stop(end);
    const last = layer.sources[layer.sources.length - 1];
    last.onended = () => {
      for (const s of layer.sources) s.disconnect();
      layer.out.disconnect();
    };
  }

  steps(speed: number): void {
    if (!this.v) return;
    this.speed = Number.isFinite(speed) ? Math.max(0, speed) : 0;
    if (this.speed < 5) {
      this.nextStep = 0;
      return;
    }
    if (this.nextStep === 0) {
      this.nextStep = this.v.ctx.currentTime + 0.02;
      this.tick();
    }
  }

  private tick(): void {
    const v = this.v;
    if (!v || this.away) return;
    const until = v.ctx.currentTime + this.lookahead;
    for (const layer of this.layers.values()) layer.schedule?.(until, this.skipBefore);
    while (this.nextStep !== 0 && this.nextStep < until) {
      const k = Math.min(this.speed / 215, 1.15);
      v.footstep(this.nextStep, 0.8 * Math.min(1, k ** 1.2), this.stepLeft);
      this.stepLeft = !this.stepLeft;
      this.nextStep += Math.min(0.9, Math.max(0.26, 0.32 * k ** -0.6));
    }
  }

  private now(): number | null {
    if (!this.v) return null;
    if (this.away) this.nap();
    return this.v.ctx.currentTime + 0.005;
  }

  private lastShot = -1;

  gunshot(): void {
    const t = this.now();
    if (t === null) return;
    this.v?.gunshot(t, t - this.lastShot < 0.2);
    this.lastShot = t;
  }

  shatter(fresh: boolean): void {
    const t = this.now();
    if (t !== null) this.v?.shatter(t, fresh);
  }

  slam(): void {
    const t = this.now();
    if (t !== null) this.v?.slam(t);
  }

  beep(): void {
    const t = this.now();
    if (t !== null) this.v?.beep(t);
  }

  radio(): void {
    const t = this.now();
    if (t !== null) this.v?.radio(t);
  }

  hover(): void {
    const t = this.now();
    if (t !== null) this.v?.hover(t);
  }

  click(): void {
    const t = this.now();
    if (t !== null) this.v?.click(t);
  }

  key(): void {
    const t = this.now();
    if (t !== null) this.v?.key(t);
  }

  flashbang(): void {
    const t = this.now();
    if (t !== null) this.v?.flashbang(t);
  }

  dispose(): void {
    this.disposed = true;
    if (this.timer !== null) clearInterval(this.timer);
    this.timer = null;
    if (this.napTimer !== null) clearTimeout(this.napTimer);
    this.napTimer = null;
    const ctx = this.ctx;
    if (ctx) {
      const now = ctx.currentTime;
      for (const layer of this.layers.values()) {
        for (const s of layer.sources) {
          try {
            s.stop(now);
          } catch {
            // already stopped
          }
        }
      }
      if (ctx instanceof AudioContext) void ctx.close();
    }
    this.layers.clear();
    this.v = null;
    this.ctx = null;
    this.master = null;
  }
}

export function createAudio(options: AudioOptions = {}): AudioEngine {
  return new Engine(options);
}
