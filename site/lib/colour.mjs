// The colours of a text, which Blinky itself gives: the same module that the page loads, here in node.
import fs from "node:fs";
import path from "node:path";
import { pathToFileURL } from "node:url";
import { escape } from "./markdown.mjs";

const NAMES = { sh: "shell", js: "javascript", jsx: "javascript", ts: "typescript", h: "c", py: "python", md: "markdown", yml: "yaml" };
const ROW = 10;

export async function colourist(folder) {
    const { load, themed } = await import(pathToFileURL(path.join(folder, "blinky.js")));
    const { TYPES } = await import(pathToFileURL(path.join(folder, "look.js")));
    const blinky = await load(fs.readFileSync(path.join(folder, "blinky.wasm")));

    // The HTML of each line.
    function linesOf(text, name) {
        const language = NAMES[name] ?? name;
        if (!blinky.languages.includes(language)) return text.replace(/\n$/, "").split("\n").map(escape);
        const file = blinky.open(text.replace(/\n$/, ""), { language, cursors: 10 });
        const height = ROW * file.linesCount;
        const editor = file.editor({ width: 20_000, height: 100 * ROW, rowHeight: ROW, letterWidth: 8, rowBytesMax: 10_000 });
        editor.focus(false);
        editor.fold("unfoldAll");
        while (!editor.rest(50)) continue;
        const lines = [];
        for (let top = 0; top < height; top += 100 * ROW) {
            editor.scroll(top);
            for (const row of editor.frame().rows) {
                lines[row.line] = row.content.pieces.map((piece) => {
                    const colour = themed(TYPES, piece.type);
                    const looks = piece.looks.filter((look) => /^bracket(\d|Alone)$/.test(look)).map((look) => `l-${look}`);
                    const names = [...(colour ? [`t-${colour}`] : []), ...looks].join(" ");
                    return names === "" || piece.text.trim() === "" ? escape(piece.text)
                        : `<span class="${names}">${escape(piece.text)}</span>`;
                }).join("");
            }
        }
        editor.close();
        const { linesCount } = file;
        file.close();
        if (lines.length !== linesCount || lines.includes(undefined)) {
            throw new Error(`${language}: ${lines.length} of ${linesCount} lines came out`);
        }
        return lines;
    }

    return {
        linesOf,
        languages: blinky.languages,
        block(text, language) {
            const label = language === "output" ? "What it prints" : "Code";
            return `<div class="code${language === "output" ? " output" : ""}"><pre tabindex="0" role="group" aria-label="${label}">` +
                `<code>${linesOf(text, language).join("\n")}</code></pre></div>`;
        },
    };
}
