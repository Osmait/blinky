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
if (!chromium && process.env.CI) {
    console.error("CHROMIUM does not say where a browser is, and nobody would see that it was skipped");
    process.exit(1);
}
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
    // A group of its own, so that all of its processes can be ended.
    "about:blank"], { stdio: ["ignore", "ignore", "ignore", "pipe", "pipe"], detached: true });

// The protocol of the browser -----------------------------------------------------------------------

const waiting = new Map();
const problems = [];
const asked = []; // The questions of the page, and what a person says to all of them.
let says = true;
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
        if (message.method === "Page.javascriptDialogOpening") {
            asked.push(message.params.message || message.params.type);
            send("Page.handleJavaScriptDialog", { accept: says });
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

const ROWS = `[...document.querySelectorAll(".bk-row")].map((row) => row.textContent)`;

// Asks until it is so, for ten seconds: a page paints some time after a key.
async function until(expression, expected, seconds = 10) {
    let found;
    for (const end = Date.now() + 1000 * seconds; Date.now() < end;) {
        assert.deepEqual(problems, []);
        found = await evaluate(expression);
        try {
            assert.deepEqual(found, expected);
            return;
        } catch {
            await new Promise((resolve) => { setTimeout(resolve, 20); });
        }
    }
    // What the page says and asked tells which of its steps never came.
    const state = await evaluate(`[document.getElementById("name")?.textContent,
        document.getElementById("notice")?.textContent, document.visibilityState]`);
    assert.deepEqual(found, expected, `${expression}: ${JSON.stringify([state, asked])}`);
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
        const texts = document.createTreeWalker(document.querySelectorAll(".bk-row")[${row}],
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

async function mouse(type, at, clickCount = 1, { alt = false } = {}) {
    await send("Input.dispatchMouseEvent", { type, ...at, button: "left", clickCount,
        modifiers: alt ? 1 : 0, buttons: type === "mouseReleased" ? 0 : 1 });
}

// What a person does ----------------------------------------------------------------------------

async function edits() {
    await until(`${ROWS}[1]`, "function greet(name) {");
    await until(`document.querySelector(".bk-type-keyword")?.textContent`, "function");
    await key("End", { ctrl: true });
    await write("if (a) {");
    await key("Enter");
    await write("b");
    await until(`${ROWS}.slice(7)`, ["if (a) {", "    b", "}"]);
    await key("a", { ctrl: true });
    await until(`document.querySelectorAll(".bk-selection").length`, 10);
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
    await until(`document.querySelectorAll(".bk-selection").length`, 2);
    await evaluate(`document.querySelector(".bk-fold").click()`);
    await until(`${ROWS}.length`, 6);
    await evaluate(`document.querySelector(".bk-fold").click()`);
    await until(`${ROWS}.length`, 10);
}

// With Alt, the mouse is of the last cursor, and the others stay where they are.
async function addsCursors() {
    const text = ["abc def ghi", "second line here", "third one", "fourth one"];
    await choose(`[${JSON.stringify(text.join("\n"))}]`, "cursors.txt");
    await until(ROWS, text);
    const press = async (from, to, times = 1) => {
        for (let count = 1; count <= times; count += 1) {
            await mouse("mousePressed", from, count, { alt: true });
            if (count === times) await mouse("mouseMoved", to, count, { alt: true });
            await mouse("mouseReleased", count === times ? to : from, count, { alt: true });
        }
    };
    const written = async (letter, rows) => {
        await write(letter);
        await until(ROWS, rows);
        await key("z", { ctrl: true });
        await until(ROWS, text);
    };
    const first = await pixel(0, 5);
    const click = async () => {
        await mouse("mousePressed", first);
        await mouse("mouseReleased", first);
        await until(`document.getElementById("state").textContent`, "Line 1, column 6");
    };
    // A hand that moves one pixel.
    await click();
    const at = await pixel(2, 3);
    await press(at, { x: at.x + 1, y: at.y });
    await written("#", ["abc d#ef ghi", text[1], "thi#rd one", text[3]]);
    // One that selects, by letters, by words and by lines.
    await click();
    await press(at, await pixel(2, 7));
    await written("#", ["abc d#ef ghi", text[1], "thi#ne", text[3]]);
    await click();
    await press(at, await pixel(2, 7), 2);
    await written("#", ["abc d#ef ghi", text[1], "#", text[3]]);
    await click();
    await press(at, { x: at.x + 1, y: at.y }, 3);
    await written("#", ["abc d#ef ghi", text[1], "#fourth one"]);
}

// Shift is still down after a capital letter, and with it an arrow does something else.
async function holdsShift() {
    await choose(`["abc def\\nghi"]`, "shift.txt");
    await until(ROWS, ["abc def", "ghi"]);
    await key("ArrowRight");
    await key("ArrowRight");
    await key("Backspace", { shift: true });
    await until(ROWS, ["ac def", "ghi"]);
    await key("ArrowDown", { shift: true, alt: true });
    await until(ROWS, ["ac def", "ac def", "ghi"]);
    await until(`document.getElementById("state").textContent`, "Line 2, column 2");
    await key("ArrowUp", { shift: true, alt: true });
    await until(ROWS, ["ac def", "ac def", "ac def", "ghi"]);
    await until(`document.getElementById("state").textContent`, "Line 2, column 2");
    await key("ArrowUp", { alt: true });
    await key("ArrowRight", { shift: true });
    await until(`document.querySelectorAll(".bk-selection").length`, 1);
    await key("Escape", { shift: true });
    await until(`document.querySelectorAll(".bk-selection").length`, 0);
    await write("A");
    // The browser writes this one, so it needs its letter.
    await send("Input.dispatchKeyEvent", { type: "keyDown", key: "Enter", text: "\r", modifiers: 8,
        windowsVirtualKeyCode: CODES.Enter });
    await until(ROWS, ["acA", " def", "ac def", "ac def", "ghi"]);
}

async function finds() {
    await key("Home", { ctrl: true });
    await key("f", { ctrl: true });
    await evaluate(`document.querySelector(".bk-wanted").value = ""`);
    await write("name");
    await until(`document.querySelector(".bk-found").textContent`, "1 of 3");
    await key("Enter");
    await until(`document.querySelector(".bk-found").textContent`, "2 of 3");
    assert.ok(await evaluate(`document.querySelectorAll(".bk-look-match").length > 0`));
    await key("Escape");
    await until(`document.querySelector(".bk-find").hidden`, true);
}

// Where the browser painted each letter of a row, from the left: the letter and its pixel.
async function lettersOf(row) {
    return evaluate(`(() => {
        const texts = document.createTreeWalker(document.querySelectorAll(".bk-row")[${row}],
            NodeFilter.SHOW_TEXT);
        const start = document.querySelector(".bk-code").getBoundingClientRect().left;
        const range = document.createRange();
        const all = [];
        while (texts.nextNode()) {
            const { data } = texts.currentNode;
            for (let at = 0; at < data.length; at += 1) {
                range.setStart(texts.currentNode, at);
                range.setEnd(texts.currentNode, at + 1);
                const { left, width } = range.getBoundingClientRect();
                all.push([data[at], left - start, width]);
            }
        }
        return all.sort((one, other) => one[1] - other[1]);
    })()`);
}

// A tab is as wide on the screen as for the cursor.
async function tabs() {
    await choose(`["a {\\n\\tb\\n\\tc\\n}"]`, "tabs.c");
    await until(`${ROWS}[1]`, "\tb");
    const [, [letter, left]] = await lettersOf(1);
    await key("ArrowDown");
    await key("End");
    await until(`document.getElementById("state").textContent`, "Line 2, column 3");
    const cursor = await evaluate(`parseFloat(document.querySelector(".bk-cursor").style.left)`);
    const [, [, , width]] = await lettersOf(1);
    assert.equal(letter, "b");
    assert.ok(Math.abs(cursor - left - width) < 1, `${letter} is at ${left}, not at ${cursor}`);
}

// Any letters before a tab, also in a row that goes on from the one before: find gives a box to each
// letter, where the core says that it is, and the browser painted the letter there (#815).
async function tabsByChance() {
    const parts = ["\t", "\t", "\t\t", "a", "bc", "word ", " ", "字", "漢字"];
    let state = 815;
    const chance = (count) => {
        state = (Math.imul(state, 1103515245) + 12345) >>> 0;
        return (state >>> 16) % count;
    };
    const line = (count) => Array.from({ length: count }, () => parts[chance(parts.length)]).join("");
    const lines = ["字bc\tx", `  ${"word ".repeat(40)}\tone\ttwo`, "\t\tb",
        ...Array.from({ length: 8 }, () => line(16)), ...Array.from({ length: 2 }, () => line(150))];
    await choose(`["${lines.join("\\n").replaceAll("\t", "\\t")}"]`, "chance.txt");
    await until(`${ROWS}[0]`, lines[0]);
    await evaluate(`document.getElementById("wrap").click()`);
    await until(`${ROWS}.length > ${lines.length + 3}`, true);
    await key("f", { ctrl: true });
    await evaluate(`(() => {
        document.querySelector(".bk-regex").click();
        const wanted = document.querySelector(".bk-wanted");
        wanted.value = "[^\\\\t]"; // A match in each letter that can be seen.
        wanted.dispatchEvent(new Event("input", { bubbles: true }));
    })()`);
    const boxesOf = (row) => `[...new Set([...document.querySelectorAll(".bk-row")[${row}]
        .querySelectorAll(".bk-look-match, .bk-look-matchCurrent")].map(({ style }) => parseFloat(style.left)))]
        .sort((one, other) => one - other)`;
    await until(`${boxesOf(0)}.length`, lines[0].length - 1);
    const rows = await evaluate(`${ROWS}.length`); // Now that the bar of find took some of them.
    let seen = 0;
    for (let row = 0; row < rows; row += 1) {
        const letters = (await lettersOf(row)).filter(([letter]) => letter !== "\t");
        await until(`${boxesOf(row)}.length`, letters.length);
        const boxes = await evaluate(boxesOf(row));
        letters.forEach(([letter, left], at) => assert.ok(Math.abs(left - boxes[at]) < 2,
            `${letter} of the row ${row} is painted at ${left}, and it is at ${boxes[at]}`));
        seen += letters.length;
    }
    assert.ok(seen > 300, `${seen} letters`);
    await evaluate(`document.querySelector(".bk-regex").click()`);
    await key("Escape");
    await evaluate(`document.getElementById("wrap").click()`);
}

// Hebrew: the browser puts its letters where the core says, and the mouse and the cursor go there.
async function ordered() {
    await choose(`["say שלום (3) now\\nab\\nאב"]`, "hebrew.txt");
    await until(`${ROWS}.length`, 3);
    const letters = await lettersOf(0);
    assert.equal(letters.map(([letter]) => letter).join(""), "say )3( םולש now");
    assert.equal(await evaluate(`document.querySelectorAll(".bk-run").length`), 6);
    const places = await evaluate(`[...document.querySelectorAll(".bk-row")[0].children].map(
        (run) => [parseFloat(run.style.left), parseFloat(run.style.width)])`);
    const letterWidth = places[0][1] / 4;
    // Each one goes after the ones at its left. Few fonts for code have Hebrew, and then it comes
    // from another one, whose letters may each have a width of their own.
    const widths = await evaluate(`(() => {
        const pen = document.createElement("canvas").getContext("2d");
        const { fontSize, fontFamily } = getComputedStyle(document.querySelector(".blinky"));
        pen.font = fontSize + " " + fontFamily;
        return [..."say )3( םולש now"].map((letter) => pen.measureText(letter).width);
    })()`);
    let place = 0;
    letters.forEach(([letter, left], column) => {
        assert.ok(Math.abs(left - place) < letterWidth / 4,
            `${letter} is painted at ${left}, and it is at ${place}`);
        place += widths[column];
    });
    // The third line goes from right to left, against its side.
    const [, [, last, one]] = await lettersOf(2);
    const right = await evaluate(`document.querySelector(".bk-code").clientWidth`);
    assert.ok(right - last - one < 2 * letterWidth, `${last} of ${right}`);

    // The cursor at its start is still inside of the page.
    await key("End", { ctrl: true });
    await key("Home");
    await until(`(() => {
        const cursor = document.querySelector(".bk-cursor").getBoundingClientRect();
        const code = document.querySelector(".bk-code").getBoundingClientRect();
        return Math.round(code.right - cursor.right);
    })()`, 0);

    // A click in the right half of the first letter of the word is the place before it.
    const at = await evaluate(`(() => {
        const box = document.querySelectorAll(".bk-run")[3].getBoundingClientRect();
        return { x: box.right - 2, y: box.top + 10 };
    })()`);
    await mouse("mousePressed", at);
    await mouse("mouseReleased", at);
    await until(`document.getElementById("state").textContent`, "Line 1, column 5");
    await key("ArrowRight");
    await key("ArrowRight", { shift: true });
    await until(`document.querySelectorAll(".bk-selection").length`, 1);
    await write("x");
    // The runs from the left, and the letters of each one as they are in the text.
    await until(`${ROWS}[0]`, "say שx)3ום ( now");
    await key("z", { ctrl: true });
    await until(`${ROWS}[0]`, "say )3שלום ( now");
}

// Gives a file as if somebody chose it. `content` is code, for the parts of a `File`.
async function choose(content, name) {
    await evaluate(`(() => {
        const files = new DataTransfer();
        files.items.add(new File(${content}, "${name}"));
        const input = document.getElementById("file");
        input.files = files.files;
        input.dispatchEvent(new Event("change"));
    })()`);
}

const NAME = `document.getElementById("name").textContent`;
const NOTICE = `document.getElementById("notice").textContent`;

// What was not saved is not lost without a question.
async function asks() {
    await until(NAME, "hello.js •");
    const [row] = await evaluate(ROWS);
    says = false;
    await choose(`["other"]`, "other.txt");
    await evaluate("new Promise((resolve) => { setTimeout(resolve, 100); })");
    assert.equal(asked.length, 1);
    assert.deepEqual([await evaluate(NAME), (await evaluate(ROWS))[0]], ["hello.js •", row]);
    await evaluate("location.reload()");
    await evaluate("new Promise((resolve) => { setTimeout(resolve, 100); })");
    assert.deepEqual(asked.slice(1), ["beforeunload"]);
    assert.equal(await evaluate(NAME), "hello.js •");
    says = true;
    await choose(`["other"]`, "other.txt");
    await until(ROWS, ["other"]);
    assert.equal(asked.length, 3);
    // Nothing was changed in this one. It is of Latin-1, and the page says so.
    await choose(`[new Uint8Array([0x63, 0x61, 0x66, 0xE9])]`, "latin1.txt");
    await until(ROWS, ["caf\uFFFD"]);
    assert.equal(asked.length, 3);
    assert.match(await evaluate(NOTICE), /UTF-8/);
    // And one that has two kinds of line endings, or that and something that is not UTF-8.
    await choose(`["a\\r\\nb\\nc\\r\\n"]`, "mixed.txt");
    await until(`${ROWS}[0]`, "a");
    assert.equal(await evaluate(NOTICE),
        "The lines of mixed.txt end in two ways, and saving leaves only CRLF.");
    await choose(`[new Uint8Array([0xE9, 0x0D, 0x0A, 0x0A])]`, "both.txt");
    await until(`${ROWS}[0]`, "\uFFFD");
    assert.match(await evaluate(NOTICE), /UTF-8.* The lines of both.txt end .* only LF\.$/);
}

// What is typed while all is replaced waits for it.
async function waits() {
    await choose(`["x\\n".repeat(30000)]`, "many.txt");
    await until(`${ROWS}[0]`, "x");
    assert.equal(await evaluate(NOTICE), "");
    await key("f", { ctrl: true });
    await evaluate(`(() => {
        document.querySelector(".bk-wanted").value = "x";
        document.querySelector(".bk-instead").value = "yy";
        document.querySelector(".bk-wanted").dispatchEvent(new Event("input", { bubbles: true }));
    })()`);
    await until(`document.querySelector(".bk-found").textContent.endsWith("of 19999")`, true);
    await evaluate(`(() => {
        document.querySelector(".bk-replaceAll").click();
        const keys = document.querySelector(".bk-keys");
        for (const letter of "MY WORK") {
            keys.value += letter; // As a keyboard, which adds to what is there.
            keys.dispatchEvent(new Event("input"));
        }
        keys.dispatchEvent(new KeyboardEvent("keydown", { key: "Enter", bubbles: true }));
    })()`);
    await until(`${ROWS}.slice(0, 3).join("|").includes("MY WORK|")`, true);
    await until(`document.querySelector(".bk-found").textContent`, "No results");
    assert.equal(await evaluate(`${ROWS}.some((row) => row === "x")`), false);
}

// The same when there is no room for what is replaced, and the button is pressed again and again.
async function full() {
    await choose(`["ax\\n".repeat(100000)]`, "full.txt");
    await until(`${ROWS}[0]`, "ax");
    await key("f", { ctrl: true });
    await evaluate(`(() => {
        document.querySelector(".bk-wanted").value = "x";
        document.querySelector(".bk-instead").value = "y".repeat(16000);
        document.querySelector(".bk-wanted").dispatchEvent(new Event("input", { bubbles: true }));
    })()`);
    await until(`document.querySelector(".bk-found").textContent.endsWith("of 19999")`, true);
    // With a clock that is stopped, each `rest` goes on until there is nothing left to do. Without
    // it, that only happens if the last step ends in time. A command of find waits as always.
    await evaluate(`(() => {
        const { now } = Performance.prototype;
        performance.now = () => (new Error().stack.includes("findDo") ? now.call(performance) : 0);
        for (let time = 0; time < 3; time += 1) document.querySelector(".bk-replaceAll").click();
        const keys = document.querySelector(".bk-keys");
        for (const letter of "MY WORK") {
            keys.value += letter; // As a keyboard, which adds to what is there.
            keys.dispatchEvent(new Event("input"));
        }
    })()`);
    await until(`${ROWS}[0].includes("MY WORK")`, true);
    assert.equal(await evaluate(NOTICE), "");
    assert.equal(await evaluate(`${ROWS}[1]`), "ax");
    await evaluate("delete performance.now");
}

// After a failure of the module the text can still be saved, with another name.
async function saves() {
    await evaluate(`(() => {
        HTMLAnchorElement.prototype.click = function () { window.savedAs = this.download; };
        // As if the module had failed, in the middle of what a key does.
        performance.now = () => { throw Object.assign(new Error("a test"), { code: "failure" }); };
        const keys = document.querySelector(".bk-keys");
        keys.dispatchEvent(new KeyboardEvent("keydown", { key: "ArrowUp", bubbles: true }));
        delete performance.now;
    })()`);
    await until(`${NOTICE}.includes("Save")`, true);
    await evaluate(`document.getElementById("save").click()`);
    assert.equal(await evaluate("window.savedAs"), "copy of many.txt");
}

// A file of 100,000 lines.
async function opens() {
    await choose(`[Array.from({ length: 100000 }, (_, line) => "int a" + line + ";").join("\\n")]`,
        "long.c");
    await until(`${ROWS}[0]`, "int a0;");
    await until(`document.getElementById("language").textContent`, "c");
    const at = await pixel(3, 3);
    await send("Input.dispatchMouseEvent", { type: "mouseWheel", ...at, deltaX: 0, deltaY: 2000 });
    await until(`${ROWS}[0]`, "int a100;");
    await key("End", { ctrl: true });
    await until(`${ROWS}.at(-1)`, "int a99999;");
    await until(`document.querySelector(".bk-row:last-child .bk-type-keyword, .bk-row:last-child .bk-type-type") !== null`, true);
    await evaluate(`document.querySelector(".bk-scroll").scrollTop = 0`);
    await until(`${ROWS}[0]`, "int a0;");
}

let failure = null;
try {
    // One of its own: the first one of some browsers is a page of theirs.
    const { browserContextId } = await send("Target.createBrowserContext", {}, undefined);
    const { targetId } = await send("Target.createTarget",
        { url: "about:blank", browserContextId }, undefined);
    session = (await send("Target.attachToTarget", { targetId, flatten: true })).sessionId;
    await send("Runtime.enable");
    await send("Page.enable");
    // The keys here are the ones of Linux and Windows, also if this is a Mac.
    await send("Emulation.setUserAgentOverride",
        { userAgent: await evaluate("navigator.userAgent"), platform: "Linux x86_64" });
    await send("Emulation.setFocusEmulationEnabled", { enabled: true });
    await send("Emulation.setDeviceMetricsOverride",
        { width: 900, height: 500, deviceScaleFactor: 1, mobile: false });
    await send("Page.navigate", { url: `http://127.0.0.1:${server.address().port}/` });
    for (const step of [edits, composes, clicks, finds, asks, addsCursors, holdsShift, tabs,
        tabsByChance, ordered, opens, full, waits, saves]) {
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
// Before the rest, which may fail too.
if (failure !== null) console.error(failure);
if (browser.exitCode === null) {
    // One that lives longer than the first goes on writing in the folder.
    process.kill(-browser.pid, "SIGKILL");
    await ended;
}
server.close();
fs.rmSync(profile, { recursive: true, force: true, maxRetries: 10, retryDelay: 100 });
if (failure !== null) process.exit(1);
