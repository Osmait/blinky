// The package for the web in node: what a page does, without a page. `BLINKY_WEB` is its folder.
import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { test as nodeTest } from "node:test";
import { pathToFileURL } from "node:url";
import { inspect } from "node:util";

const folder = process.env.BLINKY_WEB;
const { BlinkyError, load, themed } =
    await import(pathToFileURL(path.join(folder, "blinky.js")).href);
const { Memory } = await import(pathToFileURL(path.join(folder, "memory.js")).href);
const bytes = fs.readFileSync(path.join(folder, "blinky.wasm"));
const compiled = await WebAssembly.compile(bytes);
const blinky = await load(compiled);

// `BLINKY_TEST_CASES=1/4` runs one of each four, as the tests in C. All of them without it.
const [part, parts] = (process.env.BLINKY_TEST_CASES ?? "0/1").split("/").map(Number);
assert.ok(part < parts);
let testsSeen = 0;
function test(name, run) {
    if (testsSeen % parts === part) nodeTest(name, run);
    testsSeen += 1;
}

const VIEW = { width: 400, height: 100, rowHeight: 10, letterWidth: 8 };

// Runs with an editor over a text, and then nothing of it may be left.
function withEditor(text, options, use) {
    const document = blinky.open(text, options);
    const editor = document.editor(VIEW);
    try {
        return use(editor, document);
    } finally {
        editor.close();
        document.close();
    }
}

function rest(editor) {
    for (let turn = 0; turn < 10000; turn += 1) if (editor.rest(50)) return;
    assert.fail("it never ends");
}

const shown = (frame) => frame.rows.map(({ content }) =>
    content.pieces.map(({ text }) => text).join(""));

test("what a page may give to load", async () => {
    assert.ok((await load(bytes)).languages.length > 90);
    const response = new Response(bytes, { headers: { "Content-Type": "application/wasm" } });
    assert.ok((await load(Promise.resolve(response))).commands.includes("type"));
    await assert.rejects(load(new Response("", { status: 404 })), { code: "notFound" });
});

test("a module with some languages", async () => {
    const few = await load(fs.readFileSync(process.env.BLINKY_WEB_FEW));
    assert.deepEqual(few.languages.toSorted(), ["css", "html", "json"]);
    // The script inside has no colours, and what is after it does.
    const text = "<script>let a;</script><b>\n<style>a { color: red }</style>\n";
    const document = few.open(text, { language: "html" });
    const editor = document.editor(VIEW);
    rest(editor);
    const types = editor.frame().rows[1].content.pieces.map(({ type }) => type);
    assert.ok(types.includes("attribute.name.css"), types.join(" "));
    editor.close();
    document.close();
});

test("a text goes in and out", () => {
    const text = "uno\r\ndos \u{1F600} ñ\r\n";
    withEditor(text, {}, (_, document) => {
        assert.equal(document.text(), "uno\ndos \u{1F600} ñ\n");
        assert.equal(document.linesCount, 3);
        assert.equal(document.lineText(1), "dos \u{1F600} ñ");
        assert.equal(document.info().newline, "crlf");
        assert.equal(Buffer.from(document.file()).toString(), text);
        document.newline = "lf";
        assert.equal(Buffer.from(document.file()).toString(), document.text());
        const place = document.placeOf({ line: 1, column: 7 });
        assert.equal(document.text(place, document.line(1).end), "ñ");
        assert.deepEqual(document.positionOf(place), { line: 1, column: 7 });
        assert.throws(() => document.positionOf(place + 1), { code: "invalid" });
        assert.throws(() => document.line(3), BlinkyError);
    });
});

test("a snapshot is saved as its document", () => {
    const file = Buffer.from("\uFEFFa\r\nb\r\n");
    withEditor(new Uint8Array(file), {}, (editor, document) => {
        const snapshot = document.snapshot();
        const saved = (text, options) => Buffer.from(text.file(options)).toString("hex");
        assert.equal(saved(document), file.toString("hex"));
        assert.equal(saved(snapshot), file.toString("hex"));
        // What is not said is as the file had it.
        const nothing = { newline: undefined, hasMark: undefined };
        assert.equal(saved(document, nothing), file.toString("hex"));
        assert.equal(saved(snapshot, nothing), file.toString("hex"));
        // The ones of its moment, and not the ones of the document later.
        editor.type("c");
        document.newline = "lf";
        assert.equal(saved(snapshot), file.toString("hex"));
        assert.equal(saved(snapshot, { newline: "lf", hasMark: false }), "610a620a");
        snapshot.release();
        assert.throws(() => snapshot.file(), { code: "closed" });
    });
});

test("a text longer than the buffer, with letters of every size", () => {
    const text = "añ文\u{1F600}\n".repeat(50000);
    withEditor(text, {}, (_, document) => {
        assert.equal(document.text(), text);
        assert.equal(document.end().unit, text.length);
        assert.equal(Buffer.from(document.file()).toString(), text);
    });
});

test("bytes that are not UTF-8 are replaced, and it is said", () => {
    withEditor(new Uint8Array([0xEF, 0xBB, 0xBF, 0x61, 0xFF]), {}, (_, document) => {
        assert.equal(document.wasReplaced, true);
        assert.equal(document.text(), "a\uFFFD");
        assert.equal(document.info().hasMark, true);
        assert.deepEqual([...document.file().subarray(0, 4)], [0xEF, 0xBB, 0xBF, 0x61]);
    });
});

test("commands by name", () => {
    withEditor("one two\n", { language: "typescript" }, (editor, document) => {
        assert.equal(editor.run("wordRight", { way: "end", selecting: true }), "ok");
        assert.deepEqual(editor.selections, [{ anchor: 0, cursor: 3 }]);
        assert.equal(editor.type("("), "ok");
        assert.equal(document.text(), "(one) two\n");
        assert.equal(editor.run("undo"), "ok");
        assert.equal(document.text(), "one two\n");
        assert.equal(editor.run("undo"), "nothingToDo");
        assert.equal(editor.run("bottom"), "ok");
        assert.equal(editor.type("if (a) {\nb"), "ok");
        assert.equal(document.text(), "one two\nif (a) {\n    b\n}");
        assert.throws(() => editor.run("nothing"), /there is no "nothing"/);
        assert.throws(() => editor.run("left", { fast: true }), /no option "fast"/);
        assert.throws(() => editor.run("wordLeft", { way: "upper" }), /there is no "upper"/);
    });
});

test("a composition goes over what is selected", () => {
    withEditor("one", {}, (editor, document) => {
        editor.run("selectAll");
        editor.run("composeStart", { keyboard: true });
        assert.equal(editor.run("type", { text: "に", keyboard: true }), "ok");
        assert.equal(editor.run("compose", { text: "にほ", unitsBefore: 1 }), "ok");
        assert.equal(editor.run("compose", { text: "日本", unitsBefore: 2 }), "ok");
        editor.run("composeEnd", { keyboard: true });
        assert.equal(document.text(), "日本");
        assert.equal(editor.run("undo"), "ok");
        assert.equal(document.text(), "one");
    });
});

