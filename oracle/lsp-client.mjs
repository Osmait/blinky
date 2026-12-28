// Writes `parity/lsp-client.json`: every name that the capabilities of a client may have in the Language Server
// Protocol, as a path with points.
//
// Usage: node oracle/lsp-client.mjs FILE, where FILE is `lua/vim/lsp/_meta/protocol.lua` of Neovim 0.13, which has the
// types of the protocol, made from its official description.
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const here = path.join(path.dirname(fileURLToPath(import.meta.url)), '..');
const text = fs.readFileSync(process.argv[2] ?? '', 'utf8');
if (!text.includes('Based on LSP protocol 3.18')) { throw new Error('It is not the protocol 3.18'); }

const types = new Map();
let one;
for (const line of text.split('\n')) {
	const start = /^---@class (\S+?)(?:: *(.+))?$/.exec(line);
	const field = /^---@field (\S+?)\?? (.+)$/.exec(line);
	if (start) {
		one = { parents: (start[2] ?? '').split(/, */).filter(Boolean), fields: [] };
		types.set(start[1], one);
	} else if (line.startsWith('---@alias')) {
		one = undefined;
	} else if (field && one) { one.fields.push({ name: field[1], kinds: field[2].split('|') }); }
}

const names = [];
function visit(type, before, around) {
	const own = types.get(type);
	if (!own) { return; }
	if (around.includes(type)) { throw new Error(`${type} is inside of itself`); }
	for (const parent of own.parents) { visit(parent, before, [...around, type]); }
	for (const { name, kinds } of own.fields) {
		names.push(before + name);
		for (const kind of kinds) { visit(kind, `${before}${name}.`, [...around, type]); }
	}
}
visit('lsp.ClientCapabilities', '', []);
if (names.length < 200 || new Set(names).size !== names.length) { throw new Error(`${names.length} names, or one is twice`); }
const about = { '//': 'Written by oracle/lsp-client.mjs. docs/PARITY.md says what it is.', version: '3.18' };
fs.writeFileSync(path.join(here, 'parity/lsp-client.json'), JSON.stringify(about).slice(0, -1) + ',"names":[\n' +
	names.sort().map(name => JSON.stringify(name)).join(',\n') + '\n]}\n');
console.log(`${names.length} names`);
