// The home page: the first words, the editor, and the parts of the text. What it says is in `words.mjs`.
import { escape, inline } from "../lib/markdown.mjs";
import { files, words } from "../words.mjs";

export function home({ link, colour }) {
    const a = ({ text, to }, className = "") =>
        `<a${className && ` class="${className}"`} href="${escape(link(to))}">${escape(text)}</a>`;
    const p = (text, className = "") => `<p${className && ` class="${className}"`}>${inline(text, link)}</p>`;
    const { how, who, parts, speed, same, start, agents } = words;
    const [first] = files;
    const doing = (name, text) => `<button type="button" data-do="${name}" disabled>${text}</button>`;
    const sections = [
        [how.title, `${p(how.text)}${colour.block(how.code, "c")}`],
        [who.title, `${p(who.yes)}${p(who.no)}`],
        [parts.title, `<ul>${parts.list.map((one) => `<li>${inline(one, link)}</li>`).join("")}</ul>${p(parts.apart)}`],
        [speed.title, `<table><thead><tr>${speed.head.map((one) => `<th scope="col">${one}</th>`).join("")}</tr></thead><tbody>${
            speed.rows.map(([name, ...cells]) => `<tr><th scope="row">${name}</th>${cells.map((one) => `<td>${one}</td>`).join("")}</tr>`)
                .join("")}</tbody></table>${p(speed.fair, "small")}`],
        [same.title, p(same.text)],
        [start.title, `${colour.block(start.code, start.language)}${p(start.text)}${p(start.where)}`],
        [agents.title, p(agents.text)],
    ];
    // The first frame as it will be, so that nothing moves when the module comes.
    const editor = `<div class="bk" id="editor" role="region" aria-label="Blinky, to try it">
<div class="bk-bar bk-files" role="group" aria-label="Files">${files.map(({ name }, index) =>
        `<button type="button" data-file="${name}" aria-pressed="${index === 0}" disabled>${name}</button>`).join("")}
<span class="bk-state" data-bk="state"></span></div>
<div class="bk-find" data-bk="find" role="search" hidden>
<input type="text" data-bk="wanted" aria-label="Find" placeholder="Find" autocomplete="off" autocapitalize="off" spellcheck="false">
<input type="text" data-bk="instead" aria-label="Replace with" placeholder="Replace with" autocomplete="off" autocapitalize="off" spellcheck="false">
${doing("next", "Next")}${doing("replaceAll", "Replace all")}${doing("close", "Close")}<span data-bk="found" role="status"></span></div>
<div class="bk-screen" data-bk="screen"><pre class="bk-still">${colour.linesOf(first.text, first.language)
        .map((line) => `<span>${line}</span>`).join("")}</pre></div>
<div class="bk-bar bk-doing"><div role="group" aria-label="Commands">${doing("cursors", "Add a cursor")}${doing("fold", "Fold all")}${
        doing("find", "Find")}${doing("undo", "Undo")}</div><p class="bk-leave" id="leave" data-bk="leave">${escape(words.leave)}</p></div>
<p class="bk-said" data-bk="said" role="status"></p>
<noscript><p>This is a picture of the editor. The real one needs JavaScript; the rest of the site does not.</p></noscript>
</div>`;
    return `<body>
<a class="skip" href="#main">Go to the text</a>
<header class="top"><a class="brand" href="index.html">${words.name}</a><nav aria-label="Site">${words.menu.map((one) => a(one)).join("")}</nav></header>
<main id="main">
<div class="opening"><h1>${words.headline.join("<br>")}</h1>${p(words.lead)}${a(words.begin, "begin")}${p(words.state, "small")}</div>
${editor}
<p class="counts small"><span data-in>In: commands, and the widths of your letters.</span> <span data-out>Out: rows, pieces of text and cursors.</span></p>
${sections.map(([title, inner]) => `<section${title === agents.title ? ' id="agents"' : ""}><h2>${title}</h2><div>${inner}</div></section>`).join("\n")}
</main>
<footer class="end"><p>${words.end.license}</p><nav aria-label="About">${words.end.links.map((one) => a(one)).join("")}</nav></footer>
<script type="module" src="home.js"></script>
</body>
`;
}
