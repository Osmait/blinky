// The Markdown of `docs/`, as HTML. It knows what those pages use, and what it does not know is an
// error, so that no page comes out wrong without anybody seeing it.

export const escape = (text) => text.replaceAll("&", "&amp;").replaceAll("<", "&lt;").replaceAll(">", "&gt;")
    .replaceAll('"', "&quot;");

// Where a text has something that this does not know. `at` counts letters from the start of what was read.
class Unknown extends Error {
    constructor(message, at) {
        super(message);
        this.at = at;
    }
}

// The anchor that GitHub gives to a title, so that the same link is good in both places.
export function slugger() {
    const seen = new Map();
    return (title) => {
        const first = title.toLowerCase().replace(/[^\p{L}\p{N}\p{M}\s_-]/gu, "").trim().replace(/\s/g, "-");
        let slug = first;
        while (seen.has(slug)) { // `a`, `a` and `a-1` are three.
            seen.set(first, seen.get(first) + 1);
            slug = `${first}-${seen.get(first)}`;
        }
        seen.set(slug, 0);
        return slug;
    };
}

const CODE = /^(`+)(?!`)([^]*?[^`])\1(?!`)/;
const ESCAPED = /^\\([!-/:-@[-`{-~])/;
const ADDRESS = /^\]\(([^()\s<]+(?:\([^()\s]*\))?[^()\s]*)\)/;

// GitHub would do something with each of these, and this would write it as it is.
const UNKNOWN = [
    [/^!\[/, "a picture"],
    [/^\[\^/, "a note"],
    [/^`/, "a code that does not end, or with other backticks inside"],
    [/^~~|^~(?=[^\s~])[^~\n]*[^\s~]~/, "a text that is crossed out"],
    [/^&(?:#\w+|[A-Za-z]\w*);/, "a letter by its name: write the letter"],
    [/^<[A-Za-z/!?]/, "HTML, or a `<` without a bar before"],
    [/^\\\n/, "a line that is cut by hand"],
];

// Where the bracket that starts a text ends, over whole codes and other brackets. Zero if it does not.
function bracketEnd(text) {
    let depth = 0;
    for (let at = 0; at < text.length;) {
        const [whole] = CODE.exec(text.slice(at)) ?? ESCAPED.exec(text.slice(at)) ?? [text[at]];
        if (whole === "[") depth += 1;
        if (whole === "]") depth -= 1;
        if (depth === 0) return at;
        at += whole.length;
    }
    return 0;
}

// Some asterisks together. What is around them says if they may open or close, as in CommonMark.
function starsOf(text, at) {
    const { length } = /^\*+/.exec(text.slice(at))[0];
    const [before, after] = [text.slice(0, at).at(-1) ?? " ", text[at + length] ?? " "];
    const isBlank = (letter) => /\s/.test(letter);
    const isMark = (letter) => /[\p{P}\p{S}]/u.test(letter);
    return { at, length, left: length,
        opens: !isBlank(after) && (!isMark(after) || isBlank(before) || isMark(before)),
        closes: !isBlank(before) && (!isMark(before) || isBlank(after) || isMark(after)) };
}

// `parts` has HTML and asterisks. Joins each ones that close with the nearest ones that open.
function starsJoin(parts, start) {
    const isPair = (open, close) => open.left > 0 && open.opens &&
        (!(open.closes || close.opens) || (open.length + close.length) % 3 !== 0 ||
            (open.length % 3 === 0 && close.length % 3 === 0));
    for (let at = 0; at < parts.length; at += 1) {
        const close = parts[at];
        while (typeof close === "object" && close.closes && close.left > 0) {
            const from = parts.findLastIndex((one, index) => index < at && typeof one === "object" && isPair(one, close));
            if (from < 0) break;
            const count = Math.min(parts[from].left, close.left, 2);
            const inside = parts.splice(from + 1, at - from - 1, "").map((one) => typeof one === "string" ? one : written(one));
            const name = count === 2 ? "strong" : "em";
            parts[from + 1] = `<${name}>${inside.join("")}</${name}>`;
            at = from + 2;
            parts[from].left -= count;
            close.left -= count;
        }
    }
    function written({ at, left, opens, closes }) {
        if (left > 0 && (opens || closes)) {
            throw new Unknown("a `*` that opens nothing, or closes nothing: write `\\*`", start + at);
        }
        return "*".repeat(left);
    }
    return parts.map((one) => typeof one === "string" ? one : written(one)).join("");
}

// A text inside of a line. `link` says where an address goes.
export function inline(text, link = (to) => to, start = 0) {
    const parts = [];
    for (let at = 0; at < text.length;) {
        const rest = text.slice(at);
        let match;
        if ((match = CODE.exec(rest))) {
            const code = match[2].replaceAll("\n", " ");
            const isPadded = code.startsWith(" ") && code.endsWith(" ") && code.trim() !== "";
            parts.push(`<code>${escape(isPadded ? code.slice(1, -1) : code)}</code>`);
        } else if ((match = ESCAPED.exec(rest))) {
            parts.push(escape(match[1]));
        } else if (rest.startsWith("*")) {
            const stars = starsOf(text, at);
            parts.push(stars);
            match = ["*".repeat(stars.length)];
        } else if ((match = /^<(https?:\/\/[^\s>]+)>/.exec(rest))) {
            parts.push(`<a href="${escape(match[1])}">${escape(match[1])}</a>`);
        } else {
            const end = rest.startsWith("[") && !rest.startsWith("[^") ? bracketEnd(rest) : 0;
            const address = end > 0 ? ADDRESS.exec(rest.slice(end)) : null;
            if (address !== null) {
                const inside = inline(rest.slice(1, end), (to) => to, start + at + 1);
                parts.push(`<a href="${escape(link(address[1]))}">${inside}</a>`);
                match = [rest.slice(0, end + address[0].length)];
            } else {
                const [, what] = (end > 0 && /^\][([]/.test(rest.slice(end)) ? [null, "a link that is not [text](address)"]
                    : UNKNOWN.find(([pattern]) => pattern.test(rest))) ?? [];
                if (what !== undefined) throw new Unknown(what, start + at);
                // Inside of a word it is a letter, as in `row_height`.
                if (/^_+[^\s_]/.test(rest) && !/[\p{L}\p{N}_]$/u.test(text.slice(0, at))) {
                    throw new Unknown("a `_` that opens a word: use `*`, or a code", start + at);
                }
                match = /^(?:[^\\`*_[<&~!]+|[^])/.exec(rest);
                parts.push(escape(match[0]));
            }
        }
        at += match[0].length;
    }
    return starsJoin(parts, start);
}

// The words of a text, without its marks: for search, titles and descriptions.
export const plainOf = (text) => text.replace(/\[((?:`[^`]*`|[^\]])+)\]\([^)]*\)/g, "$1")
    .replace(/(`+)([\s\S]*?)\1/g, "$2").replace(/\*\*|\\(?=[|*_<])/g, "").replace(/\s+/g, " ").trim();

const FENCE = /^(\s*)(`{3,}|~{3,})\s*([\w+-]*)\s*$/;
const ITEM = /^(\s*)([-*+]|\d+[.)])(\s+)(.*)$/;
const RULE = /^\s*([-*_])(\s*\1){2,}\s*$/;
const FENCED = /^\s*(?:```[^`]*|~~~.*)$/; // Also with what `FENCE` does not know.
const TABLE = /^\s*\|?[\s:|-]+\|[\s:|-]*$/;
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

// What it does not know is an error with `name`, the one of the page, and the line.
export function markdown(source, { link, code, name = "a text" }) {
    const slug = slugger();
    const sections = [{ level: 0, title: "", id: "", text: "" }];
    const words = (text) => { sections.at(-1).text += ` ${plainOf(text)}`; };

    // `numbers` has the line of the page of each one of `lines`.
    function blocks(lines, numbers, isTight = false) {
        const out = [];
        let at = 0;
        const stop = (what, line = at) => {
            throw new Error(`${name}:${numbers[Math.min(line, numbers.length - 1)]}: ${what}`);
        };
        const written = (text, line, to = link) => {
            try {
                return inline(text, to);
            } catch (error) {
                if (!(error instanceof Unknown)) throw error;
                return stop(error.message, line + text.slice(0, error.at).split("\n").length - 1);
            }
        };
        while (at < lines.length) {
            const line = lines[at];
            let match;
            if (line.trim() === "") {
                at += 1;
            } else if (/^\s{4}/.test(line)) {
                stop("code by its blanks: use three backticks");
            } else if (/^\s+(#{1,6}\s|>)/.test(line)) {
                stop("a title or a quote after blanks");
            } else if (line.trimStart().startsWith("<!--")) {
                const first = at;
                while (at < lines.length && !lines[at].includes("-->")) at += 1;
                if (at === lines.length) stop("a comment does not end", first);
                if (!lines[at].trimEnd().endsWith("-->")) stop("a text after a comment, in its line");
                at += 1;
            } else if ((match = FENCE.exec(line))) {
                const body = [];
                const [, indent, fence, language] = match;
                const first = at;
                for (at += 1; lines[at]?.trim() !== fence; at += 1) {
                    if (at >= lines.length) stop("a block of code does not end", first);
                    body.push(lines[at].slice(Math.min(indent.length, indentOf(lines[at]))));
                }
                at += 1;
                sections.at(-1).text += ` ${body.join(" ").replace(/\s+/g, " ")}`;
                out.push(code(`${body.join("\n")}\n`, language));
            } else if (FENCED.test(line)) {
                stop("a block of code with more than its language");
            } else if ((match = /^(#{1,6})\s+(.*?)(?:\s+#+)?\s*$/.exec(line))) {
                const title = plainOf(match[2]);
                const id = slug(title);
                // Only one title of the page: another one like it is a part.
                const level = match[1].length === 1 && sections.length > 1 ? 2 : match[1].length;
                sections.push({ level, title, id, text: "" });
                const inside = written(match[2], at);
                out.push(level === 1 ? `<h1 id="${id}">${inside}</h1>`
                    : `<h${level} id="${id}">${inside}` +
                        `<a class="anchor" href="#${id}" aria-label="Link to this part"></a></h${level}>`);
                at += 1;
            } else if (RULE.test(line)) {
                out.push("<hr>");
                at += 1;
            } else if (line.startsWith(">")) {
                const first = at;
                const body = [];
                for (; lines[at]?.startsWith(">"); at += 1) body.push(lines[at].replace(/^> ?/, ""));
                if ((lines[at] ?? "").trim() !== "") stop("a line of a quote without its `>`");
                out.push(`<blockquote>${blocks(body, numbers.slice(first, at))}</blockquote>`);
            } else if (line.trimStart().startsWith("|") && TABLE.test(lines[at + 1] ?? "")) {
                const head = cellsOf(line);
                const rows = [];
                const first = at;
                if (lines[at + 1].includes(":")) stop("a column with a side of its own", at + 1);
                for (at += 2; lines[at]?.trimStart().startsWith("|"); at += 1) rows.push(cellsOf(lines[at]));
                if ((lines[at] ?? "").trim() !== "") stop("a row of a table without its first `|`");
                const lineOf = (index) => first + (index === 0 ? 0 : index + 1);
                [head, ...rows].forEach((row, index) => {
                    if (row.length !== head.length) stop(`a row has other cells: ${row.join(" | ")}`, lineOf(index));
                    words(row.join(" "));
                });
                // The first cell of a row is its name.
                const cells = (row, line) => row.map((cell, index) => index === 0
                    ? `<th scope="row">${narrow(written(cell, line))}</th>` : `<td>${narrow(written(cell, line))}</td>`).join("");
                const isNamed = head.some((cell) => cell !== "");
                out.push(`<div class="table" tabindex="0" role="region" aria-label="Table"><table>${isNamed
                    ? `<thead><tr>${head.map((cell) => cell === "" ? "<td></td>"
                        : `<th scope="col">${written(cell, first)}</th>`).join("")}</tr></thead>` : ""}<tbody>${
                    rows.map((row, index) => `<tr>${cells(row, lineOf(index + 1))}</tr>`).join("")}</tbody></table></div>`);
            } else if ((match = ITEM.exec(line))) {
                const base = match[1].length;
                const isOrdered = /\d/.test(match[2]);
                const items = [];
                let isLoose = false;
                while (at < lines.length) {
                    const item = ITEM.exec(lines[at]);
                    if (item === null || item[1].length !== base || /\d/.test(item[2]) !== isOrdered) break;
                    const inner = base + item[2].length + Math.min(item[3].length, 4);
                    if (/^\[[ xX]\]\s/.test(item[4])) stop("a box to mark in a list");
                    const body = [item[4]];
                    const first = at;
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
                    items.push([body, numbers.slice(first, first + body.length)]);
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
                    items.map(([body, from]) => `<li>${blocks(body, from, !isLoose)}</li>`).join("")}</${name}>`);
            } else {
                const body = [];
                for (; at < lines.length && lines[at].trim() !== ""; at += 1) {
                    const next = lines[at];
                    if (body.length > 0) {
                        if (/^\s*(=+|-+)\s*$/.test(next)) stop("a title by the line below: use `#`");
                        if (TABLE.test(next)) stop("a table without its first `|`");
                        // As in GitHub, only a list from 1 cuts a paragraph: a year may start a line.
                        const isItem = ITEM.test(next) && !/^\s*(?!1[.)])\d/.test(next);
                        if (/^(#{1,6}\s|>)/.test(next) || FENCED.test(next) || /^\s*(<!--|\|)/.test(next) || isItem || RULE.test(next)) break;
                    }
                    if (/\S {2,}$/.test(next) && (lines[at + 1] ?? "").trim() !== "") stop("a line that is cut by its last blanks");
                    body.push(next.trim());
                }
                const text = body.join("\n");
                words(text);
                const inside = written(text, at - body.length);
                out.push(isTight ? inside : `<p>${inside}</p>`);
            }
        }
        return out.join("\n");
    }

    const lines = source.replaceAll("\r\n", "\n").split("\n");
    const html = blocks(lines, lines.map((_, index) => index + 1));
    return { html, sections: sections.map((section) => ({ ...section, text: section.text.trim() })) };
}
