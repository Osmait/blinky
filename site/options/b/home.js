// The paints of the card, and three painters more of the frame that the editor paints.
import { classOf, editorStart, whenSeen } from "./editor/editor.js";
import { files } from "./editor/files.js";

// The paint ---------------------------------------------------------------------------------------

const page = document.documentElement;
const cards = document.querySelectorAll("[data-paint-of]");

function pressed() {
    for (const card of cards) {
        card.setAttribute("aria-pressed", String(card.dataset.paintOf === page.dataset.paint));
    }
}
for (const card of cards) {
    card.addEventListener("click", () => {
        const change = () => {
            page.dataset.paint = card.dataset.paintOf;
            pressed();
            repaint();
        };
        try {
            localStorage.setItem("blinky-paint", card.dataset.paintOf);
        } catch {
            // Then the other pages have the usual one.
        }
        const { left, top, width, height } = card.getBoundingClientRect();
        page.style.setProperty("--pour-x", `${left + width / 2}px`);
        page.style.setProperty("--pour-y", `${top + height / 2}px`);
        if (document.startViewTransition && !matchMedia("(prefers-reduced-motion: reduce)").matches) {
            document.startViewTransition(change);
        } else change();
    });
}
pressed();

// The painters ------------------------------------------------------------------------------------

// Each one gets the same frame, and nothing else. A letter is a column, as the font is of one width.
const painter = (name) => document.querySelector(`[data-painter="${name}"]`);
const textOf = (row) => row.content.pieces.map(({ text, width }) => width === null ? text : "    ").join("");

// Where to start so that the cursor is seen.
function rowsSeen(frame, count) {
    const main = frame.cursors.find(({ isMain }) => isMain)?.row ?? 0;
    const start = Math.max(0, Math.min(main - Math.floor(count / 2), frame.rows.length - count));
    return [start, frame.rows.slice(start, start + count)];
}

function terminal(frame, letter) {
    const element = painter("terminal");
    const [start, rows] = rowsSeen(frame, Math.max(3, Math.floor(element.clientHeight / 16)));
    const columns = (pixels) => Math.round(pixels / letter);
    element.replaceChildren(...rows.map((row, index) => {
        const line = document.createElement("div");
        const at = start + index;
        const cursors = new Set(frame.cursors.filter((one) => one.row === at).map(({ left }) => columns(left - row.left)));
        const selected = frame.selections.filter((one) => one.row === at)
            .map(({ left, width }) => [columns(left - row.left), columns(left - row.left + width)]);
        [...`${textOf(row)} `].forEach((one, column) => {
            const kind = cursors.has(column) ? "b" : selected.some(([from, to]) => column >= from && column < to) ? "u" : null;
            if (kind === null) line.append(one);
            else line.append(Object.assign(document.createElement(kind), { textContent: one }));
        });
        return line;
    }));
}

const COLOURS = { keyword: "--k-keyword", string: "--k-string", number: "--k-number", type: "--k-type",
    comment: "--k-comment", name: "--k-name", function: "--k-function" };
function map(frame, letter) {
    const canvas = painter("map");
    const { width, height } = canvas.parentElement.getBoundingClientRect();
    const [wide, tall] = [width - 32, height - 62];
    canvas.width = wide * devicePixelRatio;
    canvas.height = tall * devicePixelRatio;
    canvas.style.width = `${wide}px`;
    const style = getComputedStyle(canvas);
    const pen = canvas.getContext("2d");
    pen.scale(devicePixelRatio, devicePixelRatio);
    const step = Math.min(10, tall / frame.rows.length);
    const column = Math.min(4, wide / 84);
    frame.rows.forEach((row, index) => {
        let left = (row.left / letter) * column;
        for (const { text, type, width: tab } of row.content.pieces) {
            const long = tab === null ? text.length : tab / letter;
            const name = /t-(\w+)/.exec(classOf({ type, looks: [] }))?.[1];
            pen.fillStyle = style.getPropertyValue(COLOURS[name] ?? "--code-dim");
            for (const word of text.matchAll(/\S+/g)) {
                pen.beginPath();
                pen.roundRect(left + word.index * column, index * step, word[0].length * column - 1, step * 0.58, 2);
                pen.fill();
            }
            left += long * column;
        }
    });
    pen.fillStyle = style.getPropertyValue("--code-cursor");
    for (const { row, left } of frame.cursors) pen.fillRect((left / letter) * column - 1, row * step - 1, 2.5, step);
}

function pieces(frame) {
    const element = painter("pieces");
    const [, rows] = rowsSeen(frame, Math.max(3, Math.floor(element.clientHeight / 22)));
    element.replaceChildren(...rows.map((row) => {
        const line = document.createElement("div");
        line.append(...row.content.pieces.filter(({ text }) => text.trim() !== "").map((piece) => {
            const span = document.createElement("span");
            span.className = classOf(piece);
            span.textContent = piece.text.trim();
            return span;
        }));
        return line;
    }));
}

let last = null;
function repaint() {
    if (last === null) return;
    const { frame, letter } = last;
    terminal(frame, letter);
    map(frame, letter);
    pieces(frame);
}
const root = document.getElementById("editor");
whenSeen(root, () => editorStart(root, { files, onFrame(frame, { letter }) {
    last = { frame, letter };
    repaint();
} }));
addEventListener("resize", repaint);
