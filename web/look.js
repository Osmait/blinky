// The styles of `editor.js`, and which colour each type of code has. Every colour is a CSS variable,
// as `--blinky-string`, which a page may give to the editor or to anything around it.

// The start of the name of a type, as `string` for `string.escape.cpp`, and the name of its colour.
export const TYPES = {
    comment: "comment", string: "string", keyword: "keyword", number: "number", type: "type",
    regexp: "string", annotation: "type", constant: "number", operator: "operator",
    delimiter: "operator", tag: "function", "attribute.name": "name", "attribute.value": "string",
    variable: "name", predefined: "function", metatag: "keyword", invalid: "invalid",
    "keyword.md": "function", strong: "strong", emphasis: "emphasis",
};

// Each one with its light and its dark one. The letters have the contrast of WCAG AA over `back`.
const COLOURS = {
    back: ["#ffffff", "#16181b"], text: ["#111214", "#eceded"], dim: ["#696c72", "#92969d"],
    selection: ["#d5e3f7", "#2f4a6b"], match: ["#fbe3a6", "#5f4c17"],
    "match-current": ["#ffc46b", "#8a5a00"], guide: ["#e3e4e6", "#2d3035"],
    cursor: ["#111214", "#ffffff"], comment: ["#696c72", "#92969d"],
    keyword: ["#1d5fae", "#8fbcf5"], type: ["#1d5fae", "#8fbcf5"], string: ["#8f4a14", "#e6b48a"],
    number: ["#8f4a14", "#e6b48a"], operator: ["#4d5056", "#b9bcc2"], name: ["#1b6b54", "#93d3bb"],
    function: ["#1b6b54", "#93d3bb"], invalid: ["#b3261e", "#ff9d96"],
    bracket1: ["#4d5056", "#b9bcc2"], bracket2: ["#7a3ea0", "#d7b8ee"],
    bracket3: ["#8f4a14", "#e6b48a"],
};
export const COLOUR_NAMES = Object.keys(COLOURS);

const variables = Object.entries(COLOURS).map(([name, [light, dark]]) =>
    `--bk-${name}: var(--blinky-${name}, light-dark(${light}, ${dark}));`).join("\n    ");
const types = ["comment", "keyword", "type", "string", "number", "operator", "name", "function",
    "invalid"].map((name) => `.bk-type-${name} { color: var(--bk-${name}); }`).join("\n");
const brackets = [1, 2, 3, 4, 5, 6].map((level) =>
    `.bk-look-bracket${level} { color: var(--bk-bracket${(level - 1) % 3 + 1}); }`).join("\n");

