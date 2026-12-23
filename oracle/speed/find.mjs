// How long V8 takes to find the patterns of `docs/budgets/find.md`, line by line as Monaco does. What Monaco takes to make
// each line, and a place for each match, is not counted. `bench/find.c` measures the same with Blinky.
//
// Usage: node oracle/speed/find.mjs VSCODE OUTPUT [ROUNDS]
//
// Writes to OUTPUT some 16 MiB of the TypeScript of VS Code, which is what both look at.
import fs from 'node:fs';
import path from 'node:path';

const [vscode, output, rounds = '5'] = process.argv.slice(2);
const folder = path.join(vscode, 'src/vs');
let text = '';
for (const file of fs.readdirSync(folder, { recursive: true }).sort()) {
	if (!file.endsWith('.ts')) { continue; }
	text += fs.readFileSync(path.join(folder, file), 'utf8').replaceAll('\r\n', '\n');
	if (text.length > 16 * 2 ** 20) { break; }
}
fs.writeFileSync(output, text);
const mib = Buffer.byteLength(text) / 2 ** 20;
const lines = text.split('\n');
console.log(`${mib.toFixed(1)} MiB, ${lines.length} lines, node ${process.version}, V8 ${process.versions.v8}`);

const patterns = ['getLineContent', 'function\\s+\\w+\\(', '\\bconst\\b.*=>', '[A-Z]\\w+Service', '\\d+', '(\\w+)\\s*=\\s*\\1\\b',
	'\\w+$', '^\\s*//.*$', 'zzz[a-z]+q', 'todo|fixme'];
for (const pattern of patterns) {
	const flags = pattern.startsWith('todo') ? 'giu' : 'gu';
	let best = Infinity, matches = 0;
	for (let round = 0; round < Number(rounds); round++) {
		const regex = new RegExp(pattern, flags);
		matches = 0;
		const start = performance.now();
		for (const line of lines) {
			regex.lastIndex = 0;
			for (let match = regex.exec(line); match; match = regex.exec(line)) {
				matches++;
				if (match[0] === '') { regex.lastIndex++; }
			}
		}
		best = Math.min(best, performance.now() - start);
	}
	const speed = Math.round(mib / best * 1000);
	console.log(`${pattern.padEnd(22)} ${flags.padEnd(3)} ${String(matches).padStart(8)} matches ${String(speed).padStart(6)} MiB/s`);
}
