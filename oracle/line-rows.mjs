// Writes `parity/recorded/line-rows.jsonl`: where each place of a line is in its rows and back, as Monaco answers, for
// the lines of its tests and others made by chance.
//
// Usage: node oracle/line-rows.mjs VSCODE OUTPUT [LINES] [SEED]
//
// A line only has letters of one byte. `hints` has the place of each one, its bytes, and where the cursor stops around
// it: 0 both sides, 1 right, 2 left, 3 none. `cuts` has the end of each row, with the hints inside. Then, for each of
// the affinities (none, left, right, left of the hints, right of them), `rows` has the row and the byte of each place of
// the line, and `normal` the same for each place of each row. `places` has the place of the line of each one of those,
// and `inside` its hint, or -1. The blanks at the start of a row do not count.
import fs from 'node:fs';
import { monaco, random } from './lib.mjs';

const [vscode, output, count = '300', seed = '1'] = process.argv.slice(2);
const { ModelLineProjectionData } = await monaco(vscode, 'common/modelLineProjectionData.js');
const next = random(Number(seed));
const pick = list => list[next(list.length)];

const tested = [
	{ hints: [[2, 1, 0], [3, 2, 0], [10, 3, 0]], cuts: [10, 100], start: 10 },
	{ hints: [[2, 1, 0], [2, 2, 0], [6, 3, 0]], cuts: [10, 100], start: 0 },
	{ hints: [[2, 1, 0], [2, 2, 0], [7, 3, 0]], cuts: [10, 100], start: 0 },
	{ hints: [], cuts: [100], start: 10 },
];
const made = Array.from({ length: Number(count) }, () => {
	const bytes = next(40);
	const places = Array.from({ length: pick([0, 1, 2, 3, 6]) }, () => next(bytes + 1)).sort((a, b) => a - b);
	// Several at the same place are the hard ones.
	for (let i = 1; i < places.length; i++) { if (next(2) === 0) { places[i] = places[i - 1]; } }
	const hints = places.map(at => [at, next(5), next(4)]);
	const whole = bytes + hints.reduce((sum, x) => sum + x[1], 0);
	const cuts = [];
	for (let at = 1 + next(9); at < whole; at += 1 + next(9)) { cuts.push(at); }
	return { hints, cuts: [...cuts, whole], start: pick([0, 0, 2, 8]) };
});

const out = [...tested, ...made].map(line => {
	const { hints, cuts, start } = line;
	const options = hints.map(([, bytes, cursorStops]) => ({ content: 'x'.repeat(bytes), cursorStops }));
	const data = new ModelLineProjectionData(hints.length ? hints.map(x => x[0]) : null, hints.length ? options : null, cuts, [], start);
	const bytes = cuts.at(-1) - hints.reduce((sum, x) => sum + x[1], 0);
	const place = ({ outputLineIndex: row, outputOffset: at }) => [row, at - (row > 0 ? start : 0)];
	const all = cuts.flatMap((end, row) => Array.from({ length: end - (cuts[row - 1] ?? 0) + 1 }, (_, at) => [row, at]));
	const inRow = ([row, at]) => [row, at + (row > 0 ? start : 0)];
	const affinities = [2, 0, 1, 3, 4]; // None, Left, Right, LeftOfInjectedText, RightOfInjectedText.
	return {
		...line, bytes,
		rows: affinities.map(affinity => Array.from({ length: bytes + 1 }, (_, at) => place(data.translateToOutputPosition(at, affinity)))),
		normal: affinities.map(affinity => all.map(x => place(data.normalizeOutputPosition(...inRow(x), affinity)))),
		places: all.map(x => data.translateToInputOffset(...inRow(x))),
		inside: all.map(x => { const found = data.getInjectedText(...inRow(x)); return found ? options.indexOf(found.options) : -1; }),
	};
});
fs.writeFileSync(output, out.map(x => JSON.stringify(x)).join('\n') + '\n');
console.log(`${out.length} lines`);
