// The reader of Markdown: what it writes, and that what it does not know is an error with the page and the line.
// Then random texts, whose HTML is known because both are made at the same time.
//
// Usage: node markdown.mjs [FIRST_SEED]
import assert from "node:assert/strict";
import { markdown } from "../lib/markdown.mjs";

const read = (text) => markdown(text, { name: "a.md", link: (to) => to, code: (body) => `<pre>${body}</pre>` });
const p = (html) => `<p>${html}</p>`;

const GOOD = [
    ["**Up to `BLK_UNSTABLE`**", p("<strong>Up to <code>BLK_UNSTABLE</code></strong>")],
    ["**`a`** b **`c`**", p("<strong><code>a</code></strong> b <strong><code>c</code></strong>")],
    ["*`x`* and *a `x`*", p("<em><code>x</code></em> and <em>a <code>x</code></em>")],
    ["**a `` ` `` `**`**", p("<strong>a <code>`</code> <code>**</code></strong>")],
    ["**a *b*** and *a **b** c*", p("<strong>a <em>b</em></strong> and <em>a <strong>b</strong> c</em>")],
    ["***x***", p("<em><strong>x</strong></em>")],
    ["**a [b `c`](d.md)**", p('<strong>a <a href="d.md">b <code>c</code></a></strong>')],
    ["``` `` ``` and `` a`b ``", p("<code>``</code> and <code>a`b</code>")],
    ["2 * 3, row_height, a & b, x[1], ~5, `<b>`, \\*a\\*, \\<b>", p("2 * 3, row_height, a &amp; b, x[1], ~5, <code>&lt;b&gt;</code>, *a*, &lt;b&gt;")],
    ["In the year\n1984. A paragraph", p("In the year\n1984. A paragraph")],
    ["A list\n1. from one", `${p("A list")}\n<ol><li>from one</li></ol>`],
    ["A list\n- of points", `${p("A list")}\n<ul><li>of points</li></ul>`],
    ["3. three\n4. four", '<ol start="3"><li>three</li><li>four</li></ol>'],
    ["# C#", '<h1 id="c">C#</h1>'],
    ["# C ##", '<h1 id="c">C</h1>'],
    ["a\n***\nb", `${p("a")}\n<hr>\n${p("b")}`],
    ["<!-- a\nb -->\nc", p("c")],
];
for (const [text, wanted] of GOOD) assert.equal(read(text).html, wanted, text);
const ids = (text) => read(text).sections.slice(1).map(({ id }) => id);
assert.deepEqual(ids("# a\n# a\n# a-1\n# a"), ["a", "a-1", "a-1-1", "a-2"]); // As GitHub names them.

// The text, the line, and a part of what is said.
const WRONG = [
    ["![a picture](a.png)", 1, "a picture"], ['a\n[a](b.md "title")', 2, "a link"], ["[a][one]", 1, "a link"], ["[a](<b c>)", 1, "a link"],
    ["a [^1]", 1, "a note"], ["_x_", 1, "`_`"], ["a __x__", 1, "`_`"], ["~~x~~", 1, "crossed"], ["~x~", 1, "crossed"],
    ["&copy;", 1, "its name"], ["&#169;", 1, "its name"], ["a <kbd>", 1, "HTML"], ["<br>", 1, "HTML"], ["a <!-- b -->", 1, "HTML"],
    ["- a\n- [ ] x", 2, "a box"], ["a\n=====", 2, "a title"], ["a\n-----", 2, "a title"], ["a\n\n    code", 3, "its blanks"],
    ["- a\n\n      code\n", 3, "its blanks"], ["a\n\n  # b", 3, "after blanks"], ["a\n\n<!-- b", 3, "does not end"],
    ["<!-- a --> b", 1, "after a comment"], ["a `b", 1, "a code"], ["a ``b` c", 1, "a code"], ["**a", 1, "`*`"], ["a\nb **c** d*e", 2, "`*`"],
    ["a  \nb", 1, "last blanks"], ["a\\\nb", 1, "by hand"], ["```\na", 1, "does not end"], ["```c a\n```", 1, "more than its language"],
    ["> a\nb", 2, "a quote"], ["> a\n>\n> - b\n> - **c", 4, "`*`"], ["- a\n  b\n\n  c **d", 4, "`*`"], ["a | b\n--- | ---", 2, "a table"],
    ["| a | b |\n| --- | --- |\n| c |", 3, "other cells"], ["| a | b |\n| --- | --- |\n| c | d |\n| e | **f |", 4, "`*`"],
    ["| a |\n| --: |\n| b |", 2, "a side"], ["| a |\n| --- |\nb", 3, "a row"], ["# **a", 1, "`*`"],
];
for (const [text, line, what] of WRONG) {
    assert.throws(() => read(text), ({ message }) => message.startsWith(`a.md:${line}: `) && message.includes(what), text);
}