const STYLES = `
.blinky { ${variables}
    display: flex; flex-direction: column; position: relative; box-sizing: border-box;
    width: 100%; height: 100%; min-height: calc(3 * var(--bk-row, 20px)); min-width: 0;
    overflow: hidden; text-align: left; color: var(--bk-text); background: var(--bk-back);
    font: 400 var(--blinky-size, 14px)/var(--blinky-row, 1.5)
        var(--blinky-font, ui-monospace, "DejaVu Sans Mono", Menlo, Consolas, monospace);
    font-variant-ligatures: none; font-kerning: none; letter-spacing: normal; word-spacing: 0;
    text-transform: none; text-indent: 0; direction: ltr; }
.blinky.bk-light { color-scheme: light; }
.blinky.bk-dark { color-scheme: dark; }
.blinky *, .blinky *::before { box-sizing: border-box; }
.bk-place { position: relative; flex: 1 1 0; min-height: 0; overflow: hidden; cursor: text; }

/* It is the browser that scrolls something as tall as the text, with the rows always in sight. */
.bk-scroll { position: absolute; inset: 0; overflow: auto; scrollbar-gutter: stable; scrollbar-width: thin;
    scrollbar-color: var(--bk-dim) transparent; }
.bk-view { position: sticky; top: 0; left: 0; overflow: hidden; }
.bk-margin, .bk-code { position: absolute; top: 0; bottom: 0; user-select: none;
    -webkit-user-select: none; }
.bk-margin { left: 0; color: var(--bk-dim); cursor: default; }
.bk-code { right: 0; overflow: hidden; }
.bk-backs, .bk-rows, .bk-fronts { position: absolute; top: 0; left: var(--bk-left, 0); }
.bk-backs > *, .bk-fronts > * { position: absolute; }
.bk-row { position: absolute; left: 0; white-space: pre; }
.bk-back { position: absolute; z-index: -1; }
/* The core said to which side its letters go, so the browser does not. */
.bk-run { position: absolute; unicode-bidi: bidi-override; }
.bk-number { position: absolute; left: 0; right: 0; height: var(--bk-row); padding-right: 24px;
    text-align: right; font-variant-numeric: tabular-nums; }
.bk-number.bk-active { color: var(--bk-text); }
.bk-glyph { position: absolute; left: 0; top: 0; width: 14px; height: 100%; }
.bk-fold { position: absolute; right: 0; top: 0; width: 24px; height: 100%; cursor: pointer; }
.bk-fold::before { content: ""; position: absolute; left: 8px; top: calc(50% - 5px); width: 6px;
    height: 6px; border: solid currentColor; border-width: 0 1.5px 1.5px 0;
    transform: rotate(45deg); }
.bk-folded::before { transform: rotate(-45deg); left: 6px; top: calc(50% - 4px); }
/* With smaller letters, a telephone makes the page larger. A press where the cursor is, is of the code. */
.bk-keys { position: absolute; width: 1px; height: var(--bk-row); min-height: 0; margin: 0;
    padding: 0; border: 0; outline: 0; opacity: 0; resize: none; overflow: hidden; pointer-events: none;
    font-size: 16px; }
.bk-said { position: absolute; width: 1px; height: 1px; margin: 0; overflow: hidden;
    clip-path: inset(50%); }

.bk-selection { background: var(--bk-selection); }
.bk-guide { background: var(--bk-guide); }
.bk-guide.bk-active { background: var(--bk-dim); }
.bk-cursor { background: var(--bk-cursor); opacity: 0.45; }
.bk-focused .bk-cursor { opacity: 1; animation: bk-blink 1.1s steps(1) infinite; }
@keyframes bk-blink { 0%, 60% { opacity: 1; } 61%, 100% { opacity: 0; } }
@media (prefers-reduced-motion: reduce) { .bk-focused .bk-cursor { animation: none; } }
/* Who chose the colours of the system has theirs, and a cursor is only a ground. */
@media (forced-colors: active) { .blinky { border: 1px solid; }
    .bk-cursor { background: CanvasText; }
    .bk-selection { background: Highlight; opacity: 0.4; } }

${types}
.bk-type-strong { font-weight: 700; } .bk-type-emphasis { font-style: italic; }
${brackets}
.bk-look-bracketAlone { color: var(--bk-invalid); }
.bk-look-bracketMatch { outline: 1px solid var(--bk-dim); outline-offset: -1px; }
.bk-look-match { background: var(--bk-match); }
.bk-look-matchCurrent { background: var(--bk-match-current); }

.bk-find { display: flex; flex: none; flex-wrap: wrap; align-items: center; gap: 4px;
    padding: 4px 8px; border-bottom: 1px solid var(--bk-guide); font-size: 13px; }
.bk-find[hidden] { display: none; }
.bk-find input, .bk-find button { min-height: 28px; margin: 0; font: inherit; color: inherit;
    background: none; border: 1px solid transparent; border-radius: 0; }
.bk-find input { flex: 1 1 120px; min-width: 0; padding: 0 6px;
    border-bottom-color: var(--bk-dim); }
.bk-find input::placeholder { color: var(--bk-dim); opacity: 1; }
.bk-find button { padding: 0 8px; cursor: pointer; }
.bk-find button[aria-pressed="true"] { border-color: currentColor; }
.bk-find :focus-visible { outline: 2px solid currentColor; outline-offset: -2px; }
.bk-found { min-width: 6em; color: var(--bk-dim); font-variant-numeric: tabular-nums; }
@media (pointer: coarse) { .bk-find input, .bk-find button { min-height: 44px; }
    .bk-find input { font-size: 16px; } }
`;

const sheets = new WeakMap();

// Gives the styles to the page of an element, or to the shadow tree where it is. An element that is
// in neither gets them when it is.
export function stylesPut(element) {
    const root = element.getRootNode();
    if (root.adoptedStyleSheets === undefined) return;
    const page = element.ownerDocument;
    let sheet = sheets.get(page);
    if (sheet === undefined) {
        sheet = new page.defaultView.CSSStyleSheet();
        sheet.replaceSync(STYLES);
        sheets.set(page, sheet);
    }
    if (root.adoptedStyleSheets.includes(sheet)) return;
    // They go after the sheets of the page, so a style of the page over the same thing needs one name
    // more, as `.blinky .bk-row`.
    root.adoptedStyleSheets = [...root.adoptedStyleSheets, sheet];
}
