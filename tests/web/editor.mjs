// `@osmait/blinky/editor` in a page that has nothing else, in Chromium. The page only takes scripts and styles
// of its own files (`Content-Security-Policy`), as many sites do. `CHROMIUM` says where the browser is,
// and without it this is skipped.
//
// Usage: node editor.mjs PACKAGE PART, where PART is one of the names of `parts`, or nothing for all.
import assert from "node:assert/strict";
import fs from "node:fs";
import http from "node:http";
import path from "node:path";
import { browserStart } from "../../site/tests/browser.mjs";

const [, , folder, only] = process.argv;
const chromium = process.env.CHROMIUM;
if (!chromium) {
    console[process.env.CI ? "error" : "log"]("SKIPPED: CHROMIUM does not say where a browser is");
    process.exit(process.env.CI ? 1 : 0);
}

const TYPES = { ".js": "text/javascript", ".wasm": "application/wasm", ".css": "text/css" };
const PAGE = `<!doctype html><html lang="en"><title>An editor</title><link rel="stylesheet" href="/page.css">
<body><button id="before">Before</button><div id="one"></div><button id="after">After</button><div id="two"></div>`;
// With the rules that many pages have for everything.
const STYLES = `* { margin: 0; padding: 0; box-sizing: border-box; } textarea, input { width: 100%; padding: 9px; }
#one, #two { width: 700px; height: 300px; } .small { width: 300px !important; }`;
let asked = [];
const server = http.createServer((request, response) => {
    const { pathname } = new URL(request.url, "http://a");
    asked.push(pathname);
    const give = (type, content) => response.writeHead(200, { "Content-Type": type,
        "Content-Security-Policy":
            "default-src 'none'; script-src 'self' 'wasm-unsafe-eval'; style-src 'self'; connect-src 'self'; img-src data:",
    }).end(content);
    if (pathname === "/") return give("text/html; charset=utf-8", PAGE);
    if (pathname === "/page.css") return give("text/css", STYLES);
    if (pathname === "/nothing.wasm") return give("text/html", PAGE);
    const file = path.join(folder, path.normalize(pathname));
    if (!fs.existsSync(file)) return response.writeHead(404).end();
    return give(TYPES[path.extname(file)] ?? "text/plain", fs.readFileSync(file));
});
await new Promise((resolve) => { server.listen(0, "127.0.0.1", resolve); });
const address = `http://127.0.0.1:${server.address().port}/`;
const browser = await browserStart(chromium);

// The names of the page: `make` puts an editor in `#one`, and `rows` are the ones of the screen.
const HELP = `Object.assign(window, {
    $: (one) => document.querySelector(one),
    async make(options, place = "#one") {
        const { create } = await import("/editor.js");
        window.editor = await create($(place), options);
        window.heard = [];
        for (const type of ["change", "focus", "blur", "refused", "failure"]) {
            editor.on(type, () => heard.push(type));
        }
        return "made";
    },
    rows: (place = "#one") => [...document.querySelectorAll(place + " .bk-row")]
        .sort((a, b) => parseFloat(a.style.top) - parseFloat(b.style.top)).map((row) => row.textContent),
    middle: (one) => { const { left, top, width, height } = $(one).getBoundingClientRect(); return [left + width / 2, top + height / 2]; },
    // The pixel of a letter of a row, in its left half, where the browser painted it.
    pixel(row, column) {
        const all = [...document.querySelectorAll("#one .bk-row")].sort((a, b) => parseFloat(a.style.top) - parseFloat(b.style.top));
        const texts = document.createTreeWalker(all[row], NodeFilter.SHOW_TEXT);
        while (texts.nextNode() && column >= texts.currentNode.length) column -= texts.currentNode.length;
        const range = document.createRange();
        range.setStart(texts.currentNode, column);
        range.setEnd(texts.currentNode, column + 1);
        const { left, top, width, height } = range.getBoundingClientRect();
        return [left + width / 4, top + height / 2];
    },
    said: () => $("#one .bk-says").textContent.trim(),
    // The events of a browser, with what it does to the textarea before each input event. A browser that \`hears\` ends the
    // word when a script changes the textarea, as WebKit and Chromium do, and only the next letters are of another one. One
    // that does not says all of the word again. \`app\` is a step where the app does something, and \`change\` is the same inside of the
    // next event \`change\`.
    play(steps, hears = false) {
        const keys = $("#one .bk-keys");
        let before = null; // What it had when the composition started, or null.
        let value = keys.value;
        const stops = [];
        let [whole, past] = ["", ""]; // The word, and what it had when it ended for a browser that hears.
        const rest = (text) => past !== "" && text?.startsWith(past) ? text.slice(past.length) : text;
        const say = (type, data) => keys.dispatchEvent(new CompositionEvent("composition" + type, { data, bubbles: true }));
        for (const [type, one, data = null] of steps) {
            if (type === "app") {
                one();
                continue;
            }
            if (type === "change") {
                const stop = editor.on("change", () => { stop(); one(); });
                stops.push(stop);
                continue;
            }
            // Not between what the word is now and its input event: then it writes the word all the same.
            if (hears && type !== "input" && before !== null && keys.value !== value) {
                before = value = keys.value;
                past = whole;
                if (type !== "end") say("start", "");
            }
            if (type === "key") {
                keys.dispatchEvent(new KeyboardEvent("keydown", { key: one, keyCode: 229, isComposing: before !== null, bubbles: true, cancelable: true }));
            } else if (type === "input") {
                if (/omposition/.test(one) && before !== null) keys.value = before + (rest(data) ?? "");
                else if (one === "insertText") keys.value += data;
                else if (one === "insertReplacementText") keys.value = keys.value.slice(0, -1) + data;
                else if (one === "deleteContentBackward") keys.value = keys.value.slice(0, -1);
                value = keys.value;
                keys.dispatchEvent(new InputEvent("input", { inputType: one, data: rest(data), isComposing: before !== null, bubbles: true }));
            } else {
                if (type === "start") before = one.length > 0 ? keys.value.slice(0, -one.length) : keys.value;
                if (type === "start") [value, past] = [keys.value, ""];
                if (type === "end") before = null;
                whole = one;
                say(type, rest(one));
            }
        }
        for (const stop of stops) stop(); // There was no change after it.
    },
}) && "ready"`;

let isWrong = false;
const tests = [];
const test = (part, name, body, options = {}) => tests.push({ part, name, body, options });

// Answers when an expression of the page is what is wanted.
async function same(page, expression, wanted) {
    try {
        await page.until(`JSON.stringify(${expression}) === ${JSON.stringify(JSON.stringify(wanted))}`, 5);
    } catch {
        assert.deepEqual(await page.evaluate(expression), wanted);
    }
}
const make = (page, options, place = "#one") =>
    page.evaluate(`make(${JSON.stringify(options)}, ${JSON.stringify(place)})`);

const CODE = 'function hello(name) {\n    return "a";\n}\n';

// Writing -----------------------------------------------------------------------------------------

