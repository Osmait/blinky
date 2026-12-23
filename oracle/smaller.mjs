// Writes `parity/recorded/smaller.jsonl`: what `computeMoreMinimalEdits` of Monaco makes of edits by chance.
// Usage: node oracle/smaller.mjs VSCODE OUTPUT [TEXTS] [FIRST_SEED]
//
// Each line of the output is one question with its answer. The places are bytes:
//   [text, 1 if it is pretty, [[start, end, text], ...], [[start, end, text], ...]]
//       first the edits that come in, in any order, and then the ones that are left
import fs from 'node:fs';
import { monaco, random as seeded } from './lib.mjs';

const [vscode, output, count = '3000', firstSeed = '1'] = process.argv.slice(2);
const { EditorWorker } = await monaco(vscode, 'common/services/editorWebWorker.js');

const random = seeded(Number(firstSeed));
const pick = list => list[random(list.length)];
const pieces = ['a', 'b', ' ', '  ', '\t', '\n', '\n', '(', ')', '{', '}', ', ', ';', 'if', 'foo', 'é', '漢', '😀', '😃', 'x = 1'];
const make = most => Array.from({ length: random(most + 1) }, () => pick(pieces)).join('');

// Some texts write their breaks as other systems do.
const breaks = text => text.replaceAll('\n', () => pick(['\n', '\n', '\n', '\r\n', '\r']));

const worker = new EditorWorker();
const file = fs.createWriteStream(output);
let total = 0;
for (let i = 0; i < Number(count); i++) {
	const text = make(pick([3, 12, 60, 300]));
	const letters = [...text];
	const lines = text.split('\n'), url = `test:${i}`;
	worker.$acceptNewModel({ url, versionId: 1, lines, EOL: '\n' });
	const model = worker._getModel(url);
	const byte = place => Buffer.byteLength(text.slice(0, model.offsetAt({ lineNumber: place[0], column: place[1] })));
	const place = at => { const found = model.positionAt(letters.slice(0, at).join('').length); return [found.lineNumber, found.column]; };

	const cuts = Array.from({ length: 2 * (1 + random(random(4) ? 3 : 12)) }, () => random(letters.length + 1)).sort((a, b) => a - b);
	const edits = [];
	for (let at = 0; at < cuts.length; at += 2) {
		// Now and then one ends where the next one starts.
		const start = at > 0 && random(3) === 0 ? cuts[at - 1] : cuts[at], end = cuts[at + 1];
		const there = letters.slice(start, end);
		if (random(4)) { for (let left = random(4); left > 0; left--) { there.splice(random(there.length + 1), random(3), make(2)); } }
		const written = random(8) ? there.join('') : make(20);
		edits.push({ from: place(start), to: place(end), text: breaks(written) });
	}
	if (random(3) === 0) { edits.sort(() => random(3) - 1); }
	const pretty = random(2);
	const given = edits.map(({ from, to, text }) => ({ range: { startLineNumber: from[0], startColumn: from[1], endLineNumber: to[0], endColumn: to[1] }, text }));
	const asked = edits.map(({ from, to, text }) => [byte(from), byte(to), text]);
	const left = (await worker.$computeMoreMinimalEdits(url, given, pretty === 1)).map(({ range, text }) =>
		[byte([range.startLineNumber, range.startColumn]), byte([range.endLineNumber, range.endColumn]), text]);
	worker.$acceptRemovedModel(url);
	total += left.length;
	file.write(JSON.stringify([text, pretty, asked, left]) + '\n');
}
file.end();
console.log({ total });
