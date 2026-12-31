// The pins of the package: what goes in and what comes out of Blinky, counted at each frame.
import { editorStart, whenSeen } from "./editor/editor.js";
import { files } from "./editor/files.js";

const root = document.getElementById("editor");
const chart = document.querySelector(".times canvas");
const times = [];
const TIMES_MOST = 60;

function pin(name, text) {
    const element = document.querySelector(`[data-pin="${name}"]`);
    const output = element.querySelector("output");
    if (output.textContent === text) return;
    output.textContent = text;
    element.classList.remove("on");
    void element.offsetWidth; // Or the same animation does not start again.
    element.classList.add("on");
}
const many = (count, one, more) => `${count} ${count === 1 ? one : more}`;

function chartPaint() {
    const { clientWidth: width, clientHeight: height } = chart;
    const scale = devicePixelRatio;
    [chart.width, chart.height] = [width * scale, height * scale];
    const pen = chart.getContext("2d");
    pen.scale(scale, scale);
    const { color } = getComputedStyle(chart);
    const hot = getComputedStyle(chart).getPropertyValue("--hot");
    const most = Math.max(2, ...times);
    const step = width / TIMES_MOST;
    times.forEach((ms, index) => {
        const tall = Math.max(2, (ms / most) * height);
        pen.fillStyle = index === times.length - 1 ? hot : color;
        pen.fillRect(index * step, height - tall, Math.max(2, step - 3), tall);
    });
}

function onFrame(frame, { screen, ms }) {
    const view = screen.editor.viewSettings();
    pin("commands", `${screen.commands} done`);
    pin("widths", many(screen.measured, "letter", "letters"));
    pin("size", `${view.width} × ${view.height}`);
    pin("memory", `${(screen.memory.used / 1048576).toFixed(1)} MiB reserved`);
    pin("rows", many(frame.rows.length, "row", "rows"));
    pin("pieces", many(frame.rows.reduce((sum, { content }) => sum + content.pieces.length, 0), "piece", "pieces"));
    pin("selections", many(frame.selections.length, "part", "parts"));
    pin("cursors", many(frame.cursors.length, "cursor", "cursors"));
    if (ms === null) return;
    times.push(ms);
    if (times.length > TIMES_MOST) times.shift();
    document.querySelector("[data-times]").textContent = `the last one took ${ms.toFixed(1)} ms in your browser`;
    chartPaint();
}

whenSeen(root, () => editorStart(root, { files, onFrame }));
addEventListener("resize", chartPaint);
