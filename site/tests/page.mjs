// The site in Chromium: the editor of each design with a keyboard, a mouse and a finger, and what a person needs
// to read any page. `CHROMIUM` says where the browser is, as for the package, and without it this is skipped.
//
// Usage: node page.mjs FOLDER [DESIGN]
import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { serve } from "../serve.mjs";
import { browserStart } from "./browser.mjs";

const folder = path.resolve(process.argv[2]);
const chromium = process.env.CHROMIUM;
if (!chromium) {
    console[process.env.CI ? "error" : "log"]("SKIPPED: CHROMIUM does not say where a browser is");
    process.exit(process.env.CI ? 1 : 0);
}
const designs = fs.existsSync(path.join(folder, "options"))
    ? fs.readdirSync(path.join(folder, "options")).filter((name) => (process.argv[3] ?? name) === name)
        .map((name) => `options/${name}/`) : [""];
assert(designs.length > 0, `there is no design ${process.argv[3]}`);
const READY = "document.querySelector('.bk-ready') !== null";
const TEXT = "[...document.querySelectorAll('#editor .bk-row')].sort((a, b) => parseFloat(a.style.top) - parseFloat(b.style.top))" +
    ".map((row) => row.textContent)";
const CURSORS = "document.querySelectorAll('#editor .bk-cursor').length";

// Every text that is seen has the contrast that WCAG AA asks for, over what is really behind it, and what is
// pressed with a finger is large enough. It runs in the page.
function audit() {
    const pen = Object.assign(document.createElement("canvas"), { width: 1, height: 1 }).getContext("2d", { willReadFrequently: true });
    const rgba = (color) => {
        pen.clearRect(0, 0, 1, 1);
        pen.fillStyle = color;
        pen.fillRect(0, 0, 1, 1);
        return [...pen.getImageData(0, 0, 1, 1).data];
    };
    const light = ([r, g, b]) => [r, g, b].map((one) => one / 255)
        .map((one) => one <= 0.04045 ? one / 12.92 : ((one + 0.055) / 1.055) ** 2.4)
        .reduce((sum, one, index) => sum + one * [0.2126, 0.7152, 0.0722][index], 0);
    const behind = (element) => {
        for (let one = element; one; one = one.parentElement) {
            const color = rgba(getComputedStyle(one).backgroundColor);
            if (color[3] > 250) return color;
        }
        return [255, 255, 255, 255];
    };
    const wrong = new Set();
    const walker = document.createTreeWalker(document.body, NodeFilter.SHOW_TEXT);
    for (let node = walker.nextNode(); node; node = walker.nextNode()) {
        const element = node.parentElement;
        if (node.textContent.trim() === "" || !element.checkVisibility({ checkOpacity: true, checkVisibilityCSS: true })) continue;
        const { color, fontSize } = getComputedStyle(element);
        const [one, other] = [light(rgba(color)), light(behind(element))].sort((a, b) => b - a);
        const contrast = (one + 0.05) / (other + 0.05);
        const needed = parseFloat(fontSize) >= 24 ? 3 : 4.5;
        if (contrast < needed) wrong.add(`${contrast.toFixed(2)} "${node.textContent.trim().slice(0, 30)}" ${color}`);
        if (parseFloat(fontSize) < 12) wrong.add(`${fontSize} "${node.textContent.trim().slice(0, 30)}"`);
    }
    if (matchMedia("(pointer: coarse)").matches) {
        for (const element of document.querySelectorAll("button, .top a, summary, .begin")) {
            const { width, height } = element.getBoundingClientRect();
            if (width > 0 && (height < 24 || width < 24)) wrong.add(`${Math.round(width)}×${Math.round(height)} is small to press: ${element.textContent.trim()}`);
        }
    }
    for (const element of document.querySelectorAll("a, button, input, textarea, summary")) {
        const name = element.textContent.trim() || element.ariaLabel || element.labels?.[0]?.textContent;
        if (!name) wrong.add(`it has no name: ${element.outerHTML.slice(0, 80)}`);
    }
    const levels = [...document.querySelectorAll("h1, h2, h3, h4, h5, h6")].map((title) => Number(title.tagName[1]));
    if (levels.filter((level) => level === 1).length !== 1) wrong.add("it does not have one first title");
    levels.forEach((level, index) => { if (index > 0 && level > levels[index - 1] + 1) wrong.add(`a title jumps to ${level}`); });
    const { scrollWidth, clientWidth } = document.documentElement;
    if (scrollWidth > clientWidth) wrong.add(`it is ${scrollWidth - clientWidth} pixels wider than the screen`);
    return [...wrong];
}

