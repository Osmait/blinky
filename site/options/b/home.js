// The paint of the page, and the editor.
import { editorStart, whenSeen } from "./editor/editor.js";
import { files } from "./editor/files.js";

const page = document.documentElement;
const dots = document.querySelectorAll("[data-paint-of]");

function pressed() {
    for (const dot of dots) dot.setAttribute("aria-pressed", String(dot.dataset.paintOf === page.dataset.paint));
}
for (const dot of dots) {
    dot.addEventListener("click", () => {
        page.dataset.paint = dot.dataset.paintOf;
        pressed();
        try {
            localStorage.setItem("blinky-paint", page.dataset.paint);
        } catch {
            // Then the other pages have the usual one.
        }
    });
}
pressed();

const root = document.getElementById("editor");
whenSeen(root, () => editorStart(root, { files }));
