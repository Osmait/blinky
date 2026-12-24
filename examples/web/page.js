// An editor in a page: it opens a file, paints its frames, and gives the keyboard and the mouse to
// the editor. All that it knows of code comes from Blinky.
import { load, themed } from "./blinky/blinky.js";

const $ = (id) => document.getElementById(id);
const ROW = 20;
const BAR_MOST = 10_000_000; // Pixels: a browser does not scroll something much longer.

// The start of the name of a type, and the class of its colour.
const THEME = {
    comment: "comment", string: "string", keyword: "keyword", number: "number", type: "type",
    regexp: "string", annotation: "type", constant: "number", operator: "operator",
    delimiter: "delimiter", tag: "function", "attribute.name": "name", "attribute.value": "string",
    variable: "name", predefined: "function", metatag: "keyword", invalid: "bracketAlone",
};

const pen = document.createElement("canvas").getContext("2d");
const { fontSize, fontFamily } = getComputedStyle($("screen"));
pen.font = `${fontSize} ${fontFamily}`; // `font` is empty if it has no ligatures.
const measure = (letter) => pen.measureText(letter).width;
const letterWidth = measure("0");

const blinky = await load(new URL("./blinky/blinky.wasm", import.meta.url));
let text = null;
let editor = null;
let name = "untitled";
let saved = 0; // The `content` that the file has.

// Opening and saving ------------------------------------------------------------------------------

function open(bytes, path) {
    editor?.close();
    text?.close();
    kept.clear();
    name = path;
    const start = typeof bytes === "string" ? bytes : new TextDecoder().decode(bytes.slice(0, 200));
    text = blinky.open(bytes, { language: blinky.languageOf(path, start.split("\n", 1)[0]) });
    saved = text.info().content;
    editor = text.editor({ measure, letterWidth, rowHeight: ROW, ...sizes() });
    editor.focus();
    $("find").hidden = true;
    $("language").textContent = text.language ?? "plain text";
    changed();
}

async function openFile(file) {
    if (file) open(new Uint8Array(await file.arrayBuffer()), file.name);
    $("keys").focus();
}

function save() {
    const link = document.createElement("a");
    link.href = URL.createObjectURL(new Blob([text.file()]));
    link.download = name;
    link.click();
    URL.revokeObjectURL(link.href);
    saved = text.info().content;
    changed();
}

let digits = 0; // Of the number of the last line.
const digitsNow = () => Math.max(3, String(text?.linesCount ?? 1).length);

function sizes() {
    digits = digitsNow();
    const margin = Math.ceil(digits * letterWidth) + 36;
    $("margin").style.width = `${margin}px`;
    $("code").style.left = `${margin}px`;
    return {
        width: Math.max(1, Math.floor($("screen").clientWidth - margin - $("bar").offsetWidth)),
        height: Math.max(1, $("screen").clientHeight),
        wrap: $("wrap").checked ? "on" : "off",
    };
}

// Painting ----------------------------------------------------------------------------------------

const kept = new Map(); // The element of each content that is on the screen.
let isWaiting = false;

function box(className, left, top, width, height = ROW) {
    const element = document.createElement("div");
    element.className = className;
    element.style.cssText =
        `left:${left}px;top:${top}px;width:${width}px;height:${height}px`;
    return element;
}

function elementOf(content) {
    const row = document.createElement("div");
    row.className = "row";
    for (const { look, left, width, isWholeLine } of content.decorations) {
        const back = box(`back ${look}`, left, 0, width);
        if (isWholeLine) back.style.width = "100vw";
        row.append(back);
    }
    for (const piece of content.pieces) {
        const span = document.createElement("span");
        span.className = [themed(THEME, piece.type) ?? "", ...piece.looks].join(" ");
        if (piece.isBlanks) span.classList.add("blanks");
        span.textContent = piece.text;
        row.append(span);
    }
    return row;
}

function marginOf(row, top) {
    const line = document.createElement("div");
    line.style.top = `${top}px`;
    if (row.rowInLine === 0) line.textContent = row.line + 1;
    if (row.fold !== null) {
        const arrow = document.createElement("span");
        arrow.className = "fold";
        arrow.textContent = row.fold === "folded" ? "▸" : "▾";
        arrow.onclick = () => { editor.foldPress(row.line); changed(); };
        line.append(arrow);
    }
    return line;
}

