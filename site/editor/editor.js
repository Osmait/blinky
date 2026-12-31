// The editor of the home page: it takes the place of a picture of itself that the tool wrote in the
// page. All that it knows of code comes from Blinky, and here are only the painting and the keyboard.
import { load, themed } from "../blinky/blinky.js";
import { THEME } from "./theme.js";

const IS_MAC = /Mac|iPhone|iPad/.test(navigator.platform);
const WIDE = 100_000; // Pixels, for what goes along the whole row.
const SAID_MOST = 200; // Letters of what is selected, for a screen reader.

// Loading -----------------------------------------------------------------------------------------

// The module is beside, also compressed: not every server compresses what it gives.
async function moduleBytes() {
    const small = new URL("../blinky/blinky.wasm.bin", import.meta.url);
    if (typeof DecompressionStream === "undefined") {
        return (await fetch(new URL("../blinky/blinky.wasm", import.meta.url))).arrayBuffer();
    }
    const answer = await fetch(small);
    if (!answer.ok) throw new Error(`${small.pathname}: ${answer.status}`);
    return new Response(answer.body.pipeThrough(new DecompressionStream("gzip"))).arrayBuffer();
}

let loaded = null;
function blinkyLoad() {
    loaded ??= moduleBytes().then(load);
    return loaded;
}

// Calls it when the page has nothing better to do, and not before who looks at it can see `element`.
export function whenSeen(element, action) {
    const watcher = new IntersectionObserver((entries) => {
        if (!entries.some(({ isIntersecting }) => isIntersecting)) return;
        watcher.disconnect();
        if (document.readyState === "complete") action();
        else addEventListener("load", () => action(), { once: true });
    }, { rootMargin: "200px" });
    watcher.observe(element);
}

// The keyboard ------------------------------------------------------------------------------------

const WORD_END = { way: "end" };
const KEYS = {
    ArrowLeft: ["left"], ArrowRight: ["right"], ArrowUp: ["up"], ArrowDown: ["down"],
    Home: ["home"], End: ["end"], "Ctrl+Home": ["top"], "Ctrl+End": ["bottom"],
    PageUp: ["up", { paged: true }], PageDown: ["down", { paged: true }],
    "Ctrl+ArrowLeft": ["wordLeft"], "Ctrl+ArrowRight": ["wordRight", WORD_END],
    Backspace: ["deleteLeft"], "Shift+Backspace": ["deleteLeft"], Delete: ["deleteRight"],
    "Ctrl+Backspace": ["wordDeleteLeft"], "Ctrl+Delete": ["wordDeleteRight", WORD_END],
    Tab: ["tab"], "Shift+Tab": ["outdent"], "Ctrl+a": ["selectAll"], "Ctrl+z": ["undo"],
    "Ctrl+y": ["redo"], "Ctrl+Shift+z": ["redo"], "Ctrl+d": ["addNextMatch"],
    "Ctrl+Shift+l": ["selectMatches"], "Ctrl+/": ["lineComment"], "Ctrl+Shift+k": ["deleteLines"],
    "Alt+ArrowUp": ["moveLines"], "Alt+ArrowDown": ["moveLines", { down: true }],
    "Alt+Shift+ArrowUp": ["copyLines"], "Alt+Shift+ArrowDown": ["copyLines", { down: true }],
    "Ctrl+Alt+ArrowUp": ["addUp"], "Ctrl+Alt+ArrowDown": ["addDown"],
};
if (IS_MAC) {
    Object.assign(KEYS, { "Ctrl+ArrowLeft": ["home"], "Ctrl+ArrowRight": ["end"],
        "Ctrl+ArrowUp": ["top"], "Ctrl+ArrowDown": ["bottom"], "Alt+ArrowLeft": ["wordLeft"],
        "Alt+ArrowRight": ["wordRight", WORD_END], "Alt+Backspace": ["wordDeleteLeft"],
        "Ctrl+Backspace": ["deleteAllLeft"] });
}
const MOVES = new Set(["left", "right", "up", "down", "home", "end", "top", "bottom", "wordLeft",
    "wordRight"]); // These select with Shift.

