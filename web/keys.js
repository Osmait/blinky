// Which key does what in `editor.js`, as `docs/guide/keys.md` says. "Ctrl" is Cmd on a Mac, where
// "Control" is the other one.

const WORD_END = { way: "end" };
const DOWN = { down: true };

// With Shift these do the same, and select.
const MOVES = {
    ArrowLeft: ["left"], ArrowRight: ["right"], ArrowUp: ["up"], ArrowDown: ["down"],
    PageUp: ["up", { paged: true }], PageDown: ["down", { paged: true }],
    Home: ["home"], End: ["end"], "Ctrl+Home": ["top"], "Ctrl+End": ["bottom"],
    "Ctrl+ArrowLeft": ["wordLeft", { way: "startFast" }], "Ctrl+ArrowRight": ["wordRight", WORD_END],
};

const OTHERS = {
    Tab: ["tab"], "Shift+Tab": ["outdent"],
    Enter: ["type", { text: "\n", keyboard: true }],
    "Shift+Enter": ["type", { text: "\n", keyboard: true }],
    Backspace: ["deleteLeft"], "Shift+Backspace": ["deleteLeft"], Delete: ["deleteRight"],
    "Ctrl+Backspace": ["wordDeleteLeft", { spacing: true }],
    "Ctrl+Delete": ["wordDeleteRight", { spacing: true, ...WORD_END }],
    "Ctrl+a": ["selectAll"], "Ctrl+z": ["undo"], "Ctrl+y": ["redo"], "Ctrl+Shift+z": ["redo"],
    "Ctrl+l": ["expandLine"], "Ctrl+Enter": ["lineAfter"], "Ctrl+Shift+Enter": ["lineBefore"],
    "Ctrl+Shift+k": ["deleteLines"], "Alt+ArrowUp": ["moveLines"],
    "Alt+ArrowDown": ["moveLines", DOWN], "Alt+Shift+ArrowUp": ["copyLines"],
    "Alt+Shift+ArrowDown": ["copyLines", DOWN], "Ctrl+]": ["indent"], "Ctrl+[": ["outdent"],
    "Ctrl+/": ["lineComment"], "Alt+Shift+a": ["blockComment"], "Ctrl+Alt+ArrowUp": ["addUp"],
    "Ctrl+Alt+ArrowDown": ["addDown"], "Ctrl+d": ["addNextMatch"],
    "Ctrl+Shift+l": ["selectMatches"], "Alt+Shift+i": ["addLineEnds"], "Ctrl+u": ["cursorUndo"],
    "Ctrl+Shift+\\": ["bracketJump"],
};

const MAC_MOVES = {
    "Ctrl+ArrowLeft": ["home"], "Ctrl+ArrowRight": ["end"], "Ctrl+ArrowUp": ["top"],
    "Ctrl+ArrowDown": ["bottom"], "Alt+ArrowLeft": ["wordLeft", { way: "startFast" }],
    "Alt+ArrowRight": ["wordRight", WORD_END],
};
const MAC_OTHERS = {
    "Alt+Backspace": ["wordDeleteLeft", { spacing: true }],
    "Alt+Delete": ["wordDeleteRight", { spacing: true, ...WORD_END }],
    "Ctrl+Backspace": ["deleteAllLeft"], "Control+k": ["deleteAllRight"],
    "Control+t": ["transposeLetters"], "Control+j": ["joinLines"], "Control+o": ["lineBreak"],
    "Ctrl+y": null,
};

const PARTS = ["Ctrl", "Control", "Alt", "Shift"];

// `shift+ctrl+K` is `Ctrl+Shift+k`, so that an app may write it as it wants.
function nameOf(written) {
    const cut = written.lastIndexOf("+", written.length - 2); // The key may be `+`.
    const key = written.slice(cut + 1);
    const given = cut < 0 ? [] : written.slice(0, cut).toLowerCase().split("+");
    const parts = PARTS.filter((part) => given.includes(part.toLowerCase()));
    if (parts.length !== given.length) throw new TypeError(`"${written}" is not a key`);
    return [...parts, key.length === 1 ? key.toLowerCase() : key].join("+");
}

export function keyOf(event, isMac) {
    // Where the letters are not the Latin ones, a shortcut is the key of that place.
    const isOther = event.key.length === 1 && event.key > "~" && /^Key[A-Z]$/.test(event.code) &&
        (event.ctrlKey || event.metaKey);
    const key = isOther ? event.code.at(-1) : event.key;
    const parts = [];
    if (isMac ? event.metaKey : event.ctrlKey) parts.push("Ctrl");
    if (isMac && event.ctrlKey) parts.push("Control");
    if (event.altKey) parts.push("Alt");
    if (event.shiftKey) parts.push("Shift");
    return [...parts, key.length === 1 ? key.toLowerCase() : key].join("+");
}

// What each key does, with the ones of the app over the usual ones: `null` leaves one to the browser.
export function keysMake(isMac, own = {}) {
    const moves = new Map(Object.entries(MOVES));
    const others = new Map(Object.entries(OTHERS));
    if (isMac) {
        for (const [name, action] of Object.entries(MAC_MOVES)) moves.set(name, action);
        for (const [name, action] of Object.entries(MAC_OTHERS)) others.set(name, action);
    }
    const given = new Map(Object.entries(own).map(([name, action]) =>
        [nameOf(name), typeof action === "string" ? [action] : action]));
    // The action of a key, or undefined. `isMove` says that it is one that Shift makes select.
    return (name) => {
        if (given.has(name)) return { action: given.get(name), isMove: false };
        if (others.has(name)) return { action: others.get(name), isMove: false };
        // `/` and `]` need Shift in some keyboards.
        const plain = name.replace("Shift+", "");
        const action = moves.get(plain);
        if (action !== undefined) return { action, isMove: true };
        return { action: /[^a-z]$/.test(plain) && plain.at(-2) === "+" ? others.get(plain)
            : undefined, isMove: false };
    };
}
