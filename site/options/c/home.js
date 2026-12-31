// The title of the page, which is a text in Blinky, and the editor below.
import { Screen, blinkyLoad, editorStart, whenSeen } from "./editor/editor.js";
import { files } from "./editor/files.js";

const ROWS_MOST = 8;
const box = document.querySelector(".title");
const big = document.querySelector("[data-big]");
const lines = [...document.querySelectorAll("h1 > *")].map(({ textContent }) => textContent).filter((text) => text !== "");

async function titleStart() {
    const blinky = await blinkyLoad();
    await document.fonts.ready;
    big.hidden = false;
    const rowHeight = () => parseFloat(getComputedStyle(big).lineHeight);
    const screen = new Screen(big, blinky, { margin: false, rowHeight: rowHeight(), wrap: false, keepsTab: false,
        label: "The title of this page, which you can edit", onFrame() {
            // The page goes down when the title has more lines.
            const { linesCount } = screen.file;
            big.dataset.lines = Array.from({ length: linesCount }, (_, line) => line + 1).join("\n");
            box.style.setProperty("--rows", Math.min(ROWS_MOST, Math.max(lines.length, linesCount)));
        } });
    const title = screen.open(lines.join("\n"), null);
    screen.show(title);
    // A cursor at the end of each line, and the last one is selected.
    const last = lines.length - 1;
    title.editor.select(lines.map((text, line) => ({ cursor: title.file.placeOf({ line, column: text.length }),
        ...(line === last && { anchor: title.file.placeOf({ line, column: 0 }) }) })));
    screen.changed();
    box.classList.add("on");
    addEventListener("resize", () => screen.resize({ rowHeight: rowHeight() }));
}

const root = document.getElementById("editor");
whenSeen(box, titleStart);
whenSeen(root, () => editorStart(root, { files }));

// A link to a part that is folded opens it.
function unfold() {
    const part = location.hash.length > 1 && document.getElementById(location.hash.slice(1));
    if (part instanceof HTMLDetailsElement) part.open = true;
}
addEventListener("hashchange", unfold);
unfold();
