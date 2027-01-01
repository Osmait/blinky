// An editor in an element of a page: `create` gives it. It paints the frames of Blinky and gives it
// the keyboard, the mouse, the finger and the clipboard. All that is known here of code comes from
// Blinky. The types are in `editor.d.ts`, and `docs/guide/page.md` says how to start.
import { BlinkyError, load, themed } from "./blinky.js";
import { FindBox } from "./find.js";
import { keyOf, keysMake } from "./keys.js";
import { COLOUR_NAMES, TYPES, stylesPut } from "./look.js";

export { TYPES };


const WIDE = 100_000; // Pixels, for what goes along the whole row.
const TALL_MOST = 10_000_000; // Pixels: a browser does not scroll something much longer.
const NARROW = 560; // Pixels, for `wrap: "narrow"`.
const SAID_MOST = 200; // Letters of what is selected, for a screen reader.
const REST_MS = 5;
const MARGIN = 38; // Pixels beside the digits: the arrow of a fold, and some air.
const NO_ROOM = new Set(["limitReached", "outOfMemory"]);
// Before the text of the textarea there is always this: a telephone says that it deletes a letter
// only if there is one.
const BEFORE = " ";
const FOLLOWED_MOST = 100_000; // Changes of somebody else for each cursor: with more, a word ends there.

// What the editor says. An app in another language gives its own in `words`.
export const WORDS = {
    label: "Code", leave: "Tab writes a tab. Press Esc and then Tab to leave.",
    left: "Now Tab leaves the editor", selected: "Selected: {text}", blankLine: "Blank line",
    endOfLine: "End of the line", space: "Space", cursors: "{count} cursors", oneCursor: "One cursor",
    find: "Find", replace: "Replace with", matchingCase: "Match case", wholeWord: "Whole words",
    regex: "Regular expression", previous: "Previous", next: "Next", replaceOne: "Replace",
    replaceAll: "Replace all", close: "Close", count: "{at} of {count}", noResults: "No results",
    wrongPattern: "Wrong pattern", noRoom: "Too many",
};

const USUAL = { theme: "auto", readOnly: false, wrap: false, lineNumbers: true, find: true,
    keys: {}, words: {}, settings: {}, view: {} };

// The module --------------------------------------------------------------------------------------

// One for all the editors of the page, by where it comes from.
const loaded = new Map();

function moduleOf({ blinky, source }) {
    if (blinky !== undefined) return blinky;
    const from = source instanceof URL ? source.href : source;
    if (from !== undefined && typeof from !== "string") return load(from);
    if (!loaded.has(from)) {
        const module = load(from);
        loaded.set(from, module);
        // Who asks again after an error asks for it again.
        module.catch(() => moduleForget(module));
    }
    return loaded.get(from);
}

function moduleForget(module) {
    for (const [from, one] of loaded) if (one === module) loaded.delete(from);
}

// Puts an editor in an element of a page, after what the element has. Answers when somebody can type.
export async function create(element, options = {}) {
    if (element?.nodeType !== 1) {
        throw new BlinkyError("an editor goes in an element of a page", "invalid");
    }
    const module = moduleOf(options);
    return new Editor(element, await module, options, () => moduleForget(module));
}

// Painting ----------------------------------------------------------------------------------------

function pixels(element, { left, top, width, height }) {
    for (const [name, value] of Object.entries({ left, top, width, height })) {
        if (value !== undefined) element.style[name] = `${value}px`;
    }
    return element;
}

const isInMargin = ({ paint }) =>
    paint.some((one) => ["glyph", "lines", "firstLine", "margin"].includes(one));
const isBehind = ({ paint }) => paint.some((one) => one === "back" || one === "block");

const clamp = (number, least, most) => Math.max(least, Math.min(number, most));

// How many pixels the text goes each second when the mouse is out of it in a drag, or 0 inside. It is the speed of Monaco, in
// parts of `part` pixels: lines, or letters to a side. `at` is from the start of the `size` pixels that are seen.
function dragSpeed(at, size, part) {
    if (at > 0 && at < size) return 0;
    const out = (at <= 0 ? -at : at - size) / part;
    const seen = size / part;
    const speed = out <= 1.5 ? Math.max(30, seen * (1 + out))
        : out <= 3 ? Math.max(60, seen * (2 + out)) : Math.max(200, seen * (7 + out));
    return (at <= 0 ? -speed : speed) * part;
}

const bytesOf = (text) => new TextEncoder().encode(text).length;
const isHalf = (unit) => unit >= 0xDC00 && unit <= 0xDFFF; // The second one of a pair.

// Changes only what is between the first letter and the last one that are others, so the cursors stay in
// their text. One that was in the middle goes to the same line and column.
function textPut(core, wanted) {
    const { document } = core;
    const now = document.text();
    if (now === wanted) return "nothingToDo";
    const most = Math.min(now.length, wanted.length);
    let first = 0;
    while (first < most && now.charCodeAt(first) === wanted.charCodeAt(first)) first += 1;
    if (isHalf(now.charCodeAt(first)) || isHalf(wanted.charCodeAt(first))) first -= 1;
    let last = 0;
    while (last < most - first &&
        now.charCodeAt(now.length - 1 - last) === wanted.charCodeAt(wanted.length - 1 - last)) last += 1;
    if (last > 0 && isHalf(now.charCodeAt(now.length - last))) last -= 1;
    const start = bytesOf(now.slice(0, first));
    const end = start + bytesOf(now.slice(first, now.length - last));
    const isInside = (place) => place > start && place < end;
    const before = core.selections.map(({ anchor, cursor }) => [anchor, cursor].map((place) =>
        isInside(place) ? document.positionOf(place) : null));
    const result = document.edit([{ start, end, text: wanted.slice(first, wanted.length - last) }]);
    if (result !== "ok" || !before.flat().some((one) => one !== null)) return result;
    const after = core.selections;
    if (after.length !== before.length) return result; // Some of them are one now.
    core.select(after.map(({ anchor, cursor }, index) => {
        const [from, to] = before[index];
        return { anchor: from === null ? anchor : document.placeOf(from),
            cursor: to === null ? cursor : document.placeOf(to) };
    }));
    return result;
}