test("copy and paste with several cursors", () => {
    withEditor("one\ntwo\n", {}, (editor, document) => {
        assert.deepEqual(editor.copied(), { text: "one\n", texts: [], wholeLineText: true });
        assert.equal(editor.select([{ anchor: 0, cursor: 3 }, { anchor: 4, cursor: 7 }]), "ok");
        const copied = editor.copied();
        assert.deepEqual(copied, { text: "one\ntwo", texts: ["one", "two"], wholeLineText: false });
        editor.run("right");
        assert.equal(editor.run("paste", copied), "ok");
        assert.equal(document.text(), "oneone\ntwotwo\n");
        assert.deepEqual(editor.word(1), { start: 0, end: 6 });
        assert.equal(editor.word(document.end().byte), null);
    });
});

test("a frame, with its colours and its places", () => {
    withEditor("const a = 1;\n\tfoo(文)\n", { language: "javascript" }, (editor) => {
        rest(editor);
        const frame = editor.frame();
        assert.deepEqual(shown(frame), ["const a = 1;", "\tfoo(文)", ""]);
        const [first] = frame.rows[0].content.pieces;
        assert.deepEqual([first.text, first.type], ["const", "keyword.js"]);
        assert.equal(themed({ keyword: 1, "keyword.other": 2 }, first.type), 1);
        assert.equal(themed({ string: 1 }, first.type), undefined);
        const looks = frame.rows[1].content.pieces.flatMap((piece) => piece.looks);
        assert.deepEqual(looks, ["bracket1", "bracket1"]);
        // A tab of 4 columns, 4 letters, one of two columns, and the bracket.
        assert.equal(frame.rows[1].width, 11 * 8);
        assert.deepEqual(frame.cursors, [{ row: 0, left: 0, isMain: true }]);
        const hit = editor.hit(8 * 8 + 1, 15);
        assert.equal(hit.line, 1);
        assert.equal(editor.box(hit.place).left, 8 * 8);
    });
});

// Its letters come in some calls, and its pieces are read in another way if it is only of ASCII.
test("a frame of a long line", () => {
    for (const letter of ["b", "ñ"]) {
        const text = `a.${letter}(1); `.repeat(1000);
        withEditor(text, { language: "javascript" }, (editor, document) => {
            editor.viewSettings({ width: 1200 });
            rest(editor);
            const [row] = editor.frame().rows;
            const shownText = row.content.pieces.map((piece) => piece.text).join("");
            assert.ok(shownText.length > 3000 && text.startsWith(shownText));
            const names = row.content.pieces.filter((piece) => piece.text === letter);
            assert.ok(names.length > 300, "each one is a piece");
            assert.ok(row.content.pieces.some(({ looks }) => looks[0] === "bracket1"));
            editor.select([{ cursor: document.placeOf({ line: 0, column: 3500 }) }]);
            const { cursors } = editor.frame();
            assert.deepEqual(cursors.map(({ left }) => left), [3500 * 8]);
        });
    }
});

test("a row keeps its content while it is painted the same", () => {
    withEditor("one\ntwo\nthree", {}, (editor) => {
        rest(editor);
        const before = editor.frame();
        editor.type("\n");
        rest(editor);
        const after = editor.frame();
        assert.equal(after.rows[2].content, before.rows[1].content);
        assert.equal(after.rows[2].top, before.rows[1].top + 10);
        editor.type("a");
        assert.notEqual(editor.frame().rows[1].content, after.rows[1].content);
    });
});

test("selections and wrapping", () => {
    const text = "a ".repeat(40);
    withEditor(`${text}\nb`, {}, (editor, document) => {
        editor.viewSettings({ width: 200, wrap: "on" });
        editor.run("selectAll");
        const frame = editor.frame();
        assert.ok(frame.rows.length > 3);
        assert.equal(frame.rows.filter(({ rowInLine }) => rowInLine === 0).length, 2);
        assert.equal(frame.selections.length, frame.rows.length);
        const last = frame.selections.at(-1);
        assert.deepEqual([last.left, last.width, last.goesOn], [0, 8, false]);
        assert.deepEqual(editor.selections, [{ anchor: 0, cursor: document.end().byte }]);
    });
});

// Text from right to left ---------------------------------------------------------------------------

const ORDERED = { ...VIEW, bidi: true };
const texts = (pieces) => pieces.map(({ text }) => text);

function withOrder(text, options, use) {
    const document = blinky.open(text, { language: options.language });
    const editor = document.editor({ ...ORDERED, ...options.view });
    try {
        return use(editor, document);
    } finally {
        editor.close();
        document.close();
    }
}

// The letters of a row as they are on the screen, from the left, one for each column.
function screen({ content }) {
    const columns = [];
    for (const { left, width, isFromRight, pieces } of content.runs) {
        const letters = [...texts(pieces).join("")];
        if (letters[0] === "\t") letters.splice(0, 1, ...Array(width / 8).fill(" "));
        assert.equal(letters.length * 8, width);
        if (isFromRight) letters.reverse();
        letters.forEach((letter, index) => { columns[left / 8 + index] = letter; });
    }
    return Array.from(columns, (letter) => letter ?? "·").join("");
}

test("a row in two directions has its runs", () => {
    withOrder("say שלום (3) now\nplain", {}, (editor) => {
        const [row, plain] = editor.frame().rows;
        assert.deepEqual(row.content.runs.map(({ left, width, isFromRight, pieces }) =>
            [left, width, isFromRight, texts(pieces).join("")]), [
            [0, 32, false, "say "], [32, 8, true, ")"], [40, 8, false, "3"],
            [48, 48, true, "שלום ("], [96, 32, false, " now"]]);
        assert.equal(texts(row.content.pieces).join(""), "say שלום (3) now");
        assert.deepEqual([row.isFromRight, plain.isFromRight], [false, false]);
        assert.equal(plain.content.runs, null);
    });
    // Without the option nothing is ordered.
    withEditor("say שלום", {}, (editor) => {
        assert.equal(editor.frame().rows[0].content.runs, null);
        assert.throws(() => editor.viewSettings({ direction: "fromRight" }), { code: "invalid" });
    });
});

test("the pieces of a run keep their colours, and a tab is a run", () => {
    const text = 'x = ["אב", "ג"];\t// דה\tו';
    withOrder(text, { language: "javascript" }, (editor) => {
        rest(editor);
        const [row] = editor.frame().rows;
        const { runs, pieces } = row.content;
        // Each string is apart from the others, as in Monaco, and a tab goes as its line.
        assert.equal(screen(row), 'x = ["בא", "ג"];    // הד   ו');
        const letters = runs.flatMap((run) => run.pieces)
            .filter((piece) => /[אבג]/.test(piece.text));
        assert.ok(letters.every(({ type }) => type.startsWith("string")), JSON.stringify(letters));
        const long = runs.flatMap((run) => texts(run.pieces)).join("");
        assert.deepEqual([...long].toSorted(), [...texts(pieces).join("")].toSorted());
        assert.equal(runs.filter(({ pieces: [first] }) => first.text === "\t").length, 2);
    });
});

