// `@osmait/blinky/react` in a server, and in Chromium with the strict mode of the build for development, which mounts
// twice. React is not in this repository: without the folder that has it, or without a browser, this is skipped.
//
// Usage: node react.mjs PACKAGE FOLDER REACT PAGE PART. FOLDER is emptied, REACT is a `node_modules` with react and
// react-dom, PAGE is `docs/guide/page.md`, and PART is `server` or one of the names of `parts`.
import assert from "node:assert/strict";
import { execFileSync } from "node:child_process";
import fs from "node:fs";
import http from "node:http";
import { createRequire } from "node:module";
import path from "node:path";
import { browserStart } from "../../site/tests/browser.mjs";

const [folder, out, react, page] = process.argv.slice(2, 6).map((name) => path.resolve(name));
const only = process.argv[6];
if (!fs.existsSync(path.join(react, "react-dom/package.json"))) {
    console.log(`SKIPPED: there is no React in ${react}`);
    process.exit(0);
}

// In a server --------------------------------------------------------------------------------------

const modules = path.join(out, "node_modules");
fs.rmSync(out, { recursive: true, force: true });
fs.mkdirSync(path.join(modules, "@osmait/blinky"), { recursive: true });
for (const name of fs.readdirSync(folder).filter((name) => /\.js$|^package\.json$/.test(name))) {
    fs.copyFileSync(path.join(folder, name), path.join(modules, "@osmait/blinky", name));
}
for (const name of ["react", "react-dom"]) fs.symlinkSync(path.join(react, name), path.join(modules, name));
fs.writeFileSync(path.join(out, "server.mjs"), `
import { createElement } from "react";
import { renderToString } from "react-dom/server";
import { Blinky } from "@osmait/blinky/react";
process.stdout.write(renderToString(createElement(Blinky, { text: "secret", language: "c", options: { wrap: true },
    onChange() {}, onReady() {}, onError() {}, id: "code", className: "tall", style: { height: 200 } })));
`);
const html = execFileSync(process.execPath, ["server.mjs"], { cwd: out, encoding: "utf8" });
assert.equal(html, '<div id="code" class="tall" style="height:200px"></div>');
if (only === "server") {
    console.log("in a server it is an empty element");
    process.exit(0);
}

// In a page ----------------------------------------------------------------------------------------

const chromium = process.env.CHROMIUM;
if (!chromium) {
    console[process.env.CI ? "error" : "log"]("SKIPPED: CHROMIUM does not say where a browser is");
    process.exit(process.env.CI ? 1 : 0);
}

// The files of React are not modules of a browser, so one script has all of them, and each name is a module over it.
const CJS = { react: "react/cjs/react", scheduler: "scheduler/cjs/scheduler", "react-dom": "react-dom/cjs/react-dom",
    "react-dom/client": "react-dom/cjs/react-dom-client" };
const all = `const process = { env: { NODE_ENV: "development" } }; // What a bundler gives.
const all = {${Object.entries(CJS).map(([name, file]) => `${JSON.stringify(name)}(module, exports, require) {
${fs.readFileSync(path.join(react, `${file}.development.js`), "utf8")}
}`).join(",\n")}};
const made = {};
export function require(name) {
    if (!made[name]) { made[name] = { exports: {} }; all[name](made[name], made[name].exports, require); }
    return made[name].exports;
}`;
const namesOf = (name) => Object.keys(createRequire(path.join(out, "a.js"))(name)).filter((one) => /^[a-zA-Z]\w*$/.test(one));
const moduleOf = (name) => `import { require } from "/all.js"; const one = require("${name}");\n${
    namesOf(name).map((key) => `export const ${key} = one.${key};`).join("\n")}`;

// The part of React of the page: JSX of elements without anything inside, which is what the page has.
function fromJsx(code) {
    const end = (at) => {
        for (let depth = 0; ; at += 1) {
            if (code[at] === "{") depth += 1;
            if (code[at] === "}") depth -= 1;
            if (depth === 0) return at + 1;
        }
    };
    let done = 'import { createElement } from "react";\n';
    let at = 0;
    for (const { index, 0: { length }, 1: name } of code.matchAll(/<([A-Z]\w*)/g)) {
        done += code.slice(at, index);
        const properties = [];
        for (at = index + length; !code.startsWith("/>", at);) {
            const match = /^\s*(\w+)=/.exec(code.slice(at));
            if (match === null) {
                at += 1;
                assert.match(code[at - 1], /\s/, "the page has JSX that this test does not know");
                continue;
            }
            at += match[0].length;
            const last = code[at] === '"' ? code.indexOf('"', at + 1) + 1 : end(at);
            properties.push(`${match[1]}: ${code[at] === '"' ? code.slice(at, last) : `(${code.slice(at + 1, last - 1)})`}`);
            at = last;
        }
        at += 2;
        done += `createElement(${name}, { ${properties.join(", ")} })`;
    }
    return done + code.slice(at);
}
const [, jsx] = /^```jsx\n([^]*?)^```$/m.exec(fs.readFileSync(page, "utf8"));

