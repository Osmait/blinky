// The line under the editor: what went in Blinky and what came out, at each frame.
import { editorStart, whenSeen } from "./editor/editor.js";
import { files } from "./editor/files.js";

const root = document.getElementById("editor");
const [goesIn, comesOut] = ["in", "out"].map((name) => document.querySelector(`[data-${name}]`));
const many = (count, one) => `${count} ${one}${count === 1 ? "" : "s"}`;

function onFrame({ frame, ms, commands, letters }) {
    const pieces = frame.rows.reduce((sum, { content }) => sum + content.pieces.length, 0);
    goesIn.textContent = `In: ${many(commands, "command")}, and the width of ${many(letters, "letter")}.`;
    comesOut.textContent = `Out: ${many(frame.rows.length, "row")}, ${many(pieces, "piece")} of text, ${
        many(frame.cursors.length, "cursor")}, in ${ms.toFixed(1)} ms.`;
}

whenSeen(root, () => editorStart(root, { files, onFrame }));
