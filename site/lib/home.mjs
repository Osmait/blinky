// What every design of the home page has in the same way: the links, the editor and the blocks of code.
// A design only says where they go.
import { escape, inline } from "./markdown.mjs";
import { files, words } from "../words.mjs";

export function kit({ link, colour }) {
    const to = (address) => escape(link(address));
    const a = ({ text, to: address }, className = "") =>
        `<a${className && ` class="${className}"`} href="${to(address)}">${escape(text)}</a>`;
    const [first] = files;
    const doing = (name, text) => `<button type="button" data-do="${name}" disabled>${text}</button>`;
    return {
        words, a, to,
        text: (text) => inline(text, link),
        menu: `<nav aria-label="Site">${words.menu.map((one) => a(one)).join("")}</nav>`,
        code: (text, language) => colour.block(text, language),
        ways: words.start.ways.map(({ name, language, code }) => ({ name, code: colour.block(code, language) })),
        // The first frame as it will be, so that nothing moves when the module comes.
        editor: `<div class="bk" id="editor">
<div class="bk-bar bk-files" role="group" aria-label="Files">${files.map(({ name }, index) =>
        `<button type="button" data-file="${name}" aria-pressed="${index === 0}" disabled>${name}</button>`).join("")}
<span class="bk-state" data-bk="state" role="status"></span></div>
<div class="bk-find" data-bk="find" role="search" hidden>
<input type="text" data-bk="wanted" aria-label="Find" placeholder="Find" autocomplete="off" autocapitalize="off" spellcheck="false">
<input type="text" data-bk="instead" aria-label="Replace with" placeholder="Replace with" autocomplete="off" autocapitalize="off" spellcheck="false">
${doing("next", "Next")}${doing("replaceAll", "Replace all")}${doing("close", "Close")}<span data-bk="found" role="status"></span></div>
<div class="bk-screen" data-bk="screen"><pre class="bk-still">${colour.linesOf(first.text, first.language)
        .map((line) => `<span>${line}</span>`).join("")}</pre></div>
<div class="bk-bar bk-doing" role="group" aria-label="Commands">${doing("cursors", "Add a cursor")}${
        doing("comment", "Comment")}${doing("fold", "Fold all")}${doing("find", "Find")}${doing("undo", "Undo")}</div>
<p class="bk-leave" id="leave" data-bk="leave">${escape(words.live.leave)}</p>
<noscript><p class="bk-leave">This is a picture of the editor. The real one needs JavaScript; the rest of the site does not.</p></noscript>
</div>`,
    };
}
