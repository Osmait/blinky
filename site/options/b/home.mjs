// B: the paint card. Blinky draws nothing, so who comes chooses the paint of the whole page, and one
// frame is painted in four ways at once.
import { PAINTS, early } from "./paints.mjs";

export const design = {
    title: "The paint card",
    idea: "Blinky draws nothing, so you pick the paint: one tap repaints the whole site, and what you type is painted four ways at once.",
    color: "#bba9ff", mark: "#1f1147", early,
    fonts: [{ file: "cantarell.woff2", isFirst: true }, { file: "maple-mono.woff2", isFirst: true }],
};

export function home({ words: w, a, text, menu, editor, code, ways, to }) {
    const longest = Math.max(...w.speed.rows.map(([, , , most]) => most));
    const list = (title, items) => `<div><h3>${title}</h3><ul>${items.map((one) => `<li>${one}</li>`).join("")}</ul></div>`;
    return `<body>
<a class="skip" href="#main">Go to the text</a>
<header class="cover"><div class="words"><div class="bar"><a class="brand" href="index.html">${w.name}</a>${menu}</div>
<h1>${w.headline}</h1>
<p class="lead">${text(w.lead)}</p><p class="actions">${a(w.begin, "button first")}${a(w.source, "button")}</p><p class="state">${w.state}</p></div>
<div class="cards" role="group" aria-label="The paint of the page">${PAINTS.map(({ id, name, card, ink }, index) =>
        `<button type="button" data-paint-of="${id}" aria-pressed="${index === 0}" style="--card:${card};--card-ink:${ink}"><span>${name}</span><code>${card}</code></button>`).join("")}</div></header>
<main id="main">
<section class="live" aria-labelledby="live-title">
<h2 id="live-title">${w.live.title}</h2><p>${text(w.live.text)}</p>
<div class="stage">${editor}
<div class="painters" aria-hidden="true">
<figure class="terminal"><pre data-painter="terminal"></pre><figcaption>The same frame, as a terminal</figcaption></figure>
<figure class="map"><canvas data-painter="map"></canvas><figcaption>As a map</figcaption></figure>
<figure class="pieces"><div data-painter="pieces"></div><figcaption>As the pieces it is made of</figcaption></figure>
</div></div></section>
<section class="how"><div><h2>${w.how.title}</h2><p>${text(w.how.text)}</p><p>${a(w.how.more)}</p></div><div>${code(w.how.code, "c")}</div>
<div class="sides">${list(w.how.yoursTitle, w.how.yours)}${list(w.how.itsTitle, w.how.its)}</div></section>
<section class="who strong"><h2>${w.who.title}</h2><p>${w.who.yes}</p><p>${w.who.no}</p></section>
<section class="parts"><h2>${w.parts.title}</h2><dl>${w.parts.list.map(([name, about, page]) =>
        `<div><dt><a href="${to(page)}">${name}</a></dt><dd>${about}</dd></div>`).join("")}</dl>
<div class="apart"><h3>${w.parts.apart.title}</h3><ul>${w.parts.apart.list.map(([name, page]) => `<li><a href="${to(page)}">${name}</a></li>`).join("")}</ul><p>${w.parts.apart.note}</p></div></section>
<section class="speed"><h2>${w.speed.title}</h2><p>${w.speed.text}</p>
<table><thead><tr><td></td><th scope="col">${w.speed.head[1]}</th><th scope="col">${w.speed.head[2]}</th></tr></thead><tbody>${w.speed.rows.map(([name, one, other, most, least]) =>
        `<tr><th scope="row">${name}</th><td><i style="--part:${(most / longest).toFixed(4)}"></i>${one}</td><td class="own"><i style="--part:${(least / longest).toFixed(4)}"></i>${other}</td></tr>`).join("")}</tbody></table>
<div class="fair"><p>${w.speed.fair}</p><p>${w.speed.where}</p><p class="more">${w.speed.more.map((one) => a(one)).join("")}</p></div></section>
<section class="same strong"><h2>${w.same.title}</h2><p>${w.same.text}</p><p class="more">${w.same.more.map((one) => a(one)).join("")}</p></section>
<section class="start"><div><h2>${w.start.title}</h2><p>${text(w.start.text)}</p><p>${a(w.start.next, "button first")}</p></div><div class="ways">${ways.map(({ name, code: block }) =>
        `<h3>${name}</h3>${block}`).join("")}</div></section>
<section class="ends"><div><h2>${w.where.title}</h2><dl>${w.where.rows.map(([name, about]) => `<div><dt>${name}</dt><dd>${about}</dd></div>`).join("")}</dl></div>
<div id="agents"><h2>${w.agents.title}</h2><p>${w.agents.text}</p><dl>${w.agents.list.map(([name, about, page]) =>
        `<div><dt><a href="${to(page)}">${name}</a></dt><dd>${about}</dd></div>`).join("")}</dl><p>${text(w.agents.note)}</p></div></section>
</main>
<footer class="end"><p>${w.end.license}</p><nav aria-label="About">${w.end.links.map((one) => a(one)).join("")}</nav></footer>
<script type="module" src="home.js"></script>
</body>
`;
}