// What the keyboard wrote last, before each cursor. An input method writes other letters in place of those, and so does
// the accent of a letter that is held. Meanwhile the app may show another file, change the text or move the
// cursors, and then the letters before a cursor are not of the word. So it is known where the word is, and not only
// how long it was. `text` is what was written, which may be nothing yet, and then what is selected goes away with the
// first letter.
class Written {
    #core;
    #version;
    #places;

    constructor(core, text) {
        this.#core = core;
        this.text = text;
        this.units = text.length; // What it takes now: an app may have written it in another way.
        this.#version = core.document.info().version;
        const bytes = bytesOf(text);
        this.#places = core.selections.map(({ anchor, cursor }) => text !== ""
            ? { start: cursor - bytes, end: cursor }
            : { start: Math.min(anchor, cursor), end: Math.max(anchor, cursor) });
    }

    // Goes with the text after an edit of somebody else. False if nobody can say where it is: the edit was over a
    // part of it and of something else, or there were several and nobody looked between them.
    follow() {
        const { document } = this.#core;
        const { version } = document.info();
        if (version === this.#version) return true;
        const { since, list } = document.changes();
        const places = this.#places;
        if (since !== this.#version || list.length * places.length > FOLLOWED_MOST) return false;
        let isOther = false;
        for (const { start, endOld, endNew } of list) {
            const more = endNew.byte - endOld.byte;
            for (const place of places) {
                if (start.byte >= place.end) continue;
                const isBefore = endOld.byte <= place.start;
                // Inside of the word, as an app that writes it in capitals.
                const isInside = start.byte >= place.start && endOld.byte <= place.end;
                if (!isBefore && (!isInside || this.text === "" || places.length > 1)) return false;
                if (isBefore) place.start += more;
                else isOther = true;
                place.end += more;
            }
        }
        if (isOther) this.units = document.text(places[0].start, places[0].end).length;
        this.#version = version;
        return true;
    }

    // If it is still before each cursor of the editor that is on the screen.
    isThere(core) {
        if (core !== this.#core || !this.follow()) return false;
        const now = core.selections;
        return now.length === this.#places.length && now.every(({ anchor, cursor }, index) => {
            const { start, end } = this.#places[index];
            return Math.max(anchor, cursor) === end &&
                Math.min(anchor, cursor) === (this.text === "" ? start : end);
        });
    }
}

// What is selected stays: it was not the person who selected it, while a word was being written.
function cursorsLeave(core) {
    const { selections } = core;
    if (selections.every(({ anchor, cursor }) => anchor === cursor)) return;
    core.select(selections.map(({ cursor }) => ({ cursor })));
}

class Editor {
    #blinky;
    #forget; // The module failed, so nobody else gets it.
    #options;
    #words;
    #key;
    #types;
    #isMac;
    #parts;
    #find;
    #pen;
    #core = null;
    #opened = new Map(); // The version of each text that `change` told.
    #listeners = new Map();
    #ends = []; // What `destroy` undoes.
    #kept = new Map(); // The element of each content that is on the screen.
    #queue = []; // What waits until all is replaced.
    #frame = 0;
    #resting = 0;
    #letter = 8;
    #row = 20;
    #digits = 0;
    #scale = 1; // Pixels of the text for each one of the bar.
    #widest = 0; // Pixels: the bar below does not come and go with each row.
    #scrolled = [0, 0]; // Where the editor left the bar: any other place is of a person.
    #written = null; // What the keyboard wrote last, or null if something else came after it.
    #isComposing = false; // `#written` is a word that an input method has not ended.
    #isWriting = false; // The browser is between the start and the end of a word.
    #isInStep = false; // It is saying what the word is now.
    #hasLeft = false; // The word ended here, and the browser does not know it yet.
    #isAccent = false; // The word is over the letter that is held, which for the browser is `BEFORE`.
    #said = null; // What it said last that the word is, or null if it said nothing yet.
    #copied = null;
    #clicks = 0; // Of the button that is down: one, two for words, and three for lines.
    #dragged = null; // The last move of the mouse with that button down, or null.
    #dragging = 0; // The frame that moves the text because the mouse is out of it, or 0.
    #leaves = false; // After Esc, Tab goes to what is after the editor.
    #spokenLine = -1;
    #spokenCursors = 1;
    #failure = null;
    #isOver = false;
    // What `frame` says: how many commands there were, of how many letters the core asked the width, and
    // how long it took in the last ones.
    #commands = 0;
    #letters = 0;
    #spent = 0;

