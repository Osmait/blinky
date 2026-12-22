// Writes `parity/recorded/rows.jsonl`: how Monaco cuts a row in pieces to paint it.
//
// Usage: node oracle/rows.mjs VSCODE OUTPUT
//
// Each line of the output is one row: its text, where each token ends, which blanks are shown (0 none, 1 the ones at a
// boundary, 2 the selected ones, 3 the ones at the end, 4 all), whether control characters are, whether its line goes on
// in another row, the selected ranges, and the marks: start, end, look and kind (0 the letters, 1 before, 2 after, 4 only
// width). `pieces` has where each one ends, its token, or -1 for blanks and -2 for a control character, and its looks.
// Places are units of UTF-16, and the texts have a letter of three bytes and one of four too.
import fs from 'node:fs';
import { monaco, random as seeded } from './lib.mjs';

const [vscode, output] = process.argv.slice(2);
const { RenderLineInput, renderViewLine2 } = await monaco(vscode, 'common/viewLayout/viewLineRenderer.js');
const { LineDecoration } = await monaco(vscode, 'common/viewLayout/lineDecorations.js');
const { OffsetRange } = await monaco(vscode, 'common/core/ranges/offsetRange.js');
// What the painter asks of the tokens of a row. Each one has a class of its own.
const tokensOf = ends => ({ getCount: () => ends.length, getEndOffset: i => ends[i], getClassName: i => `mtk${i + 1}` });

const BLANKS = ['none', 'boundary', 'selection', 'trailing', 'all'];
const LETTERS = ['a', 'b', 'c', '<', ' ', ' ', ' ', '\t', '你', '😀', '\u0001', '\u007f', '\u202e'];
const random = seeded(5);
const out = [];
for (let turn = 0; turn < 4000; turn++) {
	const letters = Array.from({ length: random(turn % 5 ? 12 : 40) }, () => LETTERS[random(random(3) ? 7 : LETTERS.length)]);
	const text = letters.join('');
	const places = [0];
	for (const letter of letters) { places.push(places.at(-1) + letter.length); }
	const range = () => { const a = random(places.length), b = a + random(places.length - a); return [places[a], places[b]]; };
	const tokens = text ? [...new Set([...Array.from({ length: random(5) }, () => places[random(places.length)]), text.length])].filter(x => x).sort((a, b) => a - b) : [];
	const blanks = random(5), control = random(2) === 1, more = random(2) === 1;
	let selected = null;
	if (blanks === 2) {
		const ends = [...new Set(Array.from({ length: 2 * random(3) }, () => places[random(places.length)]))].sort((a, b) => a - b);
		selected = [];
		for (let i = 0; i + 1 < ends.length; i += 2) { selected.push([ends[i], ends[i + 1]]); }
	}
	const marks = Array.from({ length: random(6) }, (_, look) => {
		const kind = [0, 0, 0, 1, 2, 4][random(6)], [a, b] = range();
		return kind ? [a, a, look, kind] : [a, b, look, kind];
	}).filter(([a, b, , kind]) => kind || a < b);
	const input = new RenderLineInput(true, true, text, more, /^[\t\n\r\x20-\x7E]*$/.test(text), false, 0,
		tokensOf(tokens),
		marks.map(([a, b, look, kind]) => new LineDecoration(a + 1, b + 1, `look${look}`, kind)),
		4, 0, 10, 10, 10, -1, BLANKS[blanks], control, false, selected && selected.map(([a, b]) => new OffsetRange(a, b)), null, 0);
	const { html } = renderViewLine2(input);
	const classes = [...html.matchAll(/<span class="([^"]*)">/g)].map(x => x[1].split(' '));
	const spans = [...html.matchAll(/<span\s+class="[^"]*">([^<]*)<\/span>/g)].map(x => x[1]);
	// Where each piece ends, from what it writes: every letter writes one thing, or some that are known.
	let at = 0, column = 0;
	const pieces = [];
	spans.forEach((written, i) => {
		const names = classes[i], blank = names.includes('mtkw');
		let left = written.replace(/&[a-z#0-9]+;/g, 'x');
		while (left.length > 0) {
			const point = text.codePointAt(at), size = point > 0xffff ? 2 : 1;
			let used = size, wide = 1;
			if (point === 9) { used = wide = 4 - column % 4; } else if (blank) { used = 2; } else if (control && point === 0x202e) { used = wide = 8; }
			else if (point === 0x4f60) { wide = 2; } else if (size === 2) { wide = 2; }
			left = left.slice(used); at += size; column += wide;
		}
		const token = names.map(x => /^mtk(\d+)$/.exec(x)).find(x => x);
		pieces.push([at, blank ? -1 : names.includes('mtkcontrol') ? -2 : token ? Number(token[1]) - 1 : -1,
			names.map(x => /^look(\d+)$/.exec(x)).filter(x => x).map(x => Number(x[1])).sort((a, b) => a - b)]);
	});
	if (at !== text.length) { throw new Error(`${JSON.stringify(text)}: ${at} of ${text.length}: ${html}`); }
	// A single space at the end of a row that goes on is a piece of its own, painted as the one before it.
	const joined = [];
	for (const piece of pieces) {
		const before = joined.at(-1), start = before ? before[0] : 0, last = joined.length > 1 ? joined.at(-2)[0] : 0;
		if (before && piece[1] >= 0 && piece[1] === before[1] && String(piece[2]) === String(before[2]) && piece[0] > start && start > last
			&& blanks === 1 && start === text.length - 1) { before[0] = piece[0]; } else { joined.push(piece); }
	}
	out.push({ text, tokens, blanks, control, more, selected: selected ?? [], marks, pieces: text || marks.length ? joined : [] });
}
fs.writeFileSync(output, out.map(x => JSON.stringify(x)).join('\n') + '\n');
console.log(`${out.length} rows, ${out.reduce((sum, x) => sum + x.pieces.length, 0)} pieces`);