const APP = `
import * as React from "react";
import * as client from "react-dom/client";
import { flushSync } from "react-dom";
import { Blinky } from "@osmait/blinky/react";
const { createElement, StrictMode, useState } = React;
Object.assign(window, { React, client, flushSync, Blinky, seen: [], counts: { ready: 0 }, ref: React.createRef() });
class Boundary extends React.Component {
    state = { error: null };
    static getDerivedStateFromError(error) { return { error }; }
    render() { return this.state.error ? "caught: " + this.state.error.message : this.props.children; }
}
// \`change\` puts other properties in the component, and \`hold\` keeps what \`onChange\` said until \`give\`.
window.held = null;
function App({ first }) {
    const [props, setProps] = useState(first);
    window.change = (more) => flushSync(() => setProps((now) => ({ ...now, ...more })));
    window.props = props;
    if (props.isGone) return null;
    const { isHidden, ...rest } = props;
    const blinky = createElement(Blinky, { style: { height: 200 }, ref, onReady: () => { counts.ready += 1; },
        onChange: (text) => { seen.push(text); if (held) held.push(text); else setProps((now) => ({ ...now, text })); }, ...rest });
    return React.Activity ? createElement(React.Activity, { mode: isHidden ? "hidden" : "visible" }, blinky) : blinky;
}
window.start = (first, isStrict = true) => {
    const app = createElement(Boundary, null, createElement(App, { first }));
    window.root = client.createRoot(document.getElementById("root"));
    root.render(isStrict ? createElement(StrictMode, null, app) : app);
};
window.at = () => ref.current.core.selections;
window.isReady = true;
`;
const IMPORTS = { imports: { react: "/react.js", "react-dom": "/react-dom.js", "react-dom/client": "/client.js", "@osmait/blinky/react": "/blinky/react.js" } };
const pageOf = (script, inside = "") => `<!doctype html><html lang="en"><title>React</title><script type="importmap">${JSON.stringify(IMPORTS)}</script>
<body><div id="root">${inside}</div><script type="module" src="${script}"></script>`;
const FILES = { "/": ["text/html", pageOf("/app.js")], "/server": ["text/html", pageOf("/app.js", html)], "/guide": ["text/html", pageOf("/guide.js")],
    "/app.js": ["text/javascript", APP], "/guide.js": ["text/javascript", fromJsx(jsx)], "/all.js": ["text/javascript", all],
    "/react.js": ["text/javascript", moduleOf("react")], "/react-dom.js": ["text/javascript", moduleOf("react-dom")],
    "/client.js": ["text/javascript", moduleOf("react-dom/client")] };