    constructor(element, blinky, options, forget) {
        this.#blinky = blinky;
        this.#forget = forget;
        this.#options = { ...USUAL };
        const page = element.ownerDocument;
        const { platform = "" } = page.defaultView?.navigator ?? {};
        this.#isMac = /Mac|iPhone|iPad/.test(platform);
        this.#words = { ...WORDS, ...options.words };
        this.#build(page, options);
        element.append(this.#parts.root);
        try {
            this.#optionsSet(options);
            stylesPut(this.#parts.root);
            this.show(this.open(options));
            this.#listen(page);
        } catch (error) {
            this.destroy();
            throw error;
        }
    }

    // What it has -------------------------------------------------------------------------------------

    // The editor of `blinky.js` that is on the screen. After changing something with it, `changed`.
    get core() {
        if (this.#core === null) throw new BlinkyError("the editor was destroyed", "closed");
        return this.#core;
    }
    get blinky() { return this.#blinky; }
    get element() { return this.#parts.root; }
    get hasFocus() {
        return this.#parts.root.getRootNode().activeElement === this.#parts.keys;
    }
    get isFinding() { return this.#find?.isOpen ?? false; }
    // All is being replaced, and what a person does waits for it.
    get isWaiting() { return this.#queue.length > 0; }
    get hasFailed() { return this.#failure !== null; }

    get text() { return this.core.document.text(); }
    set text(text) {
        const wanted = String(text).replaceAll("\r\n", "\n"); // As the core has it.
        this.act((core) => textPut(core, wanted));
    }

    get language() { return this.core.document.language; }
    set language(language) {
        this.act(({ document }) => { document.language = language; });
    }

    // Changes some options, and says all of them.
    options(options = {}) {
        this.#optionsSet(options);
        this.resize();
        return { ...this.#options };
    }

    #optionsSet(options) {
        const now = { ...this.#options };
        for (const name of ["theme", "readOnly", "wrap", "lineNumbers", "tabSize", "find", "keys",
            "describedBy", "label"]) {
            if (options[name] !== undefined) now[name] = options[name];
        }
        now.settings = { ...now.settings, ...options.settings };
        now.view = { ...now.view, ...options.view };
        const key = keysMake(this.#isMac, now.keys); // It throws before anything changes.
        const { colours = {}, types = {}, scheme = "auto" } =
            typeof now.theme === "string" ? { scheme: now.theme } : now.theme;
        if (!["auto", "light", "dark"].includes(scheme)) {
            throw new BlinkyError(`there is no theme "${scheme}"`, "invalid");
        }
        const wrong = Object.keys(colours).find((name) => !COLOUR_NAMES.includes(name));
        if (wrong !== undefined) throw new BlinkyError(`there is no colour "${wrong}"`, "invalid");
        for (const [core] of this.#opened) core.settings(this.#settingsOf(now));
        this.#key = key;
        this.#types = { ...TYPES, ...types };
        this.#options = now;
        const { root, keys, leave } = this.#parts;
        root.classList.toggle("bk-light", scheme === "light");
        root.classList.toggle("bk-dark", scheme === "dark");
        for (const name of COLOUR_NAMES) {
            if (colours[name] === undefined) root.style.removeProperty(`--blinky-${name}`);
            else root.style.setProperty(`--blinky-${name}`, colours[name]);
        }
        keys.setAttribute("aria-label", now.label ?? this.#words.label);
        keys.readOnly = now.readOnly;
        if (now.describedBy !== undefined) keys.setAttribute("aria-describedby", now.describedBy);
        else keys.setAttribute("aria-describedby", leave.id);
        if (!now.find) this.findClose();
        this.#kept.clear();
    }

    #settingsOf({ readOnly, tabSize, settings }) {
        return { ...settings, readOnly, ...(tabSize !== undefined && { tabSize }) };
    }

    // Calls `listener` each time, until what it answers is called.
    on(type, listener) {
        if (!["change", "frame", "focus", "blur", "refused", "failure"].includes(type)) {
            throw new BlinkyError(`there is no event "${type}"`, "invalid");
        }
        if (!this.#listeners.has(type)) this.#listeners.set(type, new Set());
        const one = (event) => listener(event); // The same function may be there twice.
        this.#listeners.get(type).add(one);
        return () => this.#listeners.get(type).delete(one);
    }

    #tell(type, event) {
        for (const listener of this.#listeners.get(type) ?? []) listener(event);
    }

    // Texts -------------------------------------------------------------------------------------------

    // Another text, with an editor of its own that nobody sees until `show`. `path` is the name of a
    // file, for its language.
    open({ text = "", language, path, room, cursors, marks, lines, bidi = false } = {}) {
        const start = typeof text === "string" ? text
            : new TextDecoder().decode(text.slice(0, 200));
        const found = language !== undefined || path === undefined ? language ?? null
            : this.#blinky.languageOf(path, start.split("\n", 1)[0]);
        const document = this.#blinky.open(text, { language: found, room, cursors, marks, lines });
        try {
            this.#measure();
            const core = document.editor({ ...this.#sizes(document), bidi,
                settings: this.#settingsOf(this.#options) });
            this.#opened.set(core, document.info().version);
            return core;
        } catch (error) {
            document.close();
            throw error;
        }
    }

    // Puts on the screen one that `open` gave, and says which one was there.
    show(core) {
        if (!this.#opened.has(core)) throw new BlinkyError("`open` did not give it", "invalid");
        const before = this.#core;
        if (before !== null && before !== core && !this.hasFailed) {
            this.#wordLeave();
            before.focus(false);
        }
        this.#dragEnd(); // It was in the other one.
        this.#find?.close(false);
        this.#core = core;
        this.#kept.clear();
        this.#queue.length = 0;
        this.#widest = 0;
        [this.#spokenLine, this.#spokenCursors] = [-1, core.selections.length];
        core.focus(this.hasFocus);
        this.resize();
        return before;
    }

    // Closes one that is not on the screen, with its text.
    close(core) {
        if (core === this.#core) throw new BlinkyError("it is on the screen", "busy");
        if (!this.#opened.delete(core)) return;
        core.close();
        core.document.close();
    }

    // Takes everything away. What is on the screen of the page comes back to what it was.
    destroy() {
        if (this.#isOver) return;
        this.#isOver = true;
        clearTimeout(this.#resting);
        const { root } = this.#parts;
        root.ownerDocument.defaultView?.cancelAnimationFrame(this.#frame);
        this.#dragEnd();
        for (const end of this.#ends) end();
        root.remove();
        this.#listeners.clear();
        this.#queue.length = 0;
        this.#kept.clear();
        const all = [...this.#opened.keys()];
        this.#opened.clear();
        this.#core = null;
        if (this.#failure !== null) return; // Nothing of that module can be closed.
        for (const core of all) {
            core.close();
            core.document.close(); // It throws if the app has a snapshot of it.
        }
    }

    // Commands ----------------------------------------------------------------------------------------

    // Does something with `core`, and paints. `busy` is that it waits until all is replaced, and it
    // is done then, in its order.
    act(action) {
        if (this.#failure !== null) throw this.#failure;
        const { core } = this;
        this.#commands += 1;
        return this.#guard(() => {
            const start = performance.now();
            const result = this.#queue.length > 0 ? "busy" : action(core);
            this.#spent += performance.now() - start;
            if (result === "busy") this.#queue.push(action);
            else if (NO_ROOM.has(result)) this.#tell("refused", { result });
            this.changed();
            return result;
        });
    }

    // One of the commands of `docs/guide/web.md`, as `wordLeft`.
    run(command, options = {}) {
        return this.act((core) => core.run(command, options));
    }

    focus() {
        this.#parts.keys.focus({ preventScroll: true });
    }

    findOpen() {
        if (!this.#options.find || this.#failure !== null) return;
        this.#find ??= this.#findMake();
        this.#find.open();
    }

    findClose() {
        this.#find?.close(this.#find.element.contains(
            this.#parts.root.getRootNode().activeElement));
    }

    #findMake() {
        const find = new FindBox(this, this.#parts.root.ownerDocument, this.#words);
        this.#parts.place.before(find.element);
        return find;
    }

    // What is under a place of the window, as `{ clientX, clientY }` of an event. Null if nothing is.
    hit({ clientX, clientY }) {
        const { left, top } = this.#parts.code.getBoundingClientRect();
        return this.core.hit(clientX - left, clientY - top);
    }

    // Something changed: it is painted in the next frame, and the rest is done a bit each time.
    changed() {
        if (this.#failure !== null || this.#isOver) return;
        this.#wordLook();
        this.#paintSoon();
        clearTimeout(this.#resting);
        this.#resting = setTimeout(() => this.#rest(), 0);
        this.#changeTell();
    }

    #changeTell() {
        const { version } = this.#core.document.info();
        if (this.#opened.get(this.#core) === version) return;
        this.#opened.set(this.#core, version);
        this.#tell("change", {});
    }

    #rest() {
        this.#guard(() => {
            const core = this.#core;
            let isDone = core.rest(REST_MS);
            // While all is replaced nobody else edits, and what was typed waits.
            while (this.#queue.length > 0) {
                const result = this.#queue[0](core);
                if (result === "busy" && !isDone) break;
                if (this.#isOver || this.#core !== core) return;
                this.#queue.shift();
                if (result === "busy" || NO_ROOM.has(result)) this.#tell("refused", { result });
                isDone = false;
            }
            if (!isDone) {
                this.changed();
                return;
            }
            this.#paintSoon();
            this.#changeTell(); // The last step may have replaced something.
        });
    }

    // After a failure of the module only its texts can be read. It should never happen.
    #guard(action) {
        try {
            return action();
        } catch (error) {
            if (error?.code !== "failure" || this.#failure !== null) throw error;
            this.#failure = error;
            clearTimeout(this.#resting);
            this.#forget();
            this.#tell("failure", { error });
            return "invalid";
        }
    }

    // The screen --------------------------------------------------------------------------------------

    #build(page, { words }) {
        const make = (className, parent, tag = "div") => {
            const element = page.createElement(tag);
            element.className = className;
            parent?.append(element);
            return element;
        };
        const root = make("blinky");
        const place = make("bk-place", root);
        const scroll = make("bk-scroll", place);
        scroll.tabIndex = -1; // Or some browsers stop there with Tab.
        const tall = make("bk-tall", scroll);
        const view = make("bk-view", tall);
        const margin = make("bk-margin", view);
        margin.setAttribute("aria-hidden", "true"); // Or a reader says every number before the code.
        const code = make("bk-code", view);
        const [backs, rows, fronts] =
            ["bk-backs", "bk-rows", "bk-fronts"].map((name) => make(name, code));
        const keys = make("bk-keys", view, "textarea");
        for (const [name, value] of Object.entries({ wrap: "off", autocapitalize: "off",
            autocomplete: "off", autocorrect: "off", spellcheck: "false",
            "aria-multiline": "true" })) {
            keys.setAttribute(name, value);
        }
        keys.value = BEFORE;
        const leave = make("bk-said", root, "p");
        leave.id = `blinky-${Math.random().toString(36).slice(2)}`;
        leave.textContent = { ...WORDS, ...words }.leave;
        leave.setAttribute("aria-hidden", "true"); // It is only read with the textarea.
        const said = make("bk-said bk-says", root, "p");
        said.setAttribute("role", "status");
        this.#pen = page.createElement("canvas").getContext("2d");
        this.#parts = { root, place, scroll, tall, view, margin, code, backs, rows, fronts, keys, leave,
            said };
    }

    // The core asks once for each letter, and this is all that it knows of a font.
    #widthOf = (letter, font = 0) => {
        this.#letters += 1;
        if (font !== this.#penFont) this.#penSet(font);
        return this.#pen.measureText(letter).width;
    };
    #penFont = 0;
    #font = "";
    #penSet(font) {
        this.#penFont = font;
        this.#pen.font = `${(font & 2) === 0 ? "" : "italic "}${(font & 1) === 0 ? "" : "bold "}${
            this.#font}`;
    }

    #measure() {
        const { root } = this.#parts;
        const style = root.ownerDocument.defaultView.getComputedStyle(root);
        this.#font = `${style.fontSize} ${style.fontFamily}`;
        this.#penSet(0);
        this.#pen.fontKerning = "none";
        this.#letter = this.#widthOf(" ") || 8; // For the core a letter is as wide as a space.
        // The core has whole pixels.
        this.#row = Math.max(1, Math.round(parseFloat(style.lineHeight) || 1.5 * 14));
        root.style.setProperty("--bk-row", `${this.#row}px`);
    }

    get #isWrapping() {
        const { wrap } = this.#options;
        return wrap === "narrow" ? this.#parts.view.clientWidth < NARROW : wrap === true;
    }

    #sizes(document) {
        const { place, scroll, view, margin, code } = this.#parts;
        pixels(view, { width: scroll.clientWidth, height: scroll.clientHeight || place.clientHeight });
        this.#digits = this.#digitsOf(document);
        const width = this.#digits === 0 ? MARGIN / 2
            : Math.ceil(this.#digits * this.#letter) + MARGIN;
        margin.style.width = `${width}px`;
        code.style.left = `${width}px`;
        return { wrapIndent: "same", ...this.#options.view, rowHeight: this.#row,
            letterWidth: this.#letter, measure: this.#widthOf,
            width: Math.max(40, view.clientWidth - width), height: Math.max(1, view.clientHeight),
            wrap: this.#isWrapping ? "on" : "off" };
    }

    #digitsOf(document) {
        return this.#options.lineNumbers ? Math.max(2, String(document.linesCount).length) : 0;
    }

    // The font, or the size of the element, may be another one. It is seen by itself, but for a font
    // that a class of the page changes.
    resize() {
        if (this.#core === null || this.#failure !== null) return;
        stylesPut(this.#parts.root); // It may be in a page only now.
        this.#guard(() => {
            this.#measure();
            this.#kept.clear();
            this.#core.viewSettings(this.#sizes(this.#core.document));
            this.changed();
        });
    }

    #paintSoon() {
        if (this.#frame !== 0) return;
        this.#frame = this.#parts.root.ownerDocument.defaultView.requestAnimationFrame(() =>
            this.#paint());
    }

    #paint() {
        this.#frame = 0;
        if (this.#failure !== null || this.#isOver) return;
        this.#guard(() => this.#paintNow());
    }

    #box(className, sizes) {
        const element = this.#parts.root.ownerDocument.createElement("div");
        element.className = className;
        return pixels(element, sizes);
    }

    #spanOf(piece) {
        const span = this.#parts.root.ownerDocument.createElement("span");
        const type = themed(this.#types, piece.type);
        span.className = [...(type ? [`bk-type-${type}`] : []),
            ...piece.looks.map((look) => `bk-look-${look}`),
            ...(piece.isBlanks ? ["bk-blanks"] : [])].join(" ");
        span.textContent = piece.text;
        // Some tabs. The tab stops of a browser are not the ones of the editor.
        if (piece.width !== null) {
            span.style.display = "inline-block";
            span.style.width = `${piece.width}px`;
        }
        return span;
    }

    #rowOf({ content }) {
        const row = this.#box("bk-row", {});
        for (const one of content.decorations.filter(isBehind)) {
            const { look, left, width, isWholeLine } = one;
            row.append(this.#box(`bk-back bk-look-${look}`,
                { left, top: 0, width: isWholeLine ? WIDE : width, height: this.#row }));
        }
        if (content.runs === null) row.append(...content.pieces.map((one) => this.#spanOf(one)));
        // Letters from right to left: the browser shapes them, and each run has its place.
        for (const { left, width, isFromRight, pieces } of content.runs ?? []) {
            const run = this.#box("bk-run", { left, top: 0, width, height: this.#row });
            if (isFromRight) run.dir = "rtl";
            run.append(...pieces.map((one) => this.#spanOf(one)));
            row.append(run);
        }
        return row;
    }

    #marginOf(row, top, isActive) {
        const line = this.#box(isActive ? "bk-number bk-active" : "bk-number", { top });
        if (row.rowInLine === 0 && this.#digits > 0) line.textContent = row.line + 1;
        for (const { look } of row.content.decorations.filter(isInMargin)) {
            line.append(this.#box(`bk-glyph bk-look-${look}`, {}));
        }
        if (row.fold !== null) {
            const fold = this.#box(`bk-fold bk-${row.fold}`, {});
            fold.dataset.line = row.line;
            line.append(fold);
        }
        return line;
    }

    #paintNow() {
        const { scroll, tall, margin, code, backs, rows, fronts, keys } = this.#parts;
        const core = this.#core;
        const start = performance.now();
        const frame = core.frame();
        const ms = this.#spent + performance.now() - start;
        this.#spent = 0;
        const height = this.#row;
        const topOf = (index) => frame.rows[index].top - frame.scrollTop;
        const elements = frame.rows.map((row, index) => {
            const element = this.#kept.get(row.content) ?? this.#rowOf(row);
            element.style.top = `${topOf(index)}px`;
            element.style.paddingLeft = row.content.runs === null ? `${row.left}px` : 0;
            return element;
        });
        this.#kept.clear();
        frame.rows.forEach((row, index) => this.#kept.set(row.content, elements[index]));
        rows.replaceChildren(...elements);
        const active = new Set(frame.cursors.map(({ row }) => frame.rows[row]?.line));
        margin.replaceChildren(...frame.rows.map((row, index) =>
            this.#marginOf(row, topOf(index), active.has(row.line))));
        backs.replaceChildren(
            ...frame.guides.map(({ row, left, isActive }) => this.#box(
                isActive ? "bk-guide bk-active" : "bk-guide",
                { left, top: topOf(row), width: 1, height })),
            ...frame.selections.map(({ row, left, width, goesOn }) => {
                const more = goesOn ? this.#letter : 0;
                const start = frame.rows[row].isFromRight ? left - more : left;
                return this.#box("bk-selection",
                    { left: start, top: topOf(row), width: width + more, height });
            }));
        fronts.replaceChildren(...frame.cursors.map(({ row, left, isMain }) => {
            // A line from right to left starts at the side of the page, where nobody would see it.
            const { isFromRight, width } = frame.rows[row];
            return this.#box(isMain ? "bk-cursor bk-main" : "bk-cursor", { width: 2, height,
                left: isFromRight ? Math.min(left, width - 2) : left, top: topOf(row) });
        }));
        code.style.setProperty("--bk-left", `${-frame.scrollLeft}px`);
        // Where the system puts what helps to write, as the list of an input method.
        const main = frame.cursors.find(({ isMain }) => isMain);
        if (main) {
            pixels(keys, { top: topOf(main.row),
                left: code.offsetLeft + Math.max(0, main.left - frame.scrollLeft) });
        }
        const view = core.view();
        // Longer than what a browser scrolls, each pixel of the bar is some of the text.
        const screen = scroll.clientHeight;
        const isLong = view.height > TALL_MOST;
        this.#scale = isLong ? (view.height - screen) / (TALL_MOST - screen) : 1;
        this.#widest = this.#isWrapping ? 0 : Math.max(this.#widest, view.width + code.offsetLeft);
        pixels(tall, { height: Math.max(isLong ? TALL_MOST : view.height, screen),
            width: Math.max(scroll.clientWidth, this.#widest) });
        const top = frame.scrollTop / this.#scale;
        if (Math.abs(scroll.scrollTop - top) >= 1) scroll.scrollTop = top;
        if (scroll.scrollLeft !== frame.scrollLeft) scroll.scrollLeft = frame.scrollLeft;
        this.#scrolled = [scroll.scrollTop, scroll.scrollLeft];
        this.#find?.paint(core);
        this.#sayCursors(core.selections.length);
        this.#tell("frame", { frame, ms, commands: this.#commands, letters: this.#letters });
        if (this.#core !== core) return;
        // More digits, or the bar below came.
        if (this.#digitsOf(core.document) !== this.#digits ||
            scroll.clientHeight !== this.#parts.view.clientHeight) this.resize();
    }

    // What a screen reader says -----------------------------------------------------------------------

    // Only one place speaks. The same words two times are said two times if they are not the same.
    #say(text) {
        const { said } = this.#parts;
        said.textContent = text === said.textContent ? `${text}\u00a0` : text;
    }

    #sayCursors(count) {
        if (count === this.#spokenCursors) return;
        this.#spokenCursors = count;
        this.#say(count > 1 ? this.#words.cursors.replace("{count}", count) : this.#words.oneCursor);
    }

    // After a move, as in any text: what is selected, the line where the cursor came to, or the word
    // or the letter beside it.
    #sayMove(command, isSelecting) {
        const words = this.#words;
        const { document } = this.#core;
        const { line, column } = document.positionOf(this.#core.selections[0].cursor);
        const text = document.lineText(line);
        const isOther = line !== this.#spokenLine;
        this.#spokenLine = line;
        const letter = String.fromCodePoint(text.codePointAt(column) ?? 10);
        this.#say(isSelecting
            ? words.selected.replace("{text}", () => this.#core.copied().text.slice(0, SAID_MOST))
            : isOther ? text.trim() === "" ? words.blankLine : text
            : command === "wordLeft" ? /^\s*(\S*)/.exec(text.slice(column))[1]
            : command === "wordRight" ? /(\S*)\s*$/.exec(text.slice(0, column))[1]
            : letter === "\n" ? words.endOfLine : letter === " " ? words.space : letter);
    }

    // What a person does ------------------------------------------------------------------------------

    #listen(page) {
        const { scroll, place, code, margin, keys, root, view } = this.#parts;
        const window = page.defaultView;
        // Nothing of a person is heard after a failure.
        const listen = (target, type, action, options) =>
            target.addEventListener(type, (event) => {
                if (this.#failure === null && !this.#isOver) this.#guard(() => action(event));
            }, options);
        this.#listenKeys(keys, listen);
        // The keyboard stays where it is.
        listen(margin, "mousedown", (event) => event.preventDefault());
        // A frame that comes while the button is down has another arrow in the same place, and then a
        // browser gives no click: it is where the button goes down and up.
        const lineAt = ({ clientX, clientY }) =>
            root.getRootNode().elementFromPoint(clientX, clientY)?.dataset.line;
        const press = (line) => this.act((core) => core.foldPress(Number(line)));
        let pressed;
        listen(margin, "pointerdown", (event) => {
            pressed = event.button === 0 ? lineAt(event) : undefined;
        });
        listen(margin, "pointerup", (event) => {
            if (pressed !== undefined && lineAt(event) === pressed) press(pressed);
            pressed = undefined;
        });
        listen(margin, "click", ({ detail, target }) => { // Of a script.
            if (detail === 0 && target.dataset.line !== undefined) press(target.dataset.line);
        });
        // With a finger a drag moves the text, and only a tap is of the cursor.
        // Not every browser says in a click what it was made with.
        let pointer = "mouse";
        listen(view, "pointerdown", ({ pointerType }) => { pointer = pointerType; });
        listen(view, "click", (event) => {
            if (pointer === "mouse" || margin.contains(event.target)) return;
            this.focus();
            this.#clicks = Math.min(event.detail, 3) || 1;
            this.#mouse(event, ["moveTo", "wordSelect", "lineSelect"], false);
            this.#clicks = 0;
        });
        let isMouse = false;
        listen(code, "pointerdown", (event) => {
            isMouse = event.pointerType === "mouse" && event.button === 0;
            // `detail` counts the clicks only in `mousedown`, which comes after this one.
            if (isMouse) code.setPointerCapture(event.pointerId);
        });
        listen(code, "mousedown", (event) => {
            if (event.button !== 0 || !isMouse) return;
            event.preventDefault(); // Or the textarea loses the keyboard.
            this.focus();
            this.#clicks = Math.min(event.detail, 3) || 1;
            // With Alt there is one cursor more, and only that one changes.
            this.#mouse(event, event.altKey ? ["createCursor", "lastWordSelect", "lastLineSelect"]
                : ["moveTo", "wordSelect", "lineSelect"], event.shiftKey);
        });
        listen(code, "pointermove", (event) => {
            if (!isMouse || this.#clicks === 0) return;
            if (event.buttons !== 1) { // It went up where nobody saw it, or there is another one.
                this.#dragEnd();
                return;
            }
            this.#dragged = event;
            this.#dragSelect();
            if (this.#dragging === 0 && this.#dragSpeeds().some(Boolean)) this.#dragGoOn();
        });
        for (const type of ["pointerup", "pointercancel", "lostpointercapture"]) {
            listen(code, type, () => this.#dragEnd());
        }
        listen(scroll, "scroll", () => {
            const { scrollTop, scrollLeft } = scroll;
            if (Math.abs(scrollTop - this.#scrolled[0]) < 1 &&
                Math.abs(scrollLeft - this.#scrolled[1]) < 1) return;
            this.#core.scroll(scrollTop * this.#scale, scrollLeft);
            this.#paintAtOnce();
        });
        // In a text that is too long for a browser the wheel would jump over rows.
        listen(scroll, "wheel", (event) => {
            if (this.#scale === 1 || event.ctrlKey) return;
            const { scrollTop, scrollLeft } = this.#core.view();
            const unit = event.deltaMode === window.WheelEvent.DOM_DELTA_LINE ? this.#row : 1;
            this.#core.scroll(scrollTop + event.deltaY * unit, scrollLeft + event.deltaX * unit);
            this.#paintAtOnce();
            event.preventDefault();
        }, { passive: false });
        const watcher = new window.ResizeObserver(() => this.resize());
        watcher.observe(place);
        // Until its font is there, the letters have other widths.
        const fontsCame = () => this.resize();
        page.fonts?.addEventListener("loadingdone", fontsCame);
        this.#ends.push(() => watcher.disconnect(),
            () => page.fonts?.removeEventListener("loadingdone", fontsCame));
        root.classList.toggle("bk-focused", this.hasFocus);
    }

    #paintAtOnce() {
        this.#paintNow();
        this.changed();
    }

    #listenKeys(keys, listen) {
        listen(keys, "keydown", (event) => this.#keyDown(event));
        // What is written comes here, and not by its keys: a keyboard may write in many ways.
        listen(keys, "input", ({ isComposing }) => {
            if (this.#hasLeft) this.#textareaClear();
            if (this.#isWriting) return;
            const { value } = keys;
            keys.value = BEFORE;
            if (isComposing) return; // Of a word that ended here.
            if (value.length < BEFORE.length) this.run("deleteLeft");
            else if (!value.startsWith(BEFORE)) this.#accent(value);
            else if (value !== BEFORE) this.#type(value.slice(BEFORE.length));
        });
        const step = (action) => (event) => {
            this.#isInStep = true;
            try {
                action(event);
            } finally {
                this.#isInStep = false;
            }
        };
        listen(keys, "compositionstart", step(({ data }) => {
            this.#isWriting = true;
            this.#hasLeft = false;
            this.#said = null;
            this.#isAccent = data === BEFORE;
            this.#composeStart(this.#isAccent);
        }));
        listen(keys, "compositionupdate", step(({ data }) => {
            this.#isWriting = true; // A browser may go on with a word that ended here.
            this.#compose(data);
        }));
        listen(keys, "compositionend", step(({ data }) => {
            // What was chosen: Safari does not say it before. There it is nothing when Escape takes the word back, and also when
            // the focus goes away, but then the word stays in the textarea, which has the truth.
            const isSaid = data !== "" || this.#said === "";
            this.#compose(isSaid ? data : keys.value.slice(this.#isAccent ? 0 : BEFORE.length));
            this.#composeEnd();
            this.#textareaClear();
        }));
        listen(keys, "focus", () => this.#focused(true));
        listen(keys, "blur", () => this.#focused(false));
        // The clipboard only has text. What else a copy said is kept, for when it comes back.
        const copy = (event) => {
            this.#copied = this.#core.copied();
            event.clipboardData.setData("text/plain", this.#copied.text);
            event.preventDefault();
        };
        listen(keys, "copy", copy);
        listen(keys, "cut", (event) => {
            copy(event);
            if (!this.#options.readOnly) this.run("cut");
        });
        listen(keys, "paste", (event) => {
            const text = event.clipboardData.getData("text/plain");
            event.preventDefault();
            if (text === "" || this.#options.readOnly) return;
            this.run("paste", text === this.#copied?.text ? this.#copied : { text });
        });
    }

    // What the keyboard writes ------------------------------------------------------------------------

    // All of it is done inside of `act`, so that it knows what there is when it is its turn.

    #type(text) {
        this.act((core) => {
            const result = core.run("type", { text, keyboard: true });
            if (result === "ok") this.#written = this.#letterOf(core, text);
            return result;
        });
    }

    // The last letter of a text that was typed, if it is the one before the cursor and not half of a pair.
    #letterOf(core, text) {
        const { document, selections: [{ cursor }] } = core;
        const { line, column } = document.positionOf(cursor);
        if (column === 0) return null;
        const letter = document.text(document.placeOf({ line, column: column - 1 }), cursor);
        return letter === text.at(-1) ? new Written(core, letter) : null;
    }

    // On a Mac, the accent goes in place of the letter that is held.
    #accent(text) {
        this.act((core) => {
            const unitsBefore = this.#written?.isThere(core) ? this.#written.units : 0;
            if (unitsBefore === 0) cursorsLeave(core);
            const result = core.run("compose", { text, unitsBefore });
            if (result !== "busy") this.#written = null;
            return result;
        });
    }

    // With `isAccent` it writes over the letter that is held.
    #composeStart(isAccent) {
        this.act((core) => {
            const result = core.run("composeStart", { keyboard: true });
            if (result === "busy") return result;
            const letter = isAccent && this.#written?.isThere(core) ? this.#written : null;
            this.#written = letter ?? new Written(core, "");
            this.#written.over = isAccent ? letter?.text ?? "" : null;
            this.#isComposing = true;
            return result;
        });
    }

    // The word is `data` now, in place of what it was.
    #compose(data) {
        if (data === this.#said) return;
        this.#said = data;
        this.act((core) => {
            if (!this.#isComposing || !this.#written.isThere(core)) {
                // It ended where it was, or it is not there any more, and this goes where the cursors are. Nothing of
                // what is there goes away.
                if (data === "") return "nothingToDo";
                cursorsLeave(core);
                if (core.run("composeStart", { keyboard: true }) === "busy") return "busy";
                this.#written = new Written(core, "");
                this.#written.over = null;
                this.#isComposing = true;
            }
            const { over, units } = this.#written;
            const text = over !== null && data === BEFORE ? over : data;
            if (text === this.#written.text) return "nothingToDo";
            // The first letters are typed, over what is selected. The others go in place of them.
            const result = this.#written.text === "" ? core.run("type", { text, keyboard: true })
                : core.run("compose", { text, unitsBefore: units });
            if (result === "ok") {
                this.#written = new Written(core, text);
                this.#written.over = over;
            }
            return result;
        });
    }

    #composeEnd() {
        this.act((core) => {
            if (!this.#isComposing) return "nothingToDo";
            const result = core.run("composeEnd", { keyboard: true });
            if (result === "busy") return result;
            this.#written = null;
            this.#isComposing = false;
            return result;
        });
    }

    // Something happened that may not be of the keyboard.
    #wordLook() {
        if (this.#written === null) return;
        if (this.#isComposing && !this.#written.isThere(this.#core)) this.#wordLeave();
        else if (!this.#isComposing && !this.#written.follow()) this.#written = null;
    }

    // A word that an input method writes ends where it is, as it is. What comes next is another one.
    #wordLeave() {
        this.#written = null;
        if (!this.#isComposing) return;
        this.#isComposing = false;
        // Without the keyboard, it does nothing more with the word.
        const end = (core) => core.run("composeEnd");
        if (end(this.#core) === "busy") this.#queue.push(end);
        if (this.#isInStep) this.#hasLeft = true;
        else this.#textareaClear();
    }

    // With another value the browser ends its word, and says so to the input method. Not while it is saying what
    // the word is: then it goes on with it.
    #textareaClear() {
        this.#parts.keys.value = BEFORE;
        this.#isWriting = false;
        this.#hasLeft = false;
    }

    #focused(hasFocus) {
        this.#leaves = false;
        this.#parts.root.classList.toggle("bk-focused", hasFocus);
        this.#core.focus(hasFocus);
        this.changed();
        this.#tell(hasFocus ? "focus" : "blur", {});
    }

    #keyDown(event) {
        // The key that ends a composition comes after its end in Safari, and says so with 229.
        if (event.isComposing || event.keyCode === 229) return;
        if (["Unidentified", "Shift", "Dead", "Process"].includes(event.key)) return;
        // A letter that some keyboards write with AltGr, which is Ctrl and Alt in Windows.
        if (event.key.length === 1 && event.getModifierState("AltGraph")) return;
        const name = keyOf(event, this.#isMac);
        if (this.#leaves && /^(Shift\+)?Tab$/.test(name)) return; // The browser moves on.
        this.#leaves = false;
        const { action, isMove } = this.#key(name);
        if (action === null) return;
        if (typeof action === "function") action(this);
        else if (action !== undefined) {
            const [command, options] = action;
            const isSelecting = isMove && event.shiftKey;
            this.run(command, { ...options, ...(isSelecting && { selecting: true }) });
            if (isMove && !this.isWaiting) this.#sayMove(command, isSelecting);
        } else if (event.key === "Escape") this.#escape();
        else if (name === "Ctrl+f" && this.#options.find) this.findOpen();
        else return;
        event.preventDefault();
    }

    // It ends one thing each time.
    #escape() {
        if (this.isFinding) {
            this.findClose();
            return;
        }
        this.run(this.#core.selections.length > 1 ? "oneCursor" : "cancel");
        this.#leaves = true;
        this.#say(this.#words.left);
    }

    #mouse(event, commands, selecting) {
        const hit = this.hit(event);
        if (hit === null) return;
        this.run(commands[this.#clicks - 1], { place: hit.place, aside: hit.aside, selecting });
    }

    // Where the text is seen: without the numbers of the lines and the bars.
    #seen() {
        const { code, view } = this.#parts;
        const { left, top } = code.getBoundingClientRect();
        return { left, top, width: view.clientWidth - code.offsetLeft, height: view.clientHeight };
    }

    // Up to the place under the mouse, or to the nearest one that is seen: nobody selects what they do not see.
    #dragSelect() {
        const { left, top, width, height } = this.#seen();
        const { clientX, clientY } = this.#dragged;
        this.#mouse({ clientX: this.#isWrapping ? clientX : clamp(clientX, left, left + width - 1),
            clientY: clamp(clientY, top, top + height - 1) },
        ["lastMoveTo", "lastWordSelect", "lastLineSelect"], true);
    }

    // Down and to the right.
    #dragSpeeds() {
        if (this.#dragged === null) return [0, 0]; // The app ended it, as with another file.
        const { left, top, width, height } = this.#seen();
        const { clientX, clientY } = this.#dragged;
        return [dragSpeed(clientY - top, height, this.#row),
            this.#isWrapping ? 0 : dragSpeed(clientX - left, width, this.#letter)];
    }

    // While the button is down and the mouse is out of the text, the text goes to that side, also if the mouse is still.
    #dragGoOn() {
        const window = this.#parts.root.ownerDocument.defaultView;
        const before = performance.now();
        this.#dragging = window.requestAnimationFrame(() => {
            this.#dragging = 0;
            if (this.#failure !== null || this.#isOver) return;
            const speeds = this.#dragSpeeds();
            if (!speeds.some(Boolean)) return;
            this.#guard(() => this.#dragStep(speeds, (performance.now() - before) / 1000));
            if (this.#dragged !== null && this.#failure === null) this.#dragGoOn();
        });
    }

    #dragStep([down, right], seconds) {
        if (this.isWaiting) return;
        const { scroll } = this.#parts;
        const { scrollTop, scrollLeft, height } = this.#core.view();
        // The core keeps what is asked past the end, and would go there when more text comes.
        const top = clamp(Math.round(scrollTop + down * seconds), 0, height - scroll.clientHeight);
        const left = clamp(Math.round(scrollLeft + right * seconds), 0,
            scroll.scrollWidth - scroll.clientWidth);
        if (top === scrollTop && left === scrollLeft) return;
        this.#core.scroll(top, left);
        this.#dragSelect();
        this.changed();
    }

    #dragEnd() {
        this.#clicks = 0;
        this.#dragged = null;
        this.#parts.root.ownerDocument.defaultView?.cancelAnimationFrame(this.#dragging);
        this.#dragging = 0;
    }
}
