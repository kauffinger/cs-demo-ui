import { useEffect, useRef } from "react";
import type { RefObject } from "react";
import { LIMIT, MAX_SPEED, RED_FRACTION } from "../lib/trace";
import { BAD, OK, WARN } from "./contract";

// The cursor is a crosshair that spreads with mouse speed, read as u/s: under the AK-47's limit it is green.
// 4 px of mouse travel per unit, so a calm hand is accurate and a flick is not.
const PX_PER_UNIT = 4;

interface Props {
  speedRef: RefObject<number>;
  hot: boolean;
  /** Round mode: the speed comes from the keys; the crosshair reads speedRef instead of writing it. */
  keys?: boolean;
  /** Round mode with the mouse captured: the crosshair stays in the middle of the screen. */
  centered?: boolean;
}

// Over these the crosshair turns white, so it stays visible on the green buttons.
const UI = "a, button, input, select, textarea, label, [role='button'], [tabindex]";

export default function Crosshair({ speedRef, hot, keys = false, centered = false }: Props) {
  const root = useRef<HTMLDivElement>(null);
  const centeredRef = useRef(centered);
  centeredRef.current = centered;
  const label = useRef<HTMLSpanElement>(null);

  useEffect(() => {
    if (!window.matchMedia("(pointer: fine)").matches) return;
    document.documentElement.classList.add("insane-cursor");
    const el = root.current;
    if (!el) return;
    let x = -100;
    let y = -100;
    let lastX = x;
    let lastY = y;
    let lastT = performance.now();
    let speed = 0;
    let raf = 0;
    let shown = false;
    // The loop sleeps while nothing moves. Its first frame after waking takes the last frame interval it saw.
    let frameMs = 1000 / 60;
    let waking = false;
    const wake = () => {
      if (raf) return;
      waking = true;
      raf = requestAnimationFrame(loop);
    };

    const onMove = (e: PointerEvent) => {
      x = e.clientX;
      y = e.clientY;
      if (!shown) {
        shown = true;
        lastX = x;
        lastY = y;
        el.classList.add("on");
      }
      const target = e.target instanceof Element ? e.target : null;
      // The console has the system cursor; everywhere else the crosshair.
      el.classList.toggle("gone", target?.closest(".console") != null);
      el.classList.toggle("ui", target?.closest(UI) != null);
      wake();
    };
    // Only when the pointer leaves the window, not when it crosses between elements.
    const onOut = (e: MouseEvent) => {
      if (e.relatedTarget) return;
      shown = false;
      el.classList.remove("on");
    };

    const loop = (now: number) => {
      raf = 0;
      if (keys) speed = speedRef.current;
      else {
        if (!waking) frameMs = Math.max(1, now - lastT);
        const dt = frameMs;
        const px = Math.hypot(x - lastX, y - lastY);
        const instant = Math.min(260, ((px / dt) * 1000) / PX_PER_UNIT);
        // Rise fast, settle like a player decelerating.
        speed += (instant - speed) * (instant > speed ? 0.5 : 0.12);
        if (speed < 0.5) speed = 0;
        speedRef.current = speed;
      }
      const moved = x !== lastX || y !== lastY;
      lastX = x;
      lastY = y;
      lastT = now;
      waking = false;

      if (centeredRef.current) {
        x = window.innerWidth / 2;
        y = window.innerHeight / 2;
        el.classList.add("on");
        el.classList.remove("gone", "ui");
      }
      const gap = 5 + (speed / MAX_SPEED) * 26;
      const color = speed < LIMIT ? OK : speed >= MAX_SPEED * RED_FRACTION ? BAD : WARN;
      el.style.setProperty("transform", `translate3d(${x}px, ${y}px, 0)`);
      el.style.setProperty("--gap", `${gap}px`);
      el.style.setProperty("--xc", color);
      if (label.current) label.current.textContent = `${Math.round(speed)} u/s`;
      // Round mode's speed comes from the keys, so it runs every frame; here only until the spread has settled.
      if (keys || centeredRef.current || moved || speed !== 0) raf = requestAnimationFrame(loop);
    };
    raf = requestAnimationFrame(loop);
    window.addEventListener("pointermove", onMove, { passive: true });
    window.addEventListener("pointerdown", onMove, { passive: true });
    window.addEventListener("mouseout", onOut);
    return () => {
      cancelAnimationFrame(raf);
      window.removeEventListener("pointermove", onMove);
      window.removeEventListener("pointerdown", onMove);
      window.removeEventListener("mouseout", onOut);
      document.documentElement.classList.remove("insane-cursor");
    };
  }, [speedRef, keys]);

  // Classes are toggled here, not through className: React would replace the whole list and drop "on".
  useEffect(() => {
    root.current?.classList.toggle("hot", hot);
  }, [hot]);

  return (
    <div ref={root} className="xhair" aria-hidden="true">
      <i className="t" />
      <i className="r" />
      <i className="b" />
      <i className="l" />
      <i className="dot" />
      <span ref={label} />
    </div>
  );
}
