// Blinky for a page: `load` gives the module, which opens documents, and each one opens editors.
// The types are in `blinky.d.ts`, and `docs/guide/web.md` says how to start.
//
// - A place is a number of bytes of the text in UTF-8, always between two letters. `positionOf` and
//   `placeOf` change it for a line and a column of UTF-16, both from zero.
// - Nothing is freed by itself: `close` for editors and documents, and `release` for snapshots.
// - What a call gives is a copy, and it is good for ever.
import { BlinkyError, Memory, lineOf } from "./memory.js";

export { BlinkyError };

const UNITS = 1024; // Parts of a pixel, as many as there may be.
const REST_LINES = 50; // Of each step: one of 256 bytes or less counts one.
const FIND_WAIT_MS = 50;
const TAB = 9;

// What the layer in C paints by itself (`WEB_LOOK_...` in `web.h`), by its number.
const LOOKS = [
    "", "bracket1", "bracket2", "bracket3", "bracket4", "bracket5", "bracket6", "bracketAlone",
    "bracketMatch", "match", "matchCurrent", "scope", "", "", "", "",
];

const FIND_COMMANDS = ["search", "next", "previous", "go", "replace", "replaceAll", "selectAll"];

const COMMAND_NAMED = { wordLeft: "BLK_WORD_", wordRight: "BLK_WORD_", wordDeleteLeft: "BLK_WORD_",
    wordDeleteRight: "BLK_WORD_", case: "BLK_CASE_", lineComment: "BLK_COMMENT_" };
const EDITOR_NAMED = { autoIndent: "BLK_INDENT_", closeBrackets: "BLK_CLOSE_",
    closeQuotes: "BLK_CLOSE_", closeComments: "BLK_CLOSE_", overtypeClosed: "BLK_CLOSED_",
    deleteClosed: "BLK_CLOSED_", surround: "BLK_SURROUND_", multiPaste: "BLK_PASTE_",
    matchMode: "BLK_MATCH_" };
const VIEW_NAMED = { wrap: "BLK_WRAP_", wrapOverrideFirst: "BLK_WRAP_",
    wrapOverrideLast: "BLK_WRAP_", wrapIndent: "BLK_WRAP_INDENT_", whitespace: "BLK_WHITESPACE_",
    direction: "BLK_DIRECTION_" };
// The widths that a page gives in pixels, and their names in the core.
const VIEW_WIDTHS = { letterWidth: "narrow", wideWidth: "wide", controlWidth: "control" };

// The bytes of a file of this computer in node, whose `fetch` does not read them. Else null. Nothing is
// imported, or a bundler for pages would look for it.
function fileRead(address) {
    const files = address.startsWith("file:")
        ? globalThis.process?.getBuiltinModule?.("node:fs") : undefined;
    return files?.promises.readFile(new URL(address)) ?? null;
}

async function moduleOf(source) {
    let from = await source;
    let name = "the source";
    let type = "";
    if (from instanceof WebAssembly.Module) return from;
    if (typeof from === "string" || from instanceof URL) {
        name = String(from);
        from = await (fileRead(name) ?? fetch(from));
    }
    if (typeof Response !== "undefined" && from instanceof Response) {
        name = from.url || name;
        if (!from.ok) throw new BlinkyError(`${name}: ${from.status}`, "notFound");
        type = from.headers.get("content-type") ?? "";
        from = await from.arrayBuffer();
    }
    const bytes = ArrayBuffer.isView(from)
        ? new Uint8Array(from.buffer, from.byteOffset, from.byteLength) : new Uint8Array(from ?? 0);
    // Some servers give a page for what is not there, and some bundlers move the script and not this.
    if (![0, 0x61, 0x73, 0x6D].every((byte, index) => bytes[index] === byte)) {
        throw new BlinkyError(`${name} is not a module of WebAssembly${type && `, but ${type}`}. ` +
            "Give `load`, or `source` of `create`, the address of blinky.wasm", "notFound");
    }
    return WebAssembly.compile(bytes);
}

// What may still be called after a failure: it only reads a text, so that a page can save it.
const READS = new Set(["web_document_text", "web_document_info", "web_document_language",
    "web_language_name", "web_memory", "web_snapshot_text", "web_text_end", "web_text_read",
    "web_text_line", "web_text_place", "web_text_position", "web_text_save"]);

// The functions of the module, which remember the first failure. It left what it was doing in the
// middle, so each call after it throws the same error.
function guarded(exports, shared) {
    const guard = (name, call) => (...values) => {
        if (shared.failure !== null && !READS.has(name)) throw shared.failure;
        let result;
        try {
            result = call(...values);
        } catch (error) {
            // A trap, or no more stack. Any other one is of what the page gave.
            if (error instanceof WebAssembly.RuntimeError || error instanceof RangeError) {
                shared.failure ??= new BlinkyError(`the module stopped: ${error.message}`, "failure");
                throw shared.failure;
            }
            throw error;
        }
        if (shared.thrown === null) return result;
        const { error } = shared.thrown;
        shared.thrown = null;
        throw error;
    };
    const names = Object.keys(exports);
    return Object.fromEntries(names.map((name) =>
        [name, name === "memory" ? exports.memory : guard(name, exports[name])]));
}

// `source` is the address of the module, an answer of `fetch`, its bytes, or a module that was
// compiled before. Each call makes another module, with its own memory.
export async function load(source = new URL("./blinky.wasm", import.meta.url)) {
    // `failure` is the first one, and `thrown` has what `measure` threw in the call of now.
    const shared = { memory: null, editors: new Map(), failure: null, thrown: null };
    let exports = null;
    const imports = {
        measure(editor, letters, count) {
            shared.editors.get(editor >>> 0).measured(letters >>> 0, count);
        },
        // The module stops where it is, and only its texts can be read after it.
        fail(condition, file, line) {
            const bytes = new Uint8Array(exports.memory.buffer);
            const text = (at) =>
                new TextDecoder().decode(bytes.subarray(at >>> 0, bytes.indexOf(0, at >>> 0)));
            shared.failure ??=
                new BlinkyError(`${text(condition)} (${text(file)}:${line})`, "failure");
            throw shared.failure;
        },
    };
    const module = await moduleOf(source);
    exports = (await WebAssembly.instantiate(module, { blinky: imports })).exports;
    if (exports.web_start() !== 0) {
        throw new BlinkyError("there is no memory for the languages", "outOfMemory");
    }
    shared.memory = new Memory(guarded(exports, shared));
    // What a frame reads thousands of times in a long line, so it makes no object for each one.
    shared.pieces = shared.memory.wordsOf("blk_row_piece",
        ["range.start", "range.end", "token", "flags", "looks", "looksCount"]);
    shared.letters = shared.memory.wordsOf("blk_row_letter", ["range.start", "left"]);
    return new Blinky(shared);
}

