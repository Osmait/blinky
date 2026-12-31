// `docs/guide/page.md` in Chromium, as who follows it without a bundler: its page, its script and its styles, and
// the folder of the package beside them. It prints what the guide says. `CHROMIUM` says where the browser is.
//
// Usage: node guide_page.mjs PAGE FOLDER, the second one being the package.
import assert from "node:assert/strict";
import fs from "node:fs";
import http from "node:http";
import path from "node:path";
import { browserStart } from "../../site/tests/browser.mjs";

const [page, folder] = process.argv.slice(2);
const chromium = process.env.CHROMIUM;
if (!chromium) {
    console[process.env.CI ? "error" : "log"]("SKIPPED: CHROMIUM does not say where a browser is");
    process.exit(process.env.CI ? 1 : 0);
}

const blocks = (language) => [...fs.readFileSync(page, "utf8")
    .matchAll(new RegExp(`^\`\`\`${language}\n([^]*?)^\`\`\`$`, "gm"))].map(([, code]) => code);
const [html, style] = blocks("html");
const code = blocks("js").join("\n");
assert(code.includes('"@osmait/blinky/editor"'), "the script loads the package");
const FILES = {
    "/": ["text/html", html.replace("</title>", `</title>\n${style}`)],
    "/main.js": ["text/javascript",
        `${code.replaceAll('"@osmait/blinky/editor"', '"./blinky/editor.js"')}\ndocument.title = "done";\n`],
};
const server = http.createServer((request, response) => {
    const { pathname } = new URL(request.url, "http://a");
    const file = path.join(folder, path.normalize(pathname).replace(/^\/blinky\//, "/"));
    if (pathname === "/favicon.ico") return response.writeHead(204).end();
    if (!Object.hasOwn(FILES, pathname) && !fs.existsSync(file)) return response.writeHead(404).end();
    const [type, content] = FILES[pathname] ??
        [file.endsWith(".wasm") ? "application/wasm" : "text/javascript", fs.readFileSync(file)];
    return response.writeHead(200, { "Content-Type": type }).end(content);
});
await new Promise((resolve) => { server.listen(0, "127.0.0.1", resolve); });
const browser = await browserStart(chromium);
let failure = null;
try {
    const one = await browser.page({ width: 800, height: 600 });
    await one.say("Page.addScriptToEvaluateOnNewDocument", { source:
        "window.printed = []; console.log = (...values) => { printed.push(values.join(' ')); };" });
    await one.open(`http://127.0.0.1:${server.address().port}/`);
    await one.until("document.title === 'done'", 30).catch(() => {});
    assert.deepEqual(one.problems, []);
    assert.equal(await one.evaluate("document.title"), "done");
    const [output] = blocks("output");
    assert.deepEqual(await one.evaluate("printed"), output.trimEnd().split("\n"));
} catch (error) {
    failure = error;
}
await browser.stop();
server.close();
if (failure !== null) {
    console.error(failure);
    process.exit(1);
}