test("what is over a row in two directions is in several places", () => {
    withOrder("ab אבג cd\nx", {}, (editor, document) => {
        const mark = { look: "error", start: 1, end: 5 };
        document.mark(mark);
        document.mark({ look: "line", start: 0, flags: "wholeLine" });
        const at = (column) => document.placeOf({ line: 0, column });
        editor.select([{ anchor: at(1), cursor: at(4) }]);
        const frame = editor.frame();
        const boxes = (list) => list.map(({ left, width }) => [left, width]);
        // `b`, a blank, and the first letter of the word, which is its last one from the left.
        assert.deepEqual(boxes(frame.selections), [[8, 16], [40, 8]]);
        const { decorations } = frame.rows[0].content;
        const marked = (name) => boxes(decorations.filter(({ look }) => look === name));
        assert.deepEqual(marked("error"), [[8, 16], [40, 8]]);
        assert.deepEqual(marked("line"), [[0, 72]]);
        assert.deepEqual(frame.cursors, [{ row: 0, left: 40, isMain: true }]);
        editor.run("selectAll");
        assert.deepEqual(editor.frame().selections.map(({ row, left, width, goesOn }) =>
            [row, left, width, goesOn]), [[0, 0, 72, false], [0, 72, 0, true], [1, 0, 8, false]]);
    });
});

// Whatever the text is, the frame says where the cursor is as `box` does.
test("the cursor is where its box is", () => {
    const text = 'let א = "בג (12) x";\tד\nהוז abc\n\nabc';
    for (const direction of ["fromLeft", "fromRight", "byText"]) {
        const view = { direction };
        withOrder(text, { language: "javascript", view }, (editor, document) => {
            rest(editor);
            for (let line = 0; line < 4; line += 1) {
                const { length } = document.lineText(line);
                for (let column = 0; column <= length; column += 1) {
                    const cursor = document.placeOf({ line, column });
                    editor.select([{ cursor }]);
                    const [found] = editor.frame().cursors;
                    const wanted = editor.box(cursor).left;
                    assert.equal(found.left, wanted, `${direction}, ${line}:${column}`);
                }
            }
        });
    }
});

// Numbers that are the same in every run.
function randomFrom(seed) {
    let state = seed;
    return (count) => {
        state = (Math.imul(state, 1103515245) + 12345) >>> 0;
        return (state >>> 16) % count;
    };
}

// A page that paints each piece after the one before has them where the cursor is, whatever is
// before a tab: letters that are not as wide as a column, or the start of a row that goes on (#815).
test("a tab says how wide it is", () => {
    const measure = (letter) => (letter > "\u2000" ? 14 : letter > "\u0500" ? 9 : 8.5);
    const widthOf = ({ text, width }) =>
        width ?? [...text].reduce((sum, letter) => sum + (letter === " " ? 8.5 : measure(letter)), 0);
    let tabs = 0;
    for (let seed = 1; seed <= 60; seed += 1) {
        const choose = randomFrom(seed);
        const letters = ["\t", "\t", "\t\t", "a", "bc", " ", "  ", "字", "漢字", "é",
            ...(seed % 3 === 0 ? ["א", "שלום"] : [])];
        const line = () => Array.from({ length: choose(24) }, () => letters[choose(letters.length)])
            .join("");
        const text = Array.from({ length: 6 }, line).join("\n");
        const view = { measure, letterWidth: 8.5, width: 150, height: 600, direction: "byText",
            wrap: seed % 2 === 0 ? "on" : "off", settings: { tabSize: 1 + choose(8) } };
        withOrder(text, { view }, (editor, document) => {
            document.mark({ look: "half", start: 0, end: document.placeOf({ line: 3, column: 0 }) });
            let start = 0; // The byte of the text where a row starts.
            for (const { content, left, isLast } of editor.frame().rows) {
                let at = start;
                let x = left;
                for (const piece of content.pieces) {
                    const where = `${seed}: ${JSON.stringify(piece)} of ${JSON.stringify(text)}`;
                    assert.equal(piece.width !== null, piece.text.includes("\t"), where);
                    assert.ok(piece.width === null || /^\t+$/.test(piece.text), where);
                    tabs += piece.width === null ? 0 : 1;
                    if (content.runs === null) {
                        const wanted = editor.box(at).left; // A whole pixel.
                        assert.ok(Math.abs(x - wanted) < 1.1, `${where}: ${x}, not ${wanted}`);
                    }
                    x += widthOf(piece);
                    at += Buffer.byteLength(piece.text);
                }
                for (const { width, pieces } of content.runs ?? []) {
                    const sum = pieces.reduce((all, piece) => all + widthOf(piece), 0);
                    assert.ok(Math.abs(sum - width) < 0.2, `${seed}: a run of ${width} has ${sum}`);
                }
                start = at + (isLast ? 1 : 0);
            }
        });
    }
    assert.ok(tabs > 500, `${tabs}`);
});

// The marks that say to which side a line goes, as a font has them: without width.
const LEFT_MARK = "\u200E";
const RIGHT_MARK = "\u200F";
const ARABIC_MARK = "\u061C";
const measureFont = (letter) => (/^\p{Cf}+$/u.test(letter) ? 0 : 8);

const isNumber = (value) => Number.isFinite(value) && value >= 0;

// Each cursor of a frame is where `box` says, and all that is painted has a place.
function checkPlaces(editor, where) {
    const frame = editor.frame();
    for (const { content } of frame.rows) {
        for (const { left, width } of [...content.runs ?? [], ...content.decorations]) {
            assert.ok(isNumber(left) && isNumber(width), `${where}: ${left}, ${width}`);
        }
    }
    for (const { left, width } of frame.selections) {
        assert.ok(isNumber(left) && isNumber(width), `${where}: ${left}, ${width}`);
    }
    return frame;
}

test("letters without width have a place in a row in two directions", () => {
    const lines = [];
    for (const mark of [LEFT_MARK, RIGHT_MARK, ARABIC_MARK]) {
        lines.push(`${mark}שלום`, `${mark}# שלום`, mark, `${mark}abc`, `${mark}abc 12`,
            `a\t${mark}\tב`, `א\t${mark}\tב`, `ab ${mark}${mark}`, `אב ${mark}`,
            `${mark}\t${mark}`);
    }
    for (const direction of ["fromLeft", "fromRight", "byText"]) {
        for (const showsControl of [true, false]) {
            const view = { direction, showsControl, measure: measureFont, height: 400 };
            withOrder(lines.join("\n"), { view }, (editor, document) => {
                for (let line = 0; line < lines.length; line += 1) {
                    const { length } = document.lineText(line);
                    for (let column = 0; column <= length; column += 1) {
                        const cursor = document.placeOf({ line, column });
                        editor.select([{ cursor }]);
                        document.mark({ look: "empty", start: cursor, end: cursor });
                        const where = `${direction}, ${showsControl}, ${line}:${column}`;
                        const { cursors: [found] } = checkPlaces(editor, where);
                        assert.equal(found.left, editor.box(cursor).left, where);
                    }
                }
            });
        }
    }
});

