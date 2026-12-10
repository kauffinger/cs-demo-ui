// The lab's specimen: the Guide, a few FAQ answers and the findings table, as data, so every variation sets the
// same real text. Strings with markup are trusted HTML (set:html).
import { getEntry } from "astro:content";
import { findings } from "../lib/findings";
import { AUTHOR, AUTHOR_GITHUB, AUTHOR_X, CSDM, MEANING, NAME, VIDEO, VIDEO_BY, WRONG_VERDICT } from "../lib/credits";
import panelParts from "../../../docs/images/how-to-use/panel-parts.png";
import panelControls from "../../../docs/images/how-to-use/panel-controls.png";
import panelMoving from "../../../docs/images/how-to-use/panel-moving.png";
import panelTooEarly from "../../../docs/images/how-to-use/panel-too-early.png";
import panelAccurate from "../../../docs/images/how-to-use/panel-accurate.png";
import demoWithPanel from "../../../docs/images/how-to-use/demo-with-panel.jpg";

export { AUTHOR, AUTHOR_GITHUB, AUTHOR_X, CSDM, MEANING, NAME, VIDEO, VIDEO_BY, WRONG_VERDICT };

export const RELEASES = "https://github.com/kauffinger/cs-demo-ui/releases/latest";
export const GITHUB = "https://github.com/kauffinger/cs-demo-ui";

export const nav = [
  { href: "/#timing", label: "Try it" },
  { href: "/report/", label: "Demo report" },
  { href: "/guide/", label: "Guide" },
  { href: "/faq/", label: "FAQ" },
  { href: GITHUB, label: "GitHub" },
];
export const download = { href: RELEASES, label: "Download" };

export type Tone = "ok" | "warn" | "bad";

export const images = { panelParts, panelControls, demoWithPanel };

export const guide = {
  title: "Guide",
  description: "Watch a demo with the panel, read it, use its controls.",
  watch: {
    title: "Watch a demo",
    steps: [
      "Start Steam.",
      "Open <code>cs-demo-ui.exe</code> and drop a <code>.dem</code> on it.",
      "Close CS2 when done. The panel is removed.",
    ],
    notes: [
      "VAC is off until CS2 closes. Start CS2 from Steam to play.",
      "Windows warns on first start? More info, Run anyway.",
      "The camera follows you. Someone else: <b>Camera follows: a player</b> in the window.",
      "CS:GO demos need the legacy CS:GO from your Steam library.",
    ],
  },
  read: {
    title: "Read the panel",
    image: { src: panelParts, alt: "The panel with its five parts numbered" },
    parts: [
      "State and speed",
      "Distance to the speed limit",
      "Last shot (click <b>INFO</b>)",
      "Graph: dot = accurate shot, cross = moving, pink = hit",
      "Keys held",
    ],
    verdicts: [
      { word: "ACCURATE", tone: "ok" as Tone, text: "slow enough to shoot" },
      { word: "MOVING", tone: "warn" as Tone, text: "too fast" },
      { word: "IN AIR", tone: "bad" as Tone, text: "jumping or falling" },
    ],
    timings: [
      { quote: "stopped 31 ms before", text: "fired in time", tone: "ok" as Tone },
      { quote: "94 ms too early", text: "fired before stopping", tone: "warn" as Tone },
    ],
  },
  controls: {
    title: "Controls",
    intro: "Open CS2's demo controls and point at the panel. Drag it to move it.",
    image: { src: panelControls, alt: "The panel under the mouse, with its controls marked A, B and C" },
    items: [
      { key: "A", html: "back or forward 2, 5 or 10 s. <b>◁ TICK ▷</b> one tick." },
      { key: "B", html: "show or hide the key lanes." },
      { key: "C", html: "drag to show up to 10 s." },
      { key: "", html: "Click a shot on the graph to replay it. Mouse wheel zooms." },
      { key: "≡", html: "step through kills or bad shots, write a kill sheet, turn parts off." },
    ],
  },
  problems: {
    title: "Problems",
    items: [
      "The window says what's wrong and waits until it's sorted.",
      "CS2 crashed? <b>Remove the HUD from CS2</b> in the window's ⋯ menu.",
    ],
  },
  full: { href: "/guide/full/", label: "Full guide" },
};

/** The three panel states, as pictures. */
export const examples = [
  { src: panelMoving, alt: "Panel showing MOVING at 152 u/s", caption: "Still moving.", tag: "MOVING", tone: "warn" as Tone },
  {
    src: panelTooEarly,
    alt: "Panel showing the last shot 94 ms too early",
    caption: "94 ms too early.",
    tag: "TOO EARLY",
    tone: "warn" as Tone,
  },
  {
    src: panelAccurate,
    alt: "Panel showing the last shot ACCURATE, stopped 31 ms before",
    caption: "Stopped in time.",
    tag: "ACCURATE",
    tone: "ok" as Tone,
  },
];

export const faq = [
  {
    q: "Will I get VAC banned?",
    a: "CS2 only loads add-ons like this panel with VAC off (its <code>-insecure</code> mode), so that's how COPE starts it. In that mode you can't join matchmaking or any other VAC-secured server. To play again, close CS2 and start it from Steam.",
  },
  {
    q: "Does it show what was on my screen?",
    a: "Partly. A demo is the server's record of the match, and COPE shows a player's speed, keys and shots as the server had them. Your screen showed other players a little later, by your latency. So “he was running on my screen” and “he stopped in time” can both be true.",
  },
  {
    q: "When is a shot accurate?",
    a: "When the player is on the ground, under 34% of their weapon's top speed (73 u/s with an AK-47), and the gun has recovered from a jump, a draw or a scope. Each shot is judged by the game's own record of it, stored in the demo.",
  },
  {
    q: "Mac or Linux?",
    a: "No, Windows only.",
  },
];