// Random texts --------------------------------------------------------------------------------------

function make(seed) {
    let state = seed * 2654435761 % 2 ** 32 || 1;
    const below = (end) => {
        state ^= state << 13; state ^= state >>> 17; state ^= state << 5;
        return (state >>> 0) % end;
    };
    const oneOf = (list) => list[below(list.length)];
    // One piece: what is written, and its HTML. A mark does not go inside of the same one.
    const piece = (inside, deep) => {
        const kind = below(deep === 0 ? 3 : 6);
        if (kind === 0) return oneOf([["a_b", "a_b"], ["c", "c"], ["\\*", "*"], ["1 < 2", "1 &lt; 2"], ["&", "&amp;"], ["é.", "é."]]);
        if (kind === 1) return oneOf([["`x`", "<code>x</code>"], ["`**`", "<code>**</code>"], ["`` ` ``", "<code>`</code>"], ["`](`", "<code>](</code>"]]);
        const mark = [null, null, null, ["**", "strong"], ["*", "em"], ["[", "a"]][kind];
        if (!mark || inside.includes(mark[1])) return ["word", "word"];
        let [text, html] = several([...inside, mark[1]], deep - 1);
        // `***a***` has two answers, and CommonMark has the other one.
        if (/^\*.*\*$/s.test(text)) [text, html] = [`w ${text}`, `w ${html}`];
        return mark[1] === "a" ? [`[${text}](b.md#c)`, `<a href="b.md#c">${html}</a>`]
            : [`${mark[0]}${text}${mark[0]}`, `<${mark[1]}>${html}</${mark[1]}>`];
    };
    const several = (inside, deep) => {
        const all = Array.from({ length: 1 + below(4) }, () => piece(inside, deep));
        const blank = oneOf([" ", " ", "\n"]);
        return [0, 1].map((index) => all.map((one) => one[index]).join(blank));
    };
    const block = () => {
        const [text, html] = several([], 3);
        const flat = [text.replaceAll("\n", " "), html.replaceAll("\n", " ")];
        return oneOf([[text, p(html)], [`- ${flat[0]}\n- b`, `<ul><li>${flat[1]}</li><li>b</li></ul>`],
            [`> ${flat[0]}`, `<blockquote>${p(flat[1])}</blockquote>`]]);
    };
    const all = Array.from({ length: 1 + below(4) }, block);
    // Two lists together are one.
    const apart = all.flatMap((one) => [one, ["end", p("end")]]);
    return [apart.map(([text]) => text).join("\n\n"), apart.map(([, html]) => html).join("\n")];
}
const first = Number(process.argv[2] ?? 1);
for (let seed = first; seed < first + 3000; seed += 1) {
    const [text, wanted] = make(seed);
    let html;
    try {
        ({ html } = read(text));
    } catch (error) {
        html = error.message;
    }
    assert.equal(html, wanted, `seed ${seed}:\n${text}\n`);
}
console.log(`${GOOD.length} texts, ${WRONG.length} that are wrong, and 3000 random ones`);