test("a cursor where a long row is cut for lack of room", () => {
    // The rows of the screen share 512 KiB, so each one is cut inside of a run.
    const line = "אבגדהוזחטי abc ".repeat(480);
    const text = `${line}\n`.repeat(90);
    const view = { height: 800, wrap: "off" };
    withOrder(text, { view }, (editor, document) => {
        const lineBytes = document.placeOf({ line: 1, column: 0 });
        const shownBytes = Buffer.byteLength(shown(editor.frame())[1]);
        assert.ok(shownBytes < 10000 && shownBytes < lineBytes, `it is cut at ${shownBytes}`);
        for (let near = -2; near <= 2; near += 1) {
            const cursor = lineBytes + shownBytes + near;
            editor.select([{ cursor: 0 }, { cursor }]);
            const { cursors } = checkPlaces(editor, `${near}`);
            const second = cursors.find(({ isMain }) => !isMain);
            // What is not in the row has no cursor to paint.
            if (near <= 0) assert.ok(second !== undefined, `${near}`);
            if (second === undefined) continue;
            const [{ cursor: place }] = editor.selections.slice(1);
            assert.equal(second.left, editor.box(place).left, `${near}`);
        }
    });
});

test("lines from right to left", () => {
    withOrder("אב\nab\n", { view: { direction: "byText" } }, (editor) => {
        const { rows } = editor.frame();
        assert.deepEqual(rows.map(({ isFromRight }) => isFromRight), [true, false, false]);
        const [{ left, width }] = rows[0].content.runs;
        assert.equal(left + width, rows[0].width);
        assert.ok(left > 300, "it is against the right side");
        editor.run("selectAll");
        const frame = editor.frame();
        assert.deepEqual(frame.selections.filter(({ row }) => row === 0)
            .map((one) => [one.left, one.width, one.goesOn]), [[left, 16, false], [left, 0, true]]);
        // Its place depends on how wide the view is, so its content is another one.
        editor.viewSettings({ width: 200 });
        const [narrow] = editor.frame().rows;
        assert.equal(narrow.content.runs[0].left, left - 200);
        editor.viewSettings({ direction: "fromRight" });
        assert.deepEqual(editor.frame().rows.map(({ isFromRight }) => isFromRight),
            [true, true, true]);
    });
});

test("wrapped rows in two directions", () => {
    const text = "one אבג דהו two ".repeat(8);
    withOrder(text, { view: { wrap: "on", width: 100 } }, (editor, document) => {
        const { rows } = editor.frame();
        assert.ok(rows.length > 5);
        const seen = rows.map(({ content }) => texts(content.pieces).join("")).join("");
        assert.ok(text.startsWith(seen));
        for (const row of rows) assert.equal(screen(row).length * 8, row.width);
        // The end of a row, which is also the start of the next one.
        editor.select([{ cursor: 0 }]);
        editor.run("end");
        const { cursors } = editor.frame();
        assert.equal(cursors[0].row, 0);
        assert.equal(document.positionOf(editor.selections[0].cursor).line, 0);
    });
});

test("a size that is not said is the usual one", () => {
    const document = blinky.open("a");
    const editor = document.editor({ width: undefined, letterWidth: undefined });
    const { width, letterWidth } = editor.viewSettings();
    assert.deepEqual([width, letterWidth], [800, 8]);
    editor.close();
    document.close();
});

// The names of an interface of the types, but the ones that `without` has.
function optionsOf(name, without = []) {
    const types = fs.readFileSync(path.join(folder, "blinky.d.ts"), "utf8");
    const [, inside] = new RegExp(`export interface ${name} {([^]*?)\\n}`).exec(types);
    return [...inside.matchAll(/^ {4}(\w+)\?:/gm)].map(([, one]) => one)
        .filter((one) => !without.includes(one)).toSorted();
}

test("the settings come back as they are given", () => {
    withEditor("\ta\n", {}, (editor) => {
        assert.deepEqual(Object.keys(editor.settings()).toSorted(), optionsOf("EditorSettings"));
        assert.deepEqual(Object.keys(editor.viewSettings()).toSorted(),
            optionsOf("ViewOptions", ["measure"]));
        assert.equal(editor.settings().tabs, true);
        for (const readOnly of [true, false, true]) {
            assert.equal(editor.settings().readOnly, !readOnly);
            assert.equal(editor.settings({ readOnly }).readOnly, readOnly);
        }
        const given = { autoIndent: "keep", closeQuotes: "beforeWhitespace", surround: "quotes",
            deleteClosed: "never", multiPaste: "full", matchMode: "anyCase", tabSize: 3 };
        const settings = editor.settings(given);
        assert.deepEqual({ ...settings, ...given }, settings);
        assert.deepEqual(editor.settings(settings), settings);
        const look = { wrap: "column", wrapOverrideLast: "inherit", wrapIndent: "deep",
            whitespace: "trailing", keepsWords: true, letterWidth: 7.5, wideWidth: 14,
            controlWidth: 9.25 };
        const view = editor.viewSettings(look);
        assert.deepEqual({ ...view, ...look }, view);
        assert.deepEqual(editor.viewSettings(view), view);
        // Each choice is the one that was given, and not another one with the same number.
        for (const wrap of ["off", "on", "column", "bounded"]) {
            assert.equal(editor.viewSettings({ wrap }).wrap, wrap);
        }
    });
    // The ones of an editor are good for another one.
    withEditor("a", {}, (one) => withEditor("b", {}, (other) => {
        one.settings({ readOnly: true, tabSize: 7 });
        assert.deepEqual(other.settings(one.settings()), one.settings());
    }));
});

// There are hundreds of constants, and a page may ask in each key.
test("the settings go over the constants only once", () => {
    withEditor("a", {}, (editor) => {
        const { entries } = Object;
        let times = 0;
        Object.entries = (of) => {
            if (of === blinky.constants) times += 1;
            return entries(of);
        };
        try {
            for (let round = 0; round < 2; round += 1) {
                times = 0;
                editor.settings({ tabSize: 3 + round, autoIndent: "keep" });
                editor.viewSettings({ wrap: "on" });
            }
        } finally {
            Object.entries = entries;
        }
        assert.equal(times, 0);
    });
});

