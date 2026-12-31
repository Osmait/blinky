// Takes the picture that a link to the site shows, of the first screen of the home page: node site/picture.mjs FOLDER
// `CHROMIUM` says where the browser is. Then `build.mjs` has to run again, which copies it.
import path from "node:path";
import { fileURLToPath } from "node:url";
import { serve } from "./serve.mjs";
import { browserStart } from "./tests/browser.mjs";

const { server, address } = await serve(process.argv[2]);
const browser = await browserStart(process.env.CHROMIUM);
const page = await browser.page({ width: 1200, height: 630 });
await page.open(address);
await page.until("document.querySelector('.bk-ready') !== null");
await page.painted();
await page.picture(path.join(path.dirname(fileURLToPath(import.meta.url)), "home/picture.png"));
await browser.stop();
server.close();