function paint() {
    isWaiting = false;
    const frame = editor.frame();
    const topOf = (index) => frame.rows[index].top - frame.scrollTop;
    const elements = frame.rows.map((row, index) => {
        const element = kept.get(row.content) ?? elementOf(row.content);
        element.style.top = `${topOf(index)}px`;
        element.style.paddingLeft = `${row.left}px`;
        return element;
    });
    kept.clear();
    frame.rows.forEach((row, index) => kept.set(row.content, elements[index]));
    $("rows").replaceChildren(...elements);
    $("margin").replaceChildren(...frame.rows.map((row, index) => marginOf(row, topOf(index))));
    $("backs").replaceChildren(
        ...frame.guides.map(({ row, left, isActive }) =>
            box(isActive ? "guide active" : "guide", left, topOf(row), 1)),
        ...frame.selections.map(({ row, left, width, goesOn }) =>
            box("selection", left, topOf(row), width + (goesOn ? letterWidth : 0))));
    $("fronts").replaceChildren(...frame.cursors.map(({ row, left }) =>
        box("cursor", left, topOf(row), 2)));
    for (const layer of $("code").children) layer.style.left = `${-frame.scrollLeft}px`;
    // Where the system puts what helps to write, as the list of an input method.
    const main = frame.cursors.find(({ isMain }) => isMain);
    if (main) {
        $("keys").style.top = `${topOf(main.row)}px`;
        $("keys").style.left =
            `${$("code").offsetLeft + Math.max(0, main.left - frame.scrollLeft)}px`;
    }
    paintBar(frame.scrollTop);
    paintState();
    if (digitsNow() !== digits) resized();
}

// The bar is as long as the text, or shorter if the text is too long for a browser.
let barScale = 1;
let barTop = 0; // Where the page left it: any other place is of a person.
function paintBar(top) {
    const { height } = editor.view();
    barScale = Math.max(1, height / BAR_MOST);
    $("bar").firstElementChild.style.height = `${height / barScale}px`;
    $("bar").scrollTop = top / barScale;
    barTop = $("bar").scrollTop;
}

function paintState() {
    const [{ cursor }, ...others] = editor.selections;
    const { line, column } = text.positionOf(cursor);
    const cursors = others.length > 0 ? `, ${others.length + 1} cursors` : "";
    $("state").textContent = `Line ${line + 1}, column ${column + 1}${cursors}`;
    $("name").textContent = text.info().content === saved ? name : `${name} •`;
    const found = $("find").hidden ? null : editor.findState();
    if (found !== null) {
        $("found").textContent = !found.isGood ? "Wrong pattern"
            : found.count === 0 ? "No results" : `${found.at || "?"} of ${found.count}`;
    }
}

// Something changed: it is painted in the next frame, and the rest is done a bit each time.
function changed() {
    if (!isWaiting) requestAnimationFrame(paint);
    isWaiting = true;
    clearTimeout(resting);
    resting = setTimeout(rest);
}

let resting = 0;
function rest() {
    const isDone = editor.rest(6);
    if (!isWaiting) requestAnimationFrame(paint);
    isWaiting = true;
    if (!isDone) resting = setTimeout(rest);
}

// The keyboard ------------------------------------------------------------------------------------

const WORD_END = { way: "end" };
const KEYS = {
    ArrowLeft: ["left"], ArrowRight: ["right"], ArrowUp: ["up"], ArrowDown: ["down"],
    Home: ["home"], End: ["end"], "Ctrl+Home": ["top"], "Ctrl+End": ["bottom"],
    PageUp: ["up", { paged: true }], PageDown: ["down", { paged: true }],
    "Ctrl+ArrowLeft": ["wordLeft"], "Ctrl+ArrowRight": ["wordRight", WORD_END],
    Backspace: ["deleteLeft"], Delete: ["deleteRight"], "Ctrl+Backspace": ["wordDeleteLeft"],
    "Ctrl+Delete": ["wordDeleteRight", WORD_END], Tab: ["tab"], "Shift+Tab": ["outdent"],
    "Ctrl+a": ["selectAll"], "Ctrl+z": ["undo"], "Ctrl+y": ["redo"], "Ctrl+Shift+z": ["redo"],
    "Ctrl+d": ["addNextMatch"], "Ctrl+/": ["lineComment"], "Ctrl+Shift+k": ["deleteLines"],
    "Alt+ArrowUp": ["moveLines"], "Alt+ArrowDown": ["moveLines", { down: true }],
    "Ctrl+Alt+ArrowUp": ["addUp"], "Ctrl+Alt+ArrowDown": ["addDown"],
};

function keyOf(event) {
    const key = event.key.length === 1 ? event.key.toLowerCase() : event.key;
    return (event.ctrlKey || event.metaKey ? "Ctrl+" : "") + (event.altKey ? "Alt+" : "") +
        (event.shiftKey ? "Shift+" : "") + key;
}

function run(command, options = {}) {
    editor.run(command, options);
    changed();
}

$("keys").addEventListener("keydown", (event) => {
    if (event.isComposing) return;
    const key = keyOf(event);
    // With Shift, what moves selects.
    const moves = key.replace("Shift+", "");
    const isMove = /Arrow|Home|End|Page/.test(key);
    const [command, options] = KEYS[key] ?? (isMove ? KEYS[moves] : null) ?? [];
    if (command) run(command, { ...options, ...(isMove && event.shiftKey && { selecting: true }) });
    else if (key === "Escape") run(editor.selections.length > 1 ? "oneCursor" : "cancel");
    else if (key === "Enter") run("type", { text: "\n", keyboard: true });
    else if (key === "Ctrl+s") save();
    else if (key === "Ctrl+f") findOpen();
    else return;
    event.preventDefault();
});

