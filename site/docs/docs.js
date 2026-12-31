// What the documentation has besides its text: search, the part that is being read, and copying code.
const $ = (id) => document.getElementById(id);
// The list shows the page that it is, without moving the page itself. Its lines may break in another place when the
// letters come, so it looks again each time that its size changes, until somebody goes to the list.
const list = document.querySelector(".pages");
const current = list.querySelector("[aria-current]");
if (current) {
    const sizes = new ResizeObserver(() => {
        list.scrollTop += current.getBoundingClientRect().bottom - Math.min(innerHeight, list.getBoundingClientRect().bottom) + 40;
    });
    for (const one of list.children) sizes.observe(one);
    for (const event of ["pointerenter", "focusin"]) list.addEventListener(event, () => sizes.disconnect(), { once: true });
}

// Search ------------------------------------------------------------------------------------------

const box = document.querySelector(".search");
const input = $("search");
const found = $("found");
const FOUND_MOST = 12;
let index = null; // One for each part of a page: its page, title, address and words.
let asked = null;
const speak = (text) => { $("search-said").textContent = text; };

function indexLoad() {
    asked ??= fetch(box.dataset.search).then((answer) => {
        if (!answer.ok) throw new Error(String(answer.status));
        return answer.json();
    }).then((pages) => {
        index = pages.flatMap(([page, address, parts], order) => parts.map(([title, id, text]) => ({ page, title, text, order,
            address: `${box.dataset.base}${address}${id && title !== page ? `#${id}` : ""}`,
            low: text.toLowerCase(), lowTitle: `${title} ${title === page ? "" : page}`.toLowerCase() })));
    });
    return asked;
}

// Every word has to be there, and one in a title is worth more. The guide goes before the rest.
function search(words) {
    const all = [];
    for (const part of index) {
        let score = 0;
        for (const word of words) {
            const inTitle = part.lowTitle.indexOf(word);
            const inText = part.low.indexOf(word);
            if (inTitle < 0 && inText < 0) { score = 0; break; }
            score += (inTitle < 0 ? 0 : inTitle === 0 || part.lowTitle[inTitle - 1] === " " ? 12 : 6) + (inText < 0 ? 0 : 2);
        }
        if (score > 0) all.push([score - part.order / 40, part]);
    }
    return all.sort(([one], [other]) => other - one).slice(0, FOUND_MOST).map(([, part]) => part);
}

function around({ text, low }, words) {
    const at = Math.max(0, ...words.map((word) => low.indexOf(word)).filter((place) => place >= 0).slice(0, 1));
    // Whole words, from a bit before.
    const start = at < 50 ? 0 : text.indexOf(" ", at - 50) + 1;
    const end = start + 150 >= text.length ? text.length : text.lastIndexOf(" ", start + 150);
    const line = document.createElement("span");
    const piece = `${start > 0 ? "… " : ""}${text.slice(start, end)}${end < text.length ? " …" : ""}`;
    let rest = piece;
    const [word] = words;
    for (let place = rest.toLowerCase().indexOf(word); place >= 0; place = rest.toLowerCase().indexOf(word)) {
        const strong = document.createElement("b");
        strong.textContent = rest.slice(place, place + word.length);
        line.append(rest.slice(0, place), strong);
        rest = rest.slice(place + word.length);
    }
    line.append(rest);
    return line;
}

function say(text) {
    const line = document.createElement("p");
    line.textContent = text;
    speak(text);
    found.replaceChildren(line);
    found.hidden = false;
}

async function show() {
    const words = input.value.toLowerCase().split(/\s+/).filter((word) => word !== "");
    if (words.length === 0) { found.hidden = true; speak(""); return; }
    try {
        await indexLoad();
    } catch {
        asked = null;
        say("The search could not be loaded. The list of the pages is still here.");
        return;
    }
    const parts = search(words);
    if (parts.length === 0) { say("Nothing has all of those words."); return; }
    found.replaceChildren(...parts.map((part) => {
        const link = document.createElement("a");
        link.href = part.address;
        const title = document.createElement("strong");
        title.textContent = part.title === "" || part.title === part.page ? part.page : `${part.page}: ${part.title}`;
        link.append(title, around(part, words));
        return link;
    }));
    speak(`${parts.length === FOUND_MOST ? "The best " : ""}${parts.length} result${parts.length === 1 ? "" : "s"}. The down arrow goes to them.`);
    found.hidden = false;
}
input.addEventListener("focus", () => { indexLoad().catch(() => { asked = null; }); if (input.value) show(); });
input.addEventListener("input", show);
box.addEventListener("keydown", (event) => {
    const links = [input, ...found.querySelectorAll("a")];
    const at = links.indexOf(document.activeElement);
    if (event.key === "Escape") { found.hidden = true; input.focus(); }
    else if (event.key === "ArrowDown") links[Math.min(at + 1, links.length - 1)].focus();
    else if (event.key === "ArrowUp") links[Math.max(at - 1, 0)].focus();
    else if (event.key === "Enter" && document.activeElement === input) links[1]?.click();
    else return;
    event.preventDefault();
});
document.addEventListener("click", (event) => { if (!box.contains(event.target)) found.hidden = true; });
document.addEventListener("keydown", (event) => {
    if (event.key !== "/" || event.ctrlKey || event.metaKey || /^(INPUT|TEXTAREA)$/.test(document.activeElement.tagName)) return;
    event.preventDefault();
    input.focus();
});

// The part that is being read ---------------------------------------------------------------------

const links = new Map([...document.querySelectorAll(".contents a")].map((link) => [link.hash.slice(1), link]));
const titles = [...links.keys()].map($);
let isLate = false;
function here() {
    isLate = false;
    const now = titles.findLast((title) => title.getBoundingClientRect().top < 140) ?? titles[0];
    for (const [id, link] of links) link.classList.toggle("here", id === now?.id);
}
addEventListener("scroll", () => {
    if (!isLate) requestAnimationFrame(here);
    isLate = true;
}, { passive: true });
here();

// Copying -----------------------------------------------------------------------------------------

if (navigator.clipboard) {
    for (const block of document.querySelectorAll(".code:not(.output)")) {
        const button = document.createElement("button");
        button.type = "button";
        button.className = "copy";
        button.textContent = "Copy";
        button.addEventListener("click", async () => {
            await navigator.clipboard.writeText(block.querySelector("code").textContent);
            button.textContent = "Copied";
            setTimeout(() => { button.textContent = "Copy"; }, 1500);
        });
        block.append(button);
    }
}
