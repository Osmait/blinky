// `examples/web` in Chromium, with the keyboard and the mouse of the browser. `CHROMIUM` says where
// it is, as for the oracle, and without it this test is skipped. It speaks with the browser through
// a pipe, so it needs nothing else.
//
// Usage: node page.mjs FOLDER
import assert from "node:assert/strict";
import { spawn } from "node:child_process";
import fs from "node:fs";
import http from "node:http";
import os from "node:os";
import path from "node:path";

const folder = process.argv[2];
const chromium = process.env.CHROMIUM;
if (!chromium) {
    console.log("SKIPPED: CHROMIUM does not say where a browser is");
    process.exit(0);
}

const TYPES = { ".html": "text/html", ".js": "text/javascript", ".wasm": "application/wasm" };
const server = http.createServer((request, response) => {
    const name = path.normalize(new URL(request.url, "http://a").pathname).replace(/\/$/, "/index.html");
    const file = path.join(folder, name);
    if (!fs.existsSync(file)) {
        response.writeHead(404).end();
        return;
    }
    response.writeHead(200, { "Content-Type": TYPES[path.extname(file)] ?? "text/plain" });
    response.end(fs.readFileSync(file));
});
await new Promise((resolve) => server.listen(0, "127.0.0.1", resolve));

const profile = fs.mkdtempSync(path.join(os.tmpdir(), "blinky-page-"));
const browser = spawn(chromium, ["--headless", "--remote-debugging-pipe", "--no-sandbox",
    "--no-first-run", "--disable-extensions", "--disable-background-networking", "--disable-sync",
    // It never leaves this computer.
    "--host-resolver-rules=MAP * ~NOTFOUND, EXCLUDE 127.0.0.1", `--user-data-dir=${profile}`,
    "about:blank"], { stdio: ["ignore", "ignore", "ignore", "pipe", "pipe"] });

// The protocol of the browser -----------------------------------------------------------------------

const waiting = new Map();
const problems = [];
let session;
let number = 0;
let rest = "";
browser.stdio[4].setEncoding("utf8").on("data", (data) => {
    const parts = (rest + data).split("\0");
    rest = parts.pop();
    for (const message of parts.map((part) => JSON.parse(part))) {
        const one = waiting.get(message.id);
        waiting.delete(message.id);
        if (message.error) one?.reject(new Error(message.error.message));
        else one?.resolve(message.result);
        if (message.method === "Runtime.exceptionThrown") {
            const { exceptionDetails: details } = message.params;
            problems.push(details.exception?.description ?? details.text);
        }
    }
});
browser.on("exit", () => {
    for (const { reject } of waiting.values()) reject(new Error("the browser ended"));
});

function send(method, params = {}, sessionId = session) {
    return new Promise((resolve, reject) => {
        number += 1;
        waiting.set(number, { resolve, reject });
        browser.stdio[3].write(`${JSON.stringify({ id: number, method, params, sessionId })}\0`);
    });
}

async function evaluate(expression) {
    const { result, exceptionDetails } = await send("Runtime.evaluate",
        { expression, awaitPromise: true, returnByValue: true });
    if (exceptionDetails) throw new Error(exceptionDetails.exception?.description);
    return result.value;
}

const ROWS = `[...document.querySelectorAll("#rows .row")].map((row) => row.textContent)`;

// Asks until it is so, for ten seconds: a page paints some time after a key.
async function until(expression, expected) {
    let found;
    for (const end = Date.now() + 10000; Date.now() < end;) {
        assert.deepEqual(problems, []);
        found = await evaluate(expression);
        try {
            assert.deepEqual(found, expected);
            return;
        } catch {
            await new Promise((resolve) => { setTimeout(resolve, 20); });
        }
    }
    assert.deepEqual(found, expected, expression);
}

const CODES = { Enter: 13, Backspace: 8, Tab: 9, Escape: 27, End: 35, Home: 36, ArrowLeft: 37,
    ArrowUp: 38, ArrowRight: 39, ArrowDown: 40 };

async function key(name, { ctrl = false, shift = false, alt = false } = {}) {
    const modifiers = (alt ? 1 : 0) + (ctrl ? 2 : 0) + (shift ? 8 : 0);
    const code = CODES[name] ?? name.toUpperCase().charCodeAt(0);
    const one = { key: name, modifiers, windowsVirtualKeyCode: code };
    await send("Input.dispatchKeyEvent", { type: "rawKeyDown", ...one });
    await send("Input.dispatchKeyEvent", { type: "keyUp", ...one });
}

async function write(text) {
    for (const letter of text) {
        await send("Input.dispatchKeyEvent", { type: "keyDown", key: letter, text: letter });
        await send("Input.dispatchKeyEvent", { type: "keyUp", key: letter });
    }
}

// The pixel of a letter of a row, in its left half, where the browser painted it.
async function pixel(row, column) {
    return evaluate(`(() => {
        const texts = document.createTreeWalker(document.querySelectorAll("#rows .row")[${row}],
            NodeFilter.SHOW_TEXT);
        let left = ${column};
        while (texts.nextNode() && left >= texts.currentNode.length) {
            left -= texts.currentNode.length;
        }
        const range = document.createRange();
        range.setStart(texts.currentNode, left);
        range.setEnd(texts.currentNode, left + 1);
        const box = range.getBoundingClientRect();
        return { x: box.left + box.width / 4, y: box.top + box.height / 2 };
    })()`);
}

