// The files that `build.mjs` made, without a browser: every link goes somewhere, nothing is asked of another
// server, and each number of the home page is in the page that it comes from.
//
// Usage: node files.mjs FOLDER
import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { words } from "../words.mjs";

const ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "../..");
const folder = path.resolve(process.argv[2]);
const wrong = [];
const all = fs.readdirSync(folder, { recursive: true }).map(String)
    .filter((name) => fs.statSync(path.join(folder, name)).isFile());
const read = (name) => fs.readFileSync(path.join(folder, name), "utf8");

const unescaped = (text) => text.replaceAll("&amp;", "&").replaceAll("&quot;", '"');
const anchors = new Map();
const anchorsOf = (name) => {
    if (!anchors.has(name)) anchors.set(name, new Set([...read(name).matchAll(/ id="([^"]+)"/g)].map(([, id]) => id)));
    return anchors.get(name);
};
function linkCheck(from, to) {
    if (/^(https:\/\/|mailto:)/.test(to)) return;
    if (to.startsWith("/")) wrong.push(`${from}: ${to} is only good at the root of a server`);
    const [address, anchor] = to.split("#");
    const target = address === "" ? from : path.normalize(path.join(path.dirname(from), decodeURIComponent(address)));
    if (target.startsWith("..") || !fs.existsSync(path.join(folder, target))) wrong.push(`${from}: nothing at ${to}`);
    else if (anchor && target.endsWith(".html") && !anchorsOf(target).has(anchor)) wrong.push(`${from}: no part ${to}`);
}

const titles = new Map();
for (const name of all.filter((one) => one.endsWith(".html"))) {
    const html = read(name);
    for (const [, to] of html.matchAll(/ (?:href|src)="([^"]*)"/g)) linkCheck(name, unescaped(to));
    // A link may go out. What the page loads may not.
    for (const [tag] of html.matchAll(/<(?:script|img|iframe|link)\b[^>]*https?:[^>]*>/g)) {
        if (!tag.includes('rel="canonical"')) wrong.push(`${name}: it asks another server: ${tag}`);
    }
    for (const [what, pattern] of [["title", /<title>([^<]+)</], ["description", /name="description" content="([^"]+)"/],
        ["picture", /property="og:image" content="([^"]+)"/], ["first title", /<h1/], ["language", /<html lang="en"/]]) {
        if (!pattern.test(html)) wrong.push(`${name}: it has no ${what}`);
    }
    const [, title] = /<title>([^<]+)</.exec(html) ?? [];
    if (titles.has(title)) wrong.push(`${name}: the same title as ${titles.get(title)}`);
    titles.set(title, name);
    const ids = [...html.matchAll(/ id="([^"]+)"/g)].map(([, id]) => id);
    if (new Set(ids).size !== ids.length) wrong.push(`${name}: two parts have the same id`);
    // What Markdown leaves behind when nobody understood it.
    const seen = html.replace(/<(pre|code|script|style|textarea)\b[^]*?<\/\1>/g, "").replace(/<[^>]*>/g, " ");
    const [left] = /.{0,30}(?:\*\*|`|\]\(|~~|!\[|&amp;\w+;|&lt;!--|^\s*\|).{0,30}/m.exec(seen) ?? [];
    if (left) wrong.push(`${name}: Markdown that nobody read: ${left.trim()}`);
}
for (const name of all.filter((one) => one.endsWith(".css"))) {
    if (/url\(["']?(https?:)?\/|@import/.test(read(name))) wrong.push(`${name}: it asks another server, or its root`);
}
// The Markdown beside each page, and what is for agents.
for (const name of all.filter((one) => one.endsWith(".md") && one.includes("docs/"))) {
    let isCode = false;
    for (const line of read(name).split("\n")) {
        if (/^\s*(```|~~~)/.test(line)) isCode = !isCode;
        if (isCode) continue;
        for (const [, to] of line.replace(/`[^`]*`/g, "").matchAll(/\]\(([^()\s]+)\)/g)) linkCheck(name, to.split("#")[0] || "#");
    }
    if (!all.includes(name.replace(/\.md$/, ".html"))) wrong.push(`${name}: it has no page`);
}
const list = read("llms.txt");
const address = /<loc>([^<]+)<\/loc>/.exec(read("sitemap.xml"))[1];
if (!/^# Blinky\n\n> .+\n/.test(list)) wrong.push("llms.txt: it does not start with a title and a paragraph");
for (const [, to] of list.matchAll(/\]\(([^)]+)\)/g)) {
    if (!to.startsWith(address) || !all.includes(to.slice(address.length))) wrong.push(`llms.txt: nothing at ${to}`);
}
for (const [, to] of read("sitemap.xml").matchAll(/<loc>([^<]+)</g)) {
    const page = to.slice(address.length).replace(/(^|\/)$/, "$1index.html");
    if (!all.includes(page)) wrong.push(`sitemap.xml: nothing at ${to}`);
}
if (!all.includes("picture.png")) wrong.push("it has no picture for links");
// Every page of the guide is here.
for (const page of fs.readdirSync(path.join(ROOT, "docs/guide")).filter((one) => one.endsWith(".md") && one !== "README.md")) {
    if (!all.includes(`docs/guide/${page}`)) wrong.push(`${page} of the guide is not in the site`);
    if (!list.includes(`docs/guide/${page})`)) wrong.push(`llms.txt does not have ${page}`);
}
// Nothing is carried that no page asks for.
const sheets = all.filter((name) => name.endsWith(".css")).map(read).join("\n");
for (const name of all.filter((one) => one.endsWith(".woff2"))) {
    if (!sheets.includes(path.basename(name))) wrong.push(`${name}: no style uses it`);
}
for (const one of ["robots.txt", "llms-full.txt"]) if (!all.includes(one)) wrong.push(`there is no ${one}`);
if (!read("robots.txt").includes(`Sitemap: ${address}sitemap.xml`)) wrong.push("robots.txt does not say where the site map is");

// The numbers. Each range is the least and the most of the p99 of the rows that say so in the measures.
const measured = fs.readFileSync(path.join(ROOT, "docs/benchmarks/phase-4-monaco.md"), "utf8");
const has = (text, where = measured, from = "phase-4-monaco.md") => { if (!where.includes(text)) wrong.push(`${from} does not say ${text}`); };
const PARTS = { "Opening the file": "Open", "Typing a letter": "Typing", "Scrolling a page": "Scroll of a page" };
for (const [name, ...ranges] of words.speed.rows) {
    const [part] = measured.split(`### ${PARTS[name]}\n`)[1].split("\n### ");
    const rows = [...part.matchAll(/^\| code 52000l[^|]*\|([^|]*)\|([^|]*)\|/gm)];
    ranges.forEach((range, column) => {
        const all = rows.map((row) => Number(row[column + 1].split("/").at(-1)));
        const said = range.split(" to ");
        [Math.min(...all), Math.max(...all)].forEach((number, index) => {
            const half = 0.5 / 10 ** (said[index].split(".")[1] ?? "").length;
            if (Math.abs(number - Number(said[index])) > half + 1e-9) {
                wrong.push(`${name}: the home page says ${said[index]}, and the measures ${number}`);
            }
        });
    });
}
has("Ryzen 5 5600X"); has("December 23, 2026"); has("160 MiB");
has("116,571 sessions", fs.readFileSync(path.join(ROOT, "docs/criteria.md"), "utf8"), "criteria.md");
const NOT_LANGUAGES = new Set(["all.c", "files.c", "of_file.c"]);
const languages = fs.readdirSync(path.join(ROOT, "grammars")).filter((name) => name.endsWith(".c") && !NOT_LANGUAGES.has(name)).length;
if (!JSON.stringify(words).includes(` ${languages} languages`)) wrong.push(`there are ${languages} languages, and the home page does not say it`);
const header = fs.readFileSync(path.join(ROOT, "include/blinky.h"), "utf8");
const [major, minor] = ["MAJOR", "MINOR"].map((part) => new RegExp(`BLK_VERSION_${part} (\\d+)`).exec(header)[1]);
if (!words.state.includes(`Version ${major}.${minor}.`)) wrong.push(`the version is ${major}.${minor}`);

// Nobody's folders or addresses. A license has the address that its author wrote in it.
for (const name of all.filter((one) => /\.(html|md|js|mjs|json|txt|css|xml|svg)$/.test(one) && !/OFL\.txt$|THIRD_PARTY|third_party/.test(one))) {
    const [found] = /\/home\/[a-z]\w*\/|\/Users\/[A-Za-z]\w*\/|C:\\Users/.exec(read(name)) ?? [];
    if (found) wrong.push(`${name}: it has the folder of a person, ${found}`);
}

console.log(wrong.length === 0 ? `${all.length} files, and every link goes somewhere` : wrong.slice(0, 60).join("\n"));
process.exit(wrong.length === 0 ? 0 : 1);
