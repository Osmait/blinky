// Gives the page Monaco, the grammar and the data. Nothing of Monaco changes.
import { createHash } from 'node:crypto';
import fs from 'node:fs';
import http from 'node:http';
import path from 'node:path';

const TYPES = { '.js': 'text/javascript', '.json': 'application/json', '.css': 'text/css', '.ttf': 'font/ttf', '.svg': 'image/svg+xml' };
const PAGE = `<!DOCTYPE html><html><head><meta charset="utf-8"><title>E6</title>
<style>.e6-inside { font-weight: bold; } .e6-behind { background: rgba(255, 200, 0, 0.4); }</style></head><body><div id="editor"></div>
<script type="importmap">{"imports":{"vs/":"/out/vs/"}}</script><script src="/speed/clock.js"></script>
<script>
addEventListener('error', event => { window.e6Error ??= event.message ?? 'lost ' + (event.target.src ?? event.target.href); }, true);
addEventListener('unhandledrejection', event => { window.e6Error ??= String(event.reason); });
</script>
<script type="module" src="/speed/page.js"></script></body></html>`;

export async function serve({ vscode, definitions, data }) {
	const folders = { out: path.join(vscode, 'out'), definitions, speed: import.meta.dirname };
	const files = new Map(); // Each file of Monaco that a page read, and its hash.
	const server = http.createServer(async (request, response) => {
		const { pathname, search } = new URL(request.url, 'http://x');
		// With these the page is isolated, and its clock goes in steps of 5 microseconds and not of 100.
		const head = { 'cross-origin-opener-policy': 'same-origin', 'cross-origin-embedder-policy': 'require-corp', 'cache-control': 'no-store' };
		if (pathname === '/') { return response.writeHead(200, { ...head, 'content-type': 'text/html' }).end(PAGE); }
		if (pathname.startsWith('/data/')) {
			try {
				const body = await data(pathname.slice('/data/'.length));
				return response.writeHead(200, { ...head, 'content-type': 'application/octet-stream' }).end(body);
			} catch (error) { console.error(error.message); return response.writeHead(500, head).end(); }
		}
		const [, name, ...rest] = decodeURIComponent(pathname).split('/');
		const file = folders[name] && path.join(folders[name], ...rest);
		if (!file || !file.startsWith(folders[name] + path.sep) || !fs.existsSync(file) || fs.statSync(file).isDirectory()) { return response.writeHead(404, head).end(); }
		// Monaco imports its styles. Without them its rows are not in their places.
		if (file.endsWith('.css') && search !== '?style') {
			return response.writeHead(200, { ...head, 'content-type': 'text/javascript' }).end(`const link = document.createElement('link');
				link.rel = 'stylesheet'; link.href = ${JSON.stringify(`${pathname}?style`)}; document.head.append(link); await new Promise((done, fail) => { link.onload = done; link.onerror = fail; });`);
		}
		// Phase 0 left some files with its hooks, next to the ones of Monaco.
		const original = `${file}.original`;
		const body = fs.readFileSync(fs.existsSync(original) ? original : file);
		if (name === 'out' || name === 'definitions') { files.set(pathname, createHash('sha256').update(body).digest('hex')); }
		response.writeHead(200, { ...head, 'content-type': TYPES[path.extname(file)] ?? 'application/octet-stream' }).end(body);
	});
	await new Promise(resolve => server.listen(0, '127.0.0.1', resolve));
	return {
		address: `http://127.0.0.1:${server.address().port}/`,
		// One hash for everything that was served.
		monaco: () => ({ files: files.size, sha256: createHash('sha256').update([...files].sort().map(one => one.join(' ')).join('\n')).digest('hex') }),
		close: () => server.close(),
	};
}