test("writing", "the keyboard", async (page) => {
    await make(page, { text: CODE, language: "javascript" });
    await same(page, "rows()", ["function hello(name) {", '    return "a";', "}", ""]);
    await same(page, "$('#one .bk-type-keyword').textContent", "function");
    await page.evaluate("editor.focus()");
    await same(page, "[editor.hasFocus, heard]", [true, ["focus"]]);
    await page.key("End", { ctrl: true });
    await page.write("if (a) {");
    await page.key("Enter");
    await page.write("b");
    await same(page, "rows().slice(3)", ["if (a) {", "    b", "}"]);
    await same(page, "editor.text", `${CODE}if (a) {\n    b\n}`);
    await same(page, "heard.filter((one) => one === 'change').length", 10);
    // Words, with and without selecting, and the ones of `docs/guide/keys.md`.
    await page.key("Home", { ctrl: true });
    await page.key("ArrowRight", { ctrl: true, shift: true });
    await same(page, "editor.core.copied().text", "function");
    await page.key("ArrowDown", { alt: true });
    await same(page, "rows()[1]", "function hello(name) {");
    await page.key("z", { ctrl: true });
    await page.key("Enter", { ctrl: true });
    await same(page, "rows()[1].trim()", "");
    await page.key("z", { ctrl: true });
    await page.key("k", { ctrl: true, shift: true });
    await same(page, "rows()[0]", '    return "a";');
    await page.key("z", { ctrl: true });
    await same(page, "rows()[0]", "function hello(name) {");
    // The style of the page for every textarea does not make this one larger.
    assert.deepEqual(await page.evaluate("[$('#one .bk-keys').offsetWidth, getComputedStyle($('#one .bk-keys')).paddingLeft]"), [1, "0px"]);
});

test("writing", "an input method, and a telephone that deletes", async (page) => {
    await make(page, { text: "ab" });
    await page.evaluate("editor.focus()");
    await page.key("a", { ctrl: true });
    await page.say("Input.imeSetComposition", { text: "に", selectionStart: 1, selectionEnd: 1 });
    await page.say("Input.imeSetComposition", { text: "にほ", selectionStart: 2, selectionEnd: 2 });
    await same(page, "rows()", ["にほ"]);
    await page.say("Input.insertText", { text: "日本" });
    await same(page, "editor.text", "日本");
    // The key of a telephone has no name, and only the text says what it did.
    await page.evaluate("document.execCommand('delete')");
    await same(page, "editor.text", "日");
    await page.key("z", { ctrl: true });
    await page.key("z", { ctrl: true });
    await same(page, "editor.text", "ab");
});

// Each engine says in its own way what an input method wrote. The ones of WebKit were seen in Safari on a Mac
// (issues #831 and #832), but for the syllable of Korean, of which only the text was seen. The ones of
// Chromium were seen on Linux, with `Input.imeSetComposition`. The ones of Firefox and of Android are as the
// documents of both say, and nobody saw them for this.
const composed = (...words) => words.flatMap((word) => [["update", word], ["input", "insertCompositionText", word]]);
const key = (name) => ["key", name];
const WAYS = [
    // The text of the end is the one that was chosen, and the key that chose it comes after it.
    ["WebKit", "a word of Chinese that a space chooses", "你好", [["start", ""], ...composed("n", "ni", "ni h", "ni ha", "ni hao"),
        ["input", "insertFromComposition", "你好"], ["end", "你好"], key(" ")]],
    ["WebKit", "a word of Japanese that Enter accepts", "日本", [["start", ""], ...composed("に", "にほ", "日本"),
        ["input", "insertFromComposition", "日本"], ["end", "日本"], key("Enter")]],
    ["WebKit", "one that Escape takes back", "", [["start", ""], ...composed("g", "ご"),
        ["input", "deleteCompositionText"], ["end", ""], key("Escape")]],
    ["WebKit", "one that Backspace takes back", "", [["start", ""], ...composed("ㅎ"),
        ["input", "deleteCompositionText"], ["end", ""], key("Backspace")]],
    ["WebKit", "a syllable of Korean, and the space that ends it", "글 ", [["start", ""], ...composed("ㄱ", "그", "글"),
        ["input", "insertFromComposition", "글 "], ["end", "글 "], key(" ")]],
    // The end says nothing, and the word stays in the textarea. Seen in WebKit, as the next one (issue #844).
    ["WebKit", "a word whose focus goes away", "にほ", [["start", ""], ...composed("に", "にほ"), ["end", ""]]],
    ["WebKit", "a dead key whose focus goes away", "´", [["start", ""], ...composed("´"), ["end", ""]]],
    ["WebKit", "a word that comes only at the end", "你", [["start", ""], ["input", "insertFromComposition", "你"], ["end", "你"], key(" ")]],
    ["WebKit", "an accent that is chosen while its letter is held", "café",
        [..."cafe"].map((letter) => ["input", "insertText", letter]).concat([["input", "insertReplacementText", "é"]])],
    // With the arrows it is a composition over the letter before, as `textAreaInput.ts` of Monaco says.
    ["Chromium on a Mac", "an accent that is chosen with the arrows", "café", [["input", "insertText", "cafe"],
        ["start", " "], ...composed("è", "é"), ["end", "é"]]],
    ["Chromium on a Mac", "an accent that is looked at and left", "cafe", [["input", "insertText", "cafe"],
        ["start", " "], ...composed("è", " "), ["end", " "]]],
    ["Chromium", "a word of Japanese that Enter accepts", "日本", [key("Process"), ["start", ""], ...composed("に", "にほ", "日本"),
        key("Enter"), ["end", "日本"]]],
    ["Chromium", "one that Escape takes back", "", [["start", ""], ...composed("ご", ""), key("Escape"), ["end", ""]]],
    ["Firefox", "a word of Japanese that Enter accepts", "日本", [["start", ""], ...composed("に", "日本"), key("Enter"),
        ["end", "日本"], ["input", "insertCompositionText", "日本"]]],
    ["Firefox", "one that Escape takes back", "", [["start", ""], ...composed("ご"), key("Escape"), ["update", ""], ["end", ""],
        ["input", "insertCompositionText", ""]]],
    ["Android", "a word that is a composition until its space", "hi a", [key("Unidentified"), ["start", ""], ...composed("h", "hi"),
        ["end", "hi"], key("Unidentified"), ["input", "insertText", " "], ["start", ""], ...composed("a"), ["end", "a"]]],
    ["Android", "a letter less, in the word and out of it", "h", [["start", ""], ...composed("h", "ho", "h"), ["end", "h"],
        ["input", "insertText", "x"], key("Unidentified"), ["input", "deleteContentBackward"]]],
];
for (const [engine, what, wanted, steps] of WAYS) {
    test("writing", `${engine}: ${what}`, async (page) => {
        await make(page, { text: "one \n" });
        await page.evaluate("(() => { editor.focus(); editor.run('lineEnd'); })()");
        await page.evaluate(`play(${JSON.stringify(steps)})`);
        await same(page, "editor.text", `one ${wanted}\n`);
        // What comes next is as always.
        await page.write("z");
        await same(page, "editor.text", `one ${wanted}z\n`);
        await page.key("Enter");
        await same(page, "editor.text", `one ${wanted}z\n\n`);
        // And undo takes back all of it.
        await page.evaluate("(() => { while (editor.run('undo') === 'ok'); })()");
        await same(page, "editor.text", "one \n");
    });
}

// What a field of the browser has after the same events: what comes takes the place of the word, and nothing else changes it.
function fieldOf(steps) {
    let text = "";
    let [start, over] = ["", ""]; // What there was before the word, and the letter that it is over.
    for (const [type, one, data] of steps) {
        if (type === "start") [start, over] = one === " " ? [text.slice(0, -1), text.slice(-1)] : [text, ""];
        else if (type !== "input") continue;
        else if (/omposition/.test(one)) text = start + (over !== "" && data === " " ? over : data ?? "");
        else if (one === "insertText") text += data;
        else if (one === "insertReplacementText") text = text.slice(0, -1) + data;
        else if (one === "deleteContentBackward") text = text.slice(0, -1);
    }
    return text;
}