test("a wrong setting changes nothing", () => {
    withEditor("a\n", {}, (editor) => {
        const settings = editor.settings();
        assert.throws(() => editor.settings({ tabSize: 1000 }), { code: "invalid" });
        assert.throws(() => editor.settings({ tabSize: 2, wrong: 1 }), /no option "wrong"/);
        assert.throws(() => editor.settings({ tabSize: 2, autoIndent: "wrong" }), /no "wrong"/);
        assert.deepEqual(editor.settings(), settings);
        assert.equal(editor.settings({ tabSize: 3 }).tabSize, 3);
        const view = editor.viewSettings();
        assert.throws(() => editor.viewSettings({ rowHeight: 0 }), { code: "invalid" });
        assert.throws(() => editor.viewSettings({ width: 333, wrong: 1 }), /no option "wrong"/);
        // The letters are measured as before too.
        const measure = () => 100;
        assert.throws(() => editor.viewSettings({ measure, wrap: "wrong" }), /no "wrong"/);
        assert.deepEqual(editor.viewSettings(), view);
        assert.equal(editor.viewSettings({ height: 120 }).height, 120);
        assert.equal(editor.frame().rows[0].width, 8);
        editor.viewSettings({ measure });
        assert.throws(() => editor.viewSettings({ measure: () => 7, rowHeight: 0 }), BlinkyError);
        editor.type("b");
        assert.equal(editor.frame().rows[0].width, 200);
    });
});

test("a wrong setting leaves the usual width of a letter", () => {
    const wrong = [{ letterWidth: 90, rowHeight: 0 }, { letterWidth: 90, wrong: 1 },
        { letterWidth: 90, measuresLetters: true }];
    withEditor("éx", {}, (editor) => {
        for (const options of wrong) {
            assert.throws(() => editor.viewSettings(options), BlinkyError);
        }
        assert.throws(() => {
            editor.viewSettings({ measure: () => { throw new Error("oops"); } });
            editor.frame();
        }, /oops/);
        assert.equal(editor.frame().rows[0].width, 16);
    });
});

test("letters are measured by `measure`", () => {
    const document = blinky.open("ab");
    const wrong = /`measure`/;
    assert.throws(() => document.editor({ ...VIEW, measuresLetters: true }), wrong);
    const editor = document.editor({ ...VIEW, measure: () => 5 });
    assert.throws(() => editor.viewSettings({ measuresLetters: true, measure: null }), wrong);
    assert.equal(editor.frame().rows[0].width, 10);
    editor.close();
    document.close();
});

test("letters that measure", () => {
    const asked = [];
    const document = blinky.open("iW文\n");
    const editor = document.editor({ ...VIEW,
        measure: (letter) => { asked.push(letter); return letter === "W" ? 12.5 : 4; } });
    assert.equal(editor.frame().rows[0].width, 20.5);
    assert.deepEqual(asked.toSorted(), ["W", "i", "文"]);
    editor.viewSettings({ measure: () => 10 });
    assert.equal(editor.frame().rows[0].width, 30);
    editor.close();
    document.close();
});

// The view keeps the width of 16,384 letters, and here there are 20,000.
test("a screen that goes over more letters than there is room for", () => {
    const letterOf = (at) => String.fromCodePoint(0xac00 + (at % 11172)) + (at < 11172 ? "" : "\u0301");
    const lineOf = (line) => Array.from({ length: 250 }, (_, at) => letterOf(line * 250 + at)).join("");
    const document = blinky.open(Array.from({ length: 80 }, (_, line) => lineOf(line)).join("\n"));
    const editor = document.editor({ ...VIEW, measure: () => 10 });
    for (let turn = 0; turn < 160; turn += 4) {
        editor.scroll(10 * (turn < 80 ? turn : 159 - turn));
        for (const row of editor.frame().rows) assert.equal(row.width, 2500);
    }
    editor.close();
    document.close();
});

test("a document asks for its own room", () => {
    withEditor("", { room: 1000, language: "json" }, (editor, document) => {
        const text = "[1, 2],\n".repeat(200000);
        assert.equal(editor.run("paste", { text }), "ok");
        assert.equal(document.end().byte, text.length);
        rest(editor);
        editor.run("bottom");
        const row = editor.frame().rows.at(-2);
        assert.equal(row.content.pieces.find(({ text: one }) => one === "1").type, "number.json");
        assert.equal(editor.run("undo"), "ok");
        assert.equal(document.text(), "");
    });
});

test("find, and replace all", () => {
    withEditor("one two one\nONE\n", {}, (editor, document) => {
        assert.equal(editor.findState(), null);
        assert.equal(editor.findSeed(), "one");
        assert.equal(editor.find({ text: "one", looping: true }), "ok");
        rest(editor);
        assert.equal(editor.findState().count, 3);
        assert.equal(editor.findDo("next"), "ok");
        rest(editor);
        assert.equal(editor.findState().at, 1);
        const looks = editor.frame().rows[0].content.decorations.map(({ look }) => look);
        assert.deepEqual(looks.toSorted(), ["match", "matchCurrent"]);
        editor.find({ text: "(o)ne", replacement: "$1", regex: true, matchingCase: true });
        assert.equal(editor.findDo("replaceAll"), "ok");
        rest(editor);
        assert.equal(document.text(), "o two o\nONE\n");
        assert.equal(editor.run("undo"), "ok");
        editor.find({ text: "(", regex: true });
        rest(editor);
        assert.equal(editor.findState().isGood, false);
        assert.throws(() => editor.findDo("regex"), BlinkyError);
        editor.findClose();
        assert.equal(editor.findState(), null);
    });
});

test("a find command after an edit waits for what is there now", () => {
    for (const [command, text] of [["replaceAll", "Y Y zzz"], ["selectAll", "abc abc zzz"]]) {
        withEditor("zzz", {}, (editor, document) => {
            editor.find({ text: "abc", replacement: "Y" });
            rest(editor);
            assert.equal(editor.findState().count, 0);
            document.edit([{ start: 0, text: "abc abc " }]);
            assert.equal(editor.findDo(command), "ok");
            rest(editor);
            assert.equal(document.text(), text);
            assert.equal(editor.selections.length, command === "selectAll" ? 2 : 1);
        });
    }
});

test("a line break that cannot be changed now is said", () => {
    withEditor("a\na\n", {}, (editor, document) => {
        editor.find({ text: "a", replacement: "x" });
        rest(editor);
        assert.equal(editor.findDo("replaceAll"), "ok");
        assert.throws(() => { document.newline = "crlf"; }, { code: "busy" });
        assert.equal(document.info().newline, "lf");
        rest(editor);
        document.newline = "crlf";
        assert.equal(Buffer.from(document.file()).toString(), "x\r\nx\r\n");
    });
});

test("an editor that does not open leaves the others as they were", () => {
    const document = blinky.open("hello");
    const first = document.editor({ ...VIEW, settings: { tabSize: 4 } });
    const settings = { tabSize: 7 };
    assert.throws(() => document.editor({ ...VIEW, settings, rowHeight: 0 }), { code: "invalid" });
    assert.throws(() => document.editor({ ...VIEW, settings, wrong: 1 }), /no option "wrong"/);
    assert.equal(first.settings().tabSize, 4);
    const third = document.editor(VIEW);
    assert.equal(third.settings().tabSize, 4);
    const fourth = document.editor({ ...VIEW, settings });
    assert.equal(first.settings().tabSize, 7);
    for (const editor of [first, third, fourth]) editor.close();
    document.close();
});

