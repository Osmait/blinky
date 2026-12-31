// Makes the web site: node site/build.mjs [--option a|b|c] [--package FOLDER] [--out FOLDER] [--address URL]
//
// Without `--option` it makes the three designs, each one a whole site, in `options/` of the folder.
// `--package` is the package for the web, which `cmake --preset wasm` builds. README.md says the rest.
import fs from "node:fs";
import path from "node:path";
import zlib from "node:zlib";
import { fileURLToPath, pathToFileURL } from "node:url";
import { parseArgs } from "node:util";
import { colourist } from "./lib/colour.mjs";
import { kit } from "./lib/home.mjs";
import { escape, markdown, plainOf } from "./lib/markdown.mjs";
import { files as rawFiles, groups } from "./lib/pages.mjs";
import { files as demo, words } from "./words.mjs";

const HERE = path.dirname(fileURLToPath(import.meta.url));
const ROOT = path.dirname(HERE);
const SOURCE = "https://github.com/Osmait/blinky/blob/main/";
const MARK = ".made-by-blinky-site"; // Only a folder that has it is emptied.
const DESCRIPTION_MOST = 200; // Letters: a search shows no more.
const DESIGNS = ["a", "b", "c"];
const GUIDE = "docs/guide/README.md";

const { values: asked } = parseArgs({ options: { option: { type: "string" },
    package: { type: "string", default: path.join(ROOT, "build/wasm/site-package") },
    out: { type: "string", default: path.join(ROOT, "build/site") },
    address: { type: "string", default: "https://osmait.github.io/blinky/" } } });
