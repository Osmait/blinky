// Writes `parity/recorded/ghosts.jsonl`: the ghost text that Monaco has for suggestions made by chance.
// Usage: node oracle/ghosts.mjs VSCODE OUTPUT [COUNT] [FIRST_SEED]
//
// Each line of the output is one question with its answer. The places are bytes:
//   [text, start, end, suggestion, mode, cursor or -1, bytes of preview, null or [[place, letters, 1 if preview], ...]]
//       `mode` is 0 for "prefix", 1 for "subword" and 2 for "subwordSmart"
import fs from 'node:fs';
import './page.mjs';
import { monaco, random as seeded } from './lib.mjs';

const [vscode, output, count = '4000', firstSeed = '1'] = process.argv.slice(2);
const { computeGhostText } = await monaco(vscode, 'contrib/inlineCompletions/browser/model/computeGhostText.js');
const { TextReplacement } = await monaco(vscode, 'common/core/edits/textEdit.js');
const { Position } = await monaco(vscode, 'common/core/position.js');
const { Range } = await monaco(vscode, 'common/core/range.js');

const random = seeded(Number(firstSeed));
const pick = list => list[random(list.length)];
const pieces = ['a', 'b', 'foo', 'bar', '(', ')', '()', '(', ')', ' ', '  ', '\t', '{ ', ' }', ';', ', ', '=', '1', 'é', '漢', 'if ('];
const many = (most, list = pieces) => Array.from({ length: random(most + 1) }, () => pick(list));
const modes = ['prefix', 'subword', 'subwordSmart'];

const file = fs.createWriteStream(output);
let shown = 0;
for (let i = 0; i < Number(count); i++) {
	const lines = Array.from({ length: 1 + random(3) }, () => many(3, [' ', '\t', '  ']).join('') + many(6).join(''));
	const text = lines.join('\n');
	const starts = [0];
	for (const line of lines) { starts.push(starts.at(-1) + line.length + 1); }
	const position = at => { const line = starts.findLastIndex((start, index) => index < lines.length && start <= at); return new Position(line + 1, at - starts[line] + 1); };
	const byte = at => Buffer.byteLength(text.slice(0, at));
	const model = {
		getLineContent: line => lines[line - 1],
		getValueInRange: range => text.slice(starts[range.startLineNumber - 1] + range.startColumn - 1, starts[range.endLineNumber - 1] + range.endColumn - 1),
	};

	const line = random(lines.length), length = lines[line].length;
	let start = starts[line] + random(length + 1), end = Math.min(start + random(length + 1), starts[line] + length);
	if (random(20) === 0) { end = Math.min(text.length, end + 1 + random(4)); }
	// Mostly what is there with something more in it.
	const letters = text.slice(start, end).split('');
	for (let left = random(4); left > 0; left--) { letters.splice(random(letters.length + 1), random(8) ? 0 : 1, ...many(4), ...(random(12) ? [] : ['\n', 'x'])); }
	const suggestion = random(10) ? letters.join('') : many(8).join('');
	const mode = random(3), cursor = random(3) ? random(text.length + 1) : -1;
	const preview = random(3) ? 0 : random(suggestion.length + 1);

	const range = Range.fromPositions(position(start), position(end));
	const ghost = computeGhostText(new TextReplacement(range, suggestion), model, modes[mode], cursor < 0 ? undefined : position(cursor), preview);
	const parts = ghost?.parts.map(part => [byte(starts[ghost.lineNumber - 1] + part.column - 1), part.text, Number(part.preview)]) ?? null;
	shown += parts ? 1 : 0;
	file.write(JSON.stringify([text, byte(start), byte(end), suggestion, mode, cursor < 0 ? -1 : byte(cursor),
		Buffer.byteLength(suggestion.slice(suggestion.length - preview)), parts]) + '\n');
}
file.end();
console.log({ shown });