const { server, address } = await serve(folder);
const browser = await browserStart(chromium);
let isWrong = false;
async function test(name, options, body) {
    const page = await browser.page(options);
    try {
        await body(page);
        assert.deepEqual(page.problems, []);
        assert.deepEqual(page.asked.map(({ url }) => url).filter((url) => !url.startsWith(address) && !/^(data|blob):/.test(url)), []);
    } catch (error) {
        isWrong = true;
        console.error(`${name}: ${error.message}\n${page.problems.join("\n")}`);
    } finally {
        await page.close();
    }
}
const editorOpen = async (page, url) => {
    await page.open(url);
    await page.evaluate("document.getElementById('editor').scrollIntoView({ block: 'center', behavior: 'instant' })");
    await page.until(READY);
    await page.until(`${CURSORS} === 1`);
};
const middleOf = (page, selector) => page.evaluate(`(() => { const { left, top, width, height } =
    document.querySelector(${JSON.stringify(selector)}).getBoundingClientRect(); return [left + width / 2, top + height / 2]; })()`);
const press = async (page, name) => page.click(...await middleOf(page, `[data-do=${name}]`));
const same = async (page, expression, wanted) => {
    try {
        await page.until(`JSON.stringify(${expression}) === ${JSON.stringify(JSON.stringify(wanted))}`, 5);
    } catch {
        assert.deepEqual(await page.evaluate(expression), wanted);
    }
};