test("a text does not start or end inside of a letter", () => {
    for (const letter of ["é", "文", "\u{1F600}"]) {
        const bytes = Buffer.byteLength(letter);
        const document = blinky.open(`a${letter}b`);
        const snapshot = document.snapshot();
        for (const text of [document, snapshot]) {
            for (let inside = 2; inside <= bytes; inside += 1) {
                assert.throws(() => text.text(inside, bytes + 2), { code: "invalid" });
                assert.throws(() => text.text(0, inside), { code: "invalid" });
                assert.equal(text.text(inside, inside), "");
            }
            assert.equal(text.text(1, bytes + 1), letter);
        }
        snapshot.release();
        document.close();
    }
});

test("folds", () => {
    withEditor("a {\n    b\n}\nc\n", {}, (editor) => {
        rest(editor);
        assert.deepEqual(editor.frame().rows.map(({ fold }) => fold),
            ["open", null, null, null, null]);
        assert.equal(editor.foldPress(0), "ok");
        assert.deepEqual(shown(editor.frame()), ["a {", "}", "c", ""]);
        assert.equal(editor.frame().rows[0].fold, "folded");
        assert.equal(editor.fold("unfoldAll"), "ok");
        assert.equal(editor.fold("unfoldAll"), "nothingToDo");
    });
});

test("a snapshot stays as it was", () => {
    withEditor("one", {}, (editor, document) => {
        const snapshot = document.snapshot();
        editor.type("zero ");
        assert.equal(snapshot.text(), "one");
        assert.equal(document.text(), "zero one");
        const { list } = document.changes();
        assert.equal(list.at(-1).endNew.byte, 5);
        assert.throws(() => document.close(), { code: "busy" });
        snapshot.release();
        snapshot.release();
        assert.throws(() => snapshot.text(), { code: "closed" });
    });
});

test("marks and edits of the page", () => {
    withEditor("one two", {}, (editor, document) => {
        const mark = document.mark({ look: "error", start: 4, end: 7, paint: ["text", "ruler"] });
        assert.equal(document.edit([{ start: 0, end: 3, text: "1" }, { start: 7, text: "!" }]), "ok");
        assert.equal(document.text(), "1 two!");
        assert.deepEqual(document.markPlace(mark), { start: 2, end: 5 });
        const pieces = editor.frame().rows[0].content.pieces;
        assert.deepEqual(pieces.map(({ text, looks }) => [text, looks]),
            [["1 ", []], ["two", ["error"]], ["!", []]]);
        assert.equal(document.markRemove(mark), true);
        assert.equal(document.markPlace(mark), null);
        assert.equal(document.edit([{ start: 2, end: 1 }]), "invalid");
    });
});

// Only `text` takes Infinity for the end of the text. In any other function it is as a number after it.
test("a place that is not there is never the first one", () => {
    const text = "hello\nworld\n";
    for (const wrong of [Infinity, -Infinity, NaN, -1, 1e6, 2 ** 32, 2 ** 53, 2 ** 64]) {
        withEditor(text, {}, (editor, document) => {
            const said = (use) => {
                try {
                    return use();
                } catch (error) {
                    return error.code;
                }
            };
            const mark = document.mark({ look: "error", start: 7, end: 9 });
            editor.select([{ cursor: 7 }]);
            const uses = {
                edit: () => document.edit([{ start: wrong, text: "X" }]),
                editUpTo: () => document.edit([{ start: 0, end: wrong, text: "X" }]),
                select: () => editor.select([{ anchor: 0, cursor: wrong }]),
                selectFrom: () => editor.select([{ anchor: wrong, cursor: 3 }]),
                command: () => editor.run("moveTo", { place: wrong }),
                mark: () => document.mark({ look: "error", start: wrong, end: wrong }),
                markChange: () => {
                    const options = { look: "error", start: 0, end: wrong };
                    return document.markChange(mark, options) || "invalid";
                },
                line: () => document.line(wrong),
                lineText: () => document.lineText(wrong),
                positionOf: () => document.positionOf(wrong),
                text: () => (wrong > 0 ? "invalid" : document.text(wrong)),
            };
            for (const [name, use] of Object.entries(uses)) {
                assert.equal(said(use), "invalid", `${name} with ${wrong}`);
            }
            assert.notEqual(editor.foldPress(wrong), "ok");
            // The closest one is the last one, also in its line.
            if (wrong > 0) {
                assert.equal(document.placeOf({ line: wrong, column: 0 }), text.length);
                assert.equal(document.placeOf({ line: 0, column: wrong }), 5);
            }
            assert.equal(document.text(), text);
            assert.deepEqual(editor.selections, [{ anchor: 7, cursor: 7 }]);
            assert.deepEqual(document.markPlace(mark), { start: 7, end: 9 });
        });
    }
});

test("many marks with a name of their own", () => {
    const count = 20000;
    const document = blinky.open("a\n".repeat(count), { marks: count });
    const editor = document.editor(VIEW);
    // Nobody looks at the names one by one: it would be some 200 million of them.
    const { indexOf } = Array.prototype;
    let looked = 0;
    Array.prototype.indexOf = function (...values) {
        looked += this.length;
        return indexOf.apply(this, values);
    };
    try {
        for (let line = 0; line < count; line += 1) {
            document.mark({ look: `problem-${line}`, start: 2 * line, end: 2 * line + 1,
                paint: ["text"] });
        }
    } finally {
        Array.prototype.indexOf = indexOf;
    }
    assert.ok(looked < 100 * count, `${looked} names were looked at`);
    assert.deepEqual(editor.frame().rows[3].content.pieces[0].looks, ["problem-3"]);
    editor.close();
    document.close();
});

test("a text is a string or bytes, and nothing else", () => {
    withEditor("one", {}, (editor, document) => {
        const file = new TextEncoder().encode("né");
        for (const text of [file, file.buffer, new Uint8ClampedArray(file)]) {
            const other = blinky.open(text);
            assert.equal(other.text(), "né");
            other.close();
        }
        const wrong = { code: "invalid", message: /string or its bytes/ };
        for (const text of [5, null, true, {}, [97], new Uint16Array(2),
            new DataView(file.buffer)]) {
            assert.throws(() => blinky.open(text), wrong);
            assert.throws(() => editor.type(text), wrong);
            assert.throws(() => document.edit([{ start: 0, text }]), wrong);
            assert.throws(() => editor.find({ text: "o", replacement: text }), wrong);
            assert.throws(() => blinky.languageOf(text), wrong);
        }
        // Nothing of it stopped the module.
        assert.equal(editor.type("x"), "ok");
        assert.equal(document.text(), "xone");
    });
});

test("the memory comes back", () => {
    const open = () => withEditor("one\n".repeat(1000), { language: "c" }, (editor) => {
        editor.find({ text: "one" });
        rest(editor);
    });
    open();
    const { used, total } = blinky.memory();
    for (let turn = 0; turn < 20; turn += 1) open();
    assert.deepEqual(blinky.memory(), { used, total });
});