export const checked = {
  title: "How it's checked",
  lead: "Every number on the panel is compared, tick by tick, with a separate demo reader.",
  facts: [
    { value: "15", label: "demos: 5 HLTV, 5 matchmaking, 5 FACEIT" },
    { value: "217,102", label: "ticks. All pass." },
  ],
  report: { href: WRONG_VERDICT, label: "Report it" },
  full: { href: "/validation/", label: "All findings" },
};

/** The findings table from docs/validation.md: the latest `count`, newest first, and how many there are. */
export async function latestFindings(count = 8) {
  const entry = await getEntry("docs", "validation");
  if (!entry?.body) throw new Error("docs/validation.md is missing");
  const rows = findings(entry.body);
  return {
    total: rows.length,
    rows: rows
      .slice(-count)
      .reverse()
      .map((f) => ({
        ...f,
        href: `/validation/full/#${f.anchor}`,
        html: f.parts.map((part, i) => (i % 2 ? `<code>${escape(part)}</code>` : escape(part))).join(""),
      })),
  };
}

const escape = (s: string) => s.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;");

export const credits = {
  html: `Made by ${AUTHOR} (<a href="${AUTHOR_GITHUB}">GitHub</a>, <a href="${AUTHOR_X}">X</a>). Seen in <a href="${VIDEO}">${VIDEO_BY}'s video</a>. Built on the CS2 plugin of <a href="${CSDM}">CS Demo Manager</a> by AkiVer. MIT licence. Not made or endorsed by Valve.`,
};

/** The variations, in the order the switcher steps through them. */
export const variants = [
  { slug: "case-file", name: "Case File", idea: "Every excuse investigated: a typed dossier with stamps, redactions and evidence photos." },
  { slug: "le-cope", name: "Le COPE", idea: "A Paris evening paper: blackletter masthead, columns, letters to the editor." },
  { slug: "seventy-three", name: "73", idea: "A rave poster for the speed limit: giant numerals, acid colour, the trace across the page." },
  { slug: "tick", name: "Tick 195303", idea: "The page as a decoded demo: phosphor CRT, a tick gutter, console commands." },
  { slug: "ransom", name: "Ransom Note", idea: "A photocopied punk zine: cut-out letters, tape, xerox grain." },
  { slug: "tab", name: "TAB", idea: "Held TAB mid-round: the scoreboard, the kill feed and all chat." },
  // Deeper takes on 73 and Tick.
  {
    slug: "seventy-three-kinetic",
    name: "73 · Kinetic",
    idea: "Width is speed: the type runs wide while moving and narrows to a stop as you scroll.",
  },
  { slug: "seventy-three-swiss", name: "73 · Swiss", idea: "The poster on a strict grid: white paper, black, one red, exact numerals." },
  {
    slug: "seventy-three-signage",
    name: "73 · Signage",
    idea: "A road-sign system for the speed limit: the 73 sign, motorway gantries, hazard stripes.",
  },
  { slug: "tick-teletext", name: "Tick · Teletext", idea: "The demo as a teletext page: page numbers, mosaic graphics, coloured fastext links." },
  { slug: "tick-scope", name: "Tick · Scope", idea: "The demo on an oscilloscope: graticule, a speed trace, cursors measuring 31 ms." },
  { slug: "tick-printout", name: "Tick · Printout", idea: "The demo decoded onto green-bar printer paper, in dot matrix." },
  // Iterations on 73 · Kinetic and 73 · Swiss.
  {
    slug: "kinetic-trails",
    name: "Kinetic · Trails",
    idea: "Speed leaves trails: words smear into hard ghost copies while moving and snap sharp at the stop.",
  },
  {
    slug: "kinetic-track",
    name: "Kinetic · Track",
    idea: "Scroll moves the page sideways as far as he moved: a track along the strafe that brakes at the shot.",
  },
  { slug: "kinetic-paper", name: "Kinetic · Paper", idea: "Width is speed, on the Swiss grid: white paper, black ink, colour only for verdicts." },
  { slug: "swiss-night", name: "Swiss · Night", idea: "The Swiss grid at night, to sit under the dark homepage: white ink on black." },
  { slug: "swiss-data", name: "Swiss · Data", idea: "Every section a precise diagram: all 71 findings at once, small multiples, leader lines." },
  { slug: "swiss-standard", name: "Swiss · Standard", idea: "The guide as a technical standard: numbered clauses, defined terms, normative notes." },
  // Iterations on Kinetic · Trails and Kinetic · Track.
  {
    slug: "trails-register",
    name: "Trails · Register",
    idea: "A risograph print: the colour plates slip apart with his speed and come into register at the stop.",
  },
  {
    slug: "trails-counter",
    name: "Trails · Counter",
    idea: "Trails show which key he holds: A drags them one way, D pulls them back, and at the shot they're gone.",
  },
  {
    slug: "trails-you",
    name: "Trails · You",
    idea: "Your scroll is the strafe: words trail at your speed, and stopping in time makes them read ACCURATE.",
  },
  {
    slug: "track-trails",
    name: "Track · Trails",
    idea: "The sideways track, and everything on it smears while it runs and snaps sharp when it brakes.",
  },
  {
    slug: "track-scroll",
    name: "Track · Scroll",
    idea: "No sideways move: the page is as long as the distance he ran, so it's long where he was fast.",
  },
  {
    slug: "track-film",
    name: "Track · Film",
    idea: "The run on a film strip: one frame per tick, spaced by distance, and the projector holds on the shot.",
  },
];
