// Writes `parity/recorded/decorations.jsonl`: random steps with the decorations of a text of Monaco, and which ones it
// finds after each step.
//
// Usage: node oracle/decorations.mjs VSCODE OUTPUT
//
// Each line of the output is one text. Its steps are: `add` (range, owner, kind, and how it sticks), `change` (which
// one, and range), `kind` (which one, and kind), `remove`, `owner` (all of one goes away), and `edit` (range and text,
// or undo without them). Every place is a number of UTF-16 units, and the text has only ASCII. A kind is a set of: 1 a
// class behind, 2 a glyph, 4 the ruler, 8 a problem, 16 another font, 32 that it collapses. After each step there is a
// question: a range, an owner, and what is left out: 1 problems, 2 fonts, 4 all but the glyphs, or 8 all but the ruler.
// The answer has each one, by the order in which they were added, with its range.
import fs from 'node:fs';
import { monaco, random as seeded } from './lib.mjs';

const [vscode, output] = process.argv.slice(2);
const { createTextModel } = await monaco(vscode, 'test/common/testTextModel.js');
const { Range } = await monaco(vscode, 'common/core/range.js');
const { ModelDecorationOptions } = await monaco(vscode, 'common/model/textModel.js');

const optionsOf = (kind, stickiness) => ModelDecorationOptions.register({
	description: 'recorded', stickiness,
	className: kind & 8 ? 'squiggly-error' : kind & 1 ? 'back' : null,
	glyphMarginClassName: kind & 2 ? 'glyph' : null,
	overviewRuler: kind & 4 ? { color: 'red', position: 1 } : null,
	fontFamily: kind & 16 ? 'serif' : null, affectsFont: (kind & 16) !== 0,
	collapseOnReplaceEdit: (kind & 32) !== 0,
});

const out = [];
const random = seeded(11);
for (let turn = 0; turn < 150; turn++) {
	const start = Array.from({ length: random(8) }, () => 'x'.repeat(random(9))).join('\n');
	const model = createTextModel(start);
	const range = () => { const a = random(model.getValueLength() + 1), b = a + random(random(3) ? 5 : 40); return [a, Math.min(b, model.getValueLength())]; };
	const place = ([a, b]) => Range.fromPositions(model.getPositionAt(a), model.getPositionAt(b));
	const ids = [], how = [], kinds = [];
	const alive = () => { const all = ids.map((id, i) => i).filter(i => ids[i]); return all.length ? all[random(all.length)] : -1; };
	const steps = [];
	for (let step = 0; step < 30; step++) {
		const does = random(12), which = alive();
		let said;
		if (does < 5 || which < 0) {
			const [a, b] = range(), owner = random(4), kind = random(64), stickiness = random(4);
			said = ['add', a, b, owner, kind, stickiness];
			ids.push(model.deltaDecorations([], [{ range: place([a, b]), options: optionsOf(kind, stickiness) }], owner)[0]);
			how.push(stickiness);
			kinds.push(kind);
		} else if (does === 5) {
			const [a, b] = range();
			said = ['change', which, a, b];
			model.changeDecorations(accessor => accessor.changeDecoration(ids[which], place([a, b])));
		} else if (does === 6) {
			// One that enters or leaves the ruler goes to another tree without the shifts that it still had to take, and
			// ends in another place. It is a mistake of Monaco, so that never changes here.
			said = ['kind', which, (random(64) & ~4) | (kinds[which] & 4)];
			kinds[which] = said[2];
			model.changeDecorations(accessor => accessor.changeDecorationOptions(ids[which], optionsOf(said[2], how[which])));
		} else if (does === 7) {
			said = ['remove', which];
			model.deltaDecorations([ids[which]], []);
			ids[which] = null;
		} else if (does === 8 && random(3) === 0) {
			said = ['owner', random(4)];
			model.removeAllDecorationsWithOwnerId(said[1]);
			ids.forEach((id, i) => { if (id && !model.getDecorationOptions(id)) { ids[i] = null; } });
		} else {
			const [a, b] = range(), text = random(3) ? 'y'.repeat(random(4)) : 'y\ny';
			said = ['edit', a, b, text];
			model.applyEdits([{ range: place([a, b]), text }]);
		}
		const [a, b] = random(3) ? range() : [0, model.getValueLength()];
		const owner = random(4), without = random(8) ? random(4) : 4, ruler = random(8) === 0;
		const found = ruler
			? model.getOverviewRulerDecorations(owner, (without & 1) !== 0, (without & 2) !== 0)
			: model.getDecorationsInRange(place([a, b]), owner, (without & 1) !== 0, (without & 2) !== 0, false, (without & 4) !== 0);
		const answer = found.map(x => [ids.indexOf(x.id), model.getOffsetAt(x.range.getStartPosition()), model.getOffsetAt(x.range.getEndPosition())]);
		if (answer.some(([id]) => id < 0)) { throw new Error('a decoration that nobody added'); }
		steps.push([said, ruler ? [0, model.getValueLength(), owner, without | 8] : [a, b, owner, without], answer.sort((x, y) => x[0] - y[0])]);
	}
	out.push({ text: start, steps });
	model.dispose();
}
fs.writeFileSync(output, out.map(x => JSON.stringify(x)).join('\n') + '\n');
console.log(`${out.length} texts, ${out.flatMap(x => x.steps).reduce((sum, x) => sum + x[2].length, 0)} decorations found`);
process.exit(0);
