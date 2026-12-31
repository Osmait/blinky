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

// What the person has to know, until another file is opened. Nothing is nothing.
function notice(message) {
    $("notice").textContent = message;
}

const isChanged = () => text !== null && (waiting.length > 0 || text.info().content !== saved);

// What saving will change without anybody editing it.
function changesOfSaving(path) {
    const { isMixed, newline } = text.info();
    const said = [];
    if (text.wasReplaced) {
        said.push(`${path} is not UTF-8. What could not be read is a \uFFFD, and saving writes that.`);
    }
    if (isMixed) {
        said.push(`The lines of ${path} end in two ways, and saving leaves only ` +
            `${newline.toUpperCase()}.`);
    }
    return said.join(" ");
}

function open(bytes, path) {
    // The one that was there is closed when the new one is open: there may be no memory for it.
    const start = typeof bytes === "string" ? bytes : new TextDecoder().decode(bytes.slice(0, 200));
    const opened = blinky.open(bytes,
        { language: blinky.languageOf(path, start.split("\n", 1)[0]) });
    let over;
    try {
        over = opened.editor({ bidi: true, direction: "byText", measure, letterWidth,
            rowHeight: ROW, ...sizes() });
    } catch (error) {
        opened.close();
        throw error;
    }
    editor?.close();
    text?.close();
    [text, editor] = [opened, over];
    kept.clear();
    waiting.length = 0;
    name = path;
    saved = text.info().content;
    editor.focus();
    $("find").hidden = true;
    $("language").textContent = text.language ?? "plain text";
    notice(changesOfSaving(path));
    changed();
}

async function openFile(file) {
    if (!file) return;
    let bytes;
    try {
        bytes = new Uint8Array(await file.arrayBuffer());
    } catch {
        notice(`${file.name} cannot be read.`); // As a folder that is dropped.
        return;
    }
    if (isChanged() && !confirm(`${name} is not saved. Open ${file.name} and lose what changed?`)) {
        return;
    }
    try {
        open(bytes, file.name);
    } catch (error) {
        if (error.code === "failure") throw error;
        notice(`${file.name} cannot be opened: ${error.message}.`);
    }
    $("keys").focus();
}

addEventListener("beforeunload", (event) => {
    if (isChanged()) event.preventDefault(); // The browser asks.
});

function save() {
    const link = document.createElement("a");
    link.href = URL.createObjectURL(new Blob([text.file()]));
    // Something may be wrong in it after a failure, so it does not go over the file.
    link.download = hasFailed ? `copy of ${name}` : name;
    link.click();
    URL.revokeObjectURL(link.href);
    saved = text.info().content;
    changed();
}

// After a failure of the module only its texts can be read. It should never happen.
let hasFailed = false;
function failed(error) {
    if (error?.code !== "failure") return;
    hasFailed = true;
    clearTimeout(resting);
    notice("Something failed inside of the editor. Save a copy, and load the page again.");
}
addEventListener("error", (event) => failed(event.error));
addEventListener("unhandledrejection", (event) => failed(event.reason));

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

function spanOf(piece) {
    const span = document.createElement("span");
    span.className = [themed(THEME, piece.type) ?? "", ...piece.looks].join(" ");
    if (piece.isBlanks) span.classList.add("blanks");
    span.textContent = piece.text;
    // Some tabs. The tab stops of a browser are not the ones of the editor.
    if (piece.width !== null) span.style.cssText = `display:inline-block;width:${piece.width}px`;
    return span;
}