function keyOf(event) {
    const key = event.key.length === 1 ? event.key.toLowerCase() : event.key;
    return (event.ctrlKey || event.metaKey ? "Ctrl+" : "") + (event.altKey ? "Alt+" : "") +
        (event.shiftKey ? "Shift+" : "") + key;
}

// Before the text of the textarea there is always this: a telephone says that it deletes a letter only
// if there is one.
const BEFORE = " ";

// Painting ----------------------------------------------------------------------------------------

function make(className, parent) {
    const element = document.createElement("div");
    element.className = className;
    parent?.append(element);
    return element;
}

function box(className, left, top, width, height) {
    const element = make(className);
    element.style.cssText = `left:${left}px;top:${top}px;width:${width}px;height:${height}px`;
    return element;
}

function classOf(piece) {
    const name = themed(THEME, piece.type);
    return [name ? `t-${name}` : "", ...piece.looks.map((look) => `l-${look}`)].join(" ").trim();
}

function spanOf(piece) {
    const span = document.createElement("span");
    span.className = classOf(piece);
    span.textContent = piece.text;
    // The tab stops of a browser are not the ones of the editor.
    if (piece.width !== null) span.style.cssText = `display:inline-block;width:${piece.width}px`;
    return span;
}

// A text on the screen: its rows, its keyboard and its mouse. `root` is an element with a height.
class Screen {
    #blinky;
    #options;
    #parts;
    #kept = new Map();
    #file = null;
    #editor = null;
    #isWaiting = false;
    #resting = 0;
    #queue = [];
    #composed = null;
    #clicks = 0;
    #copied = null;
    #leaves = false; // After Esc, Tab goes to what is after the editor.
    #scrolled = [0, 0];
    #letter = 8;
    #started = 0;
    #digits = 3;
    #spoken = -1;
    hasFailed = false;
    commands = 0; // How many were done, and of how many letters the core asked the width.
    measured = 0;