test("writing", "the focus goes away in any moment of a word, and the text is the one of a field", async (page) => {
    let count = 0;
    await make(page, { text: "" });
    for (const [engine, what, wanted, steps] of WAYS) {
        assert.equal(fieldOf(steps), wanted, `${engine}: ${what}`);
        for (let at = 1; at <= steps.length; at += 1) {
            const past = steps.slice(0, at);
            const last = past.findLast(([type]) => type !== "key" && type !== "input");
            // Between what the word is and its input event nothing comes.
            if (last === undefined || last[0] === "end" || past.at(-1)[0] === "update") continue;
            // WebKit says nothing at the end, and the others say the word.
            const all = [...past, ["end", engine === "WebKit" || last[0] === "start" ? "" : last[1]]];
            assert.equal(await page.evaluate(`(() => {
                editor.text = "one \\n";
                editor.core.select([{ cursor: 4 }]);
                editor.focus();
                play(${JSON.stringify(all)});
                $("#after").focus();
                return editor.text;
            })()`), `one ${fieldOf(all)}
`, `${engine}: ${what}, step ${at}`);
            count += 1;
        }
    }
    assert(count > 30, "it tried something");
    // And with the one of this browser.
    await page.evaluate("(() => { editor.text = 'one \\n'; editor.core.select([{ cursor: 4 }]); editor.focus(); })()");
    await page.say("Input.imeSetComposition", { text: "にほ", selectionStart: 2, selectionEnd: 2 });
    await page.evaluate("$('#after').focus()");
    await same(page, "editor.text", "one にほ\n");
    await page.evaluate("editor.focus()");
    await page.write("z");
    await same(page, "editor.text", "one にほz\n");
});

test("writing", "an accent with several cursors, and an input method over what is selected", async (page) => {
    await make(page, { text: "\n\n" });
    await page.evaluate("(() => { editor.focus(); editor.run('addDown'); })()");
    await page.evaluate("play([['input', 'insertText', 'n'], ['input', 'insertReplacementText', 'ñ']])");
    await same(page, "editor.text", "ñ\nñ\n");
    await page.evaluate("(() => { editor.text = 'old'; editor.run('selectAll'); })()");
    await page.evaluate("play([['start', ''], ['update', 'ni'], ['input', 'insertFromComposition', '你'], ['end', '你'], ['key', ' ']])");
    await same(page, "editor.text", "你");
});

// Whatever the app does while a word is written, and in any moment of it, only what the person wrote goes away. The
// letters of the files are capitals and the ones of a word are not, so a file has to have all the capitals that the app
// left in it. A file that is not on the screen does not change, and neither is a word cut by an edit in another place.
const MEANWHILE = `(ways) => {
    const FIRST = "ONE TWO\\nTHREE\\n";
    const capitals = (text) => text.replace(/[^A-Z\\n]/g, "");
    const small = (text) => text.replace(/[^a-z\\u0080-\\uffff]/g, "");
    const edit = (...edits) => editor.act(({ document }) => document.edit(edits));
    const cursor = () => editor.core.selections[0].cursor;
    let first, other, late;
    // The ones of \`goesOn\` leave the word and its cursor as they were.
    const goesOn = {
        "nothing": () => editor.changed(),
        "an edit in the same line, before it": () => edit({ start: 0, text: "S" }),
        "an edit that takes letters away before it": () => edit({ start: 0, end: 2, text: "" }),
        "an edit in the lines after it": () => edit({ start: editor.text.indexOf("\\n") < 0 ? 0 : first.document.line(1).start, text: "SERVER\\n" }),
        "several edits at once": () => edit({ start: 0, text: "A" }, { start: 1, end: 2, text: "" }, { start: first.document.end().byte, text: "B" }),
        "two edits, one after another": () => { edit({ start: 0, text: "S" }); edit({ start: 1, text: "T\\n" }); },
        "the text with something more": () => { editor.text = "MORE " + editor.text; },
        "other options": () => { editor.options({ tabSize: 3, wrap: true }); editor.options({ tabSize: 4, wrap: false }); },
    };
    const ends = {
        "another file": () => editor.show(other),
        "another file, and it closes this one": () => { editor.close(editor.show(other)); first = null; },
        "another file and back": () => { editor.show(other); editor.show(first); },
        "the text of the start": () => { editor.text = FIRST; },
        "the text that is late by one key": () => { editor.text = late; },
        "another text": () => { editor.text = "ANOTHER"; },
        "nothing in the text": () => { editor.text = ""; },
        "a cursor in another place": () => editor.act((core) => core.select([{ cursor: 1 }])),
        "a cursor, without saying it": () => { editor.core.select([{ cursor: 2 }]); },
        "two cursors": () => editor.act((core) => core.select([{ cursor: 1 }, { cursor: first.document.line(1).start + 3 }])),
        "a command": () => editor.run("left"),
        "a command that comes back": () => { editor.run("left"); editor.run("right"); },
        "undo": () => editor.run("undo"),
        "an edit at the cursor": () => edit({ start: cursor(), text: "S" }),
        "an edit over the word and more": () => edit({ start: 1, end: cursor(), text: "S" }),
        "two edits, without saying it": () => { first.document.edit([{ start: 0, text: "S" }]); first.document.edit([{ start: 0, text: "T" }]); },
        "two edits over the word": () => editor.act(({ document }) => { document.edit([{ start: 3, end: cursor() }]); return document.edit([{ start: 0, text: "S" }]); }),
        "only to read": () => editor.options({ readOnly: true }),
    };
    // These leave something selected, and a letter that is typed goes over it. So only inside of a word.
    const selects = {
        "a selection": () => editor.act((core) => core.select([{ anchor: 0, cursor: 3 }])),
        "a selection, without saying it": () => { editor.core.select([{ anchor: 3, cursor: 0 }]); },
        "another file with something selected": () => { other.select([{ anchor: 0, cursor: 5 }]); editor.show(other); },
    };
    const wrong = [];
    let count = 0;
    const run = (what, steps, app, { hears, isInside, isWhole, wanted }) => {
        editor.options({ readOnly: false });
        editor.text = FIRST;
        first = editor.core;
        other = editor.open({ text: "OTHER FILE\\nLAST\\n" });
        other.select([{ cursor: 5 }]);
        first.select([{ cursor: 3 }]);
        editor.changed();
        late = FIRST;
        const files = [first, other];
        const open = () => files.filter((file) => file !== null && (file !== files[0] || first !== null));
        let left = null;
        let hidden = null;
        const texts = () => open().map((file) => file.document.text());
        const does = () => {
            app();
            left = texts().map(capitals);
            hidden = open().filter((file) => file !== editor.core).map((file) => [file, file.document.text()]);
        };
        const before = texts().map(capitals);
        const at = steps.findIndex(([type]) => type === "here");
        const now = () => { late = now.text; now.text = first?.document.text(); };
        now.text = FIRST;
        const all = steps.flatMap((step, index) => index === at ? [[isInside ? "change" : "app", does]]
            : index < at ? [["app", now], step] : [step]);
        let error = null;
        try {
            play(all, hears);
        } catch (thrown) {
            error = String(thrown);
        }
        count += 1;
        const has = texts();
        const good = JSON.stringify(has.map(capitals)) === JSON.stringify(left ?? before) &&
            (hidden ?? []).every(([file, text]) => file.document.text() === text) &&
            (!isWhole || small(has[0]) === small(wanted)) && $("#one .bk-keys").value === " ";
        if (!good || error !== null) wrong.push([what, error, has, left ?? before].map((one) => typeof one === "string" ? one : JSON.stringify(one)).join("  "));
        if (editor.core === other) {
            if (first === null) editor.show(files[0] = editor.open({ text: FIRST }));
            else editor.show(first);
        }
        editor.close(other);
    };
    for (const [engine, name, wanted, steps] of ways) {
        const actions = Object.entries({ ...goesOn, ...ends, ...selects });
        for (let at = 0; at <= steps.length; at += 1) {
            const past = steps.slice(0, at);
            const isOn = past.findLastIndex(([type]) => type === "start") > past.findLastIndex(([type]) => type === "end");
            for (const [what, app] of actions) {
                const isSelecting = Object.hasOwn(selects, what);
                if (isSelecting && !isOn) continue;
                // A Backspace out of a word takes away the letter before the cursor, whatever it is.
                const end = steps.findIndex(([type, one], index) => index >= at &&
                    (isSelecting ? type === "end" : one === "deleteContentBackward"));
                const all = [...past, ["here"], ...(end < 0 ? steps.slice(at) : steps.slice(at, isSelecting ? end + 1 : end))];
                for (const hears of isSelecting ? [false] : [false, true]) {
                    for (const isInside of [false, true]) {
                        run([engine, name, "before step " + at, what, ...(hears ? ["hears"] : []), ...(isInside ? ["inside of change"] : [])].join(", "),
                            all, app, { hears, isInside, wanted, isWhole: end < 0 && Object.hasOwn(goesOn, what) });
                    }
                }
            }
        }
    }
    return { count, wrong: wrong.length, some: wrong.filter((_, index) => index % Math.ceil(wrong.length / 12) === 0) };
}`;
for (const engine of [...new Set(WAYS.map(([name]) => name))]) {
    test("meanwhile", `${engine}: what an app does while a word is written`, async (page) => {
        await make(page, { text: "", cursors: 100 });
        await page.evaluate("editor.focus()");
        const ways = WAYS.filter(([name]) => name === engine);
        const { count, wrong, some } = await page.evaluate(`(${MEANWHILE})(${JSON.stringify(ways)})`);
        assert.equal(wrong, 0, `${wrong} of ${count} are wrong, as\n${some.join("\n")}`);
        assert(count > 100, "it tried something");
    });
}

