// The Markdown of `docs/`, as HTML. It knows what those pages use, and what it does not know is an
// error, so that no page comes out wrong without anybody seeing it.

export const escape = (text) => text.replaceAll("&", "&amp;").replaceAll("<", "&lt;").replaceAll(">", "&gt;")
    .replaceAll('"', "&quot;");

// The anchor that GitHub gives to a title, so that the same link is good in both places.
export function slugger() {
    const seen = new Map();
    return (title) => {
        const slug = title.toLowerCase().replace(/[^\p{L}\p{N}\p{M}\s_-]/gu, "").trim().replace(/\s/g, "-");
        const count = seen.get(slug) ?? 0;
        seen.set(slug, count + 1);
        return count === 0 ? slug : `${slug}-${count}`;
    };
}

// A text inside of a line. `link` says where an address goes.
export function inline(text, link = (to) => to) {
    let out = "";
    let at = 0;
    const plain = (piece) => { out += escape(piece); };
    while (at < text.length) {
        const rest = text.slice(at);
        let match;
        if ((match = /^(`+)(?!`)([\s\S]*?[^`])\1(?!`)/.exec(rest))) {
            const code = match[2];
            const isPadded = code.startsWith(" ") && code.endsWith(" ") && code.trim() !== "";
            out += `<code>${escape(isPadded ? code.slice(1, -1) : code)}</code>`;
        } else if ((match = /^\\([\\`*_{}[\]()#+\-.!|<>~])/.exec(rest))) {
            plain(match[1]);
        } else if ((match = /^\*\*(?=\S)((?:`[^`]*`|\\.|[^`\\])*?\S)\*\*/.exec(rest))) {
            out += `<strong>${inline(match[1], link)}</strong>`;
        } else if ((match = /^\*(?=[^\s*])((?:`[^`]*`|\\.|[^`\\*])*?[^\s*])\*(?!\*)/.exec(rest))) {
            out += `<em>${inline(match[1], link)}</em>`;
        } else if ((match = /^\[((?:`[^`]*`|\\.|\[[^\]]*\]|[^\]`\\])+)\]\(([^()\s]+(?:\([^()\s]*\))?[^()\s]*)\)/.exec(rest))) {
            out += `<a href="${escape(link(match[2]))}">${inline(match[1], (to) => to)}</a>`;
        } else if ((match = /^<(https?:\/\/[^\s>]+)>/.exec(rest))) {
            out += `<a href="${escape(match[1])}">${escape(match[1])}</a>`;
        } else if ((match = /^(?:[^\\`*[<]+|[\s\S])/.exec(rest))) {
            plain(match[0]);
        }
        at += match[0].length;
    }
    return out;
}

// The words of a text, without its marks: for search, titles and descriptions.
export const plainOf = (text) => text.replace(/\[((?:`[^`]*`|[^\]])+)\]\([^)]*\)/g, "$1")
    .replace(/(`+)([\s\S]*?)\1/g, "$2").replace(/\*\*|\\(?=[|*_<])/g, "").replace(/\s+/g, " ").trim();

const FENCE = /^(\s*)(`{3,}|~{3,})\s*([\w+-]*)\s*$/;
const ITEM = /^(\s*)([-*+]|\d+[.)])(\s+)(.*)$/;
const indentOf = (line) => /^ */.exec(line)[0].length;

function cellsOf(line) {
    const cells = [""];
    const row = line.trim().replace(/^\|/, "").replace(/\|$/, "");
    for (let at = 0; at < row.length; at += 1) {
        if (row[at] === "\\" && row[at + 1] === "|") {
            cells[cells.length - 1] += "|";
            at += 1;
        } else if (row[at] === "|") { // Also inside of code, as in GitHub.
            cells.push("");
        } else {
            cells[cells.length - 1] += row[at];
        }
    }
    return cells.map((cell) => cell.trim());
}

// `link(to)` says where an address goes, and `code(text, language)` gives the HTML of a block.
// Answers the HTML, and the sections: `{ level, title, id, text }`, with the words of each one.
// In a table a long name may go on below, but only after one of its parts.
const narrow = (html) => html.replace(/<code>[^<]*<\/code>/g, (code) => code.slice(0, -7).replace(/([_/.,(]|[a-z](?=[A-Z]))(?=\w)/g, "$1<wbr>") + "</code>");

export function markdown(source, { link, code }) {
    const slug = slugger();
    const sections = [{ level: 0, title: "", id: "", text: "" }];
    const words = (text) => { sections.at(-1).text += ` ${plainOf(text)}`; };

    function blocks(lines, isTight = false) {
        const out = [];
        let at = 0;
        while (at < lines.length) {
            const line = lines[at];
            let match;
            if (line.trim() === "") {
                at += 1;
            } else if (line.trimStart().startsWith("<!--")) {
                while (!lines[at].includes("-->")) at += 1;
                at += 1;
            } else if ((match = FENCE.exec(line))) {
                const body = [];
                const [, indent, fence, language] = match;
                for (at += 1; lines[at]?.trim() !== fence; at += 1) {
                    if (at >= lines.length) throw new Error(`a block of code does not end: ${line}`);
                    body.push(lines[at].slice(Math.min(indent.length, indentOf(lines[at]))));
                }
                at += 1;
                sections.at(-1).text += ` ${body.join(" ").replace(/\s+/g, " ")}`;
                out.push(code(`${body.join("\n")}\n`, language));
            } else if ((match = /^(#{1,6})\s+(.*?)\s*#*$/.exec(line))) {
                const title = plainOf(match[2]);
                const id = slug(title);
                // Only one title of the page: another one like it is a part.
                const level = match[1].length === 1 && sections.length > 1 ? 2 : match[1].length;
                sections.push({ level, title, id, text: "" });
                out.push(level === 1 ? `<h1 id="${id}">${inline(match[2], link)}</h1>`
                    : `<h${level} id="${id}">${inline(match[2], link)}` +
                        `<a class="anchor" href="#${id}" aria-label="Link to this part"></a></h${level}>`);
                at += 1;
            } else if (/^\s*([-*_])(\s*\1){2,}\s*$/.test(line)) {
                out.push("<hr>");
                at += 1;
            } else if (line.startsWith(">")) {
                const body = [];
                for (; lines[at]?.startsWith(">"); at += 1) body.push(lines[at].replace(/^> ?/, ""));
                out.push(`<blockquote>${blocks(body)}</blockquote>`);
            } else if (line.trimStart().startsWith("|") && /^\s*\|?[\s:|-]+\|[\s:|-]*$/.test(lines[at + 1] ?? "")) {
                const head = cellsOf(line);
                const rows = [];
                for (at += 2; lines[at]?.trimStart().startsWith("|"); at += 1) rows.push(cellsOf(lines[at]));
                for (const row of [head, ...rows]) {
                    if (row.length !== head.length) throw new Error(`a row has other cells: ${row.join(" | ")}`);
                    words(row.join(" "));
                }
                // The first cell of a row is its name.
                const cells = (row) => row.map((cell, index) => index === 0
                    ? `<th scope="row">${narrow(inline(cell, link))}</th>` : `<td>${narrow(inline(cell, link))}</td>`).join("");
                const isNamed = head.some((cell) => cell !== "");
                out.push(`<div class="table" tabindex="0" role="region" aria-label="Table"><table>${isNamed
                    ? `<thead><tr>${head.map((cell) => cell === "" ? "<td></td>"
                        : `<th scope="col">${inline(cell, link)}</th>`).join("")}</tr></thead>` : ""}<tbody>${
                    rows.map((row) => `<tr>${cells(row)}</tr>`).join("")}</tbody></table></div>`);
            } else if ((match = ITEM.exec(line))) {
                const base = match[1].length;
                const isOrdered = /\d/.test(match[2]);
                const items = [];
                let isLoose = false;
                while (at < lines.length) {
                    const item = ITEM.exec(lines[at]);
                    if (item === null || item[1].length !== base || /\d/.test(item[2]) !== isOrdered) break;
                    const inner = base + item[2].length + Math.min(item[3].length, 4);
                    const body = [item[4]];
                    for (at += 1; at < lines.length; at += 1) {
                        const next = lines[at];
                        if (next.trim() === "") {
                            const after = lines.slice(at).find((one) => one.trim() !== "");
                            if (after === undefined || indentOf(after) <= base) break;
                            body.push("");
                        } else if (indentOf(next) > base) {
                            body.push(next.slice(Math.min(indentOf(next), inner)));
                        } else if (ITEM.test(next) || lines[at - 1].trim() === "" || /^(#|```|\|)/.test(next)) {
                            break;
                        } else {
                            body.push(next);
                        }
                    }
                    if (body.includes("")) isLoose = true;
                    items.push(body);
                    let next = at;
                    while (lines[next]?.trim() === "") next += 1;
                    const follows = ITEM.exec(lines[next] ?? "");
                    if (follows === null || follows[1].length !== base) break;
                    if (next > at) isLoose = true;
                    at = next;
                }
                const start = isOrdered ? Number.parseInt(match[2], 10) : 1;
                const name = isOrdered ? "ol" : "ul";
                out.push(`<${name}${start === 1 ? "" : ` start="${start}"`}>${
                    items.map((body) => `<li>${blocks(body, !isLoose)}</li>`).join("")}</${name}>`);
            } else {
                const body = [];
                for (; at < lines.length && lines[at].trim() !== ""; at += 1) {
                    if (body.length > 0 && (/^(#{1,6}\s|>)/.test(lines[at]) || FENCE.test(lines[at]) ||
                        ITEM.test(lines[at]) || /^\s*\|/.test(lines[at]))) break;
                    body.push(lines[at].trim());
                }
                const text = body.join("\n");
                words(text);
                out.push(isTight ? inline(text, link) : `<p>${inline(text, link)}</p>`);
            }
        }
        return out.join("\n");
    }

    const html = blocks(source.replaceAll("\r\n", "\n").split("\n"));
    return { html, sections: sections.map((section) => ({ ...section, text: section.text.trim() })) };
}
