// C: the page is the document. The title of the page is a text in Blinky, with its cursors, and the
// sections have the margin of an editor, where they fold.
export const design = {
    title: "The page is the document",
    idea: "The headline itself is Blinky, in huge letters that anybody can edit, and every section folds from the margin.",
    color: "#1a1fc4", mark: "#ffe45c",
    fonts: [{ file: "roboto-flex.woff2", isFirst: true }, { file: "jetbrains-mono.woff2", isFirst: true }],
};

export function home({ words: w, a, text, menu, editor, code, ways, to }) {
    const longest = Math.max(...w.speed.rows.map(([, , , most]) => most));
    const [start, end] = w.headline.split(/(?<=,) /);
    const fold = (title, inner, { id = "", name = "" } = {}) =>
        `<details open class="fold ${name}"${id && ` id="${id}"`}><summary><h2>${title}</h2></summary><div class="inside">${inner}</div></details>`;
    const more = (list) => `<p class="more">${list.map((one) => a(one)).join("")}</p>`;
    const rows = (list) => `<dl>${list.map(([name, about, page]) =>
        `<div><dt>${page ? `<a href="${to(page)}">${name}</a>` : name}</dt><dd>${about}</dd></div>`).join("")}</dl>`;
    return `<body>
<a class="skip" href="#main">Go to the text</a>
<header><div class="bar"><a class="brand" href="index.html">${w.name}</a>${menu}</div>
<div class="title"><h1><span>${start.replace("whole ", "whole<br>")}</span><br><mark>${end}</mark></h1><div class="big" data-big hidden></div></div>
<div class="opening"><p class="lead">${text(w.lead)}</p><div><p class="actions">${a(w.begin, "button first")}${a(w.source, "button")}</p><p class="state">${w.state}</p></div></div></header>
<main id="main">
${fold(w.live.title, `<p>${text(w.live.text)}</p>${editor}`, { name: "live" })}
${fold(w.how.title, `<div class="two"><div><p>${text(w.how.text)}</p><table><thead><tr><th scope="col">${w.how.yoursTitle}</th><th scope="col">${w.how.itsTitle}</th></tr></thead><tbody>${
        w.how.yours.map((one, index) => `<tr><td>${one}</td><td>${w.how.its[index]}</td></tr>`).join("")}</tbody></table></div><div>${code(w.how.code, "c")}<p>${a(w.how.more)}</p></div></div>`)}
${fold(w.who.title, `<p class="large"><mark>${w.who.yes}</mark></p><p class="large">${w.who.no}</p>`)}
${fold(w.parts.title, `${rows(w.parts.list)}<h3>${w.parts.apart.title}</h3><ul class="apart">${w.parts.apart.list.map(([name, page]) =>
        `<li><a href="${to(page)}">${name}</a></li>`).join("")}</ul><p>${w.parts.apart.note}</p>`)}
${fold(w.speed.title, `<p>${w.speed.text}</p><table class="speed"><thead><tr><td></td><th scope="col">${w.speed.head[1]}</th><th scope="col">${w.speed.head[2]}</th></tr></thead><tbody>${
        w.speed.rows.map(([name, one, other, most, least]) =>
            `<tr><th scope="row">${name}</th><td style="--part:${(most / longest).toFixed(4)}"><span>${one}</span></td><td class="own" style="--part:${(least / longest).toFixed(4)}"><span>${other}</span></td></tr>`).join("")}</tbody></table>
<div class="two"><p>${w.speed.fair}</p><p>${w.speed.where}</p></div>${more(w.speed.more)}`)}
${fold(w.same.title, `<p class="large">${w.same.text}</p>${more(w.same.more)}`)}
${fold(w.start.title, `<p>${text(w.start.text)}</p><div class="ways">${ways.map(({ name, code: block }) =>
        `<div><h3>${name}</h3>${block}</div>`).join("")}</div><p>${a(w.start.next, "button first")}</p>`)}
${fold(w.where.title, rows(w.where.rows))}
${fold(w.agents.title, `<p>${w.agents.text}</p>${rows(w.agents.list)}<p>${text(w.agents.note)}</p>`, { id: "agents" })}
</main>
<footer class="end"><p>${w.end.license}</p><nav aria-label="About">${w.end.links.map((one) => a(one)).join("")}</nav></footer>
<script type="module" src="home.js"></script>
</body>
`;
}
