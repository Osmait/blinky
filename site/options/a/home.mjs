// A: the data sheet. Blinky is a component, so its page is the one of a databook: the editor is the
// package in the middle, with what goes in at its left and what comes out at its right.
export const design = {
    title: "The data sheet",
    idea: "Blinky as an electronic component: its pins say what goes in and what comes out, counted while you type.",
    color: "#00452e", mark: "#eff4f1",
    fonts: [{ file: "archivo.woff2", isFirst: true }, { file: "adwaita-mono.woff2", isFirst: true }],
};

const pin = (name, id) => `<li data-pin="${id}"><span>${name}</span> <output>–</output></li>`;

export function home({ words: w, a, text, menu, editor, code, ways, to }) {
    const longest = Math.max(...w.speed.rows.map(([, , , most]) => most));
    const bar = (most, name) => `<i class="${name}" style="--part:${(most / longest).toFixed(4)}"></i>`;
    return `<body>
<a class="skip" href="#main">Go to the text</a>
<header class="cover"><div class="bar"><a class="brand" href="index.html">${w.name}</a>${menu}</div>
<div class="opening"><h1>${w.headline}</h1>
<div><p class="lead">${text(w.lead)}</p><p class="actions">${a(w.begin, "button first")}${a(w.source, "button")}</p><p class="state">${w.state}</p></div></div></header>
<main id="main">
<section class="live" aria-labelledby="live-title">
<div class="package">
<ul class="pins in" aria-label="What goes in">${pin("Commands", "commands")}${pin("Widths of letters", "widths")}${pin("Size of the screen", "size")}${pin("Memory", "memory")}</ul>
${editor}
<ul class="pins out" aria-label="What comes out">${pin("Rows", "rows")}${pin("Pieces of text", "pieces")}${pin("Selections", "selections")}${pin("Cursors", "cursors")}</ul>
</div>
<div class="under"><div><h2 id="live-title">${w.live.title}</h2><p>${text(w.live.text)}</p></div>
<figure class="times"><figcaption>Your last commands, each with its frame: <output data-times>type to see them</output></figcaption><canvas height="72" aria-hidden="true"></canvas></figure></div>
</section>
<section class="row"><h2>${w.how.title}</h2><div class="wide"><p>${text(w.how.text)}</p>
<div class="two"><div>${code(w.how.code, "c")}<p>${a(w.how.more)}</p></div>
<table><thead><tr><th scope="col">${w.how.yoursTitle}</th><th scope="col">${w.how.itsTitle}</th></tr></thead><tbody>${w.how.yours.map((one, index) =>
        `<tr><td>${one}</td><td>${w.how.its[index]}</td></tr>`).join("")}</tbody></table></div></div></section>
<section class="row"><h2>${w.who.title}</h2><div class="wide two"><p>${w.who.yes}</p><p>${w.who.no}</p></div></section>
<section class="row"><h2>${w.parts.title}</h2><div class="wide"><table class="parts"><tbody>${w.parts.list.map(([name, about, page]) =>
        `<tr><th scope="row"><a href="${to(page)}">${name}</a></th><td>${about}</td></tr>`).join("")}</tbody></table>
<h3>${w.parts.apart.title}</h3><ul class="apart">${w.parts.apart.list.map(([name, page]) => `<li><a href="${to(page)}">${name}</a></li>`).join("")}</ul><p>${w.parts.apart.note}</p></div></section>
<section class="row"><h2>${w.speed.title}</h2><div class="wide"><p>${w.speed.text}</p>
<div class="scroll"><table class="speed"><thead><tr><td></td><th scope="col">${w.speed.head[1]}</th><th scope="col">${w.speed.head[2]}</th></tr></thead><tbody>${w.speed.rows.map(([name, one, other, most, least]) =>
        `<tr><th scope="row">${name}</th><td>${one}${bar(most, "other")}</td><td>${other}${bar(least, "own")}</td></tr>`).join("")}</tbody></table></div>
<p>${w.speed.fair}</p><p>${w.speed.where}</p><p class="more">${w.speed.more.map((one) => a(one)).join("")}</p></div></section>
<section class="row"><h2>${w.same.title}</h2><div class="wide"><p>${w.same.text}</p><p class="more">${w.same.more.map((one) => a(one)).join("")}</p></div></section>
<section class="row"><h2>${w.start.title}</h2><div class="wide"><p>${text(w.start.text)}</p><div class="ways">${ways.map(({ name, code: block }) =>
        `<div><h3>${name}</h3>${block}</div>`).join("")}</div><p>${a(w.start.next, "button first")}</p></div></section>
<section class="row"><h2>${w.where.title}</h2><div class="wide"><table class="parts"><tbody>${w.where.rows.map(([name, about]) =>
        `<tr><th scope="row">${name}</th><td>${about}</td></tr>`).join("")}</tbody></table></div></section>
<section class="row" id="agents"><h2>${w.agents.title}</h2><div class="wide"><p>${w.agents.text}</p><table class="parts"><tbody>${w.agents.list.map(([name, about, page]) =>
        `<tr><th scope="row"><a href="${to(page)}"><code>${name}</code></a></th><td>${about}</td></tr>`).join("")}</tbody></table><p>${text(w.agents.note)}</p></div></section>
</main>
<footer class="end"><p>${w.end.license}</p><nav aria-label="About">${w.end.links.map((one) => a(one)).join("")}</nav></footer>
<script type="module" src="home.js"></script>
</body>
`;
}
