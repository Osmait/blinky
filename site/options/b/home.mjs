// B: the editor is the page. Its code lies on the ground without any frame, before any sentence, and who comes
// chooses the paint, which is two colours.
import { PAINTS, early } from "./paints.mjs";

export const design = {
    title: "The editor first",
    idea: "The page opens as an editor without any frame, and the sentence comes under it. Four dots change the paint, which is only two colours.",
    color: "#efeafd", mark: "#2b1c5a", early,
    fonts: [{ file: "cantarell.woff2", isFirst: true }, { file: "maple-mono.woff2", isFirst: true }],
};

export const home = ({ words: w, a, p, menu, sections, end, editor }) => `<body>
<a class="skip" href="#main">Go to the text</a>
<header class="top"><a class="brand" href="index.html">${w.name}</a>
<div class="paints" role="group" aria-label="The paint of the page">${PAINTS.map(({ id, name, ground, ink }, index) =>
        `<button type="button" data-paint-of="${id}" aria-pressed="${index === 0}" aria-label="${name}" title="${name}" style="--of:${ground};--ink-of:${ink}"></button>`).join("")}</div>
${menu}</header>
<main id="main">
${editor}
<div class="opening"><h1>${w.headline.join("<br>")}</h1>${p(w.lead)}${a(w.begin, "begin")}${p(w.state, "small")}</div>
${sections.map(([title, inner]) => `<section${title === w.agents.title ? ' id="agents"' : ""}><h2>${title}</h2>${inner}</section>`).join("\n")}
</main>
${end}
<script type="module" src="home.js"></script>
</body>
`;