test("meanwhile", "an app that writes the word in another way, and one that destroys the editor", async (page) => {
    for (const hears of [false, true]) {
        for (const isWhole of [false, true]) {
            // In capitals, after each letter: only what is not the same, or all of the text in two edits.
            await make(page, { text: "ONE \n" });
            await page.evaluate("(() => { editor.focus(); editor.run('lineEnd'); })()");
            await page.evaluate(`editor.on("change", () => {
                const wanted = editor.text.toUpperCase();
                if (wanted === editor.text) return;
                if (${!isWhole}) { editor.text = wanted; return; }
                editor.act(({ document, selections: [{ cursor }], ...core }) => {
                    document.edit([{ start: 0, end: cursor, text: wanted.slice(0, cursor) }]);
                });
            })`);
            const [, , , steps] = WAYS.find(([engine]) => engine === "Android");
            await page.evaluate(`play(${JSON.stringify(steps)}, ${hears})`);
            // A browser that does not hear it says all of the word again. Nothing of before goes away.
            await same(page, "editor.text", !isWhole || hears ? "ONE HI A\n" : "ONE HHI A\n");
            await page.evaluate("editor.destroy()");
        }
    }
    for (const [engine, what, , steps] of WAYS) {
        for (let at = 0; at <= steps.length; at += 2) {
            await make(page, { text: "ONE \n" });
            await page.evaluate(`(() => { editor.focus(); const steps = ${JSON.stringify(steps)};
                const keys = $("#one .bk-keys");
                play(steps.slice(0, ${at}));
                editor.destroy();
                keys.value += "a";
                for (const type of ["compositionupdate", "compositionend"]) keys.dispatchEvent(new CompositionEvent(type, { data: "a" }));
                keys.dispatchEvent(new InputEvent("input", { data: "a" }));
            })()`);
            assert.equal(await page.evaluate("$('#one').childNodes.length"), 0, `${engine}, ${what}, step ${at}`);
        }
    }
});

test("writing", "an input method in the box to find", async (page) => {
    await make(page, { text: "a b b b" });
    await page.evaluate("(() => { editor.focus(); editor.findOpen(); })()");
    await page.say("Input.insertText", { text: "b" });
    await same(page, "$('.bk-found').textContent", "1 of 3");
    // The Enter that accepts a word in WebKit is not the one that goes to the next.
    await page.evaluate("$('.bk-wanted').dispatchEvent(new KeyboardEvent('keydown', { key: 'Enter', keyCode: 229, bubbles: true, cancelable: true }))");
    const place = "editor.core.selections[0].anchor";
    assert.equal(await page.evaluate(place), 2);
    await page.key("Enter");
    await same(page, `[${place}, $('.bk-found').textContent]`, [4, "2 of 3"]);
});

test("writing", "the clipboard", async (page) => {
    await make(page, { text: "one\ntwo\n" });
    await page.evaluate("editor.focus()");
    const clipboard = (type, text) => page.evaluate(`(() => {
        const clipboardData = new DataTransfer();
        clipboardData.setData("text/plain", ${JSON.stringify(text ?? "")});
        const event = new ClipboardEvent(${JSON.stringify(type)}, { clipboardData, cancelable: true, bubbles: true });
        $("#one .bk-keys").dispatchEvent(event);
        return [event.defaultPrevented, clipboardData.getData("text/plain")];
    })()`);
    // Nothing is selected, so it is the line, and it comes back as a line.
    assert.deepEqual(await clipboard("cut"), [true, "one\n"]);
    await same(page, "editor.text", "two\n");
    await page.key("ArrowRight");
    assert.deepEqual(await clipboard("paste", "one\n"), [true, "one\n"]);
    await same(page, "editor.text", "one\ntwo\n");
    await page.key("a", { ctrl: true });
    assert.deepEqual(await clipboard("copy"), [true, "one\ntwo\n"]);
    await page.evaluate("editor.options({ readOnly: true })");
    await clipboard("cut");
    await clipboard("paste", "x");
    await page.write("x");
    await page.key("Backspace");
    assert.equal(await page.evaluate("editor.text"), "one\ntwo\n");
});

test("writing", "the keys of the app", async (page) => {
    await page.evaluate(`(async () => {
        window.saved = [];
        await make({ text: "a" });
        editor.options({ keys: { "ctrl+S": (one) => saved.push(one.text), "Ctrl+l": null, "Ctrl+Shift+D": "duplicate",
            "Ctrl+Alt+x": ["type", { text: "xyz" }] } });
        window.addEventListener("keydown", (event) => { window.last = [event.key, event.defaultPrevented]; });
    })()`);
    await page.evaluate("editor.focus()");
    await page.key("s", { ctrl: true });
    await same(page, "[saved, last]", [["a"], ["s", true]]);
    await page.key("l", { ctrl: true });
    await same(page, "last", ["l", false]);
    await page.key("x", { ctrl: true, alt: true });
    await same(page, "editor.text", "xyza");
    assert.match(await page.evaluate("(() => { try { editor.options({ keys: { 'Meta+x': null } }); } catch (error) { return error.message; } })()"), /not a key/);
    // A keyboard with other letters: the shortcut is the key of that place.
    await page.evaluate(`$("#one .bk-keys").dispatchEvent(new KeyboardEvent("keydown",
        { key: "\u044F", code: "KeyZ", ctrlKey: true, bubbles: true, cancelable: true }))`);
    await same(page, "editor.text", "a");
});

// The mouse, the finger and who does not see --------------------------------------------------------

