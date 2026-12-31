// An editor that opens files and saves them, over the one of the package. What is here is what an app
// adds: the files, and that nobody loses what they wrote.
import { create } from "./blinky/editor.js";

const $ = (id) => document.getElementById(id);

const editor = await create($("screen"), {
    text: `// Open a file, or drop one here.
function greet(name) {
    if (name === "") {
        return "Who are you?";
    }
    return \`Hello, \${name}!\`;
}
`,
    path: "hello.js",
    bidi: true,
    view: { direction: "byText" },
    keys: { "Ctrl+s": () => save() },
});
let name = "hello.js";
let saved = editor.core.document.info().content; // The `content` that the file has.

// What the person has to know, until another file is opened. Nothing is nothing.
function notice(message) {
    $("notice").textContent = message;
}

const isChanged = () =>
    editor.isWaiting || editor.core.document.info().content !== saved;

// What saving will change without anybody editing it.
function changesOfSaving() {
    const { document: text } = editor.core;
    const { isMixed, newline } = text.info();
    const said = [];
    if (text.wasReplaced) {
        said.push(`${name} is not UTF-8. What could not be read is a \uFFFD, and saving writes that.`);
    }
    if (isMixed) {
        said.push(`The lines of ${name} end in two ways, and saving leaves only ` +
            `${newline.toUpperCase()}.`);
    }
    return said.join(" ");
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
        // The one that was there is closed when the new one is open: there may be no memory for it.
        const opened = editor.open({ text: bytes, path: file.name, bidi: true });
        editor.close(editor.show(opened));
    } catch (error) {
        if (error.code === "failure") throw error;
        notice(`${file.name} cannot be opened: ${error.message}.`);
        return;
    }
    name = file.name;
    saved = editor.core.document.info().content;
    notice(changesOfSaving());
    editor.focus();
}

function save() {
    const { document: text } = editor.core;
    const link = document.createElement("a");
    link.href = URL.createObjectURL(new Blob([text.file()]));
    // Something may be wrong in it after a failure, so it does not go over the file.
    link.download = editor.hasFailed ? `copy of ${name}` : name;
    link.click();
    URL.revokeObjectURL(link.href);
    saved = text.info().content;
    stateShow();
}

function stateShow() {
    $("name").textContent = isChanged() ? `${name} •` : name;
    $("language").textContent = editor.language ?? "plain text";
    if (editor.hasFailed) return; // Only the text can be read.
    const { selections, document: text } = editor.core;
    const { line, column } = text.positionOf(selections[0].cursor);
    const cursors = selections.length > 1 ? `, ${selections.length} cursors` : "";
    $("state").textContent = editor.isWaiting ? "Working. What you write comes after it."
        : `Line ${line + 1}, column ${column + 1}${cursors}`;
}

editor.on("frame", stateShow);
editor.on("refused", ({ result }) => notice(`The last command could not be done: ${result}.`));
// It should never happen. Then only the text can be read.
editor.on("failure", () =>
    notice("Something failed inside of the editor. Save a copy, and load the page again."));

addEventListener("beforeunload", (event) => {
    if (isChanged()) event.preventDefault(); // The browser asks.
});
$("open").onclick = () => $("file").click();
$("file").onchange = () => {
    openFile($("file").files[0]);
    $("file").value = ""; // Or the same file does not open twice.
};
$("save").onclick = save;
$("wrap").onchange = () => editor.options({ wrap: $("wrap").checked });
document.body.ondragover = (event) => event.preventDefault();
document.body.ondrop = (event) => {
    event.preventDefault();
    openFile(event.dataTransfer.files[0]);
};
stateShow();
editor.focus();
