// CS radio calls for the section heads, as on the homepage ("RADIO: COVER ME"). The repo's docs take them in turn.
export const RADIO = [
  "Go, go, go",
  "Follow me",
  "Cover me",
  "Enemy spotted",
  "Hold this position",
  "Report in",
  "Need backup",
  "Stick together",
  "Regroup",
  "Sector clear",
];

/** @param {number} n the section's number, from 1 */
export const radioCall = (n) => RADIO[(n - 1) % RADIO.length];

/** @param {number} n */
export const sectionNumber = (n) => String(n).padStart(2, "0");
