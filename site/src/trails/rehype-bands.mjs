// The docs' h2s, as rendered on the site, become bands as Band.astro draws them: the heading with its trail, and the
// line for your readout. The h2 keeps its own text only, so Astro gives it the usual id.
import { bandLen } from "./band-len.mjs";

const el = (tagName, properties, children) => ({ type: "element", tagName, properties, children });
const textOf = (node) => (node.type === "text" ? node.value : (node.children ?? []).map(textOf).join(""));

function band(h2) {
  const title = textOf(h2);
  const ghosts = [4, 3, 2, 1].map((k) => el("span", { className: ["tyo-g", `tyo-g${k}`] }, [{ type: "text", value: title }]));
  h2.properties = { ...h2.properties, className: ["tyo-tx"] };
  return el("div", { className: ["tyo-band"], dataBand: title }, [
    el("p", { className: ["tyo-meta"], ariaHidden: "true" }, [el("span", { className: ["tyo-you"] }, [])]),
    el("div", { className: ["tyo-tr", "tyo-h", `tyo-len-${bandLen(title)}`] }, [
      el("span", { className: ["tyo-gh"], ariaHidden: "true" }, ghosts),
      h2,
    ]),
  ]);
}

export default function rehypeBands() {
  return (tree) => {
    tree.children = tree.children.map((node) => (node.type === "element" && node.tagName === "h2" ? band(node) : node));
  };
}
