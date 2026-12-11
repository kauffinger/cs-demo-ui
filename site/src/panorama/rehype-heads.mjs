// The docs' h2s, as rendered on the site, become section heads as Head.astro draws them: numbered, with a radio call,
// and the h2 as the title. The h2 keeps its own text only, so Astro gives it the usual id.
import { radioCall, sectionNumber } from "./radio.mjs";

const el = (tagName, properties, children) => ({ type: "element", tagName, properties, children });
const text = (value) => ({ type: "text", value });
const textOf = (node) => (node.type === "text" ? node.value : (node.children ?? []).map(textOf).join(""));

function head(h2, n) {
  const num = sectionNumber(n);
  h2.properties = { ...h2.properties, className: ["sh-title"] };
  return el("header", { className: ["sh"], dataN: num, dataReveal: "" }, [
    el("p", { className: ["sh-radio"], ariaHidden: "true" }, [
      el("span", { className: ["sh-ch"] }, [text(`${num} · ${textOf(h2)}`)]),
      el("span", { className: ["sh-say"] }, [text(`Radio: ${radioCall(n)}`)]),
    ]),
    h2,
  ]);
}

export default function rehypeHeads() {
  return (tree) => {
    let n = 0;
    tree.children = tree.children.map((node) => (node.type === "element" && node.tagName === "h2" ? head(node, ++n) : node));
  };
}