test("pointing", "the mouse", async (page) => {
    await make(page, { text: `${CODE}one two\n`, language: "javascript" });
    await page.until("rows().length === 5");
    await page.click(...await page.evaluate("pixel(0, 11)"));
    await same(page, "[editor.hasFocus, editor.core.selections]", [true, [{ anchor: 11, cursor: 11 }]]);
    const [x, y] = await page.evaluate("pixel(0, 11)");
    await page.click(x, y, { clickCount: 2 });
    await same(page, "editor.core.copied().text", "hello");
    const [toX, toY] = await page.evaluate("pixel(1, 4)");
    await page.say("Input.dispatchMouseEvent", { type: "mousePressed", x, y, button: "left", buttons: 1, clickCount: 1 });
    await page.say("Input.dispatchMouseEvent", { type: "mouseMoved", x: toX, y: toY, button: "left", buttons: 1 });
    await page.say("Input.dispatchMouseEvent", { type: "mouseReleased", x: toX, y: toY, button: "left", clickCount: 1 });
    await same(page, "editor.core.selections", [{ anchor: 11, cursor: 27 }]);
    await same(page, "document.querySelectorAll('#one .bk-selection').length", 2);
    // With Alt, one cursor more.
    await page.click(...await page.evaluate("pixel(3, 4)"), { modifiers: 1 });
    await same(page, "document.querySelectorAll('#one .bk-cursor').length", 2);
    // The arrow of a fold.
    await page.click(...await page.evaluate("middle('#one .bk-fold')"));
    await same(page, "[rows().length, editor.hasFocus]", [4, true]);
    // The same when something is painted while the button is down.
    const [left, top] = await page.evaluate("middle('#one .bk-fold')");
    await page.say("Input.dispatchMouseEvent", { type: "mousePressed", x: left, y: top, button: "left", clickCount: 1 });
    await page.evaluate("editor.changed()");
    await page.painted();
    await page.say("Input.dispatchMouseEvent", { type: "mouseReleased", x: left, y: top, button: "left", clickCount: 1 });
    await same(page, "rows().length", 5);
    // The wheel moves the text, also before somebody goes in.
    await page.evaluate("editor.text = Array.from({ length: 200 }, (_, line) => `line ${line}`).join('\\n')");
    await same(page, "rows()[0]", "line 0");
    await page.say("Input.dispatchMouseEvent", { type: "mouseWheel", x, y, deltaX: 0, deltaY: 400 });
    await page.until("/^line (1\\d|2\\d)$/.test(rows()[0])");
});

// The mouse out of the text with the button down. The clock is the one of the test, so the speed is always the same.
const DRAG = `void Object.assign(window, {
    take() {
        const due = new Map();
        let [now, last] = [0, 0];
        const { requestAnimationFrame, cancelAnimationFrame } = window;
        window.give = () => {
            delete performance.now;
            Object.assign(window, { requestAnimationFrame, cancelAnimationFrame });
        };
        performance.now = () => now;
        window.requestAnimationFrame = (action) => { last += 1; due.set(last, action); return last; };
        window.cancelAnimationFrame = (id) => due.delete(id);
        window.step = (ms, count = 1) => {
            for (; count > 0; count -= 1) {
                now += ms;
                for (const id of [...due.keys()]) { // One may take away another one of the same frame.
                    const action = due.get(id);
                    due.delete(id);
                    action?.(now);
                }
            }
        };
    },
    area() {
        const [{ left, top }, view] = [$("#one .bk-code").getBoundingClientRect(), $("#one .bk-view")];
        return { left, top, width: view.clientWidth - $("#one .bk-code").offsetLeft, height: view.clientHeight };
    },
    // So far from the text, or inside of it.
    move(side, far, isDown = true) {
        const { left, top, width, height } = area();
        const at = { inside: [60, 60], below: [60, height + far], above: [60, -far], right: [width + far, 60],
            left: [-far, 60], corner: [width + far, height + far] }[side];
        $("#one .bk-code").dispatchEvent(new PointerEvent("pointermove", { clientX: left + at[0], clientY: top + at[1],
            buttons: isDown ? 1 : 0, pointerType: "mouse", bubbles: true }));
    },
    up: (type = "pointerup") => $("#one .bk-code").dispatchEvent(new PointerEvent(type, { bubbles: true })),
    places: () => { const { scrollTop, scrollLeft } = editor.core.view(); return [scrollTop, scrollLeft]; },
    // The end of what is selected, as it is painted: in what is seen, or what is wrong. A letter at a side may be cut, and the
    // two ends of a line may be far from there, as all of the line is selected.
    wrong() {
        const { left, top, width, height } = area();
        const one = $("#one .bk-cursor")?.getBoundingClientRect();
        if (!one) return "no cursor is painted";
        const { document: text, selections: [{ cursor }] } = editor.core;
        const isBreak = (from, to) => ["", "\\n"].includes(text.text(Math.max(0, from), to));
        const isEnd = isBreak(cursor, cursor + 1) || isBreak(cursor - 1, cursor);
        const isSeen = one.bottom > top && one.top < top + height && (isEnd || one.left > left - 9 && one.left < left + width + 9);
        return isSeen ? null : "the cursor is at " + [one.left - left, one.top - top] + " of " + [width, height];
    },
})`;
const LONG = Array.from({ length: 3001 }, (_, line) => `line ${line} ${"of some words ".repeat(line % 40)}`).join("\n");

// The button goes down in the middle, with the real mouse.
async function dragStart(page, options = {}, count = 1) {
    await make(page, { text: LONG, ...options });
    await page.until("rows().length > 3");
    await page.evaluate(DRAG);
    await page.evaluate("editor.core.scroll(20000, 300), editor.changed()");
    await page.until("!rows()[0].startsWith('line 0 ')");
    const [x, y] = await page.evaluate("(({ left, top }) => [left + 60, top + 150])(area())");
    for (let click = 1; click < count; click += 1) await page.click(x, y, { clickCount: click });
    await page.say("Input.dispatchMouseEvent", { type: "mousePressed", x, y, button: "left", buttons: 1, clickCount: count });
    await page.painted();
    await page.evaluate("take()");
    return async () => {
        await page.say("Input.dispatchMouseEvent", { type: "mouseReleased", x, y, button: "left", clickCount: count });
        await page.evaluate("editor.destroy(), give()");
    };
}

test("pointing", "a drag that leaves the text takes it along, as in Monaco", async (page) => {
    // Parts of the screen each second: lines, or letters to a side.
    const speedOf = (out, seen) => out <= 1.5 ? Math.max(30, seen * (1 + out))
        : out <= 3 ? Math.max(60, seen * (2 + out)) : Math.max(200, seen * (7 + out));
    for (const wrap of [false, true]) {
        const end = await dragStart(page, { wrap });
        const { width, height } = await page.evaluate("area()");
        const [row, letter] = await page.evaluate(`[parseFloat(getComputedStyle($("#one .bk-row")).height),
            pixel(0, 1)[0] - pixel(0, 0)[0]]`);
        for (const [side, axis, sign, size, part] of [["below", 0, 1, height, row], ["above", 0, -1, height, row],
            ["right", 1, 1, width, letter], ["left", 1, -1, width, letter]]) {
            for (const far of [0, 10, 20, 40, 60, 100, 300]) {
                const [before, after, still, wrong, last] = await page.evaluate(`(() => {
                    editor.core.scroll(20000, 300);
                    move("${side}", ${far});
                    const before = places();
                    step(10, 20);
                    const [after, problem] = [places(), wrong()];
                    move("inside", 0);
                    step(10, 20);
                    return [before, after, places(), problem, $("#one .bk-scroll").scrollWidth - $("#one .bk-scroll").clientWidth];
                })()`);
                const what = `${side} by ${far}, ${wrap ? "with" : "without"} wrapping`;
                assert.equal(wrong, null, what);
                assert.deepEqual(still, after, `${what}: inside it does not move`);
                assert.equal(after[1 - axis], before[1 - axis], `${what}: only to that side`);
                const wanted = wrap && axis === 1 ? 0 : sign * speedOf(far / part, size / part) * part / 5;
                const went = after[axis] - before[axis];
                // Each frame goes to a whole pixel. To the sides there is not always so much.
                const isNear = Math.abs(went - wanted) <= 12 || (axis === 1 && [0, last].includes(after[1]));
                assert.equal(isNear, true, `${what}: it went ${went} and not ${wanted}`);
            }
        }
        await end();
    }
});

