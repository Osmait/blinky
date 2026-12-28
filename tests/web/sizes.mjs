// The sizes that `docs/guide/web.md` says are the ones of the module, more or less.
// Usage: node tests/web/sizes.mjs GUIDE COLUMN FILE ROW [FILE ROW]...
//
// COLUMN is the title of the build in the table, as `wasm`, and ROW is how a row starts.
import fs from "node:fs";
import { gzipSync } from "node:zlib";

// A module grows a little with most of the commits. This is when a person would choose otherwise.
const APART = 0.05;

const [guide, column, ...files] = process.argv.slice(2);
const cells = (line) => line.split("|").slice(1, -1).map((cell) => cell.trim());
const lines = fs.readFileSync(guide, "utf8").split("\n");
const start = lines.findIndex((line) => line.startsWith("| Languages |"));
if (start < 0) throw new Error(`${guide} has no table of sizes`);
const at = cells(lines[start]).indexOf(`\`${column}\``);
if (at < 0) throw new Error(`the table has no column of ${column}`);
if (files.length === 0 || files.length % 2 !== 0) throw new Error("a file and its row go together");

const number = (cell) => Number(/^([\d,]+) KB$/.exec(cell)[1].replaceAll(",", ""));
let wrong = 0;
for (let index = 0; index < files.length; index += 2) {
    const [file, title] = files.slice(index, index + 2);
    const row = lines.slice(start).find((line) => line.startsWith(`| ${title} |`));
    if (row === undefined) throw new Error(`the table has no row of ${title}`);
    const bytes = fs.readFileSync(file);
    for (const [step, size] of [bytes.length, gzipSync(bytes, { level: 9 }).length].entries()) {
        const said = number(cells(row)[at + step]);
        const is = Math.round(size / 1000);
        if (Math.abs(is - said) <= said * APART) continue;
        const how = step === 0 ? "" : " with gzip";
        console.error(`${column}, ${title}${how}: the guide says ${said} KB, and it is ${is} KB`);
        wrong += 1;
    }
}
process.exitCode = wrong === 0 ? 0 : 1;
