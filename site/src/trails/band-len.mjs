// A band heading's length class: its letters, plus a little for each space, from 3 to 18. The CSS sets the font size by
// it, so every heading spans about four fifths of the page.
/** @param {string} title */
export function bandLen(title) {
  const words = title.split(/\s+/).length;
  return Math.max(3, Math.min(18, title.replace(/\s/g, "").length + Math.ceil((words - 1) * 0.4)));
}