if (asked.option !== undefined && !DESIGNS.includes(asked.option)) throw new Error(`there is no design ${asked.option}`);
if (!fs.existsSync(path.join(asked.package, "blinky.wasm"))) {
    throw new Error(`${asked.package} has no blinky.wasm. Build it: cmake --preset wasm && cmake --build --preset wasm`);
}
const ADDRESS = asked.address.replace(/\/*$/, "/");
const read = (name) => fs.readFileSync(path.join(ROOT, name), "utf8");
const colour = await colourist(path.resolve(asked.package));

// The pages ---------------------------------------------------------------------------------------

// Where a page of the repository is in the site, without its ending. The index of the guide is the one
// of all the documentation.
const placeOf = (source) => source === GUIDE ? "docs/index"
    : source.startsWith("docs/") ? source.replace(/\.md$/, "") : `docs/${source.replace(/\.md$/, "").toLowerCase()}`;

function pagesList() {
    // The index of the guide says the order, and what each page is for.
    const guide = [...read(GUIDE).matchAll(/^\d+\. \[([^\]]+)\]\(([\w-]+\.md)\): ([\s\S]*?)(?=^\d+\. |\n\n)/gm)]
        .map(([, , file, about]) => [`docs/guide/${file}`, plainOf(about).replace(/\.$/, "")]);
    const there = fs.readdirSync(path.join(ROOT, "docs/guide")).filter((name) => name.endsWith(".md") && name !== "README.md");
    const left = there.filter((name) => !guide.some(([source]) => source === `docs/guide/${name}`));
    if (left.length > 0) throw new Error(`${GUIDE} does not list ${left.join(", ")}`);
    return groups.flatMap((group) => {
        const listed = group.isGuide ? [...group.pages, ...guide]
            : group.folder ? fs.readdirSync(path.join(ROOT, group.folder)).filter((name) => name.endsWith(".md")).sort()
                .map((name) => [`${group.folder}/${name}`, null]) : group.pages;
        return listed.map(([source, about]) => {
            const text = read(source);
            const title = plainOf(/^# (.+)$/m.exec(text)[1]);
            return { source, text, group, title: source === GUIDE ? "The guide" : title, place: placeOf(source),
                about: about ?? "" };
        });
    });
}
const pages = pagesList();
const placed = new Map(pages.map((page) => [page.source, page.place]));
const raw = new Map(rawFiles.map(([source]) => [source, source === "LICENSE" ? "LICENSE.txt" : source]));

// A link of a page of the repository, from a place of the site. What is not in the site is at GitHub.
function linkFrom(from, place, ending = ".html") {
    const relative = (target) => {
        const way = path.posix.relative(path.posix.dirname(place), target);
        return way === "" ? path.posix.basename(target) : way;
    };
    return (to) => {
        if (/^(https?:|mailto:|#)/.test(to)) return to;
        const [name, anchor] = to.split("#");
        const target = path.posix.normalize(path.posix.join(path.posix.dirname(from), name)).replace(/\/$/, "");
        const end = anchor === undefined ? "" : `#${anchor}`;
        if (placed.has(target)) return relative(placed.get(target) + ending) + end;
        if (placed.has(`${target}/README.md`)) return relative(placed.get(`${target}/README.md`) + ending) + end;
        if (raw.has(target)) return relative(raw.get(target)) + end;
        if (["llms.txt", "llms-full.txt"].includes(target)) return relative(target);
        if (!fs.existsSync(path.join(ROOT, target))) throw new Error(`${from} has a link to ${to}, which is not there`);
        const isFolder = fs.statSync(path.join(ROOT, target)).isDirectory();
        return (isFolder ? SOURCE.replace("/blob/", "/tree/") : SOURCE) + target + end;
    };
}

for (const page of pages) {
    page.link = linkFrom(page.source, page.place);
    Object.assign(page, markdown(page.text, { link: page.link, code: (text, language) => colour.block(text, language) }));
    // An ADR has no line about it in a list. Before its first part it only says its state, so it is that part.
    const said = page.about || page.sections.find(({ level, text }) => level === 2 && text !== "").text;
    page.description = said.length <= DESCRIPTION_MOST ? said
        : /^.{40,}?\.(?= )/.exec(said.slice(0, DESCRIPTION_MOST))?.[0] ?? `${said.slice(0, said.lastIndexOf(" ", DESCRIPTION_MOST))} …`;
}

// Writing -----------------------------------------------------------------------------------------

function folderReady(folder) {
    if (fs.existsSync(folder) && fs.readdirSync(folder).length > 0) {
        if (!fs.existsSync(path.join(folder, MARK))) throw new Error(`${folder} has something else inside`);
        fs.rmSync(folder, { recursive: true });
    }
    fs.mkdirSync(folder, { recursive: true });
    fs.writeFileSync(path.join(folder, MARK), "Everything here is made by site/build.mjs, which empties it first.\n");
}

function headOf({ title, description, place, up, styles, design, isHome = false }) {
    const url = ADDRESS + place.replace(/(^|\/)index\.html$/, "$1");
    return `<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>${escape(title)}</title>
<meta name="description" content="${escape(description)}">
<link rel="canonical" href="${url}">
<link rel="icon" href="${up}icon.svg" type="image/svg+xml">
<meta property="og:type" content="website">
<meta property="og:title" content="${escape(title)}">
<meta property="og:description" content="${escape(description)}">
<meta property="og:url" content="${url}">
<meta property="og:image" content="${ADDRESS}picture.png">
<meta property="og:image:alt" content="${escape(words.headline.join(" "))}">
<meta name="twitter:card" content="summary_large_image">
${design.dark ? `<meta name="theme-color" media="(prefers-color-scheme: dark)" content="${design.dark}">\n` : ""}<meta name="theme-color" content="${design.color}">
${isHome ? "" : `<link rel="alternate" type="text/markdown" href="${path.posix.basename(place).replace(/\.html$/, ".md")}">\n`}${
        design.fonts.filter(({ isFirst }) => isFirst).map(({ file }) =>
            `<link rel="preload" href="${up}fonts/${file}" as="font" type="font/woff2" crossorigin>\n`).join("")}${
        styles.map((name) => `<link rel="stylesheet" href="${up}${name}">\n`).join("")}${
        design.early ? `<script>${design.early}</script>\n` : ""}</head>
`;
}

function pageHtml(page, design) {
    const up = path.posix.relative(path.posix.dirname(page.place), "") || ".";
    const base = `${up}/`;
    const relative = (place) => path.posix.relative(path.posix.dirname(page.place), place) || path.posix.basename(place);
    const at = pages.indexOf(page);
    const [before, after] = [pages[at - 1], pages[at + 1]];
    const list = groups.map((group) => {
        const own = pages.filter((one) => one.group === group);
        const isOpen = !group.isOptional || own.includes(page);
        return `<details${isOpen ? " open" : ""}><summary>${escape(group.title)}</summary><ul>${own.map((one) =>
            `<li><a href="${relative(`${one.place}.html`)}"${one === page ? ' aria-current="page"' : ""}>${escape(one.title)}</a></li>`)
            .join("")}</ul></details>`;
    }).join("\n");
    const parts = page.sections.filter(({ level }) => level === 2 || level === 3);
    const contents = parts.length < 2 ? "" : `<nav class="contents" aria-label="On this page"><p>On this page</p><ul>${
        parts.filter(({ level }) => level === 2 || parts.length < 24).map(({ level, title, id }) =>
            `<li class="level${level}"><a href="#${id}">${escape(title)}</a></li>`).join("")}</ul></nav>`;
    const home = `${base}index.html`;
    return `${headOf({ title: `${page.title} · Blinky`, description: page.description, place: `${page.place}.html`,
        up: base, styles: ["theme.css", "editor/colours.css", "docs.css"], design })}<body class="docs">
<a class="skip" href="#content">Go to the text</a>
<header class="top"><a class="brand" href="${home}">Blinky</a>
<div class="search" data-search="${base}search.json" data-base="${base}" hidden><label for="search">Search</label>
<input id="search" type="search" autocomplete="off" spellcheck="false" aria-controls="found" placeholder="Search the documentation">
<div id="found" hidden></div></div>
<nav aria-label="Site"><a href="${base}docs/index.html">Documentation</a><a href="https://github.com/Osmait/blinky">GitHub</a></nav></header>
<div class="body">
<nav class="pages" aria-label="Documentation"><details class="all" open><summary>All the pages</summary>
${list}
</details></nav>
<main id="content"><article>
${page.html}
</article>
<footer class="after"><p class="from"><a href="${page.place.split("/").at(-1)}.md">This page as Markdown</a> <a href="${SOURCE}${page.source}">Its source on GitHub</a></p>
<nav aria-label="Before and after">${before ? `<a rel="prev" href="${relative(`${before.place}.html`)}"><span>Before</span> ${escape(before.title)}</a>` : "<span></span>"}${
        after ? `<a rel="next" href="${relative(`${after.place}.html`)}"><span>Next</span> ${escape(after.title)}</a>` : ""}</nav>
<p class="license">${escape(words.end.license)}</p></footer></main>
${contents}
</div>
<script type="module" src="${base}docs.js"></script>
</body>
</html>
`;
}

// The same text, with links that are good where it is now.
const markdownOf = (page) => {
    const link = linkFrom(page.source, page.place, ".md");
    let isCode = false;
    return page.text.split("\n").map((line) => {
        if (/^\s*(```|~~~)/.test(line)) isCode = !isCode;
        return isCode ? line : line.replace(/(`[^`]*`)|\]\(([^()\s]+)\)/g, (all, code, to) => code ? all : `](${link(to)})`);
    }).join("\n");
};

function llms() {
    const line = ({ title, place, description }) => `- [${title}](${ADDRESS}${place}.md): ${description.replace(/\.$/, "")}`;
    const parts = groups.filter(({ isOptional }) => !isOptional).map((group) =>
        `## ${group.title}\n\n${pages.filter((page) => page.group === group).map(line).join("\n")}\n`);
    const headers = rawFiles.map(([source, about]) => `- [${path.posix.basename(source)}](${ADDRESS}${raw.get(source)}): ${about}`);
    const optional = pages.filter(({ group }) => group.isOptional).map(line);
    return `# Blinky\n\n> ${words.lead} ${words.state} MIT license.\n\n` +
        "An app gives it an allocator, opens a document, an editor over it and a view over the editor, sends one command for " +
        "each thing that a person does, and paints the rows of each frame. Everything outside of the stable part needs " +
        `\`#define BLK_UNSTABLE\`. The code of each page of the guide is compiled and run by a test. All the pages in one file: ${ADDRESS}llms-full.txt\n\n` +
        `${parts.join("\n")}\n## Headers\n\n${headers.join("\n")}\n\n## Optional\n\n${optional.join("\n")}\n`;
}

const icon = (design) => `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 32 32"><rect width="32" height="32" rx="6" fill="${
    design.color}"/><rect x="8" y="7" width="4" height="18" fill="${design.mark}"/><rect x="15" y="17" width="10" height="4" fill="${design.mark}"/></svg>\n`;

async function siteMake(out, name) {
    folderReady(out);
    const write = (file, content) => {
        const target = path.join(out, file);
        fs.mkdirSync(path.dirname(target), { recursive: true });
        fs.writeFileSync(target, content);
    };
    const copy = (from, file) => {
        fs.mkdirSync(path.dirname(path.join(out, file)), { recursive: true });
        fs.copyFileSync(from, path.join(out, file));
    };
    const { design, home } = await import(pathToFileURL(path.join(HERE, "options", name, "home.mjs")));

    const parts = kit({ link: linkFrom("README.md", "index.html"), colour });
    write("index.html", `${headOf({ title: words.title, description: words.description, place: "index.html", up: "",
        styles: ["theme.css", "editor/colours.css", "editor/editor.css", "home.css"], design, isHome: true })}${home(parts)}</html>\n`);
    for (const file of ["theme.css", "home.css", "home.js", "picture.png"]) {
        const from = path.join(HERE, "options", name, file);
        if (fs.existsSync(from)) copy(from, file);
    }
    for (const file of ["docs.css", "docs.js"]) copy(path.join(HERE, "docs", file), file);
    for (const file of ["editor.js", "editor.css", "colours.css", "theme.js"]) copy(path.join(HERE, "editor", file), `editor/${file}`);
    write("editor/files.js", `export const files = ${JSON.stringify(demo)};\n`);
    for (const { file } of design.fonts) copy(path.join(HERE, "fonts", file), `fonts/${file}`);
    copy(path.join(HERE, "fonts/OFL.txt"), "fonts/OFL.txt");
    write("icon.svg", icon(design));

    for (const file of ["blinky.js", "memory.js", "blinky.d.ts", "LICENSE", "THIRD_PARTY_NOTICES.md", "blinky.wasm"]) {
        copy(path.join(asked.package, file), `blinky/${file}`);
    }
    write("blinky/blinky.wasm.bin", zlib.gzipSync(fs.readFileSync(path.join(asked.package, "blinky.wasm")), { level: 9 }));

    for (const page of pages) {
        write(`${page.place}.html`, pageHtml(page, design));
        write(`${page.place}.md`, markdownOf(page));
    }
    for (const [source, place] of raw) copy(path.join(ROOT, source), place);
    write("search.json", JSON.stringify(pages.map(({ title, place, sections }) => [title, `${place}.html`,
        sections.filter(({ text, title: part }) => text !== "" || part !== "").map(({ title: part, id, text }) => [part, id, text])])));
    write("llms.txt", llms());
    write("llms-full.txt", `# Blinky: the whole documentation\n\n> ${words.lead} ${words.state}\n\n${pages.map((page) =>
        `<page source="${page.source}" address="${ADDRESS}${page.place}.html">\n\n${markdownOf(page).trim()}\n\n</page>\n`).join("\n")}`);
    write("sitemap.xml", `<?xml version="1.0" encoding="UTF-8"?>\n<urlset xmlns="http://www.sitemaps.org/schemas/sitemap/0.9">\n${
        ["", ...pages.map(({ place }) => `${place}.html`.replace("docs/index.html", "docs/"))].map((place) => `<url><loc>${ADDRESS}${place}</loc></url>`).join("\n")}\n</urlset>\n`);
    write("robots.txt", `User-agent: *\nAllow: /\nSitemap: ${ADDRESS}sitemap.xml\n`);
    return design;
}

if (asked.option !== undefined) {
    await siteMake(asked.out, asked.option);
} else {
    folderReady(asked.out);
    const designs = [];
    for (const name of DESIGNS) {
        if (!fs.existsSync(path.join(HERE, "options", name, "home.mjs"))) continue;
        designs.push([name, await siteMake(path.join(asked.out, "options", name), name)]);
    }
    fs.writeFileSync(path.join(asked.out, "index.html"), `<!doctype html><html lang="en"><meta charset="utf-8"><meta name="viewport" content="width=device-width">
<title>Blinky: the designs to choose from</title><style>body{font:18px/1.5 system-ui;margin:3rem auto;max-width:40rem;padding:0 1rem}li{margin:1rem 0}</style>
<h1>The designs to choose from</h1><p>Each one is the whole site, with the same words and the same editor.</p><ul>${designs.map(([name, { title, idea }]) =>
        `<li><a href="options/${name}/index.html">${name.toUpperCase()}: ${escape(title)}</a><br>${escape(idea)}</li>`).join("")}</ul></html>\n`);
}
console.log(`${pages.length} pages in ${path.relative(process.cwd(), asked.out)}`);
