// The code of `docs/guide/web.md` in node: it runs, and prints what the page says.
//
// Usage: node tests/web/guide.mjs PAGE FOLDER, the second one being the package.
import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath, pathToFileURL } from "node:url";

const [page, folder] = process.argv.slice(2);

// The lines of the blocks of a language, also of the ones in a comment, each one in its place.
function blocks(language) {
    let inside = null;
    let found = 0;
    const lines = fs.readFileSync(page, "utf8").split("\n").map((line) => {
        if (inside === null) {
            const start = line.match(/^(?:```|<!-- )(\w+)$/);
            if (start === null) return "";
            inside = { isWanted: start[1] === language, end: line[0] === "`" ? "```" : "-->" };
            if (inside.isWanted) found += 1;
            return "";
        }
        if (line !== inside.end) return inside.isWanted ? line : "";
        inside = null;
        return "";
    });
    assert.equal(inside, null, "a block without an end");
    assert.ok(found > 0, `no block of ${language}`);
    return lines;
}

const address = pathToFileURL(path.resolve(folder, "blinky.js")).href;
const code = blocks("js").join("\n");
assert.ok(code.includes('"./blinky/blinky.js"'), "the page loads the package");
const file = path.join(folder, "..", "guide_web.mjs");
fs.writeFileSync(file, code.replaceAll('"./blinky/blinky.js"', JSON.stringify(address)));

// The part of a browser that the page needs: files that come by their address.
globalThis.fetch = async (url) => new Response(fs.readFileSync(fileURLToPath(url)),
    { headers: { "Content-Type": "application/wasm" } });
const printed = [];
console.log = (...values) => printed.push(values.join(" "));
await import(pathToFileURL(path.resolve(file)).href);
assert.deepEqual(printed, blocks("output").filter((line) => line !== ""));