test("pointing", "a drag out of the text ends where the text does, and with the button", async (page) => {
    for (const [count, type] of [[1, "pointerup"], [2, "pointercancel"], [3, "lostpointercapture"], [1, null]]) {
        const end = await dragStart(page, {}, count);
        const ends = await page.evaluate(`(() => {
            const { scroll } = { scroll: $("#one .bk-scroll") };
            const all = [];
            for (const side of ["below", "above", "corner"]) {
                move(side, 400);
                step(100, 200);
                const { scrollTop, scrollLeft, height } = editor.core.view();
                all.push([side, wrong(), scrollTop, height - scroll.clientHeight, editor.core.selections[0].cursor,
                    scrollLeft, scroll.scrollWidth - scroll.clientWidth]);
            }
            return [all, editor.text.length];
        })()`);
        const [[below, above, corner], length] = ends;
        for (const one of [below, above, corner]) assert.equal(one[1], null, `${count} clicks, ${one[0]}`);
        assert.equal(below[2], below[3], "the last line is seen");
        assert.equal(above[2], 0);
        assert.equal(above[4] < 20, true, "up to the first line");
        assert.deepEqual([corner[2], corner[5]], [corner[3], corner[6]], "both ways at once");
        assert.equal(below[4] > length - 700, true, "up to the last line");
        // More text: the screen stays where it is, and did not keep a place past the end.
        assert.deepEqual(await page.evaluate(`(() => {
            const before = places();
            editor.text += "more\\n".repeat(200);
            return [places()[0] - before[0], editor.core.view().height > before[0] + 4000];
        })()`), [0, true]);
        // Each of these ends it, and also a move without the button, which went up where nobody saw it.
        const isStill = () => page.evaluate(`(() => {
            editor.core.scroll(20000, 0);
            move("below", 100);
            const before = String(places());
            step(10, 9);
            return String(places()) === before;
        })()`);
        assert.equal(await isStill(), false);
        await page.evaluate(type === null ? 'move("below", 100, false)' : `up("${type}")`);
        assert.equal(await isStill(), true, `${type} ends it`);
        await end();
    }
});

// What an app, and the person, may do while the text goes by, in any order.
test("pointing", "whatever the app does while a drag takes the text along", async (page) => {
    for (let seed = 1; seed <= 12; seed += 1) {
        const end = await dragStart(page, { wrap: seed % 3 === 0 }, 1 + seed % 3);
        const problem = await page.evaluate(`(() => {
            let [chance, isDown, isOver] = [${seed} * 7919, true, false];
            const below = (most) => { chance = (chance * 48271) % 2147483647; return chance % most; };
            const first = editor.core;
            const other = editor.open("another\\n".repeat(900));
            const isOther = () => editor.core === other;
            const done = [];
            const show = (core) => { editor.show(core); isDown = false; };
            const actions = {
                move: () => move(["below", "above", "right", "left", "corner", "inside"][below(6)], below(400)),
                step: () => step(1 + below(50), 1 + below(5)),
                show: () => show(isOther() ? first : other),
                showInside: () => { const stop = editor.on("frame", () => { stop(); show(isOther() ? first : other); }); step(16, 2); stop(); },
                text: () => { editor.text = "short\\n".repeat(below(40)); },
                more: () => { editor.text += "more\\n".repeat(below(400)); },
                wheel: () => { editor.core.scroll(below(30000), 0); editor.changed(); },
                undo: () => editor.run("undo"),
                up: () => { up(); isDown = false; },
                resize: () => { $("#one").style.height = 80 + below(300) + "px"; editor.resize(); },
            };
            const names = Object.keys(actions);
            for (let count = 0; count < 120; count += 1) {
                const name = names[below(names.length)];
                done.push(name);
                try { actions[name](); } catch (error) { return done.slice(-6) + ": " + error.stack; }
                if (editor.hasFailed) return done.slice(-6) + ": it failed";
                step(0, 2); // What is left to paint.
                const [before, selected] = [String(places()), JSON.stringify(editor.core.selections)];
                step(30, 3);
                if (!isDown && (String(places()) !== before || JSON.stringify(editor.core.selections) !== selected)) {
                    return done.slice(-6) + ": it goes on with the button up";
                }
                if (isDown && String(places()) !== before && wrong() !== null) return done.slice(-6) + ": " + wrong();
                const { scrollTop, height } = editor.core.view();
                if (scrollTop > Math.max(0, height - $("#one .bk-scroll").clientHeight)) return done.slice(-6) + ": past the end";
            }
            // And in the middle of it the editor goes away.
            move("below", 50);
            editor.destroy();
            step(16, 3);
            $("#one").style.height = "";
            return null;
        })()`);
        assert.equal(problem, null, `seed ${seed}`);
        await end();
    }
});

// The textarea is under the pointer after a click, and nobody sees it.
test("pointing", "a press where the cursor is", async (page) => {
    await make(page, { text: "one two three four\nfive\n" });
    await page.until("rows().length === 3");
    const at = async (row, column) => {
        await page.click(...await page.evaluate(`pixel(${row}, ${column})`));
        await page.painted();
        const place = await page.evaluate("middle('#one .bk-keys')");
        assert.equal(await page.evaluate(`document.elementFromPoint(${place}).closest('.bk-code') !== null`), true);
        return place;
    };
    for (const [clickCount, wanted] of [[2, "two"], [3, "one two three four\n"]]) {
        const place = await at(0, 4);
        for (let count = 1; count <= clickCount; count += 1) await page.click(...place, { clickCount: count });
        await same(page, "editor.core.copied().text", wanted);
    }
    const [x, y] = await at(0, 4);
    const [toX] = await page.evaluate("pixel(0, 13)");
    await page.say("Input.dispatchMouseEvent", { type: "mousePressed", x, y, button: "left", buttons: 1, clickCount: 1 });
    await page.say("Input.dispatchMouseEvent", { type: "mouseMoved", x: toX, y, button: "left", buttons: 1 });
    await page.say("Input.dispatchMouseEvent", { type: "mouseReleased", x: toX, y, button: "left", clickCount: 1 });
    await same(page, "editor.core.copied().text", "two three");
    await same(page, "editor.hasFocus", true);
});

test("pointing", "a finger", async (page) => {
    await make(page, { text: Array.from({ length: 100 }, (_, line) => `line ${line}`).join("\n") });
    await page.until("rows().length > 3");
    await page.tap(...await page.evaluate("pixel(1, 2)"));
    await page.until("editor.hasFocus");
    await page.say("Input.insertText", { text: "xx" });
    await same(page, "rows()[1]", "lixxne 1");
    const [x, y] = await page.evaluate("middle('#one')");
    for (let step = 0; step < 10; step += 1) {
        await page.say("Input.dispatchTouchEvent", { type: step === 0 ? "touchStart" : "touchMove", touchPoints: [{ x, y: y - 14 * step }] });
    }
    await page.say("Input.dispatchTouchEvent", { type: "touchEnd", touchPoints: [] });
    await page.until("editor.core.view().scrollTop > 60");
    assert.equal(await page.evaluate("editor.core.selections.length === 1 && editor.core.copied().text"), "lixxne 1\n");
}, { width: 390, height: 844, isPhone: true });

test("pointing", "a screen reader, and leaving with Tab", async (page) => {
    await make(page, { text: "one two\n\nthree", label: "The query" });
    await page.evaluate("$('#before').focus()");
    await page.key("Tab");
    await page.until("editor.hasFocus");
    await page.key("ArrowRight");
    await page.key("ArrowRight");
    await same(page, "said()", "e");
    await page.key("ArrowRight", { shift: true });
    await same(page, "said()", "Selected: e");
    await page.key("ArrowDown");
    await same(page, "said()", "Blank line");
    await page.key("ArrowDown");
    await same(page, "said()", "three");
    await page.key("ArrowUp", { ctrl: true, alt: true });
    await same(page, "said()", "2 cursors");
    await page.key("Tab");
    assert.equal(await page.evaluate("editor.hasFocus"), true);
    await page.key("Escape");
    await same(page, "said()", "One cursor");
    await page.key("Tab");
    await same(page, "document.activeElement.id", "after");
    await page.key("Tab", { shift: true });
    await page.until("editor.hasFocus");
    const { nodes } = await page.say("Accessibility.getFullAXTree");
    const box = nodes.find(({ role, ignored }) => role?.value === "textbox" && !ignored);
    assert.equal(box.name.value, "The query");
    assert.match(box.description.value, /Press Esc and then Tab to leave/);
});

