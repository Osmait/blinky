// The package as who installs it has it: `npm pack` makes the file, which is unpacked in a project, and there it is
// used by its name in node and in a worker. Nothing is asked of the network.
//
// Usage: node package.mjs PACKAGE FOLDER HEADER, where FOLDER is emptied and HEADER is `blinky.h`.
import assert from "node:assert/strict";
import { execFileSync } from "node:child_process";
import fs from "node:fs";
import path from "node:path";
import { gzipSync } from "node:zlib";

const [folder, out, header] = process.argv.slice(2).map((name) => path.resolve(name));
const project = path.join(out, "project");
const installed = path.join(project, "node_modules/@osmait/blinky");
fs.rmSync(out, { recursive: true, force: true });
fs.mkdirSync(installed, { recursive: true });

// What goes in ------------------------------------------------------------------------------------------------------

const npm = (...values) => execFileSync("npm", values, { cwd: folder, encoding: "utf8", env: { ...process.env,
    npm_config_cache: path.join(out, "cache"), npm_config_offline: "true", npm_config_update_notifier: "false" } });
const [packed] = JSON.parse(npm("pack", "--json", "--pack-destination", out));
const WANTED = ["LICENSE", "README.md", "THIRD_PARTY_NOTICES.md", "blinky-fast.wasm", "blinky.d.ts", "blinky.js",
    "blinky.wasm", "editor.d.ts", "editor.js", "fast.d.ts", "fast.js", "find.js", "keys.js", "look.js", "memory.js",
    "package.json", "react.d.ts", "react.js"];
assert.deepEqual(packed.files.map((file) => file.path).toSorted(), WANTED.toSorted());
execFileSync("tar", ["-xzf", path.join(out, packed.filename), "-C", installed, "--strip-components", "1"]);

const manifest = JSON.parse(fs.readFileSync(path.join(installed, "package.json"), "utf8"));
const version = ["MAJOR", "MINOR", "PATCH"].map((part) =>
    new RegExp(`#define BLK_VERSION_${part} (\\d+)`).exec(fs.readFileSync(header, "utf8"))[1]).join(".");
assert.equal(manifest.version, version);
// A name with a scope is private in npm, unless it says so. And nobody publishes it by mistake.
assert.deepEqual([manifest.name, manifest.publishConfig, manifest.private], ["@osmait/blinky", { access: "public" }, true]);
assert.equal(manifest.dependencies, undefined);
// Only one file asks for React, and npm does not bring it to who does not have it.
assert.deepEqual([manifest.peerDependencies, manifest.peerDependenciesMeta], [{ react: ">=18" }, { react: { optional: true } }]);
for (const [name, to] of Object.entries(manifest.exports)) {
    for (const file of typeof to === "string" ? [to] : Object.values(to)) {
        assert(fs.existsSync(path.join(installed, file)), `${name} goes to ${file}, which is not there`);
    }
}
// A script that goes to a file that is not in the package, also in its types.
for (const file of WANTED.filter((name) => /\.(js|ts)$/.test(name))) {
    const text = fs.readFileSync(path.join(installed, file), "utf8");
    for (const [, to] of text.matchAll(/(?:from |import\(|new URL\()"(\.[^"]+)"/g)) {
        assert(fs.existsSync(path.join(installed, to)), `${file} asks for ${to}, which is not there`);
    }
    const others = [...text.matchAll(/from "([^."][^"]*)"/g)].map(([, name]) => name);
    assert.deepEqual(others, file.startsWith("react.") ? ["react"] : [], `${file} asks for another package`);
}

// By its name -------------------------------------------------------------------------------------------------------

fs.writeFileSync(path.join(project, "package.json"), '{ "name": "project", "private": true, "type": "module" }\n');
fs.writeFileSync(path.join(project, "use.js"), `
import { load } from "@osmait/blinky";
import { fast } from "@osmait/blinky/fast";
import { create, TYPES, WORDS } from "@osmait/blinky/editor"; // Without a page it says so, and nothing before that.

export async function use(source) {
    const blinky = await load(source);
    const file = blinky.open("let a = 1;", { language: "javascript" });
    const editor = file.editor();
    editor.type("// ");
    const [row] = editor.frame().rows;
    const found = [file.text(), row.content.pieces[0].type];
    editor.close();
    file.close();
    return found;
}
export { create, fast, TYPES, WORDS };
`);
fs.writeFileSync(path.join(project, "worker.js"), `
import { parentPort } from "node:worker_threads";
import { use } from "./use.js";
parentPort.postMessage(await use());
`);
fs.writeFileSync(path.join(project, "main.js"), `
import assert from "node:assert/strict";
import { createRequire } from "node:module";
import { Worker } from "node:worker_threads";
import { create, fast, use } from "./use.js";
const wanted = ["// let a = 1;", "comment.js"];
assert.deepEqual(await use(), wanted);
assert.deepEqual(await use(fast), wanted);
assert.deepEqual(await use(import.meta.resolve("@osmait/blinky/blinky.wasm")), wanted);
await assert.rejects(use(new Uint8Array([60, 33, 100])), { code: "notFound" });
await assert.rejects(create(null), { code: "invalid" });
assert.deepEqual(await new Promise((resolve, reject) => {
    new Worker(new URL("./worker.js", import.meta.url)).on("message", resolve).on("error", reject);
}), wanted);
// Also from who does not write modules.
assert.equal(typeof createRequire(import.meta.url)("@osmait/blinky").load, "function");
console.log("used by its name");
`);
process.stdout.write(execFileSync(process.execPath, ["main.js"], { cwd: project, encoding: "utf8" }));

// The names of the types are the ones of the code.
const types = fs.readFileSync(path.join(installed, "editor.d.ts"), "utf8");
const { WORDS } = await import(path.join(installed, "editor.js"));
const { COLOUR_NAMES, TYPES } = await import(path.join(installed, "look.js"));
const [, words] = /export interface Words {([^]*?)\n}/.exec(types);
assert.deepEqual([...words.matchAll(/^ {4}(\w+): string;/gm)].map(([, name]) => name), Object.keys(WORDS));
const [, colours] = /export type ColourName =([^;]*);/.exec(types);
assert.deepEqual([...colours.matchAll(/"([\w-]+)"/g)].map(([, name]) => name).toSorted(), COLOUR_NAMES.toSorted());
for (const colour of Object.values(TYPES)) assert(["strong", "emphasis", ...COLOUR_NAMES].includes(colour), colour);

const KB = (bytes) => `${Math.round(bytes / 1000)} KB`;
const scripts = ["blinky.js", "memory.js", "editor.js", "find.js", "keys.js", "look.js"]
    .map((name) => fs.readFileSync(path.join(installed, name)));
console.log(`the package: ${KB(packed.size)}, and ${KB(packed.unpackedSize)} in the disk. The scripts of an editor: ${
    KB(gzipSync(Buffer.concat(scripts), { level: 9 }).length)} with gzip`);
fs.rmSync(path.join(out, "cache"), { recursive: true, force: true });
