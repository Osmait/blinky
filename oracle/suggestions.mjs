// Writes `parity/recorded/suggestions.jsonl`: which suggestions Monaco shows at a cursor, and what the
// other cursors write when one is accepted, for texts made by chance.
// Usage: node oracle/suggestions.mjs VSCODE OUTPUT [COUNT] [FIRST_SEED]
//
// Each line of the output is one question with its answer. The places are bytes:
//   [text, start, end, suggestion, first cursor, other cursor, 1 if it is seen at the first one,
//    null or [start, end, letters] that the other one writes]
import fs from 'node:fs';
import './page.mjs';
import { monaco, random as seeded } from './lib.mjs';

const [vscode, output, count = '6000', firstSeed = '1'] = process.argv.slice(2);
const { inlineCompletionIsVisible } = await monaco(vscode, 'contrib/inlineCompletions/browser/model/inlineCompletionIsVisible.js');
const { getSecondaryEdits } = await monaco(vscode, 'contrib/inlineCompletions/browser/model/inlineCompletionsModel.js');
const { TextReplacement } = await monaco(vscode, 'common/core/edits/textEdit.js');
const { createTextModel } = await monaco(vscode, 'test/common/testTextModel.js');
const { Range } = await monaco(vscode, 'common/core/range.js');

const random = seeded(Number(firstSeed));
const pick = list => list[random(list.length)];
const pieces = ['a', 'b', 'A', 'foo', 'Foo', 'bar', '(', ')', ' ', '  ', '\t', '.', 'é', 'É', '漢'];
const many = (most, list = pieces) => Array.from({ length: random(most + 1) }, () => pick(list));

const file = fs.createWriteStream(output);
let seen = 0, repeated = 0;
for (let i = 0; i < Number(count); i++) {
	const own = many(3, [' ', '\t', '']).join('') + many(5).join('');
	// Often the same line twice, as the other cursor needs it.
	const lines = [own, random(3) ? own : many(5).join(''), ...(random(2) ? [many(4).join('')] : [])];
	const text = lines.join('\n');
	const byte = at => Buffer.byteLength(text.slice(0, at));
	const model = createTextModel(text);
	const start = random(own.length + 1), end = start + random(own.length - start + 1);
	const letters = text.slice(start, end).split('');
	for (let left = random(3); left > 0; left--) { letters.splice(random(letters.length + 1), random(6) ? 0 : 1, ...many(3), ...(random(12) ? [] : ['\n'])); }
	if (random(4) === 0) { letters.push(...many(3)); }
	const suggestion = letters.join('');
	const cursor = random(8) ? start + random(own.length - start + 1) : random(text.length + 1);
	const other = random(4) ? Math.min(text.length, own.length + 1 + cursor) : random(text.length + 1);

	const range = Range.fromPositions(model.getPositionAt(start), model.getPositionAt(end));
	const edit = new TextReplacement(range, suggestion);
	const positions = [model.getPositionAt(cursor), model.getPositionAt(other)];
	const isSeen = inlineCompletionIsVisible(edit, undefined, model, positions[0]);
	let repeat = null;
	// Out of the text Monaco reads a part that is not there. The core answers that there is none.
	try { repeat = getSecondaryEdits(model, positions, edit)[0] ?? null; } catch { repeat = null; }
	if (repeat) {
		const from = model.getOffsetAt(repeat.range.getStartPosition()), to = model.getOffsetAt(repeat.range.getEndPosition());
		repeat = [byte(from), byte(to), repeat.text];
	}
	seen += Number(isSeen);
	repeated += repeat ? 1 : 0;
	file.write(JSON.stringify([text, byte(start), byte(end), suggestion, byte(cursor), byte(other), Number(isSeen), repeat]) + '\n');
	model.dispose();
}
file.end();
console.log({ seen, repeated });