// Each name of the types is there, and no other one.
test("app", "the names of the types", async (page) => {
    await make(page, { text: "a" });
    const types = fs.readFileSync(path.join(folder, "editor.d.ts"), "utf8");
    const [, inside] = /export interface Editor {([^]*?)\n}/.exec(types);
    const named = [...inside.matchAll(/^ {4}(?:readonly )?(\w+)(?=[:(<])/gm)].map(([, name]) => name);
    const names = await page.evaluate("Object.getOwnPropertyNames(Object.getPrototypeOf(editor)).filter((name) => name !== 'constructor')");
    assert.deepEqual(names.toSorted(), named.toSorted());
    const [, options] = /export interface Options {([^]*?)\n}/.exec(types);
    const known = [...options.matchAll(/^ {4}(\w+)\?:/gm)].map(([, name]) => name);
    const given = await page.evaluate("Object.keys(editor.options({ label: 'a', describedBy: 'after', tabSize: 2 })).filter((name) => name !== 'words')");
    assert.deepEqual(given.toSorted(), known.toSorted());
});

// What an app does --------------------------------------------------------------------------------

test("app", "the text, the language and the options", async (page) => {
    await make(page, { text: "a\nb", path: "x.py", tabSize: 3 });
    await same(page, "editor.language", "python");
    await page.evaluate("editor.text = 'x = 1\\n'");
    await same(page, "[rows(), heard]", [["x = 1", ""], ["change"]]);
    await page.evaluate("editor.text = 'x = 1\\n'"); // The same one is no change, and undo has nothing of it.
    assert.deepEqual(await page.evaluate("heard"), ["change"]);
    await page.evaluate("editor.run('undo')");
    await same(page, "editor.text", "a\nb");
    await page.evaluate("editor.language = null");
    assert.equal(await page.evaluate("editor.language"), null);
    assert.equal(await page.evaluate("editor.core.settings().tabSize"), 3);
    // An event that nobody hears any more.
    await page.evaluate("(() => { let count = 0; const stop = editor.on('change', () => { count += 1; }); editor.run('type', { text: 'c' }); stop(); editor.run('type', { text: 'd' }); window.count = count; })()");
    assert.equal(await page.evaluate("count"), 1);
    assert.equal(await page.evaluate("getComputedStyle($('#one .bk-number')).textAlign"), "right");
    await page.evaluate("editor.options({ lineNumbers: false, wrap: true })");
    await same(page, "$('#one .bk-margin').textContent", "");
    await page.evaluate("editor.text = 'word '.repeat(100)");
    await page.until("rows().length > 3");
    const wrong = (code) => page.evaluate(`(() => { try { ${code}; return null; } catch (error) { return error.code; } })()`);
    assert.equal(await wrong("editor.options({ theme: 'blue' })"), "invalid");
    assert.equal(await wrong("editor.options({ theme: { colours: { keywords: 'red' } } })"), "invalid");
    assert.equal(await wrong("editor.on('changes', () => {})"), "invalid");
    assert.equal(await wrong("editor.language = 'nothing'"), "invalid");
    assert.equal(await page.evaluate("make({}, '#nothing').catch((error) => error.code)"), "invalid");
});

test("app", "all is replaced, and what is typed waits for it", async (page) => {
    await make(page, { text: "x\n".repeat(30000) });
    await page.evaluate("editor.focus()");
    await page.key("f", { ctrl: true });
    await page.until("editor.isFinding && document.activeElement.classList.contains('bk-wanted')");
    await page.say("Input.insertText", { text: "x" });
    await page.until("$('.bk-found').textContent.endsWith(' of 19999')");
    await page.evaluate("$('.bk-instead').focus()");
    await page.say("Input.insertText", { text: "yy" });
    await page.evaluate("(() => { heard.length = 0; $('.bk-replaceAll').click(); editor.run('top'); for (const text of 'MY') editor.run('type', { text }); window.waited = editor.isWaiting; })()");
    assert.equal(await page.evaluate("waited"), true);
    await page.until("!editor.isWaiting && editor.text.startsWith('MYyy\\nyy\\n') && !editor.text.includes('x')", 30);
    assert(await page.evaluate("heard.includes('change') && !heard.includes('refused')"));
    await same(page, "$('.bk-found').textContent", "No results");
    // The choices of the box, and Esc.
    await page.evaluate("$('.bk-wanted').select()");
    await page.evaluate("$('.bk-wanted').focus()");
    await page.say("Input.insertText", { text: "[" });
    await page.evaluate("$('.bk-regex').click()");
    await same(page, "[$('.bk-found').textContent, $('.bk-regex').ariaPressed]", ["Wrong pattern", "true"]);
    await page.evaluate("$('.bk-wanted').focus()");
    await page.key("Escape");
    await same(page, "[editor.isFinding, editor.hasFocus]", [false, true]);
});

test("app", "the colours", async (page) => {
    await make(page, { text: "let a = 1;", language: "javascript" });
    await page.until("$('#one .bk-type-keyword') !== null");
    const colours = "[getComputedStyle($('.blinky')).backgroundColor, getComputedStyle($('.bk-type-keyword')).color]";
    assert.deepEqual(await page.evaluate(colours), ["rgb(255, 255, 255)", "rgb(29, 95, 174)"]);
    await page.evaluate("document.documentElement.style.colorScheme = 'dark'");
    assert.deepEqual(await page.evaluate(colours), ["rgb(22, 24, 27)", "rgb(143, 188, 245)"]);
    await page.evaluate("editor.options({ theme: 'light' })");
    assert.deepEqual(await page.evaluate(colours), ["rgb(255, 255, 255)", "rgb(29, 95, 174)"]);
    // A variable of the page, and one of the theme over it.
    await page.evaluate("document.body.style.setProperty('--blinky-keyword', 'red')");
    assert.equal((await page.evaluate(colours))[1], "rgb(255, 0, 0)");
    await page.evaluate("editor.options({ theme: { scheme: 'dark', colours: { keyword: 'lime' }, types: { number: 'keyword' } } })");
    assert.deepEqual(await page.evaluate(colours), ["rgb(22, 24, 27)", "rgb(0, 255, 0)"]);
    await page.until("document.querySelectorAll('.bk-type-keyword').length === 2");
    await page.evaluate("editor.options({ theme: 'auto' })");
    assert.equal((await page.evaluate(colours))[1], "rgb(255, 0, 0)");
    // The marks of the app: over the text and beside the numbers.
    await page.evaluate("editor.act(({ document }) => { document.mark({ look: 'error', start: 4, end: 5 }); document.mark({ look: 'stop', start: 0, paint: 'glyph' }); })");
    await same(page, "[document.querySelectorAll('.bk-row .bk-look-error').length, document.querySelectorAll('.bk-margin .bk-look-stop').length, document.querySelectorAll('.bk-row .bk-look-stop').length]", [1, 1, 0]);
    // A font of the page: the cursor is where its letters end.
    await page.evaluate("(() => { document.body.style.setProperty('--blinky-size', '19px'); document.body.style.setProperty('--blinky-row', '31px'); editor.resize(); editor.focus(); editor.run('lineEnd'); })()");
    await page.painted();
    const [away, height] = await page.evaluate("(() => { const range = document.createRange(); range.selectNodeContents($('.bk-row')); return [$('.bk-cursor').getBoundingClientRect().left - range.getBoundingClientRect().right, $('.bk-cursor').offsetHeight]; })()");
    assert(Math.abs(away) < 1.5, `the cursor is ${away} pixels from the end`);
    assert.equal(height, 31);
});

test("app", "several texts in one editor", async (page) => {
    await make(page, { text: "one" });
    await page.evaluate("(() => { editor.focus(); editor.run('type', { text: 'x' }); window.other = editor.open({ text: 'two', path: 'a.c' }); window.first = editor.show(other); })()");
    await same(page, "[rows(), editor.language]", [["two"], "c"]);
    await page.write("y");
    await same(page, "editor.text", "ytwo");
    await page.evaluate("editor.show(first)");
    await same(page, "rows()", ["xone"]);
    await page.key("z", { ctrl: true });
    await same(page, "editor.text", "one");
    await page.evaluate("editor.close(other)");
    assert.equal(await page.evaluate("(() => { try { editor.close(first); } catch (error) { return error.code; } })()"), "busy");
    assert.equal(await page.evaluate("(() => { try { editor.show(other); } catch (error) { return error.code; } })()"), "invalid");
});

// The page around it --------------------------------------------------------------------------------

test("page", "two at once, and one module for both", async (page) => {
    asked = [];
    await page.evaluate(`(async () => {
        const { create } = await import("/editor.js");
        window.all = await Promise.all([create($("#one"), { text: "one" }), create($("#two"), { text: "two" })]);
    })()`);
    await same(page, "[rows('#one'), rows('#two')]", [["one"], ["two"]]);
    assert.equal(asked.filter((name) => name === "/blinky.wasm").length, 1);
    assert(!asked.includes("/blinky-fast.wasm"));
    assert.equal(await page.evaluate("all[0].blinky === all[1].blinky"), true);
    await page.evaluate("all[0].destroy()");
    await page.evaluate("all[1].focus()");
    await page.write("a");
    await same(page, "all[1].text", "atwo");
    // The other build, only for who asks for it.
    await page.evaluate("(async () => { const { fast } = await import('/fast.js'); await make({ text: 'fast', source: fast }); })()");
    await same(page, "rows()", ["fast"]);
    assert(asked.includes("/blinky-fast.wasm"));
});

test("page", "nothing is left after it", async (page) => {
    await make(page, { text: "a" });
    await page.evaluate("editor.destroy()");
    assert.deepEqual(await page.evaluate("[$('#one').childNodes.length, editor.destroy() ?? null]"), [0, null]);
    const used = await page.evaluate("editor.blinky.memory().used");
    for (let time = 0; time < 3; time += 1) {
        await make(page, { text: "abc ".repeat(1000), language: "javascript" });
        await page.evaluate("(() => { editor.focus(); editor.findOpen(); editor.open({ text: 'another' }); })()");
        await page.painted();
        await page.evaluate("editor.destroy()");
    }
    assert.equal(await page.evaluate("editor.blinky.memory().used"), used);
    assert.equal(await page.evaluate("(() => { try { return editor.text; } catch (error) { return error.code; } })()"), "closed");
    // As a component of React in its strict mode: the first one is taken away before it is ready.
    await page.evaluate(`(async () => {
        const { create } = await import("/editor.js");
        const first = create($("#one"), { text: "first" }).then((one) => one.destroy());
        window.editor = await create($("#one"), { text: "second" });
        await first;
    })()`);
    await same(page, "[rows(), $('#one').childNodes.length]", [["second"], 1]);
});

test("page", "an element that is put later, that is hidden, and another size", async (page) => {
    await page.evaluate(`(async () => {
        const { create } = await import("/editor.js");
        window.place = document.createElement("div");
        place.style.height = "200px";
        window.editor = await create(place, { text: "word ".repeat(60), wrap: "narrow" });
        $("#one").append(place);
    })()`);
    await same(page, "[rows().length, getComputedStyle($('.bk-row')).position]", [1, "absolute"]);
    await page.evaluate("$('#one').classList.add('small')");
    await page.until("rows().length > 5");
    await page.evaluate("place.style.display = 'none'");
    await page.painted();
    await page.evaluate("(() => { editor.text = 'other'; place.style.display = ''; })()");
    await same(page, "rows()", ["other"]);
    // Inside of a shadow tree, which has none of the styles of the page.
    await page.evaluate(`(async () => {
        const { create } = await import("/editor.js");
        const root = $("#two").attachShadow({ mode: "open" });
        root.innerHTML = "<div></div>";
        root.firstChild.style.height = "100px";
        window.inside = await create(root.firstChild, { text: "inside" });
        inside.focus();
    })()`);
    await page.write("x");
    await same(page, "[inside.text, inside.hasFocus, getComputedStyle(inside.element.querySelector('.bk-row')).position]", ["xinside", true, "absolute"]);
});

test("page", "a module that is not one, and one that fails", async (page) => {
    const message = await page.evaluate("make({ source: '/nothing.wasm' }).catch((error) => `${error.code}: ${error.message}`)");
    assert.match(message, /^notFound: .*nothing\.wasm is not a module of WebAssembly, but text\/html\. Give `load`/);
    assert.match(await page.evaluate("make({ source: '/none.wasm' }).catch((error) => error.message)"), /404/);
    page.problems.length = 0; // The browser says that one too.
    await make(page, { text: "my work" });
    // As if the core found a mistake of its own.
    await page.evaluate("(() => { const { core } = editor; editor.act(() => { throw Object.assign(new Error('a test'), { code: 'failure' }); }); })()");
    assert.deepEqual(await page.evaluate("[heard, editor.hasFailed, editor.text]"), [["failure"], true, "my work"]);
    await page.evaluate("(() => { window.old = editor; })()");
    await make(page, { text: "again" }, "#two");
    assert.equal(await page.evaluate("editor.blinky === old.blinky"), false);
    await same(page, "rows('#two')", ["again"]);
    await page.evaluate("old.destroy()");
});

// More pixels than a browser scrolls, and lines from right to left.
test("page", "a text of a million lines", async (page) => {
    await make(page, { text: "ab\n".repeat(999_999) + "end" });
    assert.equal(await page.evaluate("$('.bk-tall').offsetHeight"), 10_000_000);
    await page.evaluate("$('.bk-scroll').scrollTop = 1e9");
    await page.until("rows().at(-1) === 'end'");
    await page.evaluate("$('.bk-scroll').scrollTop = 0");
    await page.until("editor.core.view().scrollTop === 0");
    const [x, y] = await page.evaluate("middle('#one')");
    await page.say("Input.dispatchMouseEvent", { type: "mouseWheel", x, y, deltaX: 0, deltaY: 100 });
    await same(page, "editor.core.view().scrollTop", 100);
    await page.evaluate("(() => { editor.destroy(); return make({ text: 'say \\u05D0\\u05D1 (3)', bidi: true, view: { direction: 'byText' } }); })()");
    await page.until("document.querySelectorAll('.bk-run').length > 2");
    assert.equal(await page.evaluate("getComputedStyle($('.bk-run[dir=rtl]')).direction"), "rtl");
});

const parts = [...new Set(tests.map(({ part }) => part))];
assert(only === undefined || parts.includes(only), `there is no part ${only}`);
for (const { part, name, body, options } of tests) {
    if (only !== undefined && part !== only) continue;
    const page = await browser.page({ width: 900, height: 700, ...options });
    try {
        await page.open(address);
        await page.evaluate(HELP);
        await body(page);
        assert.deepEqual(page.problems, []);
        console.log(name);
    } catch (error) {
        isWrong = true;
        console.error(`${name}: ${error.message}\n${page.problems.join("\n")}`);
    } finally {
        await page.close();
    }
}
await browser.stop();
server.close();
if (isWrong) process.exit(1);