    constructor(root, blinky, options) {
        this.#blinky = blinky;
        this.#options = options;
        const scroll = make("bk-scroll");
        const tall = make("bk-tall", scroll);
        const view = make("bk-view", tall);
        const margin = make("bk-margin", view);
        margin.setAttribute("aria-hidden", "true"); // Or a reader says every number before the code.
        const code = make("bk-code", view);
        const [backs, rows, fronts] = ["bk-backs", "bk-rows", "bk-fronts"].map((name) => make(name, code));
        const keys = document.createElement("textarea");
        keys.className = "bk-keys";
        for (const [name, value] of Object.entries({ "aria-label": this.#options.label, wrap: "off",
            autocapitalize: "off", autocomplete: "off", autocorrect: "off", spellcheck: "false",
            "aria-describedby": this.#options.describedBy })) {
            keys.setAttribute(name, value);
        }
        keys.value = BEFORE;
        view.append(keys);
        this.#parts = { root, scroll, tall, view, margin, code, backs, rows, fronts, keys };
        root.replaceChildren(scroll);
        root.classList.add("bk-live");
        this.#listen();
    }

    get editor() { return this.#editor; }
    get file() { return this.#file; }
    get rowHeight() { return this.#options.rowHeight; }
    get isFocused() { return document.activeElement === this.#parts.keys; }

    // The texts that are open stay so: `show` takes one of them, or opens it.
    open(text, language) {
        const file = this.#blinky.open(text, { language, cursors: 500, marks: 500 });
        this.#measure();
        const editor = file.editor({ rowHeight: this.#options.rowHeight, letterWidth: this.#letter,
            measure: this.measure, spaceTop: this.#options.spaceTop, spaceBottom: this.#options.spaceBottom,
            ...this.#sizes(file) });
        return { file, editor };
    }

    show({ file, editor }) {
        [this.#file, this.#editor] = [file, editor];
        this.#kept.clear();
        this.#queue.length = 0;
        this.resize();
        editor.focus(this.isFocused);
    }

    // The core asks once for each letter, and this is all that it knows of a font.
    measure = (letter) => {
        this.measured += 1;
        return this.pen.measureText(letter).width;
    };

    #measure() {
        const style = getComputedStyle(this.#parts.root);
        this.pen ??= document.createElement("canvas").getContext("2d");
        this.pen.font = `${style.fontWeight} ${style.fontSize} ${style.fontFamily}`;
        this.pen.fontKerning = "none";
        this.#letter = this.measure(" "); // For the core a letter is as wide as a space.
    }

    #sizes(file = this.#file) {
        const { view, margin, code } = this.#parts;
        this.#digits = Math.max(2, String(file.linesCount).length);
        const width = Math.ceil(this.#digits * this.#letter) + 38;
        margin.style.width = `${width}px`;
        code.style.left = `${width}px`;
        return { width: Math.max(40, view.clientWidth - width), height: Math.max(1, view.clientHeight),
            wrap: this.#isWrapping ? "on" : "off", wrapIndent: "same" };
    }

    // The font, or the size of the screen, may be another one.
    resize() {
        if (this.#editor === null || this.hasFailed) return;
        const { root, view, scroll } = this.#parts;
        view.style.width = `${scroll.clientWidth}px`;
        view.style.height = `${root.clientHeight}px`;
        this.#measure();
        this.#kept.clear();
        this.#editor.viewSettings({ letterWidth: this.#letter, measure: this.measure,
            rowHeight: this.#options.rowHeight, ...this.#sizes() });
        this.changed();
    }

    // Something changed: it is painted in the next frame, and the rest is done a bit each time.
    changed() {
        if (this.hasFailed || this.#editor === null) return;
        if (!this.#isWaiting) requestAnimationFrame(() => this.#paint());
        this.#isWaiting = true;
        clearTimeout(this.#resting);
        this.#resting = setTimeout(() => this.#rest(), 0);
    }

    #rest() {
        this.#guard(() => {
            let isDone = this.#editor.rest(5);
            // While all is replaced nobody else edits, and what was typed waits.
            while (this.#queue.length > 0) {
                if (this.#queue[0]() === "busy" && !isDone) break;
                this.#queue.shift();
                isDone = false;
            }
            if (!this.#isWaiting) requestAnimationFrame(() => this.#paint());
            this.#isWaiting = true;
            if (!isDone) this.#resting = setTimeout(() => this.#rest(), 0);
        });
    }

    #guard(action) {
        try {
            return action();
        } catch (error) {
            if (error?.code !== "failure") throw error;
            this.hasFailed = true;
            this.#options.onFail(error);
            return "invalid";
        }
    }

    act(action) {
        if (this.#editor === null || this.hasFailed) return;
        this.commands += 1;
        this.#started = performance.now();
        this.#guard(() => {
            if (this.#queue.length > 0 || action() === "busy") this.#queue.push(action);
        });
        this.#spent = performance.now() - this.#started;
        this.changed();
    }
    #spent = null;

    run(command, options = {}) {
        this.act(() => this.#editor.run(command, options));
    }

    focus() {
        this.#parts.keys.focus({ preventScroll: true });
    }

    #rowOf(row) {
        const element = make("bk-row");
        for (const { look, left, width, isWholeLine } of row.content.decorations) {
            element.append(box(`bk-back l-${look}`, left, 0, isWholeLine ? WIDE : width, this.rowHeight));
        }
        element.append(...row.content.pieces.map(spanOf));
        return element;
    }

    #marginOf(row, top, isActive) {
        const line = make(isActive ? "bk-number bk-active" : "bk-number");
        line.style.top = `${top}px`;
        if (row.rowInLine === 0) line.textContent = row.line + 1;
        if (row.fold !== null) {
            const fold = make(`bk-fold bk-${row.fold}`, line);
            fold.dataset.line = row.line;
        }
        return line;
    }

    #paint() {
        this.#isWaiting = false;
        this.#guard(() => this.#paintNow());
    }

    #paintNow() {
        if (this.hasFailed) return;
        const { root, scroll, tall, margin, code, backs, rows, fronts, keys } = this.#parts;
        const start = performance.now();
        const frame = this.#editor.frame();
        const spent = performance.now() - start;
        const height = this.rowHeight;
        const topOf = (index) => frame.rows[index].top - frame.scrollTop;
        const elements = frame.rows.map((row, index) => {
            const element = this.#kept.get(row.content) ?? this.#rowOf(row);
            element.style.top = `${topOf(index)}px`;
            element.style.paddingLeft = `${row.left}px`;
            return element;
        });
        this.#kept.clear();
        frame.rows.forEach((row, index) => this.#kept.set(row.content, elements[index]));
        rows.replaceChildren(...elements);
        const active = new Set(frame.cursors.map(({ row }) => frame.rows[row]?.line));
        margin.replaceChildren(...frame.rows.map((row, index) =>
            this.#marginOf(row, topOf(index), active.has(row.line))));
        backs.replaceChildren(
            ...frame.guides.map(({ row, left, isActive }) =>
                box(isActive ? "bk-guide bk-active" : "bk-guide", left, topOf(row), 1, height)),
            ...frame.selections.map(({ row, left, width, goesOn }) =>
                box("bk-selection", left, topOf(row), width + (goesOn ? this.#letter : 0), height)));
        fronts.replaceChildren(...frame.cursors.map(({ row, left, isMain }) =>
            box(isMain ? "bk-cursor bk-main" : "bk-cursor", left, topOf(row), 2, height)));
        code.style.setProperty("--left", `${-frame.scrollLeft}px`);
        // Where the system puts what helps to write, as the list of an input method.
        const main = frame.cursors.find(({ isMain }) => isMain);
        if (main) {
            keys.style.top = `${topOf(main.row)}px`;
            keys.style.left = `${code.offsetLeft + Math.max(0, main.left - frame.scrollLeft)}px`;
        }
        const view = this.#editor.view();
        tall.style.height = `${Math.max(view.height, root.clientHeight)}px`;
        tall.style.width = `${Math.max(scroll.clientWidth,
            this.#isWrapping ? 0 : view.width + code.offsetLeft)}px`;
        this.#scrolled = [frame.scrollTop, frame.scrollLeft];
        if (scroll.scrollTop !== frame.scrollTop) scroll.scrollTop = frame.scrollTop;
        if (scroll.scrollLeft !== frame.scrollLeft) scroll.scrollLeft = frame.scrollLeft;
        // The command, and the frame that came after it.
        this.#options.onFrame(frame, { screen: this, letter: this.#letter,
            ms: this.#spent === null ? null : this.#spent + spent });
        this.#spent = null;
        if (Math.max(2, String(this.#file.linesCount).length) !== this.#digits) this.resize();
    }

    // In a narrow screen the lines wrap, so that nobody has to go to the side to read them.
    get #isWrapping() {
        return this.#parts.view.clientWidth < 560;
    }

    // What a screen reader says after a move, as in any text: what is selected, the line where the cursor came to, or
    // the word or the letter beside it.
    #say(command, isSelecting) {
        const { line, column } = this.#file.positionOf(this.#editor.selections[0].cursor);
        const text = this.#file.lineText(line);
        const isOther = line !== this.#spoken;
        this.#spoken = line;
        const letter = String.fromCodePoint(text.codePointAt(column) ?? 10);
        this.#options.onSay(isSelecting ? `Selected: ${this.#editor.copied().text.slice(0, SAID_MOST)}`
            : isOther ? text.trim() === "" ? "Blank line" : text
            : command === "wordLeft" ? /^\s*(\S*)/.exec(text.slice(column))[1]
            : command === "wordRight" ? /(\S*)\s*$/.exec(text.slice(0, column))[1]
            : letter === "\n" ? "End of the line" : letter === " " ? "Space" : letter);
    }

    #listen() {
        const { scroll, code, margin, keys, root, view } = this.#parts;
        keys.addEventListener("keydown", (event) => this.#keyDown(event));
        // What is written comes here, and not by its keys: a keyboard may write in many ways.
        keys.addEventListener("input", () => {
            if (this.#composed !== null) return;
            const { value } = keys;
            keys.value = BEFORE;
            if (value.length < BEFORE.length) this.run("deleteLeft");
            else if (value !== BEFORE) {
                const text = value.startsWith(BEFORE) ? value.slice(BEFORE.length) : value;
                this.run("type", { text, keyboard: true });
            }
        });
        keys.addEventListener("compositionstart", () => {
            this.#composed = "";
            this.run("composeStart", { keyboard: true });
        });
        keys.addEventListener("compositionupdate", ({ data }) => {
            // The first letters are typed, over what is selected. The others go in place of them.
            const before = this.#composed;
            if (before === "") this.run("type", { text: data, keyboard: true });
            else this.run("compose", { text: data, unitsBefore: before.length });
            this.#composed = data;
        });
        keys.addEventListener("compositionend", () => {
            this.#composed = null;
            keys.value = BEFORE;
            this.run("composeEnd", { keyboard: true });
        });
        keys.addEventListener("focus", () => this.#focused(true));
        keys.addEventListener("blur", () => this.#focused(false));
        const copy = (event) => {
            this.#copied = this.#editor.copied();
            event.clipboardData.setData("text/plain", this.#copied.text);
            event.preventDefault();
        };
        keys.addEventListener("copy", copy);
        keys.addEventListener("cut", (event) => { copy(event); this.run("cut"); });
        keys.addEventListener("paste", (event) => {
            const text = event.clipboardData.getData("text/plain");
            this.run("paste", text === this.#copied?.text ? this.#copied : { text });
            event.preventDefault();
        });

        margin.addEventListener("click", (event) => {
            const { line } = event.target.dataset;
            if (line === undefined) return;
            this.act(() => this.#editor.foldPress(Number(line)));
        });
        // With a finger a drag is of the page, and only a tap is of the editor.
        view.addEventListener("click", (event) => {
            if (event.pointerType === "mouse" || margin.contains(event.target)) return;
            this.focus();
            this.#clicks = Math.min(event.detail, 3) || 1;
            this.#mouse(event, ["moveTo", "wordSelect", "lineSelect"], false);
            this.#clicks = 0;
        });
        let isMouse = false;
        code.addEventListener("pointerdown", (event) => {
            isMouse = event.pointerType === "mouse" && event.button === 0;
            if (isMouse) code.setPointerCapture(event.pointerId);
        });
        code.addEventListener("mousedown", (event) => {
            if (event.button !== 0 || !isMouse) return;
            event.preventDefault(); // Or the textarea loses the keyboard.
            this.focus();
            this.#clicks = Math.min(event.detail, 3) || 1;
            this.#mouse(event, event.altKey ? ["createCursor", "lastWordSelect", "lastLineSelect"]
                : ["moveTo", "wordSelect", "lineSelect"], event.shiftKey);
        });
        code.addEventListener("pointermove", (event) => {
            if (!isMouse || this.#clicks === 0 || event.buttons !== 1) return;
            this.#mouse(event, ["lastMoveTo", "lastWordSelect", "lastLineSelect"], true);
        });
        code.addEventListener("pointerup", () => { this.#clicks = 0; });

        scroll.addEventListener("scroll", () => {
            if (this.#editor === null || this.hasFailed) return;
            const { scrollTop, scrollLeft } = scroll;
            if (Math.abs(scrollTop - this.#scrolled[0]) < 1 &&
                Math.abs(scrollLeft - this.#scrolled[1]) < 1) return;
            this.#editor.scroll(scrollTop, scrollLeft);
            this.#paint();
        });
        new ResizeObserver(() => this.resize()).observe(root);
        // Until its font is there, the letters have other widths.
        document.fonts?.addEventListener("loadingdone", () => this.resize());
    }

    #focused(hasFocus) {
        this.#leaves = false;
        this.#parts.root.classList.toggle("bk-focused", hasFocus);
        if (this.hasFailed || this.#editor === null) return;
        this.#editor.focus(hasFocus);
        this.changed();
    }

    #keyDown(event) {
        if (event.isComposing || event.key === "Unidentified") return;
        const key = keyOf(event);
        if (this.#leaves && (key === "Tab" || key === "Shift+Tab")) return; // The browser moves on.
        if (event.key === "Shift") return;
        this.#leaves = false;
        const moves = KEYS[key.replace("Shift+", "")];
        const isMove = MOVES.has(moves?.[0]);
        const [command, options] = KEYS[key] ?? (isMove ? moves : null) ?? [];
        if (command) {
            const isSelecting = isMove && event.shiftKey;
            this.run(command, { ...options, ...(isSelecting && { selecting: true }) });
            if (isMove) this.#say(command, isSelecting);
        } else if (event.key === "Escape") {
            this.run(this.#editor.selections.length > 1 ? "oneCursor" : "cancel");
            this.#leaves = true;
            this.#options.onSay("Now Tab leaves the editor");
        } else if (key === "Enter" || key === "Shift+Enter") {
            this.run("type", { text: "\n", keyboard: true });
        } else if (key === "Ctrl+f") {
            this.#options.onFind();
        } else {
            return;
        }
        event.preventDefault();
    }

    #mouse(event, commands, selecting) {
        const { left, top } = this.#parts.code.getBoundingClientRect();
        const hit = this.#editor.hit(event.clientX - left, event.clientY - top);
        if (hit === null) return;
        this.run(commands[this.#clicks - 1], { place: hit.place, aside: hit.aside, selecting });
    }
}

// The editor with its files, its buttons and its box to find ----------------------------------------

const NO_ROOM = new Set(["limitReached", "outOfMemory"]);
const hasFolded = ({ rows }) => rows.some(({ fold }) => fold === "folded");

// `root` is the `.bk` that the tool wrote. Answers when somebody can type.
export async function editorStart(root, { files, onFrame }) {
    const $ = (name) => root.querySelector(`[data-bk="${name}"]`);
    const state = $("state");
    // Only one place speaks. The same words two times are said two times if they are not quite the same.
    const say = (text) => { $("said").textContent = text === $("said").textContent ? `${text}\u00a0` : text; };
    let wanted = null; // Who pressed the picture wants the cursor there.
    const remember = ({ clientX, clientY }) => { wanted = { clientX, clientY }; };
    $("screen").addEventListener("click", remember);
    state.textContent = "Loading the editor…";
    let blinky;
    try {
        blinky = await blinkyLoad();
        await document.fonts?.ready;
    } catch (error) {
        state.textContent = "The editor could not be loaded. What you see is its picture.";
        say(state.textContent);
        throw error;
    }
    $("screen").removeEventListener("click", remember);

    const find = $("find");
    const findShow = () => {
        find.hidden = false;
        $("wanted").value = screen.editor.findSeed() || $("wanted").value;
        $("wanted").focus();
        $("wanted").select();
        findAgain(false);
    };
    const findAgain = (moving) => screen.act(() => screen.editor.find({ text: $("wanted").value,
        replacement: $("instead").value, looping: true, moving }));
    const findHide = () => {
        screen.act(() => screen.editor.findClose());
        find.hidden = true;
        screen.focus();
    };

    let cursors = 1;
    const painted = (frame, facts) => {
        const { editor, file } = screen;
        const { selections } = editor;
        const { line, column } = file.positionOf(selections[0].cursor);
        state.textContent = selections.length > 1 ? `${selections.length} cursors`
            : `Line ${line + 1}, column ${column + 1}`;
        if (selections.length !== cursors) say(selections.length > 1 ? state.textContent : "One cursor");
        cursors = selections.length;
        root.querySelector("[data-do=fold]").textContent = hasFolded(frame) ? "Unfold all" : "Fold all";
        if (!find.hidden) {
            const found = editor.findState();
            $("found").textContent = found === null || $("wanted").value === "" ? ""
                : NO_ROOM.has(found.result) ? "Too many" : found.count === 0 ? "No results"
                : `${found.at || "?"} of ${found.count}`;
        }
        onFrame(frame, facts);
    };
    const style = getComputedStyle(root);
    const screen = new Screen($("screen"), blinky, {
        rowHeight: parseFloat(style.getPropertyValue("--bk-row")) || 22, onFrame: painted, onFind: findShow, onSay: say,
        label: "Code, in an editor made with Blinky", describedBy: $("leave").id, spaceTop: 12, spaceBottom: 12,
        onFail: () => {
            state.textContent = "Something failed inside of the editor. Load the page again.";
            say(state.textContent);
        },
    });

    const open = new Map();
    const fileShow = (name) => {
        const { text, language } = files.find((file) => file.name === name);
        if (!open.has(name)) open.set(name, screen.open(text, language));
        if (!find.hidden) find.hidden = true;
        screen.show(open.get(name));
        for (const tab of root.querySelectorAll("[data-file]")) {
            tab.setAttribute("aria-pressed", String(tab.dataset.file === name));
        }
    };
    for (const tab of root.querySelectorAll("[data-file]")) {
        tab.disabled = false;
        tab.addEventListener("click", () => fileShow(tab.dataset.file));
    }

    // What the buttons do, for who has no Ctrl.
    const actions = {
        cursors() {
            const { editor, file } = screen;
            if (editor.selections.length === 1 && editor.word(editor.selections[0].cursor) === null) {
                // In no word: the first one that is there three times.
                const words = file.text().match(/[A-Za-z_]{3,}/g) ?? [];
                const word = words.find((one) => words.filter((other) => other === one).length > 2);
                const text = file.text();
                const place = text.search(new RegExp(`\\b${word}\\b`));
                if (place < 0) return;
                const before = text.slice(0, place).split("\n");
                editor.select([{ cursor: file.placeOf({ line: before.length - 1, column: before.at(-1).length }) }]);
            }
            screen.run("addNextMatch");
            if (editor.selections.length === 1) screen.run("addNextMatch");
        },
        fold() {
            const { editor } = screen;
            screen.act(() => editor.fold(hasFolded(editor.frame()) ? "unfoldAll" : "foldAll"));
        },
        undo() { screen.run("undo"); },
        find() { if (find.hidden) findShow(); else findHide(); },
        next() { screen.act(() => screen.editor.findDo("next")); },
        replaceAll() { findAgain(false); screen.act(() => screen.editor.findDo("replaceAll")); },
        close: findHide,
    };
    for (const button of root.querySelectorAll("[data-do]")) {
        button.disabled = false;
        button.addEventListener("click", () => {
            const name = button.dataset.do;
            actions[name]();
            if (!["find", "next", "replaceAll", "close"].includes(name)) screen.focus();
        });
    }
    find.addEventListener("input", () => findAgain(true));
    find.addEventListener("keydown", (event) => {
        if (event.key === "Escape") findHide();
        else if (event.key === "Enter" && event.target.tagName === "INPUT") {
            screen.act(() => screen.editor.findDo(event.shiftKey ? "previous" : "next"));
        } else return;
        event.preventDefault();
    });

    fileShow(files[0].name);
    root.classList.add("bk-ready");
    if (wanted !== null) {
        screen.focus();
        requestAnimationFrame(() => {
            const { left, top } = $("screen").querySelector(".bk-code").getBoundingClientRect();
            const hit = screen.editor.hit(wanted.clientX - left, wanted.clientY - top);
            if (hit !== null) screen.run("moveTo", { place: hit.place, aside: hit.aside });
        });
    }
    return screen;
}
