// A: black on white. Titles hang in the left margin, and the only colour of the page is the code. Under the
// editor one line counts what goes in Blinky and what comes out.
export const design = {
    title: "Black on white",
    idea: "A white page with its titles in the margin. The only colour is the code of a dark editor, and one line under it counts what goes in and what comes out.",
    color: "#ffffff", dark: "#111214", mark: "#111214",
    fonts: [{ file: "archivo.woff2", isFirst: true }, { file: "adwaita-mono.woff2", isFirst: true }],
};

export const home = ({ words: w, a, p, menu, sections, end, editor }) => `<body>
<a class="skip" href="#main">Go to the text</a>
<header class="top"><a class="brand" href="index.html">${w.name}</a>${menu}</header>
<main id="main">
<div class="opening"><h1>${w.headline.join("<br>")}</h1>${p(w.lead)}${a(w.begin, "begin")}${p(w.state, "small")}</div>
${editor}
<p class="counts small"><span data-in>In: commands, and the widths of your letters.</span> <span data-out>Out: rows, pieces of text and cursors.</span></p>
${sections.map(([title, inner]) => `<section${title === w.agents.title ? ' id="agents"' : ""}><h2>${title}</h2><div>${inner}</div></section>`).join("\n")}
</main>
${end}
<script type="module" src="home.js"></script>
</body>
`;
