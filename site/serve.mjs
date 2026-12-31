// Gives the files of a folder, as any server of files does: node site/serve.mjs [FOLDER] [PORT]
// Under `/blinky/` it has the same ones, to see that the site works in a folder too.
import fs from "node:fs";
import http from "node:http";
import path from "node:path";
import { pathToFileURL } from "node:url";

const TYPES = { ".html": "text/html; charset=utf-8", ".js": "text/javascript", ".css": "text/css",
    ".wasm": "application/wasm", ".woff2": "font/woff2", ".png": "image/png", ".json": "application/json",
    ".svg": "image/svg+xml", ".xml": "application/xml" };

export function serve(folder, port = 0) {
    const root = path.resolve(folder);
    const server = http.createServer((request, response) => {
        const asked = decodeURIComponent(new URL(request.url, "http://a").pathname).replace(/^\/blinky\//, "/");
        const file = path.join(root, path.normalize(asked).replace(/\/$/, "/index.html"));
        if (!file.startsWith(root) || !fs.existsSync(file)) {
            response.writeHead(404, { "Content-Type": "text/plain" }).end("It is not here.\n");
        } else if (fs.statSync(file).isDirectory()) {
            response.writeHead(301, { Location: `${new URL(request.url, "http://a").pathname}/` }).end();
        } else {
            response.writeHead(200, { "Content-Type": TYPES[path.extname(file)] ?? "text/plain; charset=utf-8" });
            response.end(fs.readFileSync(file));
        }
    });
    return new Promise((resolve) => {
        server.listen(port, "127.0.0.1", () => resolve({ server, address: `http://127.0.0.1:${server.address().port}` }));
    });
}

if (import.meta.url === pathToFileURL(process.argv[1]).href) {
    const { address } = await serve(process.argv[2] ?? "build/site", Number(process.argv[3] ?? 8000));
    console.log(`${address}/`);
}
