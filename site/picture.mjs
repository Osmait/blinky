// Takes the picture that a link to the site shows, of the first screen of each design: node site/picture.mjs FOLDER
// `CHROMIUM` says where the browser is. Then `build.mjs` has to run again, which copies them.
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { serve } from "./serve.mjs";
import { browserStart } from "./tests/browser.mjs";

const folder = path.resolve(process.argv[2]);
const options = path.join(path.dirname(fileURLToPath(import.meta.url)), "options");
const { server, address } = await serve(folder);
const browser = await browserStart(process.env.CHROMIUM);
for (const name of fs.readdirSync(path.join(folder, "options"))) {
    const page = await browser.page({ width: 1200, height: 630 });
    await page.open(`${address}/options/${name}/index.html`);
    await page.until("document.querySelector('.bk-ready') !== null");
    await page.evaluate("new Promise((resolve) => { requestAnimationFrame(() => requestAnimationFrame(resolve)); })");
    await page.picture(path.join(options, name, "picture.png"));
    await page.close();
}
await browser.stop();
server.close();
