// Writes `parity/recorded/rows.jsonl`: how Monaco cuts a row in pieces to paint it.
//
// Usage: node oracle/rows.mjs VSCODE OUTPUT
//
// Each line of the output is one row: its text, where each token ends, which blanks are shown (0 none, 1 the ones at a
// boundary, 2 the selected ones, 3 the ones at the end, 4 all), whether control characters are, whether its line goes on
// in another row, the selected ranges, and the marks: start, end, look and kind (0 the letters, 1 before, 2 after, 4 only
// width). `pieces` has where each one ends, its token, or -1 for blanks and -2 for a control character, and its looks.
// Places are units of UTF-16, and the texts have a letter of three bytes and one of four too. The rows of the tests of
// Monaco come last, and `test` says which one.
import fs from 'node:fs';
import { registerHooks } from 'node:module';
import { monaco, random as seeded } from './lib.mjs';

const [vscode, output] = process.argv.slice(2);
// The rows of the tests of Monaco, with the parts that they have before the ones that only HTML needs: pieces that are
// not too long, and the cells of letters of East Asia.
registerHooks({
	load(url, context, next) {
		const loaded = next(url, context);
		if (!url.endsWith('/common/viewLayout/viewLineRenderer.js')) { return loaded; }
		const before = '  if (!input.containsRTL) {\n    tokens = splitLargeTokens(';
		const source = String(loaded.source);
		if (source.split(before).length !== 2) { throw new Error('viewLineRenderer.js is not as expected'); }
		const start = 'function resolveRenderLineInput(input) {\n';
		if (source.split(start).length !== 2) { throw new Error('viewLineRenderer.js is not as expected'); }
		return { ...loaded, source: source.replace(before, `  globalThis.rowCut?.(input, len, tokens);\n${before}`).replace(start, `${start}  globalThis.rowStart?.(input);\n`) };
	},
});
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

const chance = out.length;
let test = '';
// With other fonts each blank or each tab is a part of its own, only to give it a width in HTML. And some tests do not say
// that their text has more than ASCII.
globalThis.rowStart = input => {
	input.useMonospaceOptimizations = true;
	input.renderSpaceWidth = input.spaceWidth;
	input.isBasicASCII = /^[\t\n\r\x20-\x7E]*$/.test(input.lineContent);
};
globalThis.rowCut = (input, len, parts) => {
	if (input.fauxIndentLength > 0) { return; } // Our indent is not text.
	if (test === 'issue-99589') { return; } // Blanks between letters of right to left: `docs/DIVERGENCES.md`.
	const text = input.lineContent.slice(0, len), ends = [];
	for (let i = 0; i < input.lineTokens.getCount(); i++) {
		const end = Math.min(input.lineTokens.getEndOffset(i), len);
		if (end > (ends.at(-1) ?? 0)) { ends.push(end); }
	}
	// Tokens that do not reach the end of the row: the last one does here.
	if (ends.at(-1) !== len) { ends.pop(); ends.push(len); }
	const looks = [...new Set(input.lineDecorations.map(x => x.className))];
	const cut = parts.map(({ endIndex, type }) => {
		const names = type.split(' ');
		const kind = names.includes('mtkw') || names.includes('mtkz') ? -1 : names.includes('mtkcontrol') ? -2 : names.some(x => /^mtk\d+$/.test(x))
			? ends.findIndex(end => end >= endIndex) : -1;
		return [endIndex, kind, looks.flatMap((look, at) => look.split(' ').every(x => names.includes(x)) ? [at] : [])];
	});
	// A last space that is not shown is a piece like the one before it, as above.
	const pieces = cut.filter(([, kind, look], i) => {
		const after = cut[i + 1];
		return !(after && i === cut.length - 2 && kind >= 0 && kind === after[1] && String(look) === String(after[2]) && after[0] === cut[i][0] + 1 && text.endsWith(' '));
	});
	// One of the kind 3 only says that the letters may be wider, and one before or after a place has no letters in the
	// editor, but some tests give it some: then it is painted over them. None starts or ends in the middle of a letter.
	const inside = at => at > 0 && at < text.length && text.charCodeAt(at) >> 10 === 0x37;
	const marks = input.lineDecorations.map(x => {
		const a = x.startColumn - 1 - inside(x.startColumn - 1), b = x.endColumn - 1 + inside(x.endColumn - 1);
		return [a, b, looks.indexOf(x.className), x.type === 3 || a < b ? 0 : x.type];
	});
	out.push({
		test, text, tokens: ends, blanks: input.renderWhitespace, control: input.renderControlCharacters,
		more: input.continuesWithWrappedLine || len < input.lineContent.length,
		selected: (input.selectionsOnLine ?? []).map(x => [x.start, x.endExclusive]), marks, pieces,
	});
};
globalThis.suite = (name, body) => body();
globalThis.setup = globalThis.teardown = globalThis.suiteSetup = globalThis.suiteTeardown = () => { };
const bodies = [];
globalThis.test = (name, body) => { bodies.push([name, body]); };
globalThis.test.skip = globalThis.suite.skip = () => { };
await monaco(vscode, 'test/common/viewLayout/viewLineRenderer.test.js');
// The ones that compare with a file end there, after painting.
for (const [name, body] of bodies) { test = name; try { await body(); } catch { } }
fs.writeFileSync(output, out.map(x => JSON.stringify(x)).join('\n') + '\n');
console.log(`${out.length} rows, ${out.length - chance} of the tests, ${out.reduce((sum, x) => sum + x.pieces.length, 0)} pieces`);
