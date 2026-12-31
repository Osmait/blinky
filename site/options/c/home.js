// The title of the page, which is a text in Blinky, and the editor below.
import { Screen, blinkyLoad, editorStart, whenSeen } from "./editor/editor.js";
import { files } from "./editor/files.js";

const box = document.querySelector(".title");
const big = document.querySelector("[data-big]");
const isNarrow = matchMedia("(max-width: 720px)");

const ROWS_MOST = 8;
const ROWS_LEAST = () => linesOf().length;
// A narrow screen has it in more lines, which are other lines of the text and no wrapping.
const linesOf = () => isNarrow.matches ? ["A whole", "code", "editor,", "except", "the pixels."]
    : ["A whole", "code editor,", "except the pixels."];

async function titleStart() {
    const blinky = await blinkyLoad();
    await document.fonts.load(`800 100px "Roboto Flex"`);
    big.hidden = false;
    const sizes = () => {
        const { lineHeight } = getComputedStyle(big);
        return { rowHeight: parseFloat(lineHeight) };
    };
    // A canvas does not know how wide this font is at this size.
    const ruler = Object.assign(document.createElement("span"), { className: "ruler" });
    ruler.setAttribute("aria-hidden", "true");
    box.append(ruler);
    // The letters that are selected have another colour, as the band under them is a light one.
    const chosen = (frame, { screen }) => {
        const rows = big.querySelectorAll(".bk-row");
        frame.rows.forEach((row, index) => {
            const parts = frame.selections.filter((one) => one.row === index);
            const isWhole = parts.length === 1 && parts[0].width >= row.width - 1 && row.width > 0;
            rows[index].classList.toggle("l-chosen", isWhole);
        });
        // The page goes down when the title has more lines.
        const { linesCount } = screen.file;
        big.dataset.lines = Array.from({ length: linesCount }, (_, line) => line + 1).join("\n");
        box.style.setProperty("--rows", Math.min(ROWS_MOST, Math.max(ROWS_LEAST(), linesCount)));
    };
    const screen = new Screen(big, blinky, { margin: false, ...sizes(), ruler, wrap: false,
        onFrame: chosen, label: "The title of this page, which you can edit" });
    let opened = null;
    const open = () => {
        const lines = linesOf();
        const next = screen.open(lines.join("\n"), null);
        screen.show(next);
        opened?.editor.close();
        opened?.file.close();
        opened = next;
        const last = isNarrow.matches ? 3 : 2;
        const at = (line, column) => next.file.placeOf({ line, column });
        // A cursor in each line, and the end of the sentence is selected.
        next.editor.select(lines.map((text, line) => line < last ? { cursor: at(line, text.length) }
            : { anchor: at(line, 0), cursor: at(line, text.length) }));
        screen.changed();
    };
    open();
    box.classList.add("on");
    isNarrow.addEventListener("change", open);
    addEventListener("resize", () => screen.resize(sizes()));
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