test("what is used wrong is said, and closed things too", () => {
    const document = blinky.open("a");
    const editor = document.editor(VIEW);
    assert.throws(() => document.close(), { code: "busy" });
    editor.close();
    assert.throws(() => editor.frame(), { code: "closed" });
    document.close();
    assert.throws(() => document.text(), { code: "closed" });
    assert.throws(() => blinky.open("", { language: "nothing" }), /no language/);
    assert.throws(() => blinky.open("", { room: 5e9 }), { code: "limitReached" });
    assert.equal(blinky.languageOf("a.cpp"), "cpp");
    assert.equal(blinky.languageOf("a.nothing"), null);
});

// Right values for each function of `blinky.d.ts`. One without them here fails.
const CALLS = {
    Blinky: { memory: [], languageOf: ["a.c", "int a;"], open: ["a", { language: "c" }] },
    BlinkyText: { end: [], text: [0, 3], line: [0], lineText: [0], positionOf: [1],
        placeOf: [{ line: 0, column: 1 }], file: [{ newline: "lf", hasMark: false }] },
    BlinkySnapshot: { release: [] },
    BlinkyDocument: { info: [], snapshot: [], changes: [], marksClear: [0], close: [],
        editor: [{ ...VIEW, measure: () => 8, settings: { tabSize: 2 } }],
        edit: [[{ start: 0, end: 1, text: "b" }]],
        mark: [{ look: "error", start: 0, end: 1, paint: ["text"], grows: "endAfter" }],
        markChange: [{ index: 0, age: 1 }, { look: "error", start: 0 }],
        markRemove: [{ index: 0, age: 1 }], markPlace: [{ index: 0, age: 1 }] },
    BlinkyEditor: { settings: [{ tabSize: 2, autoIndent: "keep" }],
        viewSettings: [{ ...VIEW, measure: () => 8, wrap: "on" }], focus: [true],
        run: ["paste", { text: "a", texts: ["a", "b"] }], type: ["a"], answer: [],
        select: [[{ cursor: 1, anchor: 0 }]], copied: [], word: [1], rest: [1],
        fold: ["foldLevel", { levels: 1 }], foldPress: [0, true], find: [{ text: "a" }],
        findClose: [], findDo: ["go", 1], findState: [], findSeed: [], view: [], scroll: [10, 0],
        reveal: [1, { end: 2, kind: "top", how: ["isMouse"] }], hit: [1, 1], box: [1, 0],
        frame: [], close: [] },
};

// Some values with a wrong one in the place of each one of them, and of each one inside of it.
function* wrongOnes(value) {
    yield* [{ cursor: 3 }, 5, -1, NaN, "x", true, null, undefined, [], [null], new Set([value]),
        () => ({})];
    if (typeof value !== "object") return;
    for (const [name, inside] of Object.entries(value)) {
        for (const wrong of wrongOnes(inside)) {
            const copy = Array.isArray(value) ? [...value] : { ...value };
            copy[name] = wrong;
            yield copy;
        }
    }
}

// Calls one function with some values, on objects of its own, and leaves nothing open.
function callOnce(name, called, values) {
    const document = blinky.open("if (a) {\n    b\n}\n", { language: "c" });
    const editor = name === "BlinkyEditor" ? document.editor(VIEW) : null;
    const snapshot = name === "BlinkySnapshot" ? document.snapshot() : null;
    document.mark({ look: "error", start: 0, end: 4 });
    const one = { Blinky: blinky, BlinkyText: document, BlinkyDocument: document }[name] ??
        editor ?? snapshot;
    const open = [editor, snapshot, document].filter((last) => last !== null);
    try {
        const given = one[called](...values);
        if (typeof (given?.close ?? given?.release) === "function") open.unshift(given);
        if (editor !== null && called !== "close") editor.frame();
    } catch (error) {
        if (!(error instanceof TypeError || error instanceof BlinkyError)) throw error;
        if (error.code === "failure") throw error;
    }
    for (const last of open) {
        try {
            (last.close ?? last.release).call(last);
        } catch (error) {
            assert.equal(error.code, "closed"); // By the call.
        }
    }
}

