// The editor of the home page: it takes the place of a picture of itself that the tool wrote in the
// page. The painting and the keyboard are the ones of the package, `@osmait/blinky/editor`, and here are only
// its files and its buttons.
import { create } from "../blinky/editor.js";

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

// The editor with its files and its buttons ---------------------------------------------------------

const hasFolded = ({ rows }) => rows.some(({ fold }) => fold === "folded");

// `root` is the `.bk` that the tool wrote. Answers when somebody can type.
export async function editorStart(root, { files, onFrame }) {
    const $ = (name) => root.querySelector(`[data-bk="${name}"]`);
    const state = $("state");
    // What the editor cannot say itself, as it is not there.
    const say = (text) => { state.textContent = text; $("said").textContent = text; };
    let wanted = null; // Who pressed the picture wants the cursor there.
    const remember = ({ clientX, clientY }) => { wanted = { clientX, clientY }; };
    $("screen").addEventListener("click", remember);
    state.textContent = "Loading the editor…";
    let editor;
    try {
        const [source] = await Promise.all([moduleBytes(), document.fonts?.ready]);
        const [first] = files;
        editor = await create($("screen"), { source, text: first.text, language: first.language, cursors: 500, marks: 500,
            wrap: "narrow", view: { spaceTop: 12, spaceBottom: 12 }, describedBy: $("leave").id,
            label: "Code, in an editor made with Blinky" });
    } catch (error) {
        say("The editor could not be loaded. What you see is its picture.");
        throw error;
    }
    $("screen").removeEventListener("click", remember);
    $("screen").querySelector(".bk-still").remove();

    editor.on("failure", () => say("Something failed inside of the editor. Load the page again."));
    editor.on("frame", (event) => {
        const { selections, document: file } = editor.core;
        const { line, column } = file.positionOf(selections[0].cursor);
        state.textContent = selections.length > 1 ? `${selections.length} cursors`
            : `Line ${line + 1}, column ${column + 1}`;
        root.querySelector("[data-do=fold]").textContent = hasFolded(event.frame) ? "Unfold all" : "Fold all";
        onFrame(event);
    });

    // Each file stays open, with its cursors and its undo.
    const open = new Map([[files[0].name, editor.core]]);
    const tabs = root.querySelectorAll("[data-file]");
    const fileShow = (name) => {
        const { text, language } = files.find((file) => file.name === name);
        if (!open.has(name)) open.set(name, editor.open({ text, language, cursors: 500, marks: 500 }));
        editor.show(open.get(name));
        for (const tab of tabs) tab.setAttribute("aria-pressed", String(tab.dataset.file === name));
    };
    for (const tab of tabs) {
        tab.disabled = false;
        tab.addEventListener("click", () => fileShow(tab.dataset.file));
    }

    // What the buttons do, for who has no Ctrl.
    const actions = {
        cursors() {
            const { core } = editor;
            const file = core.document;
            if (core.selections.length === 1 && core.word(core.selections[0].cursor) === null) {
                // In no word: the first one that is there three times.
                const text = file.text();
                const words = text.match(/[A-Za-z_]{3,}/g) ?? [];
                const word = words.find((one) => words.filter((other) => other === one).length > 2);
                const place = text.search(new RegExp(`\\b${word}\\b`));
                if (place < 0) return;
                const before = text.slice(0, place).split("\n");
                core.select([{ cursor: file.placeOf({ line: before.length - 1, column: before.at(-1).length }) }]);
            }
            editor.run("addNextMatch");
            if (core.selections.length === 1) editor.run("addNextMatch");
        },
        fold() {
            editor.act((core) => core.fold(hasFolded(core.frame()) ? "unfoldAll" : "foldAll"));
        },
        undo() { editor.run("undo"); },
        find() {
            if (editor.isFinding) editor.findClose();
            else editor.findOpen();
        },
    };
    for (const button of root.querySelectorAll("[data-do]")) {
        button.disabled = false;
        button.addEventListener("click", () => {
            const name = button.dataset.do;
            actions[name]();
            if (name !== "find") editor.focus();
        });
    }

    root.classList.add("bk-ready");
    if (wanted !== null) {
        editor.focus();
        requestAnimationFrame(() => {
            const hit = editor.hit(wanted);
            if (hit !== null) editor.run("moveTo", { place: hit.place, aside: hit.aside });
        });
    }
    return editor;
}
