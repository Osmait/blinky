// The box to find and to replace of `editor.js`. The editor finds, and here are only the elements.

const NO_ROOM = new Set(["limitReached", "outOfMemory"]);
const CHOICES = { matchingCase: "Aa", wholeWord: "ab", regex: ".*" };

export class FindBox {
    #editor;
    #parts = {};
    #choices = { matchingCase: false, wholeWord: false, regex: false };

    // `editor` is the one of `editor.js`, and `words` what each part says.
    constructor(editor, page, words) {
        this.#editor = editor;
        const make = (name, tag, attributes) => {
            const element = page.createElement(tag);
            for (const [key, value] of Object.entries(attributes)) element.setAttribute(key, value);
            this.#parts[name] = element;
            return element;
        };
        const input = (name, label) => make(name, "input", { type: "text", class: `bk-${name}`,
            "aria-label": label, placeholder: label, autocomplete: "off", autocapitalize: "off",
            autocorrect: "off", spellcheck: "false" });
        const button = (name, label, text = label) => {
            const element = make(name, "button", { type: "button", class: `bk-${name}`,
                title: label, "aria-label": label });
            element.textContent = text;
            return element;
        };
        const box = make("box", "div", { class: "bk-find", role: "search" });
        box.hidden = true;
        const choices = Object.entries(CHOICES).map(([name, text]) => {
            const element = button(name, words[name], text);
            element.setAttribute("aria-pressed", "false");
            element.addEventListener("click", () => {
                this.#choices[name] = !this.#choices[name];
                element.setAttribute("aria-pressed", String(this.#choices[name]));
                this.#ask(true);
            });
            return element;
        });
        box.append(input("wanted", words.find), make("found", "span", { class: "bk-found",
            role: "status" }), ...choices, button("previous", words.previous, "↑"),
        button("next", words.next, "↓"), input("instead", words.replace),
        button("replace", words.replaceOne), button("replaceAll", words.replaceAll),
        button("close", words.close, "×"));
        for (const name of ["previous", "next", "replace", "replaceAll"]) {
            this.#parts[name].addEventListener("click", () => this.#do(name));
        }
        this.#parts.close.addEventListener("click", () => this.close());
        box.addEventListener("input", () => this.#ask(true));
        box.addEventListener("keydown", (event) => this.#keyDown(event));
        this.words = words;
    }

    get element() { return this.#parts.box; }
    get isOpen() { return !this.#parts.box.hidden; }

    open() {
        const { box, wanted } = this.#parts;
        box.hidden = false;
        wanted.value = this.#editor.core.findSeed() || wanted.value;
        wanted.focus();
        wanted.select();
        this.#ask(false);
    }

    // `isLeft` if the keyboard goes back to the text.
    close(isLeft = true) {
        if (!this.isOpen) return;
        this.#parts.box.hidden = true;
        this.#editor.act((core) => core.findClose());
        if (isLeft) this.#editor.focus();
    }

    // How many there are, after a frame.
    paint(core) {
        if (!this.isOpen) return;
        const { words } = this;
        const { wanted, found } = this.#parts;
        const state = wanted.value === "" ? null : core.findState();
        const text = state === null ? "" : !state.isGood ? words.wrongPattern
            : NO_ROOM.has(state.result) ? words.noRoom
            : state.count === 0 ? words.noResults
            : words.count.replace("{at}", state.at || "?").replace("{count}", state.count);
        if (found.textContent !== text) found.textContent = text;
    }

    #ask(moving) {
        const asked = { text: this.#parts.wanted.value, replacement: this.#parts.instead.value,
            looping: true, moving, ...this.#choices };
        this.#editor.act((core) => core.find(asked));
    }

    #do(command) {
        this.#editor.act((core) => core.findDo(command));
    }

    #keyDown(event) {
        if (event.isComposing || event.keyCode === 229) return; // It is of an input method.
        if (event.key === "Escape") this.close();
        else if (event.key === "Enter" && event.target === this.#parts.instead) this.#do("replace");
        else if (event.key === "Enter" && event.target === this.#parts.wanted) {
            this.#do(event.shiftKey ? "previous" : "next");
        } else return;
        event.preventDefault();
    }
}