// The value of the longest start of the name of a type: with `{ string: 1, "string.escape": 2 }`,
// `string.escape.cpp` is 2 and `string.quote` is 1. `undefined` if there is none.
export function themed(theme, type) {
    let name = type ?? "";
    while (name !== "" && !Object.hasOwn(theme, name)) {
        name = name.includes(".") ? name.slice(0, name.lastIndexOf(".")) : "";
    }
    return name === "" ? undefined : theme[name];
}

class Blinky {
    #shared;

    constructor(shared) {
        this.#shared = shared;
        // The looks that a page names, by number. The first ones are of the layer.
        shared.looks = [...LOOKS];
        shared.lookNumbers = new Map(
            LOOKS.map((name, look) => [name, look]).filter(([name]) => name !== ""));
    }

    // The numbers of `blinky.h`, by their names there.
    get constants() {
        return this.#shared.memory.constants;
    }

    get commands() {
        return [...this.#shared.memory.names("BLK_DO_").keys()];
    }

    get languages() {
        const { exports } = this.#shared.memory;
        return Array.from({ length: exports.web_languages_count() }, (_, language) =>
            nameOf(this.#shared, language));
    }

    // The memory of the module, in bytes: what is taken now, and what there is.
    memory() {
        const { memory } = this.#shared;
        memory.exports.web_memory();
        return { used: memory.number(0), total: memory.exports.memory.buffer.byteLength };
    }

    // The id of the language of a file, by its name and then by its first line, or null.
    languageOf(path, firstLine = "") {
        const { memory } = this.#shared;
        return memory.texts([path, firstLine], ([name, line]) =>
            nameOf(this.#shared,
                memory.exports.web_language_of_file(name.at, name.bytes, line.at, line.bytes)));
    }

    // `text` is a string, or the bytes of a file.
    open(text = "", options = {}) {
        return new BlinkyDocument(this.#shared, text, options);
    }
}

function nameOf({ memory }, language) {
    const at = memory.exports.web_language_name(language) >>> 0;
    const bytes = memory.number(0);
    return bytes > 0 ? memory.text(at, bytes) : null;
}

function languageOf({ memory }, name) {
    if (name === null) return memory.constants.BLK_LANGUAGE_UNKNOWN;
    const language = memory.texts([name], ([{ at, bytes }]) =>
        memory.exports.web_language(at, bytes) >>> 0);
    if (language === memory.constants.BLK_LANGUAGE_UNKNOWN) {
        throw new BlinkyError(`there is no language "${name}"`, "invalid");
    }
    return language;
}

// A name of the page for how something is painted, as a number of the core.
function lookOf({ looks, lookNumbers }, name) {
    let look = lookNumbers.get(name);
    if (look === undefined) {
        look = looks.push(name) - 1;
        lookNumbers.set(name, look);
    }
    return look;
}

// A text that is read: the one of a document as it is now, or a snapshot.
class BlinkyText {
    #shared;
    #text;
    #saving;

    // `text` gives the `blk_text`, or throws if it is not there any more. `saving` gives the
    // `newline` and the `hasMark` of its file.
    constructor(shared, text, saving) {
        this.#shared = shared;
        this.#text = text;
        this.#saving = saving;
    }

    // The place after the last letter, counted in every way.
    end() {
        const { memory } = this.#shared;
        memory.exports.web_text_end(this.#text());
        return { byte: memory.number(0), line: memory.number(1), point: memory.number(2),
            unit: memory.number(3) };
    }

    get linesCount() {
        return this.end().line + 1;
    }

    text(start = 0, end = Infinity) {
        const { memory } = this.#shared;
        const text = this.#text();
        const last = Math.min(end, this.end().byte);
        const parts = [];
        for (let at = start; !(at >= last);) { // What is no number is refused below.
            const bytes = memory.exports.web_text_read(text, at, last);
            if (bytes === 0) throw new BlinkyError(`${at} is inside of a letter`, "invalid");
            parts.push(memory.text(memory.bufferAt, bytes));
            at += bytes;
        }
        return parts.join("");
    }

    // Where a line starts and where it ends, without its line break.
    line(line) {
        const { memory } = this.#shared;
        memory.must(memory.exports.web_text_line(this.#text(), lineOf(line)), `line ${line}`);
        return { start: memory.number(0), end: memory.number(1) };
    }

    lineText(line) {
        const { start, end } = this.line(line);
        return this.text(start, end);
    }

    // The closest place there is.
    placeOf({ line, column }) {
        return this.#shared.memory.exports.web_text_place(
            this.#text(), lineOf(line), lineOf(column));
    }

    positionOf(place) {
        const { memory } = this.#shared;
        const result = memory.exports.web_text_position(this.#text(), place);
        memory.must(result, `the place ${place}`);
        return { line: memory.number(0), column: memory.number(1) };
    }

    // The bytes of a file with this text, with the line breaks and the mark that the file had,
    // unless the page says others.
    file(options = {}) {
        const { memory } = this.#shared;
        const text = this.#text();
        const usual = this.#saving();
        const { newline = usual.newline, hasMark = usual.hasMark } = options;
        const kind = memory.named("BLK_NEWLINE_", newline);
        const flags = hasMark ? memory.constants.BLK_SAVE_MARK : 0;
        const parts = [];
        for (let is_first = 1; ; is_first = 0) {
            const bytes = memory.exports.web_text_save(text, kind, flags, is_first);
            if (bytes === 0) break;
            parts.push(memory.bytes.slice(memory.bufferAt, memory.bufferAt + bytes));
        }
        const whole = new Uint8Array(parts.reduce((sum, part) => sum + part.length, 0));
        let at = 0;
        for (const part of parts) {
            whole.set(part, at);
            at += part.length;
        }
        return whole;
    }
}

class BlinkySnapshot extends BlinkyText {
    #release;

    // `saving` is how the document was saved when it was taken.
    constructor(shared, document, saving) {
        const { exports } = shared.memory;
        let at = exports.web_snapshot_take(document) >>> 0;
        if (at === 0) throw new BlinkyError("there are too many snapshots", "limitReached");
        super(shared, () => {
            if (at === 0) throw new BlinkyError("the snapshot was released", "closed");
            return exports.web_snapshot_text(at);
        }, () => saving);
        this.#release = () => {
            if (at !== 0) exports.web_snapshot_release(document, at);
            at = 0;
        };
    }

    release() {
        this.#release();
    }
}

class BlinkyDocument extends BlinkyText {
    #shared;
    #at = 0;

    constructor(shared, text, options) {
        super(shared, () => shared.memory.exports.web_document_text(this.#here),
            () => this.info());
        this.#shared = shared;
        const { language = null, room = 0, cursors = 0, marks = 0, lines = 0 } = options;
        const { memory } = shared;
        const number = languageOf(shared, language);
        const at = memory.texts([text], ([one]) => {
            memory.numbersSet([room, cursors, marks, lines]);
            return memory.exports.web_document_open(one.at, one.bytes, number) >>> 0;
        });
        memory.must(memory.number(0), "the document cannot be opened");
        this.#at = at;
        // The text was not UTF-8, so saving it writes another one.
        this.wasReplaced = memory.number(1) === 1;
    }

    get #here() {
        if (this.#at === 0) throw new BlinkyError("the document is closed", "closed");
        return this.#at;
    }

    // Its editors and its snapshots go first.
    close() {
        const { memory } = this.#shared;
        memory.must(memory.exports.web_document_close(this.#here), "the document cannot be closed");
        this.#at = 0;
    }

    info() {
        const { memory } = this.#shared;
        const at = memory.exports.web_document_info(this.#here);
        const info = memory.read("blk_document_info", at);
        return {
            version: info.version,
            content: info.content,
            newline: info.newline === 0 ? "lf" : "crlf",
            hasMark: info.hasMark === 1,
            isMixed: info.newlineMixed === 1,
            canUndo: info.canUndo === 1,
            canRedo: info.canRedo === 1,
            reservedBytes: info.reservedBytes,
        };
    }

    get language() {
        return nameOf(this.#shared, this.#shared.memory.exports.web_document_language(this.#here));
    }

    set language(name) {
        const { memory } = this.#shared;
        const language = languageOf(this.#shared, name);
        const result = memory.exports.web_document_language_set(this.#here, language);
        memory.must(result, "the language cannot be changed");
    }

    set newline(newline) {
        const { memory } = this.#shared;
        const kind = memory.named("BLK_NEWLINE_", newline);
        const result = memory.exports.web_document_newline_set(this.#here, kind);
        memory.must(result, "the line break cannot be changed");
    }

    snapshot() {
        return new BlinkySnapshot(this.#shared, this.#here, this.info());
    }

    editor(options = {}) {
        return new BlinkyEditor(this.#shared, this, this.#here, options);
    }

    // Some edits in one step of undo, in order, and with the places of the text before them.
    edit(edits) {
        const { memory } = this.#shared;
        const here = this.#here;
        const size = memory.sizeOf("blk_edit");
        return memory.texts(edits.map(({ text = "" }) => text), (texts) =>
            memory.block(edits.length * size, (at) => {
                for (const [index, { start, end = start }] of edits.entries()) {
                    const one = at + index * size;
                    memory.clear("blk_edit", one);
                    memory.fieldSet("blk_edit", one, "start", start);
                    memory.fieldSet("blk_edit", one, "end", end);
                    memory.fieldSet("blk_edit", one, "text", texts[index].at);
                    memory.fieldSet("blk_edit", one, "textBytes", texts[index].bytes);
                }
                return memory.result(memory.exports.web_document_edit(here, at, edits.length));
            }));
    }

    // What the last command changed, to tell it to who follows the text: a server, or another copy.
    // Each change has the places of its own moment. `since` is the version before the first one.
    changes() {
        const { memory } = this.#shared;
        const here = this.#here;
        const list = [];
        const most = Math.floor(memory.bufferBytes / memory.sizeOf("blk_change"));
        for (let count = 1; list.length < count;) {
            count = memory.exports.web_document_changes(here, list.length);
            const some = Math.min(most, count - list.length);
            if (some <= 0) break;
            list.push(...memory.readAll("blk_change", memory.bufferAt, some));
        }
        return { since: memory.exports.web_document_changes_since(here), list };
    }

    // Marks ---------------------------------------------------------------------------------------

    #decoration(options, use) {
        const { memory } = this.#shared;
        const { look, start, end = start, paint = "back", grows = [], order = 0, owner = 0,
            lane = 0, flags = [] } = options;
        const struct = "blk_decoration_options";
        return memory.block(memory.sizeOf(struct), (at) => {
            memory.clear(struct, at);
            memory.fieldSet(struct, at, "marks", memory.bits("BLK_MARK_", grows));
            memory.fieldSet(struct, at, "start", start);
            memory.fieldSet(struct, at, "end", end);
            const inside = memory.place(struct, at, "decoration");
            const set = (name, value) => memory.fieldSet("blk_decoration", inside, name, value);
            set("look", lookOf(this.#shared, look));
            set("owner", owner);
            set("order", order);
            set("paint", memory.bits("BLK_PAINT_", paint));
            set("flags", memory.bits("BLK_DECORATION_", flags));
            set("lane", lane);
            return use(at);
        });
    }

    // Something that is painted over a part of the text, and that follows it.
    mark(options) {
        const { memory } = this.#shared;
        const here = this.#here;
        memory.must(
            this.#decoration(options, (at) => memory.exports.web_mark_add(here, at)), "the mark");
        return { index: memory.number(0), age: memory.number(1) };
    }

    // False if it was removed, as in the two below.
    markChange({ index, age }, options) {
        const { memory } = this.#shared;
        const here = this.#here;
        const result = this.#decoration(options, (at) =>
            memory.exports.web_mark_change(here, index, age, at));
        return memory.result(result) === "ok";
    }

    markRemove({ index, age }) {
        const { memory } = this.#shared;
        return memory.result(memory.exports.web_mark_remove(this.#here, index, age)) === "ok";
    }

    // Where it is now, or null.
    markPlace({ index, age }) {
        const { memory } = this.#shared;
        if (memory.exports.web_mark_get(this.#here, index, age) !== 0) return null;
        return { start: memory.number(0), end: memory.number(1) };
    }

    // The ones of an owner. The usual one is zero.
    marksClear(owner = 0) {
        this.#shared.memory.exports.web_marks_clear(this.#here, owner);
    }
}

class BlinkyEditor {
    #shared;
    #at = 0;
    #measure = null;
    #letterWidth = 0; // The usual one, in pixels.
    #rows = new Map(); // What was read of each row, by its stamp.

    constructor(shared, document, documentAt, options) {
        const { memory } = shared;
        this.#shared = shared;
        this.document = document;
        const { settings, bidi = false, width = 800, height = 600, rowHeight = 20, letterWidth = 8,
            ...view } = options;
        // The order of the letters takes memory, so it is asked for here and not later.
        const at = memory.exports.web_editor_open(documentAt, bidi ? 1 : 0) >>> 0;
        memory.must(memory.number(0), "the editor cannot be opened");
        this.#at = at;
        shared.editors.set(at, { measured: (letters, count) => this.#measured(letters, count) });
        try {
            // First what is only of this one: the tab size is of all the editors of the document.
            this.viewSettings({ width, height, rowHeight, letterWidth, ...view });
            if (settings !== undefined) this.settings(settings);
        } catch (error) {
            this.close();
            throw error;
        }
    }

    get #here() {
        if (this.#at === 0) throw new BlinkyError("the editor is closed", "closed");
        return this.#at;
    }

    close() {
        const { memory, editors } = this.#shared;
        memory.exports.web_editor_close(this.#here);
        editors.delete(this.#at);
        this.#at = 0;
        this.#rows.clear();
    }

    // Settings ------------------------------------------------------------------------------------

    // Changes the ones that are given, and says all of them, as they are given. If one is wrong,
    // none changes.
    settings(options = {}) {
        const { memory } = this.#shared;
        const here = this.#here;
        const struct = "blk_editor_settings";
        const at = memory.exports.web_editor_settings(here);
        const names = { flags: "BLK_SETTING_", named: EDITOR_NAMED };
        memory.options(struct, at, options, names);
        memory.must(memory.exports.web_editor_settings_set(here), "the settings");
        return memory.optionsOf(struct, at, names);
    }

    // The same with the ones of the view. `width`, `height` and the widths are pixels. `measure`
    // gives the width of a letter in pixels, for a font whose letters are not all equal.
    viewSettings(options = {}) {
        const { memory } = this.#shared;
        const here = this.#here;
        const struct = "blk_view_settings";
        const at = memory.exports.web_editor_look(here);
        const { measure, ...rest } = options;
        if (measure !== undefined && measure !== null && typeof measure !== "function") {
            throw new BlinkyError("`measure` is a function, or null", "invalid");
        }
        const isOtherFont = measure !== undefined || rest.letterWidth !== undefined;
        const letterWidth = rest.letterWidth ?? this.#letterWidth;
        for (const [name, field] of Object.entries(VIEW_WIDTHS)) {
            if (rest[name] !== undefined) rest[field] = Math.max(1, Math.round(rest[name] * UNITS));
            delete rest[name];
        }
        if (rest.narrow !== undefined) {
            rest.wide ??= 2 * rest.narrow;
            rest.control ??= rest.narrow;
        }
        const before = { measure: this.#measure, letterWidth: this.#letterWidth };
        const now = measure === undefined ? before.measure : measure;
        if (rest.measuresLetters && now === null) {
            throw new BlinkyError("`measuresLetters` needs `measure`", "invalid");
        }
        if (measure !== undefined) rest.measuresLetters ??= measure !== null;
        const names = { flags: "BLK_VIEW_", named: VIEW_NAMED };
        const set = () => memory.exports.web_editor_look_set(here, isOtherFont ? 1 : 0);
        if (isOtherFont) this.#rows.clear();
        this.#measure = now; // It may be asked for a width while they are set.
        this.#letterWidth = letterWidth;
        try {
            memory.options(struct, at, { ...rest, units: UNITS }, names);
            memory.must(set(), "the settings of the view");
        } catch (error) {
            this.#measure = before.measure;
            this.#letterWidth = before.letterWidth;
            memory.exports.web_editor_look(here); // The ones that it has.
            set(); // Nor the widths of the letters.
            throw error;
        }
        const { units, ...found } = memory.optionsOf(struct, at, names);
        for (const [name, field] of Object.entries(VIEW_WIDTHS)) {
            found[name] = found[field] / units;
            delete found[field];
        }
        return found;
    }

    // The core asks for the widths while it works, so `measure` calls nothing of here. If it throws,
    // the core ends what it does with the usual width, and the call throws it then: an error that
    // goes through the module leaves it in the middle.
    #measured(letters, count) {
        const { memory } = this.#shared;
        const struct = "blk_letter_width";
        const size = memory.sizeOf(struct);
        for (let index = 0; index < count; index += 1) {
            const at = letters + index * size;
            const bytes = Math.min(memory.field(struct, at, "textBytes"), 32);
            const text = memory.text(memory.place(struct, at, "text"), bytes);
            let width = this.#letterWidth;
            try {
                width = this.#measure(text, memory.field(struct, at, "font"));
            } catch (error) {
                this.#shared.thrown ??= { error };
            }
            memory.fieldSet(struct, at, "width", Math.max(0, Math.round(width * UNITS)));
        }
    }

    // Whether it has the keyboard.
    focus(hasFocus = true) {
        this.#shared.memory.exports.web_editor_focus(this.#here, hasFocus ? 1 : 0);
    }

    // Commands ------------------------------------------------------------------------------------

    // One of `commands`, as `wordLeft`, with its options: `{ selecting: true, way: "end" }`. It
    // says how it went: `ok`, `nothingToDo`, `limitReached`...
    run(name, { text = "", texts = [], ...options } = {}) {
        const { memory } = this.#shared;
        const here = this.#here;
        const kind = memory.named("BLK_DO_", name);
        const struct = "blk_editor_command";
        const piece = memory.sizeOf("blk_piece");
        return memory.texts([text, ...texts], ([whole, ...parts]) =>
            memory.block(parts.length * piece, (pieces) => {
                const at = memory.exports.web_editor_command(here);
                memory.options(struct, at, options,
                    { flags: "BLK_HOW_", named: { way: COMMAND_NAMED[name] } });
                memory.fieldSet(struct, at, "kind", kind);
                memory.fieldSet(struct, at, "text", whole.at);
                memory.fieldSet(struct, at, "textBytes", whole.bytes);
                if (parts.length > 0) {
                    for (const [index, part] of parts.entries()) {
                        memory.pieceSet(pieces + index * piece, part);
                    }
                    memory.fieldSet(struct, at, "texts", pieces);
                    memory.fieldSet(struct, at, "textsCount", parts.length);
                }
                return memory.result(memory.exports.web_editor_run(here));
            }));
    }

    // As the keyboard: a bracket closes, and Enter indents.
    type(text) {
        return this.run("type", { text, keyboard: true });
    }

    // What else the last command said, as how many cursors were left out.
    answer() {
        const { memory } = this.#shared;
        const at = memory.exports.web_editor_answer(this.#here);
        return memory.read("blk_editor_answer", at);
    }

    // `[{ anchor, cursor }]`, the main one first.
    get selections() {
        const { memory } = this.#shared;
        const here = this.#here;
        const count = memory.exports.web_editor_selections(here, 0, 0);
        return memory.block(count * memory.sizeOf("blk_selection"), (at) => {
            memory.exports.web_editor_selections(here, at, count);
            return memory.readAll("blk_selection", at, count);
        });
    }

    // `[{ cursor }]` is enough for one without anything selected.
    select(selections) {
        const { memory } = this.#shared;
        const here = this.#here;
        if (!Array.isArray(selections)) {
            throw new BlinkyError("the selections are a list, as `[{ cursor: 3 }]`", "invalid");
        }
        const size = memory.sizeOf("blk_selection");
        return memory.block(selections.length * size, (at) => {
            for (const [index, { cursor, anchor = cursor }] of selections.entries()) {
                memory.fieldSet("blk_selection", at + index * size, "anchor", anchor);
                memory.fieldSet("blk_selection", at + index * size, "cursor", cursor);
            }
            return memory.result(memory.exports.web_editor_select(here, at, selections.length));
        });
    }

    // What goes to the clipboard, and the options of the command `paste` that puts it back.
    copied() {
        const { memory } = this.#shared;
        const here = this.#here;
        const count = memory.exports.web_editor_copied(here, 0, 0);
        const parts = memory.block(count * memory.sizeOf("blk_copied"), (at) => {
            memory.exports.web_editor_copied(here, at, count);
            return memory.readAll("blk_copied", at, count);
        });
        // The break of a line is not in its range, as the last one of a text has none.
        const texts = parts.map(({ start, end, isLine }) =>
            this.document.text(start, end) + (isLine === 1 ? "\n" : ""));
        return {
            text: texts.join("\n"),
            texts: texts.length > 1 ? texts : [],
            wholeLineText: parts.length === 1 && parts[0].isLine === 1,
        };
    }

    // The word at a place, or null.
    word(place) {
        const { memory } = this.#shared;
        if (memory.exports.web_editor_word(this.#here, place) !== 0) return null;
        return { start: memory.number(0), end: memory.number(1) };
    }

    // What is left for when nobody writes: colours, brackets, folds, and find. It takes some
    // milliseconds and says if there is nothing left. After it, there may be something to paint.
    rest(ms = 4) {
        const { exports } = this.#shared.memory;
        const here = this.#here;
        const end = performance.now() + ms;
        do {
            if (exports.web_editor_rest(here, REST_LINES) === 1) return true;
        } while (performance.now() < end);
        return false;
    }

    // One of `BLK_FOLDS_DO_...`, as `toggle` or `foldAll`.
    fold(name, { levels = 0 } = {}) {
        const { memory } = this.#shared;
        const kind = memory.named("BLK_FOLDS_DO_", name);
        return memory.result(memory.exports.web_editor_fold(this.#here, kind, levels));
    }

    // A click on the arrow of a line.
    foldPress(line, isRecursive = false) {
        const { memory } = this.#shared;
        const result = memory.exports.web_editor_fold_press(
            this.#here, lineOf(line), isRecursive ? 1 : 0);
        return memory.result(result);
    }

    // Find ----------------------------------------------------------------------------------------

    // What the box of find has now: `{ text, replacement, regex, wholeWord, matchingCase,
    // keepingCase, looping, moving }`. It opens it the first time.
    find({ text = "", replacement = "", ...options } = {}) {
        const { memory } = this.#shared;
        const here = this.#here;
        const opened = memory.result(memory.exports.web_find_open(here));
        if (opened !== "ok" && opened !== "nothingToDo") return opened;
        const struct = "blk_finding_asked";
        return memory.texts([text, replacement], ([wanted, instead]) =>
            memory.block(memory.sizeOf(struct), (at) => {
                memory.clear(struct, at);
                memory.options(struct, at, options, { flags: "BLK_FINDING_" });
                memory.pieceSet(memory.place(struct, at, "text"), wanted);
                memory.pieceSet(memory.place(struct, at, "replacement"), instead);
                return memory.result(memory.exports.web_find_change(here, at));
            }));
    }

    findClose() {
        this.#shared.memory.exports.web_find_close(this.#here);
    }

    // `next`, `previous`, `go` with a number, `replace`, `replaceAll`, `selectAll` or `search`. It
    // starts, and `rest` ends it. While the search goes on it waits a moment, and then it is
    // `busy`.
    findDo(name, index = 0) {
        const { memory } = this.#shared;
        const here = this.#here;
        if (!FIND_COMMANDS.includes(name)) throw new BlinkyError(`there is no "${name}"`, "invalid");
        const command = memory.named("BLK_FINDING_", name);
        const end = performance.now() + FIND_WAIT_MS;
        for (;;) {
            const result = memory.result(memory.exports.web_find_do(here, command, index));
            if (result !== "busy" || performance.now() > end) return result;
            this.rest(1);
        }
    }

    // Null while it is closed. `at` is the number of the match of the cursor from one, or zero.
    findState() {
        const { memory } = this.#shared;
        const at = memory.exports.web_find_state(this.#here) >>> 0;
        if (at === 0) return null;
        const { flags, count, at: current, pattern, leftOut, result } =
            memory.read("blk_finding_state", at);
        const { BLK_FINDING_IS_CUT, BLK_FINDING_IS_BUSY, BLK_PATTERN_GOOD } = memory.constants;
        return { count, at: current, isCut: (flags & BLK_FINDING_IS_CUT) !== 0,
            isBusy: (flags & BLK_FINDING_IS_BUSY) !== 0, isGood: pattern === BLK_PATTERN_GOOD,
            leftOut, result: memory.result(result) };
    }

    // What a box takes from the selection when it opens.
    findSeed() {
        const { memory } = this.#shared;
        const bytes = memory.exports.web_find_seed(this.#here, 0);
        return memory.text(memory.bufferAt, bytes);
    }

    // The view ------------------------------------------------------------------------------------

    view() {
        const { memory } = this.#shared;
        return memory.read("blk_view_info", memory.exports.web_editor_view(this.#here));
    }

    // Pixels. Past the end is the end.
    scroll(top, left = 0) {
        const { memory } = this.#shared;
        const pixels = (number) => Math.max(0, Math.round(number));
        const result = memory.exports.web_editor_scroll(this.#here, pixels(top), pixels(left));
        return memory.result(result);
    }

    // `kind` is `nearest`, `center`, `top`... and `how` has `isMinimal`, `isMouse`, `isVertical`.
    reveal(start, { end = start, kind = "centerOutside", how = [] } = {}) {
        const { memory } = this.#shared;
        return memory.result(memory.exports.web_editor_reveal(this.#here, start, end,
            memory.named("BLK_REVEAL_", kind), memory.bits("BLK_REVEAL_", how)));
    }

    // What is under a pixel of the screen. `place` and `aside` are for the commands of the mouse.
    hit(x, y) {
        const { memory } = this.#shared;
        const at = memory.exports.web_editor_hit(this.#here, Math.round(x), Math.round(y)) >>> 0;
        return at === 0 ? null : memory.read("blk_view_hit", at);
    }

    // Where a place is, in pixels from the start of everything.
    box(place, aside = 0) {
        const { memory } = this.#shared;
        const at = memory.exports.web_editor_box(this.#here, place, aside) >>> 0;
        return at === 0 ? null : memory.read("blk_view_box", at);
    }

    // What is on the screen now. The `content` of a row is the same object while what is painted in
    // it is the same, so a page keeps what it made for each one.
    frame() {
        const { memory } = this.#shared;
        const here = this.#here;
        const at = memory.exports.web_editor_frame(here) >>> 0;
        if (at === 0) memory.must(memory.number(0), "the frame");
        const frame = memory.read("blk_frame", at);
        const reader = new FrameReader(this.#shared, here, frame, () => this.selections);
        const kept = this.#rows;
        this.#rows = new Map();
        const lists = memory.readAll("blk_frame_row", frame.rows, frame.rowsCount);
        const rows = lists.map((row) => {
            const inside = kept.get(row.stamp) ?? reader.inside(row);
            this.#rows.set(row.stamp, inside);
            return reader.row(row, inside);
        });
        const insides = lists.map(({ stamp }) => this.#rows.get(stamp));
        return {
            scrollTop: frame.scrollTop,
            scrollLeft: frame.scrollLeft,
            isLate: frame.isLate !== 0,
            leftOut: frame.leftOut,
            rows,
            selections: reader.selections(lists, insides),
            cursors: reader.cursors(lists, insides),
            guides: reader.guides(lists),
        };
    }
}

// Makes the objects of a frame from its structs.
class FrameReader {
    #types = new Map();

    // `selections` gives the ones of the editor.
    constructor(shared, editor, frame, selections) {
        this.shared = shared;
        this.memory = shared.memory;
        this.names = shared.looks;
        this.editor = editor;
        this.frame = frame;
        this.askSelections = selections;
        this.places = null;
    }

    type(token) {
        const { memory } = this;
        if (token === memory.constants.BLK_PIECE_NO_TYPE) return null;
        let type = this.#types.get(token);
        if (type === undefined) {
            const at = memory.exports.web_editor_type(this.editor, token) >>> 0;
            type = memory.text(at, memory.number(0));
            this.#types.set(token, type);
        }
        return type;
    }

    looks(first, count) {
        const names = [];
        if (count === 0) return names;
        const { data } = this.memory;
        const at = this.frame.looks + 4 * first;
        for (let index = 0; index < count; index += 1) {
            names.push(this.names[data.getUint32(at + 4 * index, true)] ?? "");
        }
        return names;
    }

    // What does not change while the stamp of a row is the same.
    inside(row) {
        const inside = { letters: null, runs: null };
        const isOrdered = (row.flags & this.memory.constants.BLK_FRAME_ROW_IS_ORDERED) !== 0;
        if (isOrdered) inside.runs = this.runs(row);
        const ends = [];
        const content = { pieces: this.pieces(row, inside, ends), runs: null };
        if (isOrdered) content.runs = this.runsPainted(row, inside.runs, content.pieces, ends);
        content.decorations = this.decorations(row, inside);
        inside.content = content;
        return inside;
    }

    // The byte where each one ends goes to `ends`. The tabs are apart from the letters beside them, as
    // only the core knows how wide they are: a browser counts its tab stops in another way.
    pieces(row, inside, ends) {
        const { memory, frame } = this;
        const text = frame.text + row.text;
        const bytes = memory.bytes.subarray(text, text + row.bytes).includes(TAB)
            ? memory.bytes.slice(text, text + row.bytes) : null;
        // It may take memory, and then what was read of it before is of no use.
        if (bytes !== null && inside.runs === null) inside.letters ??= this.letters(row);
        const { size, places: [start, end, token, flags, looks, looksCount] } = this.shared.pieces;
        const words = memory.words(frame.pieces + 4 * row.pieces * size, row.piecesCount * size);
        const { BLK_PIECE_BLANKS, BLK_PIECE_CONTROL } = memory.constants;
        // In a row of ASCII a byte is a unit, so its text is read once.
        const whole = memory.text(text, row.bytes);
        const isAscii = whole.length === row.bytes;
        const pieces = [];
        for (let at = 0; at < words.length; at += size) {
            const to = words[at + end];
            for (let from = words[at + start], isOver = false; !isOver;) {
                const stop = bytes === null ? to : this.pieceEnd(bytes, from, to, inside);
                const isTabs = from < stop && bytes?.[from] === TAB;
                ends.push(stop);
                pieces.push({
                    text: isAscii ? whole.slice(from, stop) : memory.text(text + from, stop - from),
                    type: this.type(words[at + token]),
                    isBlanks: (words[at + flags] & BLK_PIECE_BLANKS) !== 0,
                    isControl: (words[at + flags] & BLK_PIECE_CONTROL) !== 0,
                    looks: this.looks(words[at + looks], words[at + looksCount]),
                    width: isTabs ? this.tabsWidth(row, inside, from, stop) : null,
                });
                from = stop;
                isOver = from >= to;
            }
        }
        return pieces;
    }

    // Where some tabs end, or some letters without any. In a row in two directions a tab is a run.
    pieceEnd(bytes, start, end, { runs }) {
        if (start === end) return end;
        let at = start + 1;
        if (bytes[start] === TAB) {
            while (runs === null && at < end && bytes[at] === TAB) at += 1;
            return at;
        }
        while (at < end && bytes[at] !== TAB) at += 1;
        return at;
    }

    tabsWidth(row, inside, start, end) {
        if (inside.runs !== null) return inside.runs.find((run) => run.start === start)?.width ?? 0;
        return this.left(row, inside, end) - this.left(row, inside, start);
    }

    // The boxes of some bytes of a row in two directions, from the left.
    boxes(row, start, end) {
        const { memory } = this;
        const struct = "blk_row_box";
        const most = Math.floor(memory.bufferBytes / memory.sizeOf(struct));
        const count = memory.exports.web_editor_boxes(
            this.editor, row.row, start, end, memory.bufferAt, most);
        return memory.readAll(struct, memory.bufferAt, Math.min(count, most))
            .map(({ left, right }) => ({ left: left / UNITS, width: (right - left) / UNITS }));
    }

    // The runs of a row in two directions, from the left. A tab is one by itself: only the core
    // knows how wide it is.
    runs(row) {
        const { memory, frame } = this;
        const struct = "blk_row_run";
        const most = Math.floor(memory.bufferBytes / memory.sizeOf(struct));
        const found = [];
        for (let count = 1; found.length < count;) {
            count = memory.exports.web_editor_runs(
                this.editor, row.row, found.length, memory.bufferAt, most);
            const some = Math.min(most, count - found.length);
            if (some <= 0) break;
            found.push(...memory.readAll(struct, memory.bufferAt, some));
        }
        const at = frame.text + row.text;
        const bytes = memory.bytes.slice(at, at + row.bytes);
        const runs = [];
        for (const { range: { start, end }, left, right, level } of found) {
            const isFromRight = level % 2 === 1;
            const add = (from, to, box) => runs.push({ start: from, end: to, isFromRight, ...box });
            const tab = bytes.indexOf(TAB, start);
            if (tab < 0 || tab >= end) {
                add(start, end, { left: left / UNITS, width: (right - left) / UNITS });
                continue;
            }
            let side = (isFromRight ? right : left) / UNITS;
            for (let from = start; from < end;) {
                const next = bytes.indexOf(TAB, from);
                const to = next === from ? from + 1 : next < 0 || next > end ? end : next;
                // Letters without width have no box: they are where the part before them ends.
                const box = this.boxes(row, from, to)[0] ?? { left: side, width: 0 };
                add(from, to, box);
                side = isFromRight ? box.left : box.left + box.width;
                from = to;
            }
        }
        return runs.sort((one, other) => one.left - other.left);
    }

    // What a page paints of each run: the pieces are cut where it ends, and go as in the text.
    runsPainted(row, runs, pieces, ends) {
        const { memory, frame } = this;
        const text = frame.text + row.text;
        const cut = new Map();
        let at = 0;
        for (const run of runs.toSorted((one, other) => one.start - other.start)) {
            const inside = [];
            cut.set(run, inside);
            for (; at < pieces.length; at += 1) {
                const start = at === 0 ? 0 : ends[at - 1];
                const from = Math.max(run.start, start);
                const to = Math.min(run.end, ends[at]);
                // One without letters goes with what is before it.
                if (to > from || start === ends[at]) {
                    inside.push({ ...pieces[at], text: memory.text(text + from, to - from) });
                }
                if (ends[at] > run.end) break;
            }
        }
        return runs.map((run) => {
            const { left, width, isFromRight } = run;
            return { left, width, isFromRight, pieces: cut.get(run) };
        });
    }

    // The side where the letter at a byte starts in a row in two directions, or where the row ends.
    // A row that is cut for lack of room ends inside of a run, which goes on after it.
    edge(row, runs, byte) {
        if (runs.length === 0) return row.startWidth / UNITS;
        const run = runs.find(({ start, end }) => start <= byte && byte < end) ??
            runs.reduce((last, one) => (one.end > last.end ? one : last));
        // The letters up to the end of the run may have no width, and then it is at that end.
        const [box] = byte < run.end ? this.boxes(row, byte, run.end) : [];
        if (box === undefined) return run.isFromRight ? run.left : run.left + run.width;
        return run.isFromRight ? box.left + box.width : box.left;
    }

    // Where some bytes of any row are: one place, or more in a row in two directions.
    parts(row, inside, { start, end }) {
        if (inside.runs === null) {
            const left = this.left(row, inside, start);
            return [{ left, width: this.left(row, inside, end) - left }];
        }
        const boxes = start < end ? this.boxes(row, start, end) : [];
        return boxes.length > 0 ? boxes : [{ left: this.edge(row, inside.runs, start), width: 0 }];
    }

    decorations(row, inside) {
        const { memory, frame } = this;
        const struct = "blk_row_decoration";
        const at = frame.decorations + row.decorations * memory.sizeOf(struct);
        const { BLK_DECORATION_WHOLE_LINE, BLK_ROW_IS_HIDDEN } = memory.constants;
        const paints = memory.names("BLK_PAINT_");
        return memory.readAll(struct, at, row.decorationsCount)
            .filter(({ rowFlags }) => (rowFlags & BLK_ROW_IS_HIDDEN) === 0)
            .flatMap(({ range, decoration }) => {
                const isWholeLine = (decoration.flags & BLK_DECORATION_WHOLE_LINE) !== 0;
                const parts = isWholeLine && inside.runs !== null
                    ? [{ left: 0, width: row.width / UNITS }] : this.parts(row, inside, range);
                return parts.map(({ left, width }) => ({
                    look: this.names[decoration.look] ?? "",
                    left,
                    width,
                    isWholeLine,
                    paint: [...paints].filter(([, bit]) => decoration.paint & bit)
                        .map(([name]) => name),
                    lane: decoration.lane,
                }));
            });
    }

    row(row, { content }) {
        const { memory } = this;
        const { BLK_FRAME_ROW_IS_LAST, BLK_FRAME_ROW_IS_CUT, BLK_FRAME_ROW_IS_LATE,
            BLK_FRAME_ROW_FROM_RIGHT } = memory.constants;
        const fold = row.rowInLine === 0 ? memory.exports.web_editor_fold_of(this.editor, row.line)
            : 0;
        return {
            row: row.row,
            line: row.line,
            rowInLine: row.rowInLine,
            top: row.top,
            height: row.height,
            left: row.startWidth / UNITS,
            width: row.width / UNITS,
            isLast: (row.flags & BLK_FRAME_ROW_IS_LAST) !== 0,
            isCut: (row.flags & BLK_FRAME_ROW_IS_CUT) !== 0,
            isLate: (row.flags & BLK_FRAME_ROW_IS_LATE) !== 0,
            isFromRight: (row.flags & BLK_FRAME_ROW_FROM_RIGHT) !== 0,
            fold: [null, "open", "folded"][fold],
            content,
        };
    }

    // Where each letter of a row is: its byte and its pixel. It is only asked for a row that has
    // something to paint there.
    letters(row) {
        const { memory } = this;
        const bytes = 4 * this.shared.letters.size;
        const usual = Math.floor(memory.bufferBytes / bytes);
        if (row.bytes <= usual) return this.lettersIn(row, memory.bufferAt, usual);
        // Each call walks the whole row, so all of them are asked for at once if there is memory.
        const at = memory.exports.web_take(row.bytes * bytes) >>> 0;
        if (at === 0) return this.lettersIn(row, memory.bufferAt, usual);
        try {
            return this.lettersIn(row, at, row.bytes);
        } finally {
            memory.give(at, row.bytes * bytes);
        }
    }

    lettersIn(row, room, most) {
        const { memory } = this;
        const { size, places: [start, left] } = this.shared.letters;
        const starts = [];
        const lefts = [];
        for (let count = 1; starts.length < count;) {
            count = memory.exports.web_editor_letters(
                this.editor, row.row, starts.length, room, most);
            const some = Math.min(most, count - starts.length);
            if (some <= 0) break;
            const words = memory.words(room, some * size);
            for (let at = 0; at < words.length; at += size) {
                starts.push(words[at + start]);
                lefts.push((words[at + left] + 4294967296 * words[at + left + 1]) / UNITS);
            }
        }
        return { starts, lefts };
    }

    // Pixels from the start of the text to a byte of a row.
    left(row, inside, byte) {
        if (byte >= row.bytes) return row.width / UNITS;
        inside.letters ??= this.letters(row);
        const { starts, lefts } = inside.letters;
        let first = 0;
        let last = starts.length;
        while (first < last) {
            const middle = (first + last) >> 1;
            if (starts[middle] < byte) first = middle + 1;
            else last = middle;
        }
        return first < lefts.length ? lefts[first] : row.width / UNITS;
    }

    selections(rows, insides) {
        const { memory, frame } = this;
        const list = memory.readAll(
            "blk_frame_selection", frame.selections, frame.selectionsCount);
        return list.flatMap(({ selection, row, range, rowFlags }) => {
            const isMain = selection === 0;
            // It goes on in the next row, so the line break is selected too.
            const goesOn = (rowFlags & memory.constants.BLK_ROW_ENDS) === 0;
            const inside = insides[row];
            const parts = this.parts(rows[row], inside, range)
                .map((part) => ({ row, ...part, isMain, goesOn }));
            if (inside.runs === null || !goesOn) return parts;
            // The letter at the side of the row may be another one, so the line break is apart.
            const { startWidth, width, flags } = rows[row];
            const isFromRight = (flags & memory.constants.BLK_FRAME_ROW_FROM_RIGHT) !== 0;
            const left = (isFromRight ? startWidth : width) / UNITS;
            return [...parts.filter((part) => part.width > 0).map((part) =>
                ({ ...part, goesOn: false })), { row, left, width: 0, isMain, goesOn }];
        });
    }

    cursors(rows, insides) {
        const { memory, frame } = this;
        return memory.readAll("blk_frame_cursor", frame.cursors, frame.cursorsCount)
            .map(({ selection, row, at }) => ({
                row, left: this.cursor(rows[row], insides[row], at, selection),
                isMain: selection === 0,
            }));
    }

    // Where two runs meet there are two places for a cursor, and the core says which one. At a side
    // of a row it would speak of the row beside.
    cursor(row, inside, at, selection) {
        if (inside.runs === null) return this.left(row, inside, at);
        if (at === 0 || at >= row.bytes) return this.edge(row, inside.runs, at);
        this.places ??= this.askSelections();
        const { exports } = this.memory;
        const box = exports.web_editor_box(this.editor, this.places[selection].cursor, 0) >>> 0;
        return box === 0 ? this.edge(row, inside.runs, at)
            : this.memory.field("blk_view_box", box, "left");
    }

    guides(rows) {
        const { memory } = this;
        if (rows.length === 0) return [];
        const first = rows[0].row;
        const count = memory.exports.web_editor_guides(this.editor, first, rows.length);
        return memory.readAll("blk_guide", memory.bufferAt, count).map(
            ({ row, x, level, isActive }) => ({
                row: row - first, left: x / UNITS, level, isActive: isActive === 1,
            }));
    }
}