function elementOf(content) {
    const row = document.createElement("div");
    row.className = "row";
    for (const { look, left, width, isWholeLine } of content.decorations) {
        const back = box(`back ${look}`, left, 0, width);
        if (isWholeLine) back.style.width = "100vw";
        row.append(back);
    }
    if (content.runs === null) row.append(...content.pieces.map(spanOf));
    // Letters from right to left: the browser shapes them, and each run has its place.
    for (const { left, width, isFromRight, pieces } of content.runs ?? []) {
        const run = box("run", left, 0, width);
        if (isFromRight) run.dir = "rtl";
        run.append(...pieces.map(spanOf));
        row.append(run);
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
    if (hasFailed) return;
    const frame = editor.frame();
    const topOf = (index) => frame.rows[index].top - frame.scrollTop;
    const elements = frame.rows.map((row, index) => {
        const element = kept.get(row.content) ?? elementOf(row.content);
        element.style.top = `${topOf(index)}px`;
        element.style.paddingLeft = row.content.runs === null ? `${row.left}px` : 0;
        return element;
    });
    kept.clear();
    frame.rows.forEach((row, index) => kept.set(row.content, elements[index]));
    $("rows").replaceChildren(...elements);
    $("margin").replaceChildren(...frame.rows.map((row, index) => marginOf(row, topOf(index))));
    $("backs").replaceChildren(
        ...frame.guides.map(({ row, left, isActive }) =>
            box(isActive ? "guide active" : "guide", left, topOf(row), 1)),
        ...frame.selections.map(({ row, left, width, goesOn }) => {
            const more = goesOn ? letterWidth : 0;
            const start = frame.rows[row].isFromRight ? left - more : left;
            return box("selection", start, topOf(row), width + more);
        }));
    $("fronts").replaceChildren(...frame.cursors.map(({ row, left }) => {
        // A line from right to left starts at the side of the page, where nobody would see it.
        const { isFromRight, width } = frame.rows[row];
        return box("cursor", isFromRight ? Math.min(left, width - 2) : left, topOf(row), 2);
    }));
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
    $("state").textContent = waiting.length > 0 ? "Working. What you write comes after it."
        : `Line ${line + 1}, column ${column + 1}${cursors}`;
    $("name").textContent = isChanged() ? `${name} •` : name;
    const found = $("find").hidden ? null : editor.findState();
    if (found !== null) {
        $("found").textContent = !found.isGood ? "Wrong pattern"
            : NO_ROOM.includes(found.result) ? "There is no room for it"
            : found.count === 0 ? "No results" : `${found.at || "?"} of ${found.count}`;
    }
}

// Something changed: it is painted in the next frame, and the rest is done a bit each time.
function changed() {
    if (hasFailed) return;
    if (!isWaiting) requestAnimationFrame(paint);
    isWaiting = true;
    clearTimeout(resting);
    resting = setTimeout(rest);
}

let resting = 0;
function rest() {
    let isDone = editor.rest(6);
    // What is done now may leave more to do, and then the next one may have to wait for it.
    while (waiting.length > 0 && !didWait(waiting[0], isDone)) {
        waiting.shift();
        isDone = false;
    }
    if (!isWaiting) requestAnimationFrame(paint);
    isWaiting = true;
    if (!isDone) resting = setTimeout(rest);
}

// What a person does ------------------------------------------------------------------------------

// While all is replaced nobody else edits, and a command is `busy`. It is done after that, in its
// order, so nothing that is typed is lost.
const waiting = [];
const NO_ROOM = ["limitReached", "outOfMemory"];

// Does something that answers how it went. True if it has to wait, which it does not after `rest`
// ended: then there is nothing to wait for.
function didWait(action, isDone = false) {
    const result = action();
    if (result === "busy" && !isDone) return true;
    if (result === "busy" || NO_ROOM.includes(result)) {
        notice(`The last command could not be done: ${result}.`);
    }
    return false;
}

function act(action) {
    if (waiting.length > 0 || didWait(action)) waiting.push(action);
    changed();
}

// The keyboard ------------------------------------------------------------------------------------

const WORD_END = { way: "end" };
const KEYS = {
    ArrowLeft: ["left"], ArrowRight: ["right"], ArrowUp: ["up"], ArrowDown: ["down"],
    Home: ["home"], End: ["end"], "Ctrl+Home": ["top"], "Ctrl+End": ["bottom"],
    PageUp: ["up", { paged: true }], PageDown: ["down", { paged: true }],
    "Ctrl+ArrowLeft": ["wordLeft"], "Ctrl+ArrowRight": ["wordRight", WORD_END],
    Backspace: ["deleteLeft"], "Shift+Backspace": ["deleteLeft"], Delete: ["deleteRight"],
    "Ctrl+Backspace": ["wordDeleteLeft"],
    "Ctrl+Delete": ["wordDeleteRight", WORD_END], Tab: ["tab"], "Shift+Tab": ["outdent"],
    "Ctrl+a": ["selectAll"], "Ctrl+z": ["undo"], "Ctrl+y": ["redo"], "Ctrl+Shift+z": ["redo"],
    "Ctrl+d": ["addNextMatch"], "Ctrl+/": ["lineComment"], "Ctrl+Shift+k": ["deleteLines"],
    "Alt+ArrowUp": ["moveLines"], "Alt+ArrowDown": ["moveLines", { down: true }],
    "Alt+Shift+ArrowUp": ["copyLines"], "Alt+Shift+ArrowDown": ["copyLines", { down: true }],
    "Ctrl+Alt+ArrowUp": ["addUp"], "Ctrl+Alt+ArrowDown": ["addDown"],
};
// These select with Shift. Any other key with Shift is another key.
const MOVES = new Set(["left", "right", "up", "down", "home", "end", "top", "bottom", "wordLeft",
    "wordRight"]);

function keyOf(event) {
    const key = event.key.length === 1 ? event.key.toLowerCase() : event.key;
    return (event.ctrlKey || event.metaKey ? "Ctrl+" : "") + (event.altKey ? "Alt+" : "") +
        (event.shiftKey ? "Shift+" : "") + key;
}

function run(command, options = {}) {
    act(() => editor.run(command, options));
}

$("keys").addEventListener("keydown", (event) => {
    if (event.isComposing) return;
    const key = keyOf(event);
    const moves = KEYS[key.replace("Shift+", "")];
    const isMove = MOVES.has(moves?.[0]);
    const [command, options] = KEYS[key] ?? (isMove ? moves : null) ?? [];
    if (command) run(command, { ...options, ...(isMove && event.shiftKey && { selecting: true }) });
    else if (key === "Escape" || key === "Shift+Escape") run(editor.selections.length > 1 ? "oneCursor" : "cancel");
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
const PRESSES = ["moveTo", "wordSelect", "lineSelect"];
// With Alt there is one cursor more, and only that one changes. While the button is down it is the
// same without Alt: there is no other one then.
const ALT_PRESSES = ["createCursor", "lastWordSelect", "lastLineSelect"];
const DRAGS = ["lastMoveTo", "lastWordSelect", "lastLineSelect"];
function mouse(event, commands, selecting) {
    const { left, top } = $("code").getBoundingClientRect();
    const hit = editor.hit(event.clientX - left, event.clientY - top);
    if (hit === null) return;
    run(commands[clicks - 1], { place: hit.place, aside: hit.aside, selecting });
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
    mouse(event, event.altKey ? ALT_PRESSES : PRESSES, event.shiftKey);
});
$("code").addEventListener("pointermove", (event) => {
    if (clicks > 0 && event.buttons === 1) mouse(event, DRAGS, true);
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
    const asked = { text: $("wanted").value, replacement: $("instead").value,
        regex: $("regex").checked, looping: true, moving };
    act(() => editor.find(asked));
}

function findOpen() {
    $("find").hidden = false;
    $("wanted").value = editor.findSeed();
    $("wanted").focus();
    $("wanted").select();
    find(false);
}

function findDo(command) {
    act(() => editor.findDo(command));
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
$("file").onchange = () => {
    openFile($("file").files[0]);
    $("file").value = ""; // Or the same file does not open twice.
};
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