async function mouse(type, at, clickCount = 1) {
    await send("Input.dispatchMouseEvent",
        { type, ...at, button: "left", buttons: type === "mouseReleased" ? 0 : 1, clickCount });
}

// What a person does ----------------------------------------------------------------------------

async function edits() {
    await until(`${ROWS}[1]`, "function greet(name) {");
    await until(`document.querySelector("#rows .keyword")?.textContent`, "function");
    await key("End", { ctrl: true });
    await write("if (a) {");
    await key("Enter");
    await write("b");
    await until(`${ROWS}.slice(7)`, ["if (a) {", "    b", "}"]);
    await key("a", { ctrl: true });
    await until(`document.querySelectorAll(".selection").length`, 10);
    await write("x");
    await until(ROWS, ["x"]);
    await key("z", { ctrl: true });
    await until(`${ROWS}.length`, 10);
}

// An input method writes a word, changes it, and leaves it.
async function composes() {
    await key("a", { ctrl: true });
    await send("Input.imeSetComposition", { text: "に", selectionStart: 1, selectionEnd: 1 });
    await send("Input.imeSetComposition", { text: "にほ", selectionStart: 2, selectionEnd: 2 });
    await until(ROWS, ["にほ"]);
    await send("Input.insertText", { text: "日本" });
    await until(ROWS, ["日本"]);
    await key("z", { ctrl: true });
    await until(`${ROWS}.length`, 10);
}

async function clicks() {
    const start = await pixel(1, 9);
    await mouse("mousePressed", start);
    await mouse("mouseReleased", start);
    await until(`document.getElementById("state").textContent`, "Line 2, column 10");
    await mouse("mousePressed", start, 2);
    await mouse("mouseReleased", start, 2);
    await write("hello");
    await until(`${ROWS}[1]`, "function hello(name) {");
    const end = await pixel(2, 4);
    await mouse("mousePressed", start);
    await mouse("mouseMoved", end);
    await mouse("mouseReleased", end);
    await until(`document.querySelectorAll(".selection").length`, 2);
    await evaluate(`document.querySelector("#margin .fold").click()`);
    await until(`${ROWS}.length`, 6);
    await evaluate(`document.querySelector("#margin .fold").click()`);
    await until(`${ROWS}.length`, 10);
}

async function finds() {
    await key("Home", { ctrl: true });
    await key("f", { ctrl: true });
    await evaluate(`document.getElementById("wanted").value = ""`);
    await write("name");
    await until(`document.getElementById("found").textContent`, "1 of 3");
    await key("Enter");
    await until(`document.getElementById("found").textContent`, "2 of 3");
    assert.ok(await evaluate(`document.querySelectorAll(".match").length > 0`));
    await key("Escape");
    await until(`document.getElementById("find").hidden`, true);
}

// A file of 100,000 lines, which is given as if somebody chose it.
async function opens() {
    await evaluate(`(() => {
        const lines = Array.from({ length: 100000 }, (_, line) => "int a" + line + ";");
        const files = new DataTransfer();
        files.items.add(new File([lines.join("\\n")], "long.c"));
        const input = document.getElementById("file");
        input.files = files.files;
        input.dispatchEvent(new Event("change"));
    })()`);
    await until(`${ROWS}[0]`, "int a0;");
    await until(`document.getElementById("language").textContent`, "c");
    const at = await pixel(3, 3);
    await send("Input.dispatchMouseEvent", { type: "mouseWheel", ...at, deltaX: 0, deltaY: 2000 });
    await until(`${ROWS}[0]`, "int a100;");
    await key("End", { ctrl: true });
    await until(`${ROWS}.at(-1)`, "int a99999;");
    await until(`document.querySelector("#rows .row:last-child .keyword, #rows .row:last-child .type") !== null`, true);
    await evaluate(`document.getElementById("bar").scrollTop = 0`);
    await until(`${ROWS}[0]`, "int a0;");
}

let failure = null;
try {
    let page;
    for (let turn = 0; turn < 100 && !page; turn += 1) {
        const { targetInfos } = await send("Target.getTargets", {}, undefined);
        page = targetInfos.find(({ type }) => type === "page");
        if (!page) await new Promise((resolve) => { setTimeout(resolve, 50); });
    }
    const { targetId } = page;
    session = (await send("Target.attachToTarget", { targetId, flatten: true })).sessionId;
    await send("Runtime.enable");
    await send("Emulation.setFocusEmulationEnabled", { enabled: true });
    await send("Emulation.setDeviceMetricsOverride",
        { width: 900, height: 500, deviceScaleFactor: 1, mobile: false });
    await send("Page.navigate", { url: `http://127.0.0.1:${server.address().port}/` });
    for (const step of [edits, composes, clicks, finds, opens]) {
        await step();
        console.log(step.name);
    }
    if (process.env.BLINKY_PICTURE) {
        const { data } = await send("Page.captureScreenshot");
        fs.writeFileSync(process.env.BLINKY_PICTURE, Buffer.from(data, "base64"));
    }
} catch (error) {
    failure = error;
}
const ended = new Promise((resolve) => { browser.on("exit", resolve); });
if (browser.exitCode === null) {
    browser.kill();
    await ended;
}
server.close();
fs.rmSync(profile, { recursive: true, force: true, maxRetries: 5 });
if (failure !== null) {
    console.error(failure);
    process.exit(1);
}
