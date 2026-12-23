// Writes `parity/lsp.json`: every method of the Language Server Protocol, from the official package. And
// `modules/lsp/methods.h` and the constants of `include/blinky_lsp.h`, with their names and what a server says to have them.
//
// Usage: node oracle/lsp.mjs FOLDER, where FOLDER is `vscode-languageserver-protocol` 3.18.
import fs from 'node:fs';
import path from 'node:path';
import { createRequire } from 'node:module';
import { fileURLToPath } from 'node:url';

const here = path.join(path.dirname(fileURLToPath(import.meta.url)), '..');
const folder = path.resolve(process.argv[2] ?? '');
const { version } = JSON.parse(fs.readFileSync(path.join(folder, 'package.json'), 'utf8'));
if (!version.startsWith('3.18.')) { throw new Error(`The version is ${version}, and not 3.18`); }
const protocol = createRequire(import.meta.url)(path.join(folder, 'lib/common/api.js'));

const rows = new Map();
function visit(object, depth) {
	if (depth > 3 || !object || (typeof object !== 'object' && typeof object !== 'function')) { return; }
	for (const value of Object.values(object)) {
		const kind = value?.type?.constructor?.name ?? '';
		if (typeof value?.method === 'string' && /Request|Notification/.test(kind)) {
			rows.set(value.method, {
				method: value.method,
				kind: kind.includes('Request') ? 'request' : 'notification',
				from: value.messageDirection === 'serverToClient' ? 'server' : 'client',
				client: value.capabilities?.client,
				server: value.capabilities?.server,
			});
		} else if (typeof value === 'object') { visit(value, depth + 1); }
	}
}
visit(protocol, 0);
// The ones of the protocol itself, which the package keeps apart.
for (const [method, from] of [['$/cancelRequest', 'both'], ['$/progress', 'both'], ['$/setTrace', 'client'], ['$/logTrace', 'server']]) {
	rows.set(method, { method, kind: 'notification', from });
}

// What `modules/lsp` has done: the method, and its tests.
const done = {};
const list = [...rows.values()].sort((a, b) => (a.method < b.method ? -1 : 1))
	.map(row => ({ ...row, state: done[row.method] ? 'done' : 'pending', tests: done[row.method] }));
const count = kind => list.filter(row => row.kind === kind).length;
if (count('request') !== 69 || count('notification') !== 26) {
	throw new Error(`${count('request')} requests and ${count('notification')} notifications, and not 69 and 26`);
}
const about = { '//': 'Written by oracle/lsp.mjs. docs/PARITY.md says what each state means.', version: '3.18' };
const text = JSON.stringify(about).slice(0, -1) + ',"methods":[\n' + list.map(row => JSON.stringify(row)).join(',\n') + '\n]}\n';
fs.writeFileSync(path.join(here, 'parity/lsp.json'), text);

const constant = method => 'BLK_LSP_' + method.replace('$/', '').replace(/([a-z])([A-Z])/g, '$1_$2').replaceAll('/', '_').toUpperCase();
if (new Set(list.map(row => constant(row.method))).size !== list.length) { throw new Error('Two methods have the same constant'); }
const from = { client: 'BK_LSP_FROM_CLIENT', server: 'BK_LSP_FROM_SERVER', both: 'BK_LSP_FROM_BOTH' };
fs.writeFileSync(path.join(here, 'modules/lsp/methods.h'), `// Written by oracle/lsp.mjs from the official list of version 3.18. Do not edit it.
//
// BK_LSP_METHOD(constant, name, is_request, from, capability): the capability is where the server
// says that it has it, or an empty text if the protocol does not say.
#pragma once

// clang-format off
#define BK_LSP_METHODS(BK_LSP_METHOD) \\
${list.map(row => `    BK_LSP_METHOD(${constant(row.method)}, \\\n        "${row.method}", ${row.kind === 'request'}, ${from[row.from]}, \\\n        "${row.server ?? ''}")`).join(' \\\n')}
// clang-format on
`);
const header = path.join(here, 'include/blinky_lsp.h');
const [before, after] = [/^[^]*\/\/ methods: start\n/, /\/\/ methods: end\n[^]*$/].map(part => fs.readFileSync(header, 'utf8').match(part)[0]);
fs.writeFileSync(header, before + list.map((row, index) => `#define ${constant(row.method)} ${index}U`).map((line, index) => (line + ` // ${list[index].method}`).length > 100 ? line + '\n' : line + ` // ${list[index].method}\n`).join('') + after);
console.log(`${list.length} methods, ${list.filter(row => row.state === 'done').length} done`);