for (const [name, functions] of Object.entries(CALLS)) {
    test(`a wrong value for ${name} never stops the module`, () => {
        const types = fs.readFileSync(path.join(folder, "blinky.d.ts"), "utf8");
        const start = `export interface ${name}(?: extends \\w+)? {`;
        const [, inside] = new RegExp(`${start}([^]*?)\n}`).exec(types);
        const named = [...inside.matchAll(/^ {4}(\w+)\(/gm)].map(([, one]) => one);
        assert.deepEqual(Object.keys(functions).toSorted(), named.toSorted());
        withEditor("another file", {}, (other) => {
            for (const [called, right] of Object.entries(functions)) {
                for (const values of [right, ...wrongOnes(right)]) {
                    if (!Array.isArray(values)) continue;
                    try {
                        callOnce(name, called, values);
                        assert.equal(other.type("x"), "ok");
                    } catch (error) {
                        assert.fail(`${called}(${inspect(values)}): ${error.stack}`);
                    }
                }
            }
        });
    });
}

test("the package never asks for a block of no size", () => {
    const { exports } = new WebAssembly.Instance(compiled, { blinky: {
        measure() {},
        fail() {
            throw new Error("the module stopped");
        },
    } });
    assert.equal(exports.web_start(), 0);
    const memory = new Memory(exports);
    for (const wrong of [NaN, 0, -1, undefined]) {
        assert.throws(() => memory.take(wrong), { code: "invalid" });
    }
    memory.give(memory.take(8), 8);
});

test("what is not a list of selections selects nothing", () => {
    withEditor("my text", {}, (editor) => {
        editor.select([{ anchor: 1, cursor: 2 }]);
        for (const wrong of [{ cursor: 3 }, 3, new Set([{ cursor: 1 }]), null, undefined, "abc",
            { length: 1 }]) {
            assert.throws(() => editor.select(wrong), { code: "invalid" });
            assert.deepEqual(editor.selections, [{ anchor: 1, cursor: 2 }]);
        }
        assert.equal(editor.select([]), "invalid");
        assert.equal(editor.type("x"), "ok");
    });
});

test("a `measure` that is no function is refused", () => {
    withEditor("ab", {}, (editor) => {
        for (const wrong of [5, "8", {}, true]) {
            assert.throws(() => editor.viewSettings({ measure: wrong }), { code: "invalid" });
            assert.equal(editor.frame().rows[0].width, 16);
        }
        editor.viewSettings({ measure: () => 5 });
        editor.viewSettings({ measure: null, measuresLetters: false });
        assert.equal(editor.frame().rows[0].width, 16);
    });
});

// Every name that the module has is in the types, and no other one.
test("the types have the names of the module", () => {
    const types = fs.readFileSync(path.join(folder, "blinky.d.ts"), "utf8");
    const union = (name) => {
        const found = new RegExp(`export type ${name} =([^;]*);`).exec(types);
        return [...found[1].matchAll(/"(\w+)"/g)].map(([, one]) => one).toSorted();
    };
    const flags = (name) => {
        const [, inside] = new RegExp(`export interface ${name} {([^]*?)\\n}`).exec(types);
        return [...inside.matchAll(/^ {4}(\w+)\?: boolean;/gm)].map(([, one]) => one).toSorted();
    };
    const camel = (name) =>
        name.toLowerCase().replace(/_([a-z0-9])/g, (_, letter) => letter.toUpperCase());
    const names = (...starts) => starts.flatMap((start) => Object.keys(blinky.constants)
        .filter((name) => name.startsWith(start)).map((name) => camel(name.slice(start.length))))
        .toSorted();
    assert.deepEqual(union("CommandName"), blinky.commands.toSorted());
    assert.deepEqual(union("FoldCommand"), names("BLK_FOLDS_DO_"));
    assert.deepEqual(union("Paint"), names("BLK_PAINT_"));
    assert.deepEqual(union("MarkFlag"), names("BLK_DECORATION_"));
    assert.deepEqual(union("Way"), names("BLK_WORD_", "BLK_CASE_", "BLK_COMMENT_"));
    assert.deepEqual(flags("CommandOptions"), names("BLK_HOW_"));
    assert.deepEqual(flags("EditorSettings"), names("BLK_SETTING_"));
    assert.deepEqual(flags("ViewOptions"), names("BLK_VIEW_"));
});

// Every field of an object that the package gives is in its type, and no other one.
test("the types have the fields of what the package gives", () => {
    const types = fs.readFileSync(path.join(folder, "blinky.d.ts"), "utf8");
    const fieldsOf = (name) => {
        const [, inside] = new RegExp(`export interface ${name} {([^]*?)(?:\\n| )}`).exec(types);
        const code = inside.replaceAll(/\/\*[^]*?\*\//g, "");
        return [...code.matchAll(/(?:readonly )?(\w+)\??:/g)].map(([, one]) => one).toSorted();
    };
    withOrder("if (a) {\n    b \u05D0\u05D1\n}\n", { language: "c" }, (editor, document) => {
        document.mark({ look: "error", start: 0, end: 4, paint: "text" });
        const mark = document.mark({ look: "error", start: 0, end: 4 });
        editor.type("x");
        editor.select([{ anchor: 0, cursor: 12 }]);
        editor.find({ text: "b" });
        rest(editor);
        const frame = editor.frame();
        const { content } = frame.rows[1];
        const { list: [change] } = document.changes();
        const given = {
            Range: document.line(0), Position: document.positionOf(0), Place: document.end(),
            DocumentInfo: document.info(), Change: change, Mark: mark, Answer: editor.answer(),
            Selection: editor.selections[0], FindState: editor.findState(), ViewInfo: editor.view(),
            Hit: editor.hit(1, 1), Box: editor.box(0), Frame: frame, Row: frame.rows[0],
            RowContent: content, Piece: content.pieces[0], Run: content.runs[0],
            RowDecoration: frame.rows[0].content.decorations[0],
            FrameSelection: frame.selections[0], FrameCursor: frame.cursors[0],
            FrameGuide: frame.guides[0],
        };
        for (const [name, one] of Object.entries(given)) {
            assert.ok(one, `there is no ${name} here`);
            assert.deepEqual(Object.keys(one).toSorted(), fieldsOf(name), name);
        }
    });
});

// Loads the package with some functions of the module changed. No call of it that fails is known.
async function loadWith(change) {
    const { instantiate } = WebAssembly;
    WebAssembly.instantiate = async (...values) => {
        const { exports } = await instantiate(...values);
        return { exports: { ...exports, ...change(exports) } };
    };
    try {
        return await load(compiled);
    } finally {
        WebAssembly.instantiate = instantiate;
    }
}

test("after a failure only the text is read", async () => {
    const wrong = [
        ["web_give", (exports) => exports.web_give(0, 0), /block != NULL/],
        ["a trap", () => { throw new WebAssembly.RuntimeError("unreachable"); }, /unreachable/],
    ];
    for (const [what, fails, message] of wrong) {
        let isWrong = false;
        const one = await loadWith((exports) => ({ web_editor_fold: (...values) =>
            (isWrong ? fails(exports) : exports.web_editor_fold(...values)) }));
        const file = Buffer.from("\uFEFFone\r\ntwo");
        const document = one.open(new Uint8Array(file));
        const snapshot = document.snapshot();
        const editor = document.editor(VIEW);
        editor.type("a");
        isWrong = true;
        const errors = [];
        for (const use of [() => editor.fold("foldAll"), () => editor.type("b"),
            () => editor.frame(), () => editor.rest(), () => editor.close(),
            () => document.edit([{ start: 0, text: "c" }]), () => one.open("")]) {
            assert.throws(use, (error) => errors.push(error) > 0, what);
        }
        assert.ok(errors[0] instanceof BlinkyError);
        assert.equal(errors[0].code, "failure");
        assert.match(errors[0].message, message);
        assert.deepEqual(new Set(errors).size, 1, "the same one each time");
        assert.equal(document.text(), "aone\ntwo");
        assert.equal(document.lineText(1), "two");
        assert.equal(Buffer.from(document.file()).toString(), "\uFEFFaone\r\ntwo");
        assert.equal(Buffer.from(snapshot.file()).toString(), file.toString());
    }
    // Another module knows nothing of it.
    withEditor("a", {}, (editor) => assert.equal(editor.type("b"), "ok"));
});

test("what `measure` throws goes out when the call is over", () => {
    const document = blinky.open("ab");
    let isWrong = false;
    const measure = (letter) => {
        if (isWrong) throw new Error(`no ${letter}`);
        return 5;
    };
    const editor = document.editor({ ...VIEW, measure });
    assert.equal(editor.frame().rows[0].width, 10);
    isWrong = true;
    editor.type("xyz");
    assert.throws(() => editor.frame(), /no x/);
    // The usual width, until the page gives them again.
    assert.equal(editor.frame().rows[0].width, 10 + 3 * 8);
    isWrong = false;
    editor.viewSettings({ measure });
    assert.equal(editor.frame().rows[0].width, 25);
    editor.close();
    document.close();
});

// `load` turns this call into an error with the text of the condition.
test("a failure goes out of the module", () => {
    let said = null;
    const { exports } = new WebAssembly.Instance(compiled, { blinky: {
        measure() {},
        fail(condition) {
            const memory = new Uint8Array(exports.memory.buffer);
            said = Buffer.from(memory.subarray(condition, memory.indexOf(0, condition))).toString();
            throw new Error("failed");
        },
    } });
    assert.equal(exports.web_start(), 0);
    assert.throws(() => exports.web_start(), /failed/);
    assert.equal(said, "web.languages == NULL");
});
