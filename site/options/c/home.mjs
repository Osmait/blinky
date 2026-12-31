// C: the page is a file. Everything has the same letter and a number of line, the title is a text in Blinky
// that anybody can edit, and what is not needed at first is folded.
export const design = {
    title: "The page is a file",
    idea: "One font of code, one blue ink and the numbers of the lines. The title is itself Blinky and can be edited, and every part starts folded.",
    color: "#ffffff", dark: "#0f1230", mark: "#1a1fc4",
    fonts: [{ file: "jetbrains-mono.woff2", isFirst: true }, { file: "jetbrains-mono-semibold.woff2" }],
};

export const home = ({ words: w, a, p, menu, sections, end, editor }) => `<body>
<a class="skip" href="#main">Go to the text</a>
<header class="top"><a class="brand" href="index.html">${w.name}</a>${menu}</header>
<main id="main">
<div class="title"><h1><span>${w.headline[0]}</span><br><mark>${w.headline[1]}</mark></h1><div class="big" data-big hidden></div></div>
<div class="line">${p(w.lead)}</div>
<div class="line">${a(w.begin, "begin")} ${p(w.state, "small")}</div>
<div class="line">${editor}</div>
${sections.map(([title, inner]) =>
        `<details class="line"${title === w.agents.title ? ' id="agents"' : ""}><summary><h2>${title}</h2></summary><div class="inside">${inner}</div></details>`).join("\n")}
</main>
${end}
<script type="module" src="home.js"></script>
</body>
`;
