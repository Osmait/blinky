// Writes `parity/recorded/looks.jsonl`: in which way Monaco shows edits made by chance, and which lines they change.
// Usage: node oracle/looks.mjs VSCODE OUTPUT [COUNT] [FIRST_SEED]
//
// Each line of the output is one question with its answer. The places are bytes, and the lines start at zero:
//   [text, [[start, end, letters], ...], [cursor, ...], shifting, may it go beside, does it fit there,
//    way, first line, how many go out, [new line, ...], null or [[start, end, letters], ...]]
//       `shifting` is 0 for "always", 1 for "horizontal" and 2 for "never"
//       The last one is the words that are painted, when the way is "wordReplacements"
import fs from 'node:fs';
import './page.mjs';
import { monaco, random as seeded } from './lib.mjs';

const [vscode, output, count = '6000', firstSeed = '1'] = process.argv.slice(2);
const views = 'contrib/inlineCompletions/browser/view/inlineEdits';
const { InlineEditsView } = await monaco(vscode, `${views}/inlineEditsView.js`);
const { InlineEditsSideBySideView } = await monaco(vscode, `${views}/inlineEditsViews/inlineEditsSideBySideView.js`);
const { InlineEditWithChanges } = await monaco(vscode, `${views}/inlineEditWithChanges.js`);
const { TextEdit, TextReplacement } = await monaco(vscode, 'common/core/edits/textEdit.js');
const { StringText } = await monaco(vscode, 'common/core/text/abstractText.js');
const { RangeMapping, lineRangeMappingFromRangeMappings } = await monaco(vscode, 'common/diff/rangeMapping.js');
const { Range } = await monaco(vscode, 'common/core/range.js');

const random = seeded(Number(firstSeed));
const pick = list => list[random(list.length)];
const pieces = ['a', 'b', 'foo', 'bar', '(', ')', '.', ' ', '  ', '\t', ';', '1', 'é', '漢', '\u3000'];
const many = (most, list = pieces) => Array.from({ length: random(most + 1) }, () => pick(list));
const value = it => ({ read: () => it, get: () => it });

const file = fs.createWriteStream(output);
const seen = {};
for (let i = 0; i < Number(count); i++) {
	const lines = Array.from({ length: 1 + random(5) }, () => random(6) ? many(2, ['\t', '  ', ' ']).join('') + many(6).join('') : '');
	if (random(40) === 0) { lines[0] += 'x'.repeat(95 + random(10)); }
	const text = lines.join('\n');
	const original = new StringText(text);
	const byte = at => Buffer.byteLength(text.slice(0, at));
	const positions = original.getTransformer();

	// Pieces that do not touch, as the core gives them.
	const edits = [];
	let from = 0;
	for (let left = random(3) ? 1 : 1 + random(3); left > 0 && from <= text.length; left--) {
		const start = random(4) ? from + random(Math.min(text.length - from, 30) + 1) : Math.max(from, text.lastIndexOf('\n', from + random(30)) + 1);
		const end = random(2) ? start : Math.min(text.length, start + random(12));
		const letters = random(4) ? many(3) : random(2) ? many(4, [' ', '\t', '\n', 'x', 'y z']) : [];
		if (random(8) === 0) { letters.push('\n', ...many(3)); }
		if (random(30) === 0) { letters.push('w'.repeat(97 + random(5))); }
		const written = letters.join('');
		if (written === text.slice(start, end)) { continue; }
		edits.push([start, end, written]);
		from = end + 1;
	}
	if (edits.length === 0) { continue; }

	const cursors = Array.from({ length: random(5) ? 1 : 2 }, () => random(text.length + 1));
	const shifting = random(3), mayBeside = random(4) !== 0, fits = random(3) !== 0;
	const edit = new TextEdit(edits.map(([start, end, written]) => new TextReplacement(Range.fromPositions(positions.getPosition(start), positions.getPosition(end)), written)));
	const newText = new StringText(edit.applyToString(text));
	const at = cursors.map(cursor => positions.getPosition(cursor));
	const inline = new InlineEditWithChanges(original, { kind: 'edit' }, edit, at[0], at, [], { action: { kind: 'edit' }, originalTextRef: { uri: 'a' } });
	const diff = lineRangeMappingFromRangeMappings(RangeMapping.fromEdit(edit), original, newText, true);

	InlineEditsSideBySideView.fitsInsideViewport = () => fits;
	const view = {
		_previousView: undefined, _editor: { getLayoutInfo: () => ({ width: 1 }), getModel: () => ({ uri: 'a', getEOL: () => '\n' }) },
		_editorObs: { model: value({ uri: 'a' }), layoutInfoWidth: value(1) },
		_useCodeShifting: value(['always', 'horizontal', 'never'][shifting]), _renderSideBySide: value(mayBeside ? 'auto' : 'never'),
		_getCacheId: () => 'a',
	};
	Object.setPrototypeOf(view, InlineEditsView.prototype);
	const model = { inlineEdit: inline, editorType: 'textEditor', displayLocation: undefined };
	const state = view._determineRenderState({ ...model, newText, diff }, undefined, diff, newText);
	if (!state) { continue; }
	const way = state.kind;
	seen[way] = (seen[way] ?? 0) + 1;
	const words = way !== 'wordReplacements' ? null : state.replacements.map(one => {
		const [start, end] = [one.range.getStartPosition(), one.range.getEndPosition()].map(place => byte(positions.getOffset(place)));
		return [start, end, one.text];
	});
	const { originalLineRange, lineEdit } = inline;
	file.write(JSON.stringify([text, edits.map(([start, end, written]) => [byte(start), byte(end), written]), cursors.map(byte),
		shifting, Number(mayBeside), Number(fits), way, originalLineRange.startLineNumber - 1, originalLineRange.length, lineEdit.newLines, words]) + '\n');
}
file.end();
console.log(seen);