// What is written comes here, and not by its keys: a keyboard may write in many ways.
let composed = null; // What an input method wrote until now, or null.
$("keys").addEventListener("input", () => {
    if (composed !== null) return;
    run("type", { text: $("keys").value, keyboard: true });
    $("keys").value = "";
});
$("keys").addEventListener("compositionstart", () => {
    composed = "";
    run("composeStart", { keyboard: true });
});
$("keys").addEventListener("compositionupdate", ({ data }) => {
    // The first letters are typed, over what is selected. The others go in place of them.
    if (composed === "") run("type", { text: data, keyboard: true });
    else run("compose", { text: data, unitsBefore: composed.length });
    composed = data;
});
$("keys").addEventListener("compositionend", () => {
    composed = null;
    $("keys").value = "";
    run("composeEnd", { keyboard: true });
});
$("keys").addEventListener("focus", () => { editor.focus(true); changed(); });
$("keys").addEventListener("blur", () => { editor.focus(false); changed(); });

// The clipboard only has text. What else a copy said is kept, for when the same text comes back.
let copied = null;
function copy(event) {
    copied = editor.copied();
    event.clipboardData.setData("text/plain", copied.text);
    event.preventDefault();
}
$("keys").addEventListener("copy", copy);
$("keys").addEventListener("cut", (event) => { copy(event); run("cut"); });
$("keys").addEventListener("paste", (event) => {
    const pasted = event.clipboardData.getData("text/plain");
    run("paste", pasted === copied?.text ? copied : { text: pasted });
    event.preventDefault();
});

// The mouse ---------------------------------------------------------------------------------------

let clicks = 0; // Of the button that is down: one, two for words, and three for lines.
function mouse(event, options) {
    const { left, top } = $("code").getBoundingClientRect();
    const hit = editor.hit(event.clientX - left, event.clientY - top);
    if (hit === null) return;
    const command = ["moveTo", "wordSelect", "lineSelect"][clicks - 1];
    run(options.command ?? command, { place: hit.place, aside: hit.aside,
        selecting: options.selecting });
}

$("code").addEventListener("pointerdown", (event) => {
    if (event.button !== 0) return;
    // `detail` counts the clicks only in `mousedown`, which comes after this one.
    $("code").setPointerCapture(event.pointerId);
});
$("code").addEventListener("mousedown", (event) => {
    if (event.button !== 0) return;
    event.preventDefault(); // Or the textarea loses the keyboard.
    $("keys").focus();
    clicks = Math.min(event.detail, 3) || 1;
    mouse(event, { selecting: event.shiftKey, command: event.altKey ? "createCursor" : undefined });
});
$("code").addEventListener("pointermove", (event) => {
    if (clicks > 0 && event.buttons === 1) mouse(event, { selecting: true });
});
$("code").addEventListener("pointerup", () => { clicks = 0; });

$("screen").addEventListener("wheel", (event) => {
    const { scrollTop, scrollLeft } = editor.view();
    const unit = event.deltaMode === WheelEvent.DOM_DELTA_LINE ? ROW : 1;
    editor.scroll(scrollTop + event.deltaY * unit, scrollLeft + event.deltaX * unit);
    changed();
    event.preventDefault();
}, { passive: false });
$("bar").addEventListener("scroll", () => {
    if ($("bar").scrollTop === barTop) return;
    editor.scroll($("bar").scrollTop * barScale, editor.view().scrollLeft);
    changed();
});

// Find --------------------------------------------------------------------------------------------

function find(moving) {
    editor.find({ text: $("wanted").value, replacement: $("instead").value,
        regex: $("regex").checked, looping: true, moving });
    changed();
}

function findOpen() {
    $("find").hidden = false;
    $("wanted").value = editor.findSeed();
    $("wanted").focus();
    $("wanted").select();
    find(false);
}

function findDo(command) {
    editor.findDo(command);
    changed();
}

$("find").addEventListener("input", () => find(true));
$("find").addEventListener("keydown", (event) => {
    if (event.key === "Enter" && event.target.type === "text") {
        findDo(event.shiftKey ? "previous" : "next");
    } else if (event.key === "Escape") {
        editor.findClose();
        $("find").hidden = true;
        $("keys").focus();
    }
});
$("next").onclick = () => findDo("next");
$("replaceAll").onclick = () => findDo("replaceAll");

// The page ----------------------------------------------------------------------------------------

$("open").onclick = () => $("file").click();
$("file").onchange = () => openFile($("file").files[0]);
$("save").onclick = save;
document.body.ondragover = (event) => event.preventDefault();
document.body.ondrop = (event) => {
    event.preventDefault();
    openFile(event.dataTransfer.files[0]);
};
function resized() {
    editor.viewSettings(sizes());
    changed();
}
$("wrap").onchange = resized;

open(`// Open a file, or drop one here.
function greet(name) {
    if (name === "") {
        return "Who are you?";
    }
    return \`Hello, \${name}!\`;
}
`, "hello.js");
$("keys").focus();
new ResizeObserver(resized).observe($("screen"));
