// Gives the files of a folder, as any server of files does: node site/serve.mjs [FOLDER] [PORT] [BASE]
// With a base, such as `/blinky/`, they are only under it, as where a site is one of several. For the tests, `late` is
// how many milliseconds the scripts and the fonts wait, as from far away.
import fs from "node:fs";
import http from "node:http";
import path from "node:path";
import { pathToFileURL } from "node:url";

const TYPES = { ".html": "text/html; charset=utf-8", ".js": "text/javascript", ".css": "text/css",
    ".wasm": "application/wasm", ".woff2": "font/woff2", ".png": "image/png", ".json": "application/json",
    ".svg": "image/svg+xml", ".xml": "application/xml" };

export function serve(folder, port = 0, base = "/", late = 0) {
    const root = path.resolve(folder);
    const server = http.createServer((request, response) => {
        const asked = path.posix.normalize(decodeURIComponent(new URL(request.url, "http://a").pathname));
        const file = path.join(root, asked.slice(base.length - 1).replace(/\/$/, "/index.html"));
        if (!asked.startsWith(base) || !file.startsWith(root) || !fs.existsSync(file)) {
            response.writeHead(404, { "Content-Type": "text/plain" }).end("It is not here.\n");
        } else if (fs.statSync(file).isDirectory()) {
            response.writeHead(301, { Location: `${new URL(request.url, "http://a").pathname}/` }).end();
        } else {
            response.writeHead(200, { "Content-Type": TYPES[path.extname(file)] ?? "text/plain; charset=utf-8" });
            setTimeout(() => response.end(fs.readFileSync(file)), /\.(js|woff2|bin)$/.test(file) ? late : 0);
        }
    });
    return new Promise((resolve) => {
        server.listen(port, "127.0.0.1", () => resolve({ server, address: `http://127.0.0.1:${server.address().port}${base}` }));
    });
}

if (import.meta.url === pathToFileURL(process.argv[1]).href) {
    const { address } = await serve(process.argv[2] ?? "build/site", Number(process.argv[3] ?? 8000), process.argv[4]);
    console.log(address);
}