const server = http.createServer((request, response) => {
    const { pathname } = new URL(request.url, "http://a");
    const file = path.join(folder, path.normalize(pathname).replace(/^\/blinky\//, "/"));
    if (pathname === "/favicon.ico") return response.writeHead(204).end();
    if (!Object.hasOwn(FILES, pathname) && !fs.existsSync(file)) return response.writeHead(404).end();
    const [type, content] = FILES[pathname] ?? [file.endsWith(".wasm") ? "application/wasm" : "text/javascript", fs.readFileSync(file)];
    return response.writeHead(200, { "Content-Type": type }).end(content);
});
await new Promise((resolve) => { server.listen(0, "127.0.0.1", resolve); });
const address = `http://127.0.0.1:${server.address().port}`;
const browser = await browserStart(chromium);

const tests = [];
const test = (part, name, body, where = "/") => tests.push({ part, name, body, where });
async function same(one, expression, wanted) {
    try {
        await one.until(`JSON.stringify(${expression}) === ${JSON.stringify(JSON.stringify(wanted))}`, 5);
    } catch {
        assert.deepEqual(await one.evaluate(expression), wanted);
    }
}
const start = async (one, props, isStrict = true) => {
    await one.evaluate(`start(${JSON.stringify(props)}, ${isStrict})`);
    await one.until("ref.current !== null");
};

test("writing", "the strict mode, and a person who writes", async (one) => {
    await start(one, { text: "a\n", language: "javascript" });
    await same(one, "[document.querySelectorAll('.blinky').length, counts.ready, ref.current.language]", [1, 1, "javascript"]);
    await one.evaluate("(() => { ref.current.focus(); ref.current.run('lineEnd'); })()");
    await one.write("bcd");
    await same(one, "[props.text, seen, ref.current.text]", ["abcd\n", ["ab\n", "abc\n", "abcd\n"], "abcd\n"]);
    assert.deepEqual(await one.evaluate("at()"), [{ anchor: 4, cursor: 4 }]);
    // What came back did nothing, so it is no step of undo either.
    await one.key("z", { ctrl: true });
    await same(one, "[props.text, ref.current.text]", ["a\n", "a\n"]);
});

test("writing", "a text that comes back late", async (one) => {
    await start(one, { text: "" });
    await one.evaluate("(() => { held = []; ref.current.focus(); })()");
    await one.write("abc");
    await same(one, "held", ["a", "ab", "abc"]);
    // The first one comes when there are three letters, as with a transition or a slow render.
    await one.evaluate("change({ text: held[0] })");
    assert.equal(await one.evaluate("ref.current.text"), "abc");
    await one.write("d");
    await one.evaluate("change({ text: held.at(-1) })");
    assert.equal(await one.evaluate("ref.current.text"), "abcd");
    // From now on the same text is one that the app wants.
    await one.evaluate("change({ text: 'a' })");
    assert.equal(await one.evaluate("ref.current.text"), "a");
});

test("writing", "an app that changes what is written", async (one) => {
    await start(one, { text: "" });
    await one.evaluate("change({ onChange: (text) => change({ text: text.toUpperCase() }) })");
    await one.evaluate("ref.current.focus()");
    await one.write("abc");
    await same(one, "[ref.current.text, at()]", ["ABC", [{ anchor: 3, cursor: 3 }]]);
});

test("outside", "another text leaves the cursor and the undo", async (one) => {
    await start(one, { text: "one\ntwo\nthree\nfour" });
    const put = (text) => one.evaluate(`change({ text: ${JSON.stringify(text)} })`);
    await one.evaluate("(() => { seen.length = 0; ref.current.focus(); ref.current.act((core) => core.select([{ anchor: 8, cursor: 13 }])); })()");
    // Before it, after it, and with more bytes than letters.
    await put("zero é\none\ntwo\nthree\nfour");
    assert.equal(await one.evaluate("ref.current.core.copied().text"), "three");
    await put("zero é\none\ntwo\nthree\nfour\nfive 😀");
    assert.equal(await one.evaluate("ref.current.core.copied().text"), "three");
    await put("zero é\none\ntwo\nthree\nfour\nfive 😁"); // The first half of both letters is the same.
    assert.equal(await one.evaluate("ref.current.text"), "zero é\none\ntwo\nthree\nfour\nfive 😁");
    await put("zero é\r\none\r\ntwo\r\nthree\r\nfour\r\nfive 😁"); // The same one, with the lines of Windows.
    assert.deepEqual(await one.evaluate("seen"), []); // The app knows what it put.
    // Each one is a step, and what was written before is still there.
    for (const text of ["zero é\none\ntwo\nthree\nfour\nfive 😀", "zero é\none\ntwo\nthree\nfour", "one\ntwo\nthree\nfour"]) {
        await one.key("z", { ctrl: true });
        await same(one, "ref.current.text", text);
    }
    await same(one, "[props.text, seen.length]", ["one\ntwo\nthree\nfour", 3]);
});

test("outside", "a formatter changes what is around the cursor", async (one) => {
    await start(one, { text: "if(a){\nb( );\n}\nend" });
    await one.evaluate("ref.current.act((core) => core.select([{ cursor: core.document.placeOf({ line: 1, column: 1 }) }]))");
    await one.evaluate("change({ text: 'if (a) {\\n    b();\\n}\\n\\nend' })");
    assert.deepEqual(await one.evaluate("ref.current.core.document.positionOf(at()[0].cursor)"), { line: 1, column: 1 });
    await one.evaluate("change({ text: '' })");
    assert.deepEqual(await one.evaluate("at()"), [{ anchor: 0, cursor: 0 }]);
    // The screen stays where it is.
    await one.evaluate("change({ text: Array.from({ length: 300 }, (_, line) => 'line ' + line).join('\\n') })");
    await one.evaluate("(() => { ref.current.core.scroll(2000, 0); ref.current.changed(); })()");
    await one.painted();
    await one.evaluate("change({ text: props.text + '\\nmore' })");
    await one.painted();
    assert.equal(await one.evaluate("ref.current.core.view().scrollTop"), 2000);
});

test("options", "the language, the options and the properties of the element", async (one) => {
    await start(one, { text: "a", id: "code", className: "tall", options: { readOnly: true, tabSize: 3 } });
    await same(one, "[document.querySelector('#code').className, ref.current.language, ref.current.options().readOnly, ref.current.core.settings().tabSize]", ["tall", null, true, 3]);
    await one.evaluate("change({ language: 'python', className: 'small', options: { tabSize: 2 } })");
    await same(one, "[document.querySelector('#code').className, ref.current.language, ref.current.options().readOnly, ref.current.core.settings().tabSize]", ["small", "python", false, 2]);
    // The same options in another object are nothing, and the functions of the keys are the last ones.
    await one.evaluate(`(() => {
        window.pressed = [];
        window.optionsWith = (name) => ({ tabSize: 2, view: { pastLastLine: false }, keys: { "Ctrl+s": () => pressed.push(name) } });
        change({ options: optionsWith("one") });
        const { options } = ref.current;
        window.asked = 0;
        ref.current.options = (...values) => { asked += 1; return options.apply(ref.current, values); };
        change({ options: optionsWith("two") });
        ref.current.focus();
    })()`);
    await one.key("s", { ctrl: true });
    await same(one, "[asked, pressed]", [0, ["two"]]);
    await one.evaluate("change({ options: { lineNumbers: false } })");
    await same(one, "[asked, document.querySelector('.bk-margin').textContent]", [1, ""]);
    assert.deepEqual(await one.evaluate("ref.current.options().keys"), {});
});

test("options", "the page of the guide", async (one) => {
    await one.until("document.querySelector('.bk-type-keyword')?.textContent === 'let'");
    await one.click(...await one.evaluate("(() => { const { left, top } = document.querySelector('.bk-row').getBoundingClientRect(); return [left + 2, top + 5]; })()"));
    await one.write("x");
    await same(one, "document.querySelector('.bk-row').textContent", "xlet a = 1;");
}, "/guide");

test("leaving", "it goes away, and gives back its memory", async (one) => {
    await start(one, { text: "one" });
    await one.evaluate("(() => { window.old = ref.current; window.blinky = old.blinky; window.used = blinky.memory().used; change({ isGone: true }); })()");
    await same(one, "[ref.current, document.getElementById('root').innerHTML]", [null, ""]);
    assert.equal(await one.evaluate("(() => { try { return old.text; } catch (error) { return error.code; } })()"), "closed");
    assert((await one.evaluate("used - blinky.memory().used")) > 0);
    await one.evaluate("change({ isGone: false })");
    await one.until("ref.current !== null");
    assert.equal(await one.evaluate("blinky.memory().used"), await one.evaluate("used"));
    // One that leaves before its module is there.
    await one.evaluate("(() => { change({ isGone: true }); change({ isGone: false }); change({ isGone: true }); })()");
    await one.painted();
    await same(one, "document.querySelectorAll('.blinky').length", 0);
});

test("leaving", "one that React hides has its text when it comes back", async (one) => {
    await start(one, { text: "one", onChange: null });
    await one.evaluate("(() => { ref.current.run('type', { text: 'my ' }); change({ isHidden: true }); })()");
    await one.until("ref.current === null");
    await one.evaluate("change({ isHidden: false })");
    await one.until("ref.current !== null");
    assert.equal(await one.evaluate("ref.current.text"), "my one");
});

test("leaving", "a module that does not come", async (one) => {
    await one.evaluate("start({ text: 'a', options: { source: '/none.wasm' } })");
    await one.until("document.getElementById('root').textContent.startsWith('caught: ')");
    await one.evaluate("(() => { root.unmount(); window.errors = []; start({ text: 'a', options: { source: '/none.wasm' }, onError: (error) => errors.push(error.code) }); })()");
    await one.until("errors.length > 0");
    assert.equal(await one.evaluate("document.getElementById('root').textContent"), "");
    one.problems.length = 0; // The browser and React say them too.
});

test("leaving", "what a server wrote", async (one) => {
    await one.evaluate(`(() => { window.root = client.hydrateRoot(document.getElementById("root"), React.createElement(Blinky, { ref, text: "secret",
        language: "c", options: { wrap: true }, id: "code", className: "tall", style: { height: 200 } }), { onRecoverableError: (error) => seen.push(error.message) }); })()`);
    await one.until("ref.current !== null");
    assert.deepEqual(await one.evaluate("[ref.current.text, seen, document.querySelectorAll('#code .blinky').length]"), ["secret", [], 1]);
}, "/server");

const parts = [...new Set(tests.map(({ part }) => part))];
assert(only === undefined || parts.includes(only), `there is no part ${only}`);
let isWrong = false;
for (const { part, name, body, where } of tests) {
    if (only !== undefined && part !== only) continue;
    const one = await browser.page({ width: 900, height: 600 });
    try {
        await one.open(`${address}${where}`);
        if (where !== "/guide") await one.until("window.isReady");
        await body(one);
        assert.deepEqual(one.problems, []);
        console.log(name);
    } catch (error) {
        isWrong = true;
        console.error(`${name}: ${error.message}\n${one.problems.join("\n")}`);
    } finally {
        await one.close();
    }
}
await browser.stop();
server.close();
process.exit(isWrong ? 1 : 0);