for (const design of designs) {
    const home = `${address}/${design}index.html`;
    await test(`${design} with the keyboard and the mouse`, {}, async (page) => {
        await editorOpen(page, home);
        const first = "// This is Blinky, and you can type in it.";
        await same(page, `${TEXT}[0]`, first);
        // Before the editor has the keyboard, the wheel is of the page.
        const [x, y] = await middleOf(page, "#editor .bk-screen");
        const before = await page.evaluate("scrollY");
        await page.say("Input.dispatchMouseEvent", { type: "mouseWheel", x, y, deltaX: 0, deltaY: 120 });
        await page.until(`scrollY > ${before}`, 5);
        await page.evaluate("document.getElementById('editor').scrollIntoView({ block: 'center', behavior: 'instant' })");

        const [left, top] = await page.evaluate("(() => { const { left, top } = document.querySelector('#editor .bk-code').getBoundingClientRect(); return [left, top]; })()");
        await page.click(left + 40, top + 20);
        await page.until("document.activeElement.className === 'bk-keys'");
        await page.key("Home");
        await page.write("ab");
        await same(page, `${TEXT}[0]`, `ab${first}`);
        await page.key("z", { ctrl: true });
        await same(page, `${TEXT}[0]`, first);
        // Several cursors, that write at once, and Esc leaves one.
        await press(page, "cursors");
        await page.until(`${CURSORS} > 1`);
        const many = await page.evaluate(CURSORS);
        await page.write("x");
        await same(page, `${CURSORS} === ${many} && ${TEXT}.join().split("x").length > ${many}`, true);
        await page.key("z", { ctrl: true });
        await page.key("Escape");
        await same(page, CURSORS, 1);
        // Folds: all of them, and then none.
        const rows = await page.evaluate(`${TEXT}.length`);
        await press(page, "fold");
        await page.until(`${TEXT}.length < ${rows}`);
        await press(page, "fold");
        await same(page, `${TEXT}.length`, rows);
        // Find, and replace everywhere.
        await page.key("f", { ctrl: true });
        await page.until("document.activeElement.dataset.bk === 'wanted'");
        await page.evaluate("document.activeElement.select()");
        await page.say("Input.insertText", { text: "frame" });
        await page.until("/^\\d+ of \\d+$/.test(document.querySelector('[data-bk=found]').textContent)");
        await page.evaluate("document.querySelector('[data-bk=instead]').focus()");
        await page.say("Input.insertText", { text: "scene" });
        await press(page, "replaceAll");
        await page.until(`!${TEXT}.join().includes("frame") && ${TEXT}.join().includes("scene")`);
        await page.key("Escape");
        await page.until("document.activeElement.className === 'bk-keys' && document.querySelector('[data-bk=find]').hidden");
        // An input method writes a word in steps.
        await page.click(...await middleOf(page, "[data-file='notes.md']"));
        await same(page, `${TEXT}[0]`, "# Things to try");
        await page.evaluate("document.querySelector('#editor .bk-keys').focus()");
        await page.say("Input.imeSetComposition", { text: "に", selectionStart: 1, selectionEnd: 1 });
        await page.say("Input.imeSetComposition", { text: "日本", selectionStart: 2, selectionEnd: 2 });
        await page.say("Input.insertText", { text: "日本" });
        await same(page, `${TEXT}[0]`, "日本# Things to try");
        // Tab writes, and after Esc it leaves.
        await page.key("Tab");
        await page.until("document.activeElement.className === 'bk-keys'");
        await page.key("Escape");
        await page.key("Tab");
        await page.until("document.activeElement.className !== 'bk-keys'");
    });

    // From the start of the page, Tab gets to the editor: nothing before it keeps the keyboard.
    await test(`${design} with Tab`, {}, async (page) => {
        await editorOpen(page, home);
        await page.evaluate("scrollTo(0, 0)");
        const seen = [];
        for (let at = 0; at < 25; at += 1) {
            await page.key("Tab");
            const [isEditor, name] = await page.evaluate("[document.activeElement.matches('#editor .bk-keys'), document.activeElement.ariaLabel ?? document.activeElement.textContent.trim()]");
            if (isEditor) return;
            seen.push(name);
        }
        assert.fail(`Tab went only to: ${seen.join(", ")}`);
    });

    await test(`${design} with a finger`, { width: 390, height: 844, isPhone: true }, async (page) => {
        await editorOpen(page, home);
        const [x, y] = await middleOf(page, "#editor .bk-row:nth-child(2)");
        await page.tap(x, y);
        await page.until("document.activeElement.className === 'bk-keys'");
        await page.say("Input.insertText", { text: "hello " });
        await page.until(`${TEXT}.join().includes("hello ")`);
        // A drag over the editor moves the page.
        await page.evaluate("document.activeElement.blur()");
        const before = await page.evaluate("scrollY");
        const [left, top] = await middleOf(page, "#editor .bk-screen");
        for (let step = 0; step < 10; step += 1) {
            await page.say("Input.dispatchTouchEvent", { type: step === 0 ? "touchStart" : "touchMove",
                touchPoints: [{ x: left, y: top - 18 * step }] });
        }
        await page.say("Input.dispatchTouchEvent", { type: "touchEnd", touchPoints: [] });
        await page.until(`scrollY > ${before} + 50`, 5);
    });

    await test(`${design} without JavaScript`, { hasScript: false }, async (page) => {
        await page.say("Page.navigate", { url: home });
        await new Promise((resolve) => { setTimeout(resolve, 600); });
        const { root } = await page.say("DOM.getDocument", { depth: -1 });
        const { outerHTML } = await page.say("DOM.getOuterHTML", { nodeId: root.nodeId });
        assert.match(outerHTML, /This is a picture of the editor/);
        assert.match(outerHTML, /<span class="t-comment">\/\/ This is Blinky/);
    });

    // What is read, in each size and with each theme.
    const paints = await (async () => {
        const page = await browser.page();
        await page.open(home);
        const names = await page.evaluate("[...document.querySelectorAll('[data-paint-of]')].map(({ dataset }) => dataset.paintOf)");
        await page.close();
        return names.length > 0 ? names : [null];
    })();
    for (const paint of paints) {
        for (const isDark of paint === null ? [false, true] : [false]) {
            for (const [width, isPhone] of [[320, true], [768, true], [1440, false]]) {
                const theme = paint ?? (isDark ? "dark" : "light");
                await test(`${design} ${theme} ${width}`, { width, isDark, isPhone, isReduced: true }, async (page) => {
                    await editorOpen(page, home);
                    if (paint) await page.evaluate(`document.querySelector("[data-paint-of=${paint}]").click()`);
                    await page.evaluate("document.querySelectorAll('details').forEach((one) => { one.open = true; })");
                    assert.deepEqual(await page.evaluate(`(${audit})()`), []);
                    // Nobody who asked for less movement sees any.
                    assert.deepEqual(await page.evaluate("document.getAnimations().map(({ animationName }) => animationName)"), []);
                    await page.open(`${address}/${design}docs/guide/start.html`);
                    assert.deepEqual(await page.evaluate(`(${audit})()`), []);
                });
            }
        }
    }

    await test(`${design} the documentation, in a folder of a server`, {}, async (page) => {
        await page.open(`${address}/blinky/${design}docs/index.html`);
        await page.evaluate("document.getElementById('search').focus()");
        await page.write("undo");
        await page.until("document.querySelector('#found a') !== null");
        await page.key("ArrowDown");
        const wanted = await page.evaluate("document.activeElement.href");
        await page.key("Enter");
        await page.until(`location.href === ${JSON.stringify(wanted)} && document.readyState === "complete"`);
        await page.painted();
        await page.write("/");
        await page.until("document.activeElement.id === 'search'");
        await page.write("nothing has this wrod");
        await page.until("/^Nothing/.test(document.getElementById('found').textContent)");
        // The last page of the list is seen in it, and the text starts at its start.
        await page.open(`${address}/${design}docs/security.html`);
        await page.until("document.querySelector('.search').hidden === false");
        assert.equal(await page.evaluate("scrollY"), 0);
        assert(await page.evaluate("document.querySelector('.pages [aria-current]').getBoundingClientRect().bottom <= innerHeight"));
    });

    // How heavy it is. The numbers go in `site/README.md`.
    await test(`${design} its weight`, {}, async (page) => {
        await page.open(home);
        await page.until(READY);
        const took = await page.evaluate("Math.round(performance.now())");
        const own = page.asked.filter(({ url }) => url.startsWith(address));
        const bytes = own.reduce((sum, one) => sum + one.bytes, 0);
        const module = own.filter(({ url }) => /\/blinky\//.test(url)).reduce((sum, one) => sum + one.bytes, 0);
        console.log(`${design} ${Math.round(bytes / 1000)} KB in ${own.length} files, ${Math.round(module / 1000)} of them Blinky, and typing after ${took} ms`);
        assert(bytes < 700_000, `${bytes} bytes are too many`);
        assert(!own.some(({ url }) => url.endsWith("blinky.wasm")), "it asked for the module that is not compressed");
    });
}
await browser.stop();
server.close();
if (isWrong) process.exit(1);
console.log("the site works");
